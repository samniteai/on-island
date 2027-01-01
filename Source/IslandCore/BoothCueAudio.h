// Optional low-latency macOS CoreAudio (AUHAL) Dual-Output Master & Headphone Cue (PFL) router.
// - Mode 0: Game Default (completely inactive; USynthComponent plays directly to OS default output).
// - Mode 1: Dual Device (dedicated Cue AUHAL on Headphone device + optional dedicated Master AUHAL when
//           MasterDeviceUid differs from OS default, zeroing USynthComponent to prevent double playback).
// - Mode 2: 4-Channel Split (single 4-channel AUHAL unit on one USB DJ interface: Ch 1-2 Master, Ch 3-4 Cue,
//           clock-locked in a single render callback with zero Master/Cue clock drift).
#pragma once

#include <atomic>
#include <cmath>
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

    /** Lock-free 4-channel SPSC ring buffer for single-clock 4-ch split (Ch 1-2 Master, Ch 3-4 Cue). */
    struct FQuadRingBuffer
    {
        static constexpr uint32_t Capacity = 16384; // 4-channel frames (power of 2)
        static constexpr uint32_t Mask = Capacity - 1;
        float Data[Capacity * 4] = {};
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

        void Push(const float* MasterInterleaved, const float* CueInterleaved, uint32_t Frames)
        {
            uint32_t W = Write.load(std::memory_order_relaxed);
            const uint32_t R = Read.load(std::memory_order_acquire);
            const uint32_t Free = Capacity - (W - R);
            const uint32_t Count = Frames < Free ? Frames : Free;
            for (uint32_t I = 0; I < Count; ++I)
            {
                const uint32_t Slot = (W + I) & Mask;
                Data[Slot * 4 + 0] = MasterInterleaved ? MasterInterleaved[I * 2] : 0.f;
                Data[Slot * 4 + 1] = MasterInterleaved ? MasterInterleaved[I * 2 + 1] : 0.f;
                Data[Slot * 4 + 2] = CueInterleaved ? CueInterleaved[I * 2] : 0.f;
                Data[Slot * 4 + 3] = CueInterleaved ? CueInterleaved[I * 2 + 1] : 0.f;
            }
            Write.store(W + Count, std::memory_order_release);
        }

        void Pop(float* MstL, float* MstR, float* CueL, float* CueR, uint32_t Frames)
        {
            uint32_t R = Read.load(std::memory_order_relaxed);
            const uint32_t W = Write.load(std::memory_order_acquire);
            const uint32_t Avail = W - R;
            const uint32_t Count = Frames < Avail ? Frames : Avail;
            for (uint32_t I = 0; I < Count; ++I)
            {
                const uint32_t Slot = (R + I) & Mask;
                MstL[I] = Data[Slot * 4 + 0];
                MstR[I] = Data[Slot * 4 + 1];
                CueL[I] = Data[Slot * 4 + 2];
                CueR[I] = Data[Slot * 4 + 3];
            }
            for (uint32_t I = Count; I < Frames; ++I)
            {
                MstL[I] = MstR[I] = CueL[I] = CueR[I] = 0.f;
            }
            Read.store(R + Count, std::memory_order_release);
        }
    };

    /** Enumerate available CoreAudio output devices (returns empty on non-Mac). */
    std::vector<FAudioDeviceDesc> ListOutputDevices();

    /** Configure and start/stop CoreAudio routing.
        Mode: 0 = Off (Game Default), 1 = Dual Device (MasterDeviceUid + CueDeviceUid),
              2 = 4-Channel Single-Clock Split (Ch 1-2 Master, Ch 3-4 Cue). */
    bool Configure(int32_t Mode, const std::string& MasterDeviceUid, const std::string& CueDeviceUid,
                   int32_t SampleRate, int32_t BufferFrames);

    /** Stop and tear down all active CoreAudio AUHAL units. */
    void Shutdown();

    /** True when Cue/Headphone output is actively running (Mode 1 or Mode 2). */
    bool IsRunning();

    /** True when Master audio is routed to CoreAudio AUHAL instead of USynthComponent (Mode 1 w/ custom Master, or Mode 2). */
    bool IsMasterRoutedExternally();

    /** True when running single-clock 4-channel split (Mode 2). */
    bool IsSplitMode();

    /** Single-producer ownership guard so at most one UBoothAudio pushes to SPSC ring buffers during level travel. */
    void ClaimProducer(const void* Producer);
    void ReleaseProducer(const void* Producer);
    bool IsProducer(const void* Producer);

    /** Push stereo Cue audio (Mode 1). */
    void PushCueAudio(const float* InterleavedStereo, uint32_t Frames);

    /** Push stereo Master audio (Mode 1 with custom Master device). */
    void PushMasterAudio(const float* InterleavedStereo, uint32_t Frames);

    /** Push paired Master + Cue stereo frames atomically into single-clock 4-channel split (Mode 2). */
    void PushSplitAudio(const float* MasterInterleaved, const float* CueInterleaved, uint32_t Frames);

    /** Trigger a 1.5s verification tone: 0 = Stop, 1 = Master (440 Hz), 2 = Cue/Headphones (660 Hz). */
    void TriggerTestTone(int32_t Target);

    /** Currently active test tone target (0, 1, or 2). */
    int32_t ActiveTestTone();

    /** Mix active test tone into Master and/or Cue stereo buffers (safe on audio thread, zero allocations). */
    void MixTestTone(float* MasterInterleaved, float* CueInterleaved, uint32_t Frames, int32_t SampleRate);
}
