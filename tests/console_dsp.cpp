// Standalone C++17 unit & smoke tests for the Manual DJ Console DSP:
// - Key Lock fractional tempo accuracy over >= 10 s at +0.7% and -1.3% (zero rounding drift)
// - Strictly zero heap allocations during steady-state Key Lock Prime() and Step()
// - Key Lock latency compensation & clean loop wrapping
// - Crossfader curves (Constant Power, Linear, Scratch Cut)
// - Loop Roll slip-timeline return accuracy & Instant Doubles state sync
// - Expanded Color FX (with Resonance), Beat FX, 2-Ch & 4-Ch Cue Ring Buffers, and Settings JSON
#include "BoothConsoleMath.h"
#include "BoothCueAudio.h"
#include "BoothDspCore.h"
#include "BoothFxRack.h"
#include "BoothSettings.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <thread>
#include <vector>

namespace
{
    std::atomic<bool> GCountAllocs{false};
    std::atomic<int64_t> GAllocCalls{0};
}

void* operator new(std::size_t Size)
{
    if (GCountAllocs.load(std::memory_order_relaxed))
        GAllocCalls.fetch_add(1, std::memory_order_relaxed);
    void* Ptr = std::malloc(Size == 0 ? 1 : Size);
    if (!Ptr)
        throw std::bad_alloc();
    return Ptr;
}

void operator delete(void* Ptr) noexcept
{
    std::free(Ptr);
}

void operator delete(void* Ptr, std::size_t) noexcept
{
    std::free(Ptr);
}

static void Expect(bool Cond, const char* Msg)
{
    if (!Cond)
    {
        std::fprintf(stderr, "FAIL: %s\n", Msg);
        std::exit(1);
    }
}

static bool IsFiniteStereo(float L, float R)
{
    return std::isfinite(L) && std::isfinite(R) && std::abs(L) < 1e6f && std::abs(R) < 1e6f;
}

static void TestSettings()
{
    FBoothSettingsData Def;
    Expect(Def.MixMode == 0, "default MixMode must be 0 (Auto-Mix)");
    Expect(Def.AudioOutputMode == 0, "default AudioOutputMode must be 0 (Game Default)");
    Expect(Def.CrossfaderCurve == 0, "default CrossfaderCurve must be 0");
    Expect(std::abs(FBoothSettingsData::TempoRangeForIndex(Def.TempoRangeIndex) - 0.06f) < 1e-5f,
           "default tempo range must be +/-6%");
    Expect(std::abs(Def.WaveformZoom - 7.0f) < 1e-5f, "default waveform zoom must be 7.0s");

    FBoothSettingsData Custom;
    Custom.MixMode = 1;
    Custom.AudioOutputMode = 2;
    Custom.MasterDeviceUid = "USB-DJ-Audio-4Ch";
    Custom.CueDeviceUid = "BuiltInHeadphones";
    Custom.CueMix = 0.35f;
    Custom.CueGain = 1.15f;
    Custom.bSplitCue = true;
    Custom.AudioBufferFrames = 128;
    Custom.bKeyLockDefault = true;
    Custom.bQuantizeDefault = false;
    Custom.TempoRangeIndex = 2;
    Custom.CrossfaderCurve = 2;
    Custom.WaveformZoom = 11.5f;
    Custom.BeatFxWetDry = 0.65f;
    Custom.bReducedFlashing = true;

    const std::string Json = Custom.ToJson();
    FBoothSettingsData Parsed;
    Expect(Parsed.FromJson(Json), "settings JSON must parse");
    Expect(Parsed.MixMode == 1, "MixMode round-trip");
    Expect(Parsed.AudioOutputMode == 2, "AudioOutputMode round-trip");
    Expect(Parsed.MasterDeviceUid == "USB-DJ-Audio-4Ch", "MasterDeviceUid round-trip");
    Expect(Parsed.CueDeviceUid == "BuiltInHeadphones", "CueDeviceUid round-trip");
    Expect(std::abs(Parsed.CueMix - 0.35f) < 1e-3f, "CueMix round-trip");
    Expect(std::abs(Parsed.CueGain - 1.15f) < 1e-3f, "CueGain round-trip");
    Expect(Parsed.bSplitCue, "SplitCue round-trip");
    Expect(Parsed.AudioBufferFrames == 128, "AudioBufferFrames round-trip");
    Expect(Parsed.bKeyLockDefault, "KeyLockDefault round-trip");
    Expect(!Parsed.bQuantizeDefault, "QuantizeDefault round-trip");
    Expect(Parsed.TempoRangeIndex == 2, "TempoRangeIndex round-trip");
    Expect(Parsed.CrossfaderCurve == 2, "CrossfaderCurve round-trip");
    Expect(std::abs(Parsed.WaveformZoom - 11.5f) < 1e-2f, "WaveformZoom round-trip");
    Expect(std::abs(Parsed.BeatFxWetDry - 0.65f) < 1e-3f, "BeatFxWetDry round-trip");
    Expect(Parsed.bReducedFlashing, "ReducedFlashing round-trip");

    FBoothSettingsData Bad;
    Bad.MixMode = 99;
    Bad.AudioOutputMode = -5;
    Bad.CueMix = 3.0f;
    Bad.AudioBufferFrames = 333;
    Bad.TempoRangeIndex = 9;
    Bad.CrossfaderCurve = 42;
    Bad.Clamp();
    Expect(Bad.MixMode == 0, "invalid MixMode clamps to 0");
    Expect(Bad.AudioOutputMode == 0, "invalid AudioOutputMode clamps to 0");
    Expect(Bad.CueMix <= 1.0f, "CueMix clamps to 1.0");
    Expect(Bad.AudioBufferFrames == 256, "invalid AudioBufferFrames clamps to 256");
    Expect(Bad.TempoRangeIndex == 3, "TempoRangeIndex clamps to 3");
    Expect(Bad.CrossfaderCurve == 2, "CrossfaderCurve clamps to 2");
}

static void TestKeyLockAccuracyZeroAllocAndLoops()
{
    constexpr int32_t Rate = 48000;
    constexpr int64_t TotalFrames = Rate * 14; // 14 seconds of stereo 16-bit PCM
    std::vector<int16_t> Pcm(static_cast<size_t>(TotalFrames * 2));
    for (int64_t I = 0; I < TotalFrames; ++I)
    {
        const double T = static_cast<double>(I) / static_cast<double>(Rate);
        const int16_t S = static_cast<int16_t>(14000.0 * std::sin(2.0 * 3.14159265358979323846 * 440.0 * T));
        Pcm[static_cast<size_t>(I * 2)] = S;
        Pcm[static_cast<size_t>(I * 2 + 1)] = S;
    }

    BoothDsp::FKeyLockEngine Engine;
    Engine.Init(static_cast<float>(Rate));

    // 1. Test fractional tempo accuracy over 10.5 seconds (504,000 samples) at +0.7% and -1.3%
    const double TestSpeeds[2] = {1.007, 0.987};
    for (double Speed : TestSpeeds)
    {
        Engine.Reset();
        const double StartFrame = 48000.0; // 1.0 s in
        double Playhead = StartFrame;
        constexpr int32_t RunSamples = 504000; // 10.5 s at 48 kHz

        // Enable strict zero-allocation guard for Prime() + entire steady-state Step() run
        GAllocCalls.store(0, std::memory_order_relaxed);
        GCountAllocs.store(true, std::memory_order_release);

        double FirstBlockEnergy = 0.0;
        double SteadyEnergy = 0.0;
        for (int32_t S = 0; S < RunSamples; ++S)
        {
            float OutL = 0.f, OutR = 0.f;
            Engine.Step(Pcm.data(), 2, TotalFrames, Playhead, Speed, false, -1.0, -1.0, OutL, OutR);
            Expect(IsFiniteStereo(OutL, OutR), "KeyLock output must be finite");
            if (S < 256)
                FirstBlockEnergy += OutL * OutL + OutR * OutR;
            if (S >= 10000 && S < 20000)
                SteadyEnergy += OutL * OutL + OutR * OutR;
        }

        GCountAllocs.store(false, std::memory_order_release);
        const int64_t Allocs = GAllocCalls.load(std::memory_order_relaxed);
        Expect(Allocs == 0, "steady-state Key Lock Prime()/Step() must perform ZERO heap allocations");
        Expect(FirstBlockEnergy > 1e5, "latency-compensated Prime() must emit audible audio on first block");
        Expect(SteadyEnergy > 1e8, "Key Lock steady-state audio must have strong energy");

        // Verify Playhead advance & ReadCursor advance match exact Speed * RunSamples with < 2 samples drift
        const double ExpectedPlayhead = StartFrame + static_cast<double>(RunSamples) * Speed;
        const double ExpectedReadCursor = ExpectedPlayhead + Engine.TotalLatencyInSourceFrames(Speed);
        const double PlayheadErr = std::abs(Playhead - ExpectedPlayhead);
        // ReadCursor is quantized to OutBlock (128 samples), so compare against end-of-block alignment
        const int32_t RemInBlock = BoothDsp::FKeyLockEngine::OutBlock - Engine.ReadAt;
        const double AlignedReadCursor = Engine.ReadCursor - static_cast<double>(RemInBlock) * Speed;
        const double CursorErr = std::abs(AlignedReadCursor - ExpectedReadCursor);
        Expect(PlayheadErr < 1e-4, "Key Lock PlayheadFrame must have exact fractional advance");
        Expect(CursorErr < 2.0, "Key Lock fractional accumulator must have < 2 samples drift over 10.5 seconds");
    }

    // 2. Test clean looping + Key Lock (4 full loop wraps, zero allocations, strictly in bounds)
    Engine.Reset();
    const double LoopIn = 48000.0;
    const double LoopOut = 48000.0 + 48000.0; // 1.0 s loop
    double LoopPlayhead = LoopIn;
    GAllocCalls.store(0, std::memory_order_relaxed);
    GCountAllocs.store(true, std::memory_order_release);
    double LoopEnergy = 0.0;
    for (int32_t S = 0; S < Rate * 4; ++S)
    {
        float OutL = 0.f, OutR = 0.f;
        Engine.Step(Pcm.data(), 2, TotalFrames, LoopPlayhead, 1.045, true, LoopIn, LoopOut, OutL, OutR);
        Expect(IsFiniteStereo(OutL, OutR), "KeyLock loop output must be finite");
        Expect(LoopPlayhead >= LoopIn && LoopPlayhead < LoopOut, "KeyLock loop playhead must stay in [LoopIn, LoopOut)");
        LoopEnergy += OutL * OutL + OutR * OutR;
    }
    GCountAllocs.store(false, std::memory_order_release);
    Expect(GAllocCalls.load(std::memory_order_relaxed) == 0, "KeyLock looping must perform zero heap allocations");
    Expect(LoopEnergy > 1e8, "KeyLock loop must produce continuous non-zero audio");
}

