// Optional low-latency macOS CoreAudio (AUHAL) Headphone Cue (PFL) output.
// Completely inactive when AudioOutputMode == 0 (Game Default).
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace BoothCueAudio
{
    struct FAudioDeviceDesc
    {
        std::string Uid;
        std::string Name;
        int32_t OutputChannels = 0;
    };

    /** Lock-free stereo SPSC ring buffer between UBoothAudio::OnGenerateAudio and AUHAL render callback. */
    struct FCueRingBuffer
    {
        static constexpr uint32_t Capacity = 16384; // stereo frames (power of 2)
        static constexpr uint32_t Mask = Capacity - 1;
        float Data[Capacity * 2] = {};
        std::atomic<uint32_t> Write{0};
        std::atomic<uint32_t> Read{0};

        void Clear()
        {
            Write.store(0, std::memory_order_relaxed);
            Read.store(0, std::memory_order_relaxed);
        }

        uint32_t AvailableRead() const
        {
            return Write.load(std::memory_order_acquire) - Read.load(std::memory_order_relaxed);
        }

        void Push(const float* InterleavedStereo, uint32_t Frames)
        {
            uint32_t W = Write.load(std::memory_order_relaxed);
            const uint32_t R = Read.load(std::memory_order_acquire);
            const uint32_t Free = Capacity - (W - R);
            const uint32_t Count = Frames < Free ? Frames : Free;
            for (uint32_t I = 0; I < Count; ++I)
            {
                const uint32_t Slot = (W + I) & Mask;
                Data[Slot * 2] = InterleavedStereo[I * 2];
                Data[Slot * 2 + 1] = InterleavedStereo[I * 2 + 1];
            }
            Write.store(W + Count, std::memory_order_release);
        }

        void Pop(float* OutL, float* OutR, uint32_t Frames)
        {
            uint32_t R = Read.load(std::memory_order_relaxed);
            const uint32_t W = Write.load(std::memory_order_acquire);
            const uint32_t Avail = W - R;
            const uint32_t Count = Frames < Avail ? Frames : Avail;
            for (uint32_t I = 0; I < Count; ++I)
            {
                const uint32_t Slot = (R + I) & Mask;
                OutL[I] = Data[Slot * 2];
                OutR[I] = Data[Slot * 2 + 1];
            }
            for (uint32_t I = Count; I < Frames; ++I)
            {
                OutL[I] = 0.f;
                OutR[I] = 0.f;
            }
            Read.store(R + Count, std::memory_order_release);
        }
    };

    /** Enumerate available CoreAudio output devices (returns empty on non-Mac). */
    std::vector<FAudioDeviceDesc> ListOutputDevices();

    /** Configure and start/stop the AUHAL headphone cue output.
        Mode: 0 = Off, 1 = Separate Cue Device (Ch 1-2), 2 = 4-Channel Split (Ch 3-4 on Cue/Master device). */
    bool Configure(int32_t Mode, const std::string& DeviceUid, int32_t SampleRate, int32_t BufferFrames);

    /** Stop and tear down the AUHAL output unit. */
    void Shutdown();

    /** True when the headphone cue AUHAL stream is actively running. */
    bool IsRunning();

    /** Push interleaved stereo cue samples from UBoothAudio::OnGenerateAudio (lock-free). */
    void PushCueAudio(const float* InterleavedStereo, uint32_t Frames);
}
