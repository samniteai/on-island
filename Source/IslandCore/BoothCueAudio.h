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
#include <mutex>
#include <string>
#include <thread>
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

    /** Wait-free single-producer in-flight gate (StoreLoad seq_cst).
        Audio threads call TryEnter/Leave without ever taking a mutex.
        Game thread calls Claim/Release/Pause/Resume to quiesce in-flight callbacks before handoff or ring Clear(). */
    struct FProducerGate
    {
        std::atomic<const void*> Owner{nullptr};
        std::atomic<int32_t> InFlight{0};
        std::mutex ControlMutex;

        bool IsOwner(const void* Producer) const
        {
            const void* Current = Owner.load(std::memory_order_seq_cst);
            return Current != nullptr && Current == Producer;
        }

        bool TryEnter(const void* Producer)
        {
            if (!Producer || Owner.load(std::memory_order_seq_cst) != Producer)
                return false;
            InFlight.fetch_add(1, std::memory_order_seq_cst);
            if (Owner.load(std::memory_order_seq_cst) != Producer)
            {
                InFlight.fetch_sub(1, std::memory_order_release);
                return false;
            }
            return true;
        }

        void Leave()
        {
            InFlight.fetch_sub(1, std::memory_order_release);
        }

        void QuiesceInFlight() const
        {
            while (InFlight.load(std::memory_order_seq_cst) != 0)
                std::this_thread::yield();
        }

        void Claim(const void* NewProducer)
        {
            std::lock_guard<std::mutex> Lock(ControlMutex);
            const void* Prev = Owner.load(std::memory_order_seq_cst);
            if (Prev == NewProducer)
                return;
            Owner.store(nullptr, std::memory_order_seq_cst);
            QuiesceInFlight();
            if (NewProducer != nullptr)
                Owner.store(NewProducer, std::memory_order_seq_cst);
        }

        void Release(const void* Producer)
        {
            if (!Producer)
                return;
            std::lock_guard<std::mutex> Lock(ControlMutex);
            const void* Expected = Producer;
            if (Owner.compare_exchange_strong(Expected, nullptr, std::memory_order_seq_cst))
                QuiesceInFlight();
        }

        const void* Pause()
        {
            std::lock_guard<std::mutex> Lock(ControlMutex);
            const void* Saved = Owner.exchange(nullptr, std::memory_order_seq_cst);
            QuiesceInFlight();
            return Saved;
        }

        void Resume(const void* SavedProducer)
        {
            if (!SavedProducer)
                return;
            std::lock_guard<std::mutex> Lock(ControlMutex);
            if (Owner.load(std::memory_order_seq_cst) == nullptr)
                Owner.store(SavedProducer, std::memory_order_seq_cst);
        }
    };

    /** Pure validation for Mode 1 (Dual Device) routing so PFL cue can never leak into Master. */
    struct FDualRoutingDecision
    {
        bool bValid = false;
        bool bNeedsExternalMaster = false;
    };

    inline FDualRoutingDecision ResolveDualDeviceRouting(uint32_t UnknownId, uint32_t OsDefaultId,
                                                         const std::string& CueUid, uint32_t FoundCueId,
                                                         const std::string& MasterUid, uint32_t FoundMasterId)
    {
        FDualRoutingDecision Out;
        // Reject empty or missing Cue UID instead of falling back to OS default.
        if (CueUid.empty() || FoundCueId == UnknownId)
            return Out;

        // If an explicit Master UID was requested, reject if missing instead of falling back to OS default.
        const bool bExplicitMaster = !MasterUid.empty();
        const uint32_t EffectiveMasterId = bExplicitMaster ? FoundMasterId : OsDefaultId;
        if (EffectiveMasterId == UnknownId)
            return Out;

        // Reject overlapping Cue and Master devices (including Cue == OsDefault when Master uses OsDefault).
        if (FoundCueId == EffectiveMasterId)
            return Out;

        const bool bNeedsExternalMaster = bExplicitMaster && (EffectiveMasterId != OsDefaultId);
        if (!bNeedsExternalMaster && FoundCueId == OsDefaultId)
            return Out;

        Out.bValid = true;
        Out.bNeedsExternalMaster = bNeedsExternalMaster;
        return Out;
    }

    /** Single-producer ownership guard so at most one UBoothAudio pushes to SPSC ring buffers during level travel. */
    void ClaimProducer(const void* Producer);
    void ReleaseProducer(const void* Producer);
    bool IsProducer(const void* Producer);
    bool TryEnterProducer(const void* Producer);
    void LeaveProducer();

    struct FProducerScope
    {
        bool bActive = false;

        explicit FProducerScope(const void* Producer) : bActive(TryEnterProducer(Producer)) {}
        ~FProducerScope()
        {
            if (bActive)
                LeaveProducer();
        }
        FProducerScope(const FProducerScope&) = delete;
        FProducerScope& operator=(const FProducerScope&) = delete;

        explicit operator bool() const { return bActive; }
    };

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