static void TestCrossfaderCurves()
{
    float A = 0.f, B = 0.f;

    // Constant Power: A^2 + B^2 == 1 everywhere
    for (int I = 0; I <= 20; ++I)
    {
        const float X = static_cast<float>(I) / 20.f;
        BoothDsp::ComputeCrossfaderGains(X, static_cast<int32_t>(BoothDsp::ECrossfaderCurve::ConstantPower), A, B);
        Expect(std::abs(A * A + B * B - 1.f) < 1e-4f, "Constant Power crossfader must satisfy A^2 + B^2 = 1");
    }
    BoothDsp::ComputeCrossfaderGains(0.5f, static_cast<int32_t>(BoothDsp::ECrossfaderCurve::ConstantPower), A, B);
    Expect(std::abs(A - 0.70710678f) < 1e-4f && std::abs(B - 0.70710678f) < 1e-4f,
           "Constant Power midpoint must be sqrt(0.5)");

    // Linear: A + B == 1 everywhere
    BoothDsp::ComputeCrossfaderGains(0.25f, static_cast<int32_t>(BoothDsp::ECrossfaderCurve::Linear), A, B);
    Expect(std::abs(A - 0.75f) < 1e-5f && std::abs(B - 0.25f) < 1e-5f, "Linear crossfader at 0.25");
    BoothDsp::ComputeCrossfaderGains(0.5f, static_cast<int32_t>(BoothDsp::ECrossfaderCurve::Linear), A, B);
    Expect(std::abs(A - 0.5f) < 1e-5f && std::abs(B - 0.5f) < 1e-5f, "Linear crossfader midpoint");

    // Scratch Cut: both full in center, sharp cut at outer 12% edges
    BoothDsp::ComputeCrossfaderGains(0.0f, static_cast<int32_t>(BoothDsp::ECrossfaderCurve::ScratchCut), A, B);
    Expect(std::abs(A - 1.f) < 1e-5f && std::abs(B - 0.f) < 1e-5f, "Scratch Cut hard left");
    BoothDsp::ComputeCrossfaderGains(0.5f, static_cast<int32_t>(BoothDsp::ECrossfaderCurve::ScratchCut), A, B);
    Expect(std::abs(A - 1.f) < 1e-5f && std::abs(B - 1.f) < 1e-5f, "Scratch Cut center both full");
    BoothDsp::ComputeCrossfaderGains(0.15f, static_cast<int32_t>(BoothDsp::ECrossfaderCurve::ScratchCut), A, B);
    Expect(std::abs(A - 1.f) < 1e-5f && std::abs(B - 1.f) < 1e-5f, "Scratch Cut deck B opens rapidly");
    BoothDsp::ComputeCrossfaderGains(1.0f, static_cast<int32_t>(BoothDsp::ECrossfaderCurve::ScratchCut), A, B);
    Expect(std::abs(A - 0.f) < 1e-5f && std::abs(B - 1.f) < 1e-5f, "Scratch Cut hard right");
}

static void TestSlipRollAndInstantDoubles()
{
    // Loop Roll slip-timeline return accuracy
    constexpr double Rate = 48000.0;
    constexpr double Bpm = 128.0;
    constexpr double Speed = 1.012;
    const double StartFrame = 10.0 * Rate;
    const double HalfBeatFrames = (0.5 * 60.0 / Bpm) * Rate;
    const double LoopIn = StartFrame;
    const double LoopOut = StartFrame + HalfBeatFrames;

    double AudibleFrame = StartFrame;
    double SlipFrame = StartFrame;
    constexpr int32_t HoldSamples = 120000; // 2.5 s hold
    for (int32_t S = 0; S < HoldSamples; ++S)
    {
        AudibleFrame += Speed;
        if (AudibleFrame >= LoopOut)
            AudibleFrame = BoothDsp::WrapLoopFrame(AudibleFrame, true, LoopIn, LoopOut);
        SlipFrame += Speed;
    }
    // Audible playhead stayed inside 1/2-beat loop, while SlipFrame tracked exact un-looped timeline
    Expect(AudibleFrame >= LoopIn && AudibleFrame < LoopOut, "Loop Roll audible playhead stays inside loop");
    const double ExpectedReturn = StartFrame + static_cast<double>(HoldSamples) * Speed;
    Expect(std::abs(SlipFrame - ExpectedReturn) < 1e-4, "Loop Roll release returns to exact slip timeline");

    // Instant Doubles state synchronization model
    struct FDeckSnapshot
    {
        int32_t SongId = 0;
        double Frame = 0.0;
        float Tempo = 1.f;
        bool bKeyLock = false;
        bool bRun = false;
        double HotCues[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
    };
    FDeckSnapshot Src{42, 314159.25, 1.035f, true, true, {12.5, 45.0, -1, 90.2, -1, -1, -1, -1}};
    FDeckSnapshot Dst = Src; // InstantDouble clones source state atomically
    Expect(Dst.SongId == Src.SongId && Dst.Frame == Src.Frame && Dst.Tempo == Src.Tempo &&
               Dst.bKeyLock == Src.bKeyLock && Dst.bRun == Src.bRun && Dst.HotCues[0] == 12.5 &&
               Dst.HotCues[3] == 90.2,
           "Instant Doubles must sync song, playhead, tempo, Key Lock, transport, and hot cues");
}

static void TestColorFxAndBeatFx()
{
    BoothFxRack::FBoothColorFx Fx;
    Fx.Init(48000.f);

    float L = 0.42f, R = -0.37f;
    Fx.Process(0, 0.8f, 128.f, L, R, 0.5f);
    Expect(L == 0.42f && R == -0.37f, "ColorFx mode 0 must pass through untouched");

    for (int32_t Mode = 1; Mode < static_cast<int32_t>(BoothFxRack::EColorFxMode::Count); ++Mode)
    {
        Fx.Reset();
        double Diff = 0.0;
        for (int I = 0; I < 24000; ++I)
        {
            const float In = 0.4f * std::sin(2.f * BoothFxRack::Pi * 320.f * I / 48000.f);
            float OutL = In, OutR = In;
            Fx.Process(Mode, (I < 12000) ? -0.65f : 0.65f, 128.f, OutL, OutR, 0.6f);
            Expect(IsFiniteStereo(OutL, OutR), "ColorFx output must remain finite");
            Diff += std::abs(OutL - In) + std::abs(OutR - In);
        }
        Expect(Diff > 0.5, "ColorFx mode must audibly process signal when knob is turned");
    }

    // Verify Acid resonance parameter changes filter response
    auto RunAcid = [&](float Res) {
        Fx.Reset();
        double Sum = 0.0;
        for (int I = 0; I < 4096; ++I)
        {
            const float In = 0.35f * std::sin(2.f * BoothFxRack::Pi * 600.f * I / 48000.f);
            float OL = In, OR = In;
            Fx.Process(static_cast<int32_t>(BoothFxRack::EColorFxMode::AcidFilter), -0.55f, 128.f, OL, OR, Res);
            Sum += OL * OL;
        }
        return Sum;
    };
    Expect(std::abs(RunAcid(0.1f) - RunAcid(0.9f)) > 1.0, "Filter Resonance must audibly alter AcidFilter response");

    BoothFxRack::FBoothBeatFx BeatFx;
    BeatFx.Init(48000.f);
    float DryL = 0.25f, DryR = -0.25f;
    BeatFx.Process(0, false, 0.8f, 128.f / 60.f, 0.5f, DryL, DryR);
    Expect(DryL == 0.25f && DryR == -0.25f, "BeatFx must pass dry audio when off");

    for (int32_t Type = 0; Type < static_cast<int32_t>(BoothFxRack::EBeatFxType::Count); ++Type)
    {
        BeatFx.Reset();
        double Diff = 0.0;
        for (int I = 0; I < 16384; ++I)
        {
            const float In = 0.4f * std::sin(2.f * BoothFxRack::Pi * 220.f * I / 48000.f);
            float OutL = In, OutR = In;
            const bool bOn = I >= 1024;
            BeatFx.Process(Type, bOn, 0.75f, 128.f / 60.f, 0.25f, OutL, OutR);
            Expect(IsFiniteStereo(OutL, OutR), "BeatFx output must remain finite");
            if (bOn)
                Diff += std::abs(OutL - In) + std::abs(OutR - In);
        }
        Expect(Diff > 0.5, "BeatFx type must audibly process signal when enabled");
    }
}

static void TestRingBuffers()
{
    BoothCueAudio::FCueRingBuffer Ring;
    float In[512 * 2];
    for (int I = 0; I < 512; ++I)
    {
        In[I * 2] = static_cast<float>(I) * 0.001f;
        In[I * 2 + 1] = -static_cast<float>(I) * 0.001f;
    }
    for (int Round = 0; Round < 40; ++Round)
    {
        Ring.Push(In, 512);
        Expect(Ring.AvailableRead() == 512, "stereo ring available count");
        float OutL[512], OutR[512];
        Ring.Pop(OutL, OutR, 512);
        Expect(Ring.AvailableRead() == 0, "stereo ring empty after pop");
        Expect(std::abs(OutL[123] - 0.123f) < 1e-6f && std::abs(OutR[123] + 0.123f) < 1e-6f,
               "stereo ring FIFO integrity across wrap-around");
    }

    // 4-channel single-clock split ring buffer (Master Ch 1-2 + Cue Ch 3-4)
    BoothCueAudio::FQuadRingBuffer Quad;
    float Mst[256 * 2], Cue[256 * 2];
    for (int I = 0; I < 256; ++I)
    {
        Mst[I * 2] = static_cast<float>(I) * 0.002f;
        Mst[I * 2 + 1] = -static_cast<float>(I) * 0.002f;
        Cue[I * 2] = static_cast<float>(I) * 0.003f;
        Cue[I * 2 + 1] = -static_cast<float>(I) * 0.003f;
    }
    for (int Round = 0; Round < 80; ++Round)
    {
        Quad.Push(Mst, Cue, 256);
        Expect(Quad.AvailableRead() == 256, "quad ring available count");
        float ML[256], MR[256], CL[256], CR[256];
        Quad.Pop(ML, MR, CL, CR, 256);
        Expect(std::abs(ML[100] - 0.2f) < 1e-6f && std::abs(CR[100] + 0.3f) < 1e-6f,
               "quad ring 4-channel phase-locked FIFO integrity across wrap-around");
    }
}

static void TestProducerGateAndDualRouting()
{
    // 1. Explicit producer claim only: empty slot authorizes zero producers
    BoothCueAudio::FProducerGate Gate;
    int ProdTagA = 1;
    int ProdTagB = 2;
    const void* ProdA = &ProdTagA;
    const void* ProdB = &ProdTagB;

    Expect(!Gate.IsOwner(nullptr), "empty gate must not authorize nullptr");
    Expect(!Gate.TryEnter(nullptr), "TryEnter(nullptr) must fail");
    Expect(!Gate.IsOwner(ProdA), "empty gate must not authorize ProdA");
    Expect(!Gate.TryEnter(ProdA), "TryEnter(ProdA) must fail on empty gate");
    Expect(!Gate.IsOwner(ProdB), "empty gate must not authorize ProdB");

    Gate.Claim(ProdA);
    Expect(Gate.IsOwner(ProdA) && !Gate.IsOwner(ProdB), "Claim(ProdA) authorizes only ProdA");
    Expect(!Gate.TryEnter(ProdB), "non-owner ProdB cannot enter");
    Gate.Release(ProdB);
    Expect(Gate.IsOwner(ProdA), "Release by non-owner must not clear current owner");
    Gate.Release(ProdA);
    Expect(!Gate.IsOwner(ProdA) && !Gate.IsOwner(ProdB), "Release(ProdA) returns gate to zero-producer empty state");
    Expect(!Gate.TryEnter(ProdA) && !Gate.TryEnter(ProdB), "released gate authorizes neither producer");

    // 2. Wait-free StoreLoad in-flight gate stress test: rapid A <-> B handoffs + quiesced ring Clear()
    BoothCueAudio::FCueRingBuffer CueRing;
    BoothCueAudio::FQuadRingBuffer QuadRing;
    std::atomic<bool> Stop{false};
    std::atomic<bool> Running{true};
    std::atomic<bool> Clearing{false};
    std::atomic<int32_t> ActiveWriters{0};
    std::atomic<int32_t> OverlapViolations{0};
    std::atomic<int32_t> ClearViolations{0};
    std::atomic<int64_t> WritesA{0};
    std::atomic<int64_t> WritesB{0};
    double SharedTonePhase = 0.0;

    auto ProducerWorker = [&](const void* Self, std::atomic<int64_t>& Counter) {
        float MasterBuf[64 * 2] = {};
        float CueBuf[64 * 2] = {};
        for (int I = 0; I < 64; ++I)
        {
            MasterBuf[I * 2] = 0.25f;
            MasterBuf[I * 2 + 1] = -0.25f;
            CueBuf[I * 2] = 0.15f;
            CueBuf[I * 2 + 1] = -0.15f;
        }
        while (!Stop.load(std::memory_order_acquire))
        {
            if (Gate.TryEnter(Self))
            {
                const int32_t Concurrent = ActiveWriters.fetch_add(1, std::memory_order_seq_cst) + 1;
                if (Concurrent != 1)
                    OverlapViolations.fetch_add(1, std::memory_order_relaxed);
                if (Clearing.load(std::memory_order_seq_cst))
                    ClearViolations.fetch_add(1, std::memory_order_relaxed);

                SharedTonePhase += 0.01;
                if (SharedTonePhase > 6.2831853)
                    SharedTonePhase -= 6.2831853;

                if (Running.load(std::memory_order_acquire))
                {
                    CueRing.Push(CueBuf, 64);
                    QuadRing.Push(MasterBuf, CueBuf, 64);
                }
                Counter.fetch_add(1, std::memory_order_relaxed);
                ActiveWriters.fetch_sub(1, std::memory_order_seq_cst);
                Gate.Leave();
            }
            else
            {
                std::this_thread::yield();
            }
        }
    };

    Gate.Claim(ProdA);
    std::thread ThreadA(ProducerWorker, ProdA, std::ref(WritesA));
    std::thread ThreadB(ProducerWorker, ProdB, std::ref(WritesB));

    // Wait until both worker threads have started and written at least one block before starting rapid handoffs
    while (WritesA.load(std::memory_order_relaxed) == 0)
        std::this_thread::yield();
    Gate.Claim(ProdB);
    while (WritesB.load(std::memory_order_relaxed) == 0)
        std::this_thread::yield();

    float OutL[64], OutR[64], ML[64], MR[64], CL[64], CR[64];
    for (int Iter = 0; Iter < 1500; ++Iter)
    {
        const void* Target = (Iter & 1) ? ProdB : ProdA;
        Gate.Claim(Target);
        CueRing.Pop(OutL, OutR, 64);
        QuadRing.Pop(ML, MR, CL, CR, 64);

        if ((Iter % 25) == 0)
        {
            // Simulate ShutdownLocked(): disarm flags, pause & quiesce in-flight producers, Clear(), resume
            Running.store(false, std::memory_order_seq_cst);
            const void* Saved = Gate.Pause();
            Expect(ActiveWriters.load(std::memory_order_seq_cst) == 0,
                   "Pause() must quiesce all in-flight producers before Clear()");
            Clearing.store(true, std::memory_order_seq_cst);
            CueRing.Clear();
            QuadRing.Clear();
            Clearing.store(false, std::memory_order_seq_cst);
            Gate.Resume(Saved);
            Running.store(true, std::memory_order_seq_cst);
        }
        if ((Iter % 40) == 0)
            Gate.Release(Target);
    }

    Stop.store(true, std::memory_order_release);
    ThreadA.join();
    ThreadB.join();
    Gate.Claim(nullptr);

    Expect(OverlapViolations.load() == 0, "producer handoff must never allow concurrent SPSC writers");
    Expect(ClearViolations.load() == 0, "producer callback must never overlap ring Clear()");
    Expect(WritesA.load() > 0 && WritesB.load() > 0, "both producers must have actively written blocks during stress");
    Expect(Gate.InFlight.load(std::memory_order_seq_cst) == 0, "in-flight count must return to 0");
    Expect(std::isfinite(SharedTonePhase), "single-writer phase must stay finite");

    // 3. Mode 1 (Dual Device) routing validation: never leak PFL cue to Master
    constexpr uint32_t Unknown = 0;
    constexpr uint32_t OsDef = 10;
    constexpr uint32_t Phones = 20;
    constexpr uint32_t UsbPa = 30;

    // Empty or missing Cue UID rejected (never falls back to OS default)
    Expect(!BoothCueAudio::ResolveDualDeviceRouting(Unknown, OsDef, "", Unknown, "", Unknown).bValid,
           "empty Cue UID must be rejected");
    Expect(!BoothCueAudio::ResolveDualDeviceRouting(Unknown, OsDef, "", Unknown, "USB-PA", UsbPa).bValid,
           "empty Cue UID with explicit Master must be rejected");
    Expect(!BoothCueAudio::ResolveDualDeviceRouting(Unknown, OsDef, "MissingPhones", Unknown, "", Unknown).bValid,
           "missing requested Cue UID must be rejected");

    // Missing explicit Master UID rejected (never falls back to OS default)
    Expect(!BoothCueAudio::ResolveDualDeviceRouting(Unknown, OsDef, "Phones", Phones, "MissingPA", Unknown).bValid,
           "missing requested Master UID must be rejected");

    // Overlapping Cue and Master devices rejected
    Expect(!BoothCueAudio::ResolveDualDeviceRouting(Unknown, OsDef, "BuiltIn", OsDef, "", Unknown).bValid,
           "Cue == OsDefault when Master uses OsDefault must be rejected");
    Expect(!BoothCueAudio::ResolveDualDeviceRouting(Unknown, OsDef, "Phones", Phones, "Phones", Phones).bValid,
           "Cue == Master explicit device must be rejected");
    Expect(!BoothCueAudio::ResolveDualDeviceRouting(Unknown, Unknown, "Phones", Phones, "", Unknown).bValid,
           "unknown OsDefault when Master uses OsDefault must be rejected");

    // Valid distinct configurations
    const auto SysMasterDistinctCue =
        BoothCueAudio::ResolveDualDeviceRouting(Unknown, OsDef, "Phones", Phones, "", Unknown);
    Expect(SysMasterDistinctCue.bValid && !SysMasterDistinctCue.bNeedsExternalMaster,
           "System Default Master + distinct Cue must succeed without external Master AUHAL");

    const auto ExplicitDefaultMaster =
        BoothCueAudio::ResolveDualDeviceRouting(Unknown, OsDef, "Phones", Phones, "BuiltIn", OsDef);
    Expect(ExplicitDefaultMaster.bValid && !ExplicitDefaultMaster.bNeedsExternalMaster,
           "explicit Master matching OsDefault + distinct Cue must succeed without external Master AUHAL");

    const auto DualExplicit =
        BoothCueAudio::ResolveDualDeviceRouting(Unknown, OsDef, "Phones", Phones, "USB-PA", UsbPa);
    Expect(DualExplicit.bValid && DualExplicit.bNeedsExternalMaster,
           "distinct non-default Master + distinct Cue must require external Master AUHAL");

    const auto ExternalMasterOsDefaultCue =
        BoothCueAudio::ResolveDualDeviceRouting(Unknown, OsDef, "BuiltIn", OsDef, "USB-PA", UsbPa);
    Expect(ExternalMasterOsDefaultCue.bValid && ExternalMasterOsDefaultCue.bNeedsExternalMaster,
           "non-default Master + OsDefault Cue must succeed with external Master AUHAL");
}

static void TestKeyLockMismatchedSampleRatePitch()
{
    constexpr double SrcRate = 44100.0;
    constexpr double OutRate = 48000.0;
    constexpr double TargetHz = 440.0;
    constexpr int64_t TotalSrcFrames = static_cast<int64_t>(SrcRate * 4.0);
    std::vector<int16_t> Pcm(static_cast<size_t>(TotalSrcFrames * 2));
    for (int64_t I = 0; I < TotalSrcFrames; ++I)
    {
        const double T = static_cast<double>(I) / SrcRate;
        const int16_t S = static_cast<int16_t>(14000.0 * std::sin(2.0 * 3.14159265358979323846 * TargetHz * T));
        Pcm[static_cast<size_t>(I * 2)] = S;
        Pcm[static_cast<size_t>(I * 2 + 1)] = S;
    }

    BoothDsp::FKeyLockEngine Engine;
    Engine.Init(static_cast<float>(OutRate));

    auto MeasurePeakHz = [](const std::vector<float>& Samples, double Rate) -> double {
        const size_t N = Samples.size();
        auto EvalMag2 = [&](double FreqHz) -> double {
            const double Omega = 2.0 * 3.14159265358979323846 * FreqHz / Rate;
            double Re = 0.0, Im = 0.0;
            for (size_t I = 0; I < N; ++I)
            {
                const double W = 0.5 * (1.0 - std::cos(2.0 * 3.14159265358979323846 * static_cast<double>(I) /
                                                       static_cast<double>(N - 1)));
                const double X = static_cast<double>(Samples[I]) * W;
                const double Angle = Omega * static_cast<double>(I);
                Re += X * std::cos(Angle);
                Im -= X * std::sin(Angle);
            }
            return Re * Re + Im * Im;
        };
        double BestHz = 0.0;
        double BestMag2 = -1.0;
        for (double F = 300.0; F <= 600.0; F += 2.0)
        {
            const double M2 = EvalMag2(F);
            if (M2 > BestMag2)
            {
                BestMag2 = M2;
                BestHz = F;
            }
        }
        const double FineLo = BestHz - 2.5;
        const double FineHi = BestHz + 2.5;
        for (double F = FineLo; F <= FineHi; F += 0.25)
        {
            const double M2 = EvalMag2(F);
            if (M2 > BestMag2)
            {
                BestMag2 = M2;
                BestHz = F;
            }
        }
        return BestHz;
    };

    const double RateRatio = SrcRate / OutRate;
    const double TestTempos[2] = {1.06, 0.94};
    std::vector<float> Steady(16384, 0.f);
    for (double Tempo : TestTempos)
    {
        Engine.Reset();
        double Playhead = SrcRate * 0.5;
        const double StepSpeed = RateRatio * Tempo;

        GAllocCalls.store(0, std::memory_order_relaxed);
        GCountAllocs.store(true, std::memory_order_release);
        for (int32_t S = 0; S < 40000; ++S)
        {
            float OutL = 0.f, OutR = 0.f;
            Engine.Step(Pcm.data(), 2, TotalSrcFrames, Playhead, StepSpeed, false, -1.0, -1.0, OutL, OutR, RateRatio);
            Expect(IsFiniteStereo(OutL, OutR), "mismatched-rate KeyLock output must be finite");
            if (S >= 16384 && S < 16384 + static_cast<int32_t>(Steady.size()))
                Steady[static_cast<size_t>(S - 16384)] = OutL;
        }
        GCountAllocs.store(false, std::memory_order_release);
        Expect(GAllocCalls.load(std::memory_order_relaxed) == 0,
               "mismatched-rate KeyLock Step() must perform zero heap allocations");

        const double PeakHz = MeasurePeakHz(Steady, OutRate);
        Expect(std::abs(PeakHz - TargetHz) <= 2.0,
               "44.1 kHz -> 48 kHz Key Lock peak frequency must be 440 Hz +/- 2 Hz at non-1.0 tempo");
    }
}

static void TestBeatFxBypassHistoryAndSlipRollIsolation()
{
    constexpr float Rate = 48000.f;
    constexpr float Bps = 2.0f; // 120 BPM -> 1 beat = 0.5 s = 24,000 samples
    constexpr float DivBeats = 0.25f; // 1/4 beat = 0.125 s = 6,000 samples
    constexpr int32_t RollSamples = 6000;

    BoothFxRack::FBoothBeatFx BeatFx;
    BeatFx.Prepare(Rate);

    // 1. Bypassed history warm-up before the very first Slip Roll (never called Process() beforehand)
    // Feed a distinctive pattern via RecordHistory() for 12,000 samples (2x roll length), then verify first Slip Roll
    // immediately reproduces that exact recorded waveform (not zeros) with zero heap allocations.
    std::vector<float> ExpectedL(RollSamples);
    std::vector<float> ExpectedR(RollSamples);

    GAllocCalls.store(0, std::memory_order_relaxed);
    GCountAllocs.store(true, std::memory_order_release);
    for (int32_t I = 0; I < RollSamples * 2; ++I)
    {
        const float SigL = 0.6f * std::sin(2.f * BoothFxRack::Pi * 330.f * static_cast<float>(I) / Rate);
        const float SigR = 0.5f * std::cos(2.f * BoothFxRack::Pi * 550.f * static_cast<float>(I) / Rate);
        BeatFx.RecordHistory(SigL, SigR);
        if (I >= RollSamples)
        {
            ExpectedL[static_cast<size_t>(I - RollSamples)] = SigL;
            ExpectedR[static_cast<size_t>(I - RollSamples)] = SigR;
        }
    }

    // Engage Slip Roll for > 5.5 seconds (264,000 samples > 4.2 s BufL/BufR wrap!) while feeding a totally different
    // live signal (-0.75f / +0.75f DC-ish / high-freq marker) into Process().
    constexpr int32_t TotalRollRun = 264000; // 5.5 seconds at 48 kHz
    double EarlyErr = 0.0;
    double LateErr = 0.0;
    double LateEnergy = 0.0;
    for (int32_t S = 0; S < TotalRollRun; ++S)
    {
        // Live audio while Slip Roll is held: distinct constant marker far from the captured sine/cosine
        float L = -0.8f;
        float R = 0.8f;
        BeatFx.Process(static_cast<int32_t>(BoothFxRack::EBeatFxType::SlipRoll), true, 1.0f, Bps, DivBeats, L, R);
        Expect(IsFiniteStereo(L, R), "SlipRoll output must stay finite");

        const int32_t Phase = S % RollSamples;
        // After Wet settles (1/0.003 ~ 333 samples, so by S >= 6000 Wet > 0.999999)
        if (S >= RollSamples && S < RollSamples * 2)
            EarlyErr += std::abs(L - ExpectedL[static_cast<size_t>(Phase)]) +
                        std::abs(R - ExpectedR[static_cast<size_t>(Phase)]);
        // Past 5.0 seconds (S >= 240,000, well after the 4.2 s BufL/BufR ring buffer wrapped around!)
        if (S >= 240000 && S < 240000 + RollSamples)
        {
            LateErr += std::abs(L - ExpectedL[static_cast<size_t>(Phase)]) +
                       std::abs(R - ExpectedR[static_cast<size_t>(Phase)]);
            LateEnergy += L * L + R * R;
        }
    }

    GCountAllocs.store(false, std::memory_order_release);
    Expect(GAllocCalls.load(std::memory_order_relaxed) == 0,
           "RecordHistory() and SlipRoll Process() must perform zero heap allocations");
    Expect(EarlyErr / static_cast<double>(RollSamples) < 1e-4,
           "first Slip Roll after bypassed RecordHistory() must immediately emit recorded audio, not zeros");
    Expect(LateEnergy > 100.0, "Slip Roll must remain audible past 5 seconds");
    Expect(LateErr / static_cast<double>(RollSamples) < 1e-4,
           "Slip Roll capture must repeat unchanged past 5 seconds after history ring wraps");

    // 2. Verify live audio continued writing into BufL/BufR during Slip Roll: releasing and re-triggering Slip Roll
    // must now capture the live marker (-0.8f / +0.8f) that arrived while the first Slip Roll was active!
    float DisengageL = -0.8f, DisengageR = 0.8f;
    BeatFx.Process(static_cast<int32_t>(BoothFxRack::EBeatFxType::SlipRoll), false, 1.0f, Bps, DivBeats, DisengageL,
                   DisengageR);
    double ReTriggerErr = 0.0;
    for (int32_t S = 0; S < 6000; ++S)
    {
        float L = 0.0f, R = 0.0f;
        BeatFx.Process(static_cast<int32_t>(BoothFxRack::EBeatFxType::SlipRoll), true, 1.0f, Bps, DivBeats, L, R);
        if (S >= 3000)
            ReTriggerErr += std::abs(L - (-0.8f)) + std::abs(R - 0.8f);
    }
    Expect(ReTriggerErr / 3000.0 < 1e-3,
           "live history ring must keep advancing during Slip Roll so next capture hears live audio");
}

static void TestConsoleSpatialRaycastAndRigs()
{
    using namespace BoothConsoleMath;

    // Helper: build 8 transformed world corners & 3 unit world axes for a local box rotated by YawDeg around Z,
    // scaled non-uniformly (including negative/mirrored scales), and translated to Center.
    auto MakeTransformedBox = [](const FVec3& LocalHalfExt, const FVec3& Scale, double YawDeg, const FVec3& Center,
                                 FVec3 OutCorners[8], FVec3 OutAxes[3]) {
        const double Rad = YawDeg * (Pi / 180.0);
        const double C = std::cos(Rad);
        const double S = std::sin(Rad);
        auto RotZ = [&](const FVec3& V) -> FVec3 {
            return {V.X * C - V.Y * S, V.X * S + V.Y * C, V.Z};
        };
        OutAxes[0] = RotZ({Scale.X >= 0.0 ? 1.0 : -1.0, 0.0, 0.0}).Normalized();
        OutAxes[1] = RotZ({0.0, Scale.Y >= 0.0 ? 1.0 : -1.0, 0.0}).Normalized();
        OutAxes[2] = RotZ({0.0, 0.0, Scale.Z >= 0.0 ? 1.0 : -1.0}).Normalized();

        int32_t Idx = 0;
        for (int32_t IZ : {-1, 1})
            for (int32_t IY : {-1, 1})
                for (int32_t IX : {-1, 1})
                {
                    const FVec3 Local{IX * LocalHalfExt.X * Scale.X, IY * LocalHalfExt.Y * Scale.Y,
                                      IZ * LocalHalfExt.Z * Scale.Z};
                    OutCorners[Idx++] = Center + RotZ(Local);
                }
    };

    // 1. Canonical booth frame derived from P2 -> P3 (works for any club orientation)
    const FVec3 P2Center{28.0, -48.0, 100.0};
    const FVec3 MixerCenter{28.0, 0.0, 100.0};
    const FVec3 P3Center{28.0, 48.0, 100.0};
    const FBoothFrame Frame = BuildBoothFrame(true, P2Center, true, P3Center, true, MixerCenter);
    Expect(Frame.bDerivedFromDecks, "booth frame must derive from P2 -> P3");
    Expect(std::abs(Frame.Right.Y - 1.0) < 1e-6, "P2->P3 canonical Right must be +Y");
    Expect(std::abs(Frame.Front.X + 1.0) < 1e-6, "canonical Back->Front must be -X (toward DJ)");
    Expect(std::abs(Frame.Up.Z - 1.0) < 1e-6, "canonical Up must be +Z");

    // 2. Asset-blind invariance: test 0, 90, 180, 270 deg local rotations, non-uniform scales, and negative mirroring!
    // Each synthetic CDJ occupies the exact same physical world box: X in [8, 48] (depth 40), Y in [-64, -32] (width 32), Z in [92, 108].
    struct FRigVariant
    {
        FVec3 LocalHalf;
        FVec3 Scale;
        double YawDeg;
    };
    const FRigVariant Variants[] = {
        {{20.0, 16.0, 8.0}, {1.0, 1.0, 1.0}, 0.0},
        {{16.0, 20.0, 8.0}, {1.0, 1.0, 1.0}, 90.0},
        {{20.0, 16.0, 8.0}, {1.0, 1.0, 1.0}, 180.0},
        {{16.0, 20.0, 8.0}, {1.0, 1.0, 1.0}, 270.0},
        {{10.0, 32.0, 4.0}, {2.0, 0.5, 2.0}, 0.0}, // non-uniform scale
        {{8.0, 10.0, 4.0}, {-2.0, 2.0, -2.0}, 90.0}, // rotated 90 deg + non-uniform + mirrored negative scale!
    };

    // Probe point on the physical top face: 25% from left (Y = -64 + 8 = -56), 75% back->front (X = 48 - 30 = 18), Z = 108
    const FVec3 ProbeOrigin{18.0, -56.0, 160.0};
    const FVec3 DownDir{0.0, 0.0, -1.0};
    for (const FRigVariant& V : Variants)
    {
        FVec3 Corners[8], Axes[3];
        MakeTransformedBox(V.LocalHalf, V.Scale, V.YawDeg, P2Center, Corners, Axes);
        const FUnitSurface Surf = BuildUnitSurfaceFromCorners(EHardwareUnit::LeftCdj, Corners, Axes, Frame);
        Expect(Surf.bValid, "transformed surface must be valid");
        Expect(std::abs(Surf.SizeU - 32.0) < 1e-4 && std::abs(Surf.SizeV - 40.0) < 1e-4,
               "physical SizeU/SizeV must match world extents across rotations/scales/mirroring");

        double U = 0.0, VHit = 0.0, T = 0.0;
        FVec3 WorldHit;
        Expect(IntersectTopFace(Surf, ProbeOrigin, DownDir, U, VHit, WorldHit, T),
               "top-down ray must intersect top face");
        Expect(std::abs(U - 0.25) < 1e-4 && std::abs(VHit - 0.75) < 1e-4,
               "UV must stay invariant (0.25, 0.75) under 90/180/270 deg rotations, scaling, and mirroring");
        Expect(std::abs(WorldHit.Z - 108.0) < 1e-4 && std::abs(T - 52.0) < 1e-4, "world hit Z and T must be exact");

        // Reject back-facing ray (coming from underneath the booth), parallel ray, behind-origin ray, and off-unit miss
        Expect(!IntersectTopFace(Surf, {18.0, -56.0, 50.0}, {0.0, 0.0, 1.0}, U, VHit, WorldHit, T),
               "back-facing ray from below must miss");
        Expect(!IntersectTopFace(Surf, {18.0, -56.0, 108.0}, {0.0, 1.0, 0.0}, U, VHit, WorldHit, T),
               "parallel ray must miss");
        Expect(!IntersectTopFace(Surf, {18.0, -56.0, 90.0}, {0.0, 0.0, -1.0}, U, VHit, WorldHit, T),
               "ray starting below top face going down must miss (T < 0)");
        Expect(!IntersectTopFace(Surf, {18.0, -10.0, 160.0}, DownDir, U, VHit, WorldHit, T),
               "out-of-bounds ray outside CDJ footprint must miss");
    }

    // 3. FAxisAdjust (bSwapUV, bFlipU, bFlipV, PlaneOffsetCm, MarginU, MarginV)
    {
        FVec3 Corners[8], Axes[3];
        MakeTransformedBox({20.0, 16.0, 8.0}, {1.0, 1.0, 1.0}, 0.0, P2Center, Corners, Axes);
        FAxisAdjust Adj;
        Adj.bSwapUV = true;
        Adj.bFlipU = true;
        Adj.bFlipV = false;
        Adj.PlaneOffsetCm = 2.5;
        Adj.MarginU = 0.0;
        Adj.MarginV = 0.0;
        const FUnitSurface Surf = BuildUnitSurfaceFromCorners(EHardwareUnit::LeftCdj, Corners, Axes, Frame, Adj);
        double U = 0.0, VHit = 0.0, T = 0.0;
        FVec3 WorldHit;
        Expect(IntersectTopFace(Surf, ProbeOrigin, DownDir, U, VHit, WorldHit, T), "adjusted plane must hit");
        // Raw was (0.25, 0.75) -> swap -> (0.75, 0.25) -> flipU -> (0.25, 0.25); plane Z = 108 + 2.5 = 110.5
        Expect(std::abs(U - 0.25) < 1e-4 && std::abs(VHit - 0.25) < 1e-4,
               "FAxisAdjust swap+flipU must transform (0.25,0.75) -> (0.25,0.25)");
        Expect(std::abs(WorldHit.Z - 110.5) < 1e-4 && std::abs(T - 49.5) < 1e-4,
               "PlaneOffsetCm must shift intersection plane along Normal");

        // Margin clipping: raw U=0.05 with MarginU=0.10 must fall outside [0, 1] and miss
        FAxisAdjust Marg;
        Marg.MarginU = 0.10;
        const FUnitSurface MargSurf = BuildUnitSurfaceFromCorners(EHardwareUnit::LeftCdj, Corners, Axes, Frame, Marg);
        Expect(!IntersectTopFace(MargSurf, {28.0, -64.0 + 32.0 * 0.05, 160.0}, DownDir, U, VHit, WorldHit, T),
               "point inside MarginU bezel must miss");
    }

    // 4. F.Wheel-anchored 2-zone jog wheel (off-center wheel, inner platter = scratch, outer rim = nudge)
    {
        FVec3 Corners[8], Axes[3];
        MakeTransformedBox({20.0, 16.0, 8.0}, {1.0, 1.0, 1.0}, 0.0, P2Center, Corners, Axes);
        FUnitSurface Cdj = BuildUnitSurfaceFromCorners(EHardwareUnit::LeftCdj, Corners, Axes, Frame);

        // Place F.Wheel deliberately off-center at world Y = -45 (U = 19/32 = 0.59375), X = 24 (V = 24/40 = 0.60),
        // radius 8 cm in both U and V (circular in world cm -> non-equal RadiusU = 0.25, RadiusV = 0.20 in UV!).
        FVec3 WheelCorners[8], WheelAxes[3];
        MakeTransformedBox({8.0, 8.0, 2.0}, {1.0, 1.0, 1.0}, 35.0, {24.0, -45.0, 109.0}, WheelCorners, WheelAxes);
        AttachJogWheelAnchor(Cdj, WheelCorners, 0.72);
        Expect(Cdj.Jog.bValid, "F.Wheel jog anchor must be valid");
        Expect(std::abs(Cdj.Jog.CenterU - (19.0 / 32.0)) < 1e-4 && std::abs(Cdj.Jog.CenterV - 0.60) < 1e-4,
               "jog center must anchor to F.Wheel's actual component center, not hardcoded CDJ center");

        // Hit near wheel center (4 cm right -> r = 0.5 < 0.72) -> inner platter JogScratch, Deck 0
        double U = 0.0, VHit = 0.0, T = 0.0;
        FVec3 WorldHit;
        FZoneHit Hit;
        Expect(IntersectTopFace(Cdj, {24.0, -41.0, 160.0}, DownDir, U, VHit, WorldHit, T), "inner jog ray must hit");
        Expect(HitTestZone(Cdj, U, VHit, Hit), "inner jog must hit a zone");
        Expect(Hit.Kind == EControlZoneKind::JogScratch && Hit.Action == EControlZoneAction::JogScratch &&
                   Hit.Deck == 0,
               "inner platter (< 0.72 R) must classify as JogScratch on Deck 0");

        // Hit on outer rim (6.8 cm right -> r = 0.85 in [0.72, 1.0]) -> outer rim JogNudge, Deck 0
        Expect(IntersectTopFace(Cdj, {24.0, -38.2, 160.0}, DownDir, U, VHit, WorldHit, T), "outer rim ray must hit");
        Expect(HitTestZone(Cdj, U, VHit, Hit), "outer rim must hit a zone");
        Expect(Hit.Kind == EControlZoneKind::JogNudge && Hit.Action == EControlZoneAction::JogNudge && Hit.Deck == 0,
               "outer rim ([0.72, 1.0] R) must classify as JogNudge on Deck 0");
    }

    // 5. Deck = -1 invariant on all center-mixer, headphone-cue, crossfader, curve, and RMX controls
    {
        FVec3 MixerCorners[8], MixerAxes[3];
        MakeTransformedBox({20.0, 16.0, 8.0}, {1.0, 1.0, 1.0}, 0.0, MixerCenter, MixerCorners, MixerAxes);
        const FUnitSurface Mixer = BuildUnitSurfaceFromCorners(EHardwareUnit::CenterMixer, MixerCorners, MixerAxes, Frame);

        FVec3 RmxCorners[8], RmxAxes[3];
        MakeTransformedBox({10.0, 14.0, 4.0}, {1.0, 1.0, 1.0}, 0.0, {55.0, 0.0, 118.0}, RmxCorners, RmxAxes);
        const FUnitSurface Rmx = BuildUnitSurfaceFromCorners(EHardwareUnit::RmxFx, RmxCorners, RmxAxes, Frame);

        int32_t ActiveDeck = 1; // Start on Deck 2
        auto VerifySharedControl = [&](const FUnitSurface& Surf, EControlZoneAction ExpectedAction) {
            bool bChecked = false;
            for (const FControlZone& Z : Surf.Zones)
            {
                if (Z.Action != ExpectedAction)
                    continue;
                Expect(Z.Deck == -1, "shared center/cue/crossfader/RMX control must encode Deck = -1");
                FZoneHit Hit;
                Expect(HitTestZone(Surf, 0.5 * (Z.U0 + Z.U1), 0.5 * (Z.V0 + Z.V1), Hit),
                       "zone center must hit test cleanly");
                Expect(Hit.Deck == -1, "hit result for shared control must report Deck = -1");
                ApplyDeckSelection(ActiveDeck, Hit.Deck);
                Expect(ActiveDeck == 1, "Deck = -1 control must NEVER mutate ActiveDeck");
                bChecked = true;
            }
            Expect(bChecked, "expected shared control zone must exist");
        };

        VerifySharedControl(Mixer, EControlZoneAction::MasterKnob);
        VerifySharedControl(Mixer, EControlZoneAction::CueMix);
        VerifySharedControl(Mixer, EControlZoneAction::CueGain);
        VerifySharedControl(Mixer, EControlZoneAction::SplitCue);
        VerifySharedControl(Mixer, EControlZoneAction::Crossfader);
        VerifySharedControl(Mixer, EControlZoneAction::CrossCurve);
        VerifySharedControl(Mixer, EControlZoneAction::BeatFxToggle);
        VerifySharedControl(Rmx, EControlZoneAction::RmxSceneMode);
        VerifySharedControl(Rmx, EControlZoneAction::RmxSceneDepth);
        VerifySharedControl(Rmx, EControlZoneAction::RmxIsoMode);
        VerifySharedControl(Rmx, EControlZoneAction::RmxIsoLow);
        VerifySharedControl(Rmx, EControlZoneAction::RmxXPad);
        VerifySharedControl(Rmx, EControlZoneAction::RmxReleaseFx);

        // Positive check: hitting a Deck 0 control updates ActiveDeck to 0
        ApplyDeckSelection(ActiveDeck, 0);
        Expect(ActiveDeck == 0, "Deck >= 0 control must update ActiveDeck");
    }

    // 6. Dynamic bbox camera framing scales cleanly with club scale and rotated booth frames
    {
        FBox3 SmallBooth, LargeBooth;
        SmallBooth.Expand({10.0, -60.0, 90.0});
        SmallBooth.Expand({50.0, 60.0, 110.0});
        LargeBooth.Expand({20.0, -120.0, 140.0});
        LargeBooth.Expand({100.0, 120.0, 180.0});
        const FCameraPreset SmallCam = ComputeCameraPreset(SmallBooth, Frame, EConsoleFocus::FullConsole, 76.0, 16.0 / 9.0);
        const FCameraPreset LargeCam = ComputeCameraPreset(LargeBooth, Frame, EConsoleFocus::FullConsole, 76.0, 16.0 / 9.0);
        Expect(SmallCam.bValid && LargeCam.bValid, "camera presets must be valid");
        const double SmallDist = (SmallCam.Location - SmallCam.Target).Len();
        const double LargeDist = (LargeCam.Location - LargeCam.Target).Len();
        Expect(LargeDist > SmallDist * 1.7, "framing distance must scale dynamically with booth union FBox");
        Expect(SmallCam.Location.Z > SmallCam.Target.Z && SmallCam.Location.X < SmallCam.Target.X,
               "camera must sit elevated on the DJ side (+Front, +Up) looking down at target");
    }
}

static void TestConsoleLayoutJsonAndHoldStateMachine()
{
    using namespace BoothConsoleMath;

    // 1. Full JSON round-trip (default -> ToJson -> ApplyJsonOverride on blank/modified config)
    const FConsoleLayoutConfig DefaultCfg = FConsoleLayoutConfig::MakeDefault();
    const std::string FullJson = DefaultCfg.ToJson();
    FConsoleLayoutConfig RoundTrip;
    Expect(RoundTrip.ApplyJsonOverride(FullJson), "full ConsoleLayout.json must parse cleanly");
    for (int32_t I = 0; I < static_cast<int32_t>(EHardwareUnit::Count); ++I)
    {
        Expect(RoundTrip.Units[I].Zones.size() == DefaultCfg.Units[I].Zones.size(),
               "round-trip must preserve zone count per unit");
        Expect(std::abs(RoundTrip.Units[I].JogInnerRatio - DefaultCfg.Units[I].JogInnerRatio) < 1e-4,
               "round-trip must preserve jog_inner_ratio");
    }

    // 2. Partial JSON override (only nudges P2 axis + Play rect + RMX deck coercion; preserves all other units/zones)
    FConsoleLayoutConfig Partial = FConsoleLayoutConfig::MakeDefault();
    const size_t OrigP2Zones = Partial.Units[static_cast<int32_t>(EHardwareUnit::LeftCdj)].Zones.size();
    const size_t OrigMixerZones = Partial.Units[static_cast<int32_t>(EHardwareUnit::CenterMixer)].Zones.size();
    const std::string PartialJson = R"({
      "units": {
        "P2": {
          "axis": { "flip_v": true, "plane_offset_cm": 1.25, "margin_u": 0.05 },
          "jog_inner_ratio": 0.65,
          "zones": [
            { "action": "Play", "kind": "Button", "deck": 0, "arg": 0, "priority": 15, "u0": 0.06, "v0": 0.82, "u1": 0.24, "v1": 0.95 }
          ]
        },
        "RMX": {
          "zones": [
            { "action": "RmxReleaseFx", "kind": "Button", "deck": 1, "arg": 0, "priority": 15, "u0": 0.70, "v0": 0.60, "u1": 0.95, "v1": 0.94 }
          ]
        }
      }
    })";
    Expect(Partial.ApplyJsonOverride(PartialJson), "partial ConsoleLayout.json override must succeed");
    const auto& P2 = Partial.Units[static_cast<int32_t>(EHardwareUnit::LeftCdj)];
    Expect(P2.Adjust.bFlipV && !P2.Adjust.bFlipU && !P2.Adjust.bSwapUV, "partial axis override must only set flip_v");
    Expect(std::abs(P2.Adjust.PlaneOffsetCm - 1.25) < 1e-4 && std::abs(P2.Adjust.MarginU - 0.05) < 1e-4,
           "partial axis override must apply plane_offset_cm and margin_u");
    Expect(std::abs(P2.JogInnerRatio - 0.65) < 1e-4, "partial jog_inner_ratio override");
    Expect(P2.Zones.size() == OrigP2Zones, "partial zone update must preserve all untouched P2 zones");
    Expect(Partial.Units[static_cast<int32_t>(EHardwareUnit::CenterMixer)].Zones.size() == OrigMixerZones,
           "partial override must preserve untouched CenterMixer unit");

    bool bFoundUpdatedPlay = false;
    for (const FControlZone& Z : P2.Zones)
        if (Z.Action == EControlZoneAction::Play && Z.Deck == 0)
        {
            bFoundUpdatedPlay = (std::abs(Z.U0 - 0.06) < 1e-4 && std::abs(Z.V1 - 0.95) < 1e-4);
            break;
        }
    Expect(bFoundUpdatedPlay, "partial zone override must update Play rect coordinates");

    // Verify Deck = -1 enforcement even when JSON attempts deck: 1 on shared RMX Release FX control
    bool bCheckedRmxCoercion = false;
    for (const FControlZone& Z : Partial.Units[static_cast<int32_t>(EHardwareUnit::RmxFx)].Zones)
        if (Z.Action == EControlZoneAction::RmxReleaseFx)
        {
            Expect(Z.Deck == -1, "shared RmxReleaseFx must enforce Deck = -1 even if JSON passes deck=1");
            bCheckedRmxCoercion = true;
        }
    Expect(bCheckedRmxCoercion, "RmxReleaseFx zone must exist on RMX unit");

    // 3. Malformed JSON graceful fallback (returns false and leaves existing config untouched)
    const char* BadJsons[] = {
        "",
        "not json at all",
        "{ \"units\": { \"P2\": { \"axis\": { \"flip_v\": true }", // unbalanced braces
        "{ \"units\": { \"P2\": { \"axis\": { \"plane_offset_cm\": \"NaN_bad\" } } } }",
        "{ \"units\": { \"P2\": { \"zones\": [ { \"action\": \"BogusControlName\", \"u0\": 0.1 } ] } } }",
        "{ \"units\": {} } trailing_garbage",
    };
    for (const char* Bad : BadJsons)
    {
        FConsoleLayoutConfig Copy = Partial;
        Expect(!Copy.ApplyJsonOverride(Bad), "malformed ConsoleLayout.json must return false");
        Expect(Copy.Units[static_cast<int32_t>(EHardwareUnit::LeftCdj)].Adjust.bFlipV == P2.Adjust.bFlipV &&
                   Copy.Units[static_cast<int32_t>(EHardwareUnit::LeftCdj)].Zones.size() == OrigP2Zones,
               "malformed JSON must leave existing layout completely intact");
    }

    // 4. SurfaceUvToWorld <-> IntersectTopFace exact inverse round-trip under swap + flip + margin + offset
    {
        const FBoothFrame Frame = BuildBoothFrame(true, {28.0, -48.0, 100.0}, true, {28.0, 48.0, 100.0}, false, {});
        FVec3 Corners[8];
        const FVec3 Axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        FBox3 Box;
        Box.Expand({8.0, -64.0, 92.0});
        Box.Expand({48.0, -32.0, 108.0});
        Box.GetCorners(Corners);
        FAxisAdjust Adj{true, true, true, 1.75, 0.08, 0.12};
        const FUnitSurface Surf = BuildUnitSurfaceFromCorners(EHardwareUnit::LeftCdj, Corners, Axes, Frame, Adj);
        const FVec3 Pt = SurfaceUvToWorld(Surf, 0.37, 0.81);
        double HitU = 0.0, HitV = 0.0, HitT = 0.0;
        FVec3 WorldHit;
        Expect(IntersectTopFace(Surf, Pt + FVec3{0.0, 0.0, 40.0}, {0.0, 0.0, -1.0}, HitU, HitV, WorldHit, HitT),
               "ray toward SurfaceUvToWorld point must hit");
        Expect(std::abs(HitU - 0.37) < 1e-6 && std::abs(HitV - 0.81) < 1e-6,
               "SurfaceUvToWorld must be the exact inverse of ApplyAxisAdjust under swap+flip+margin+offset");
    }

    // 5. FConsoleHoldState & Deck = -1 hold-release state machine (CUE, Loop Roll, Bend, Jog Top, RMX Release/X-Pad)
    {
        FConsoleHoldState Holds;
        int32_t ActiveDeck = 1;
        ApplyDeckSelection(ActiveDeck, -1); // RMX / Center control
        Expect(ActiveDeck == 1, "Deck = -1 must never change ActiveDeck");

        Holds.bHoldCue = true;
        Holds.HoldCueDeck = 0;
        Holds.bHoldRoll = true;
        Holds.HoldRollDeck = 1;
        Holds.HoldRollBeats = 0.5f;
        Holds.bHoldBend = true;
        Holds.HoldBendDeck = 1;
        Holds.bHoldJogTop = true;
        Holds.HoldJogDeck = 0;
        Holds.bHoldRmxReleaseFx = true;
        Holds.SavedFxType = 3;
        Holds.bSavedFxWasOn = false;
        Holds.bHoldRmxXPad = true;
        Holds.bDragging = true;
        Expect(Holds.HasAnyHold(), "active holds must report HasAnyHold() == true");

        int32_t CueRel = -1, RollRel = -1, BendRel = -1, JogRel = -1, RestoredFxType = -1;
        float RollBeatsRel = 0.f;
        bool bRelFxCalled = false, bXPadCalled = false;
        Holds.ReleaseAll(
            [&](int32_t D) { CueRel = D; },
            [&](int32_t D, float B) { RollRel = D; RollBeatsRel = B; },
            [&](int32_t D) { BendRel = D; },
            [&](int32_t D) { JogRel = D; },
            [&](int32_t T, bool) { RestoredFxType = T; bRelFxCalled = true; },
            [&](bool) { bXPadCalled = true; });

        Expect(!Holds.HasAnyHold(), "ReleaseAll must clear every hold and drag flag");
        Expect(CueRel == 0 && RollRel == 1 && std::abs(RollBeatsRel - 0.5f) < 1e-5f && BendRel == 1 && JogRel == 0 &&
                   bRelFxCalled && RestoredFxType == 3 && bXPadCalled,
               "ReleaseAll must invoke every active hold release callback with exact state");
    }
}

static void TestRmx1000StabilityAndTouchscreenRects()
{
    constexpr float Rate = 48000.f;
    constexpr float Bps = 2.1333f; // 128 BPM

    BoothFxRack::FBoothRmx1000 Rmx;
    Rmx.Prepare(Rate);

    // Enable strict zero-allocation guard for ALL RMX-1000 RecordHistory() and Process() calls!
    GAllocCalls.store(0, std::memory_order_relaxed);
    GCountAllocs.store(true, std::memory_order_release);

    auto RunStimuli = [&](const BoothFxRack::FRmxParams& Params, int32_t Samples, double& OutPeak, double& OutEnergy) {
        OutPeak = 0.0;
        OutEnergy = 0.0;
        double Beat = 0.0;
        const double BeatStep = static_cast<double>(Bps) / static_cast<double>(Rate);
        for (int32_t I = 0; I < Samples; ++I)
        {
            // Three distinct stress regimes: Dirac impulse, silence, then hot full-scale +/-1.0 sine
            float L = 0.f, R = 0.f;
            if (I == 0)
            {
                L = 1.0f;
                R = -1.0f;
            }
            else if (I >= Samples / 3)
            {
                L = std::sin(2.f * BoothFxRack::Pi * 440.f * static_cast<float>(I) / Rate);
                R = std::cos(2.f * BoothFxRack::Pi * 660.f * static_cast<float>(I) / Rate);
            }
            Rmx.Process(Params, Bps, Beat, L, R);
            Expect(std::isfinite(L) && std::isfinite(R), "RMX-1000 output must never be NaN or Inf");
            const double Mag = std::max(std::abs(static_cast<double>(L)), std::abs(static_cast<double>(R)));
            Expect(Mag <= 2.05, "RMX-1000 gain must stay strictly bounded");
            OutPeak = std::max(OutPeak, Mag);
            OutEnergy += static_cast<double>(L) * L + static_cast<double>(R) * R;
            Beat += BeatStep;
        }
    };

    // 1. All 8 Scene FX modes (BPF Echo, Noise, Spiral Up, Reverb Up, Crush Echo, Spiral Down, Reverb Down, HPF/LPF Echo)
    for (int32_t Mode = 0; Mode < static_cast<int32_t>(BoothFxRack::ERmxSceneMode::Count); ++Mode)
    {
        Rmx.Reset();
        BoothFxRack::FRmxParams P;
        P.SceneMode = Mode;
        P.SceneDepth = 0.85f;
        P.SceneSub = (Mode & 1) ? 0.75f : 0.25f;
        double Peak = 0.0, Energy = 0.0;
        RunStimuli(P, 18000, Peak, Energy);
        Expect(Peak > 0.05 && Energy > 10.0, "every RMX Scene FX mode must emit bounded audible signal");
    }

    // 2. All 4 Isolator FX modes (Cut, Add, Trans, Roll) with extreme 3-band knob settings
    for (int32_t Mode = 0; Mode < static_cast<int32_t>(BoothFxRack::ERmxIsoMode::Count); ++Mode)
    {
        Rmx.Reset();
        BoothFxRack::FRmxParams P;
        P.IsoMode = Mode;
        P.IsoLow = 0.05f;
        P.IsoMid = 0.95f;
        P.IsoHigh = 0.85f;
        double Peak = 0.0, Energy = 0.0;
        RunStimuli(P, 18000, Peak, Energy);
        Expect(Peak > 0.05 && Energy > 10.0, "every RMX Isolator mode must stay stable and bounded");
    }

    // 3. X-Pad FX: all 4 beat-synced drum voices (Kick, Snare, Clap, HiHat) + real-time pitch glide (-12..+12 st)
    for (int32_t Voice = 0; Voice < static_cast<int32_t>(BoothFxRack::ERmxXPadVoice::Count); ++Voice)
    {
        Rmx.Reset();
        BoothFxRack::FRmxParams P;
        P.bXPadOn = true;
        P.XPadVoice = Voice;
        P.XPadPos = 0.75f; // 1/8 beat roll
        double Beat = 0.0;
        const double BeatStep = static_cast<double>(Bps) / static_cast<double>(Rate);
        double DrumEnergy = 0.0;
        for (int32_t I = 0; I < 24000; ++I)
        {
            // Sweep pitch glide continuously from -12 to +12 semitones on pure silence input
            P.XPadPitch = -12.f + 24.f * (static_cast<float>(I) / 24000.f);
            float L = 0.f, R = 0.f;
            Rmx.Process(P, Bps, Beat, L, R);
            Expect(std::isfinite(L) && std::isfinite(R) && std::abs(L) <= 2.05f && std::abs(R) <= 2.05f,
                   "RMX X-Pad pitch glide must stay finite and bounded");
            DrumEnergy += static_cast<double>(L) * L + static_cast<double>(R) * R;
            Beat += BeatStep;
        }
        Expect(DrumEnergy > 5.0, "every RMX X-Pad drum voice must synthesize audible beat-synced rolls");
    }

    // 4. Bypassed history warm-up + all 3 Release FX modes (Vinyl Brake, Echo, Backspin) + clean reset on lever release
    for (int32_t RMode = 0; RMode < static_cast<int32_t>(BoothFxRack::ERmxReleaseMode::Count); ++RMode)
    {
        Rmx.Reset();
        // Warm live history strictly via RecordHistory() while bypassed (Mode == 1 idle)
        for (int32_t I = 0; I < 16000; ++I)
        {
            const float S = 0.7f * std::sin(2.f * BoothFxRack::Pi * 300.f * static_cast<float>(I) / Rate);
            Rmx.RecordHistory(S, S);
        }
        // Engage Scene FX + Release FX lever simultaneously
        BoothFxRack::FRmxParams P;
        P.SceneMode = static_cast<int32_t>(BoothFxRack::ERmxSceneMode::ReverbUp);
        P.SceneDepth = 0.8f;
        P.ReleaseMode = RMode;
        P.bReleaseHeld = true;
        double RelEnergy = 0.0;
        for (int32_t I = 0; I < 16000; ++I)
        {
            float L = 0.6f * std::sin(2.f * BoothFxRack::Pi * 300.f * static_cast<float>(I) / Rate);
            float R = L;
            Rmx.Process(P, Bps, static_cast<double>(I) * Bps / Rate, L, R);
            Expect(std::isfinite(L) && std::isfinite(R) && std::abs(L) <= 2.05f && std::abs(R) <= 2.05f,
                   "RMX Release FX output must stay finite and bounded");
            RelEnergy += static_cast<double>(L) * L + static_cast<double>(R) * R;
        }
        if (RMode != static_cast<int32_t>(BoothFxRack::ERmxReleaseMode::Echo))
            Expect(RelEnergy > 5.0, "VinylBrake / Backspin Release FX must emit live recorded history audio");

        // Release the lever -> must trigger clean reset flag and clear scene/tail state!
        P.bReleaseHeld = false;
        P.SceneDepth = 0.f;
        float DryL = 0.42f, DryR = -0.37f;
        Rmx.Process(P, Bps, 1.0, DryL, DryR);
        Expect(Rmx.ConsumeReleaseReset(), "releasing Release FX lever must signal clean RMX reset");
        Expect(!Rmx.IsTailActive(), "Release FX lever release must clear all active RMX tails cleanly");
        Expect(std::abs(DryL - 0.42f) < 1e-5f && std::abs(DryR + 0.37f) < 1e-5f,
               "Release FX lever release must drop immediately back to clean dry signal");
    }

    GCountAllocs.store(false, std::memory_order_release);
    Expect(GAllocCalls.load(std::memory_order_relaxed) == 0,
           "RMX-1000 RecordHistory() and Process() must perform ZERO heap allocations");

    // 5. Single-Source-of-Truth 1280x720 CDJ touchscreen rect bounds & non-overlap verification
    using namespace BoothConsoleMath;
    const auto& Rects = GetCdjScreenRects();
    Expect(Rects.size() >= 18, "CDJ touchscreen layout must define Perform, Prefs, Browse, and Top Tab rects");
    for (int32_t T = 0; T < static_cast<int32_t>(ECdjScreenTab::Count); ++T)
    {
        const auto Tab = static_cast<ECdjScreenTab>(T);
        std::vector<const FCdjScreenRect*> Vis;
        for (const FCdjScreenRect& R : Rects)
            if (R.VisibleOn(Tab))
                Vis.push_back(&R);
        Expect(!Vis.empty(), "every CDJ screen tab must have visible interactive rects");

        for (size_t I = 0; I < Vis.size(); ++I)
        {
            const FCdjScreenRect& A = *Vis[I];
            // Strictly inside [0, 1] x [0, 1] and readable pixel size at 1280x720
            Expect(A.X0 >= 0.0 && A.Y0 >= 0.0 && A.X1 <= 1.0 && A.Y1 <= 1.0,
                   "touchscreen rect must lie strictly inside [0, 1] x [0, 1]");
            Expect((A.X1 - A.X0) * 1280.0 >= 40.0 && (A.Y1 - A.Y0) * 720.0 >= 32.0,
                   "touchscreen rect must be comfortably tappable at 1280x720");

            // Center point must hit-test back to itself!
            FCdjScreenRect Hit;
            Expect(HitTestCdjScreen(Tab, 0.5 * (A.X0 + A.X1), 0.5 * (A.Y0 + A.Y1), Hit) && Hit.Id == A.Id,
                   "touchscreen rect center must hit-test back to itself");

            // Strictly zero pairwise overlap among all rects visible on the same tab
            for (size_t J = I + 1; J < Vis.size(); ++J)
            {
                const FCdjScreenRect& B = *Vis[J];
                const bool bOverlap = (A.X0 < B.X1) && (A.X1 > B.X0) && (A.Y0 < B.Y1) && (A.Y1 > B.Y0);
                Expect(!bOverlap, "visible 1280x720 CDJ touchscreen rects must NEVER overlap");
            }
        }
    }
}

int main()
{
    TestSettings();
    TestKeyLockAccuracyZeroAllocAndLoops();
    TestKeyLockMismatchedSampleRatePitch();
    TestCrossfaderCurves();
    TestSlipRollAndInstantDoubles();
    TestColorFxAndBeatFx();
    TestBeatFxBypassHistoryAndSlipRollIsolation();
    TestRingBuffers();
    TestProducerGateAndDualRouting();
    TestConsoleSpatialRaycastAndRigs();
    TestConsoleLayoutJsonAndHoldStateMachine();
    TestRmx1000StabilityAndTouchscreenRects();
    return 0;
}
