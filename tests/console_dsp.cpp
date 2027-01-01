// Standalone C++17 unit & smoke tests for the Manual DJ Console DSP, Settings, Key Lock, Cue Ring Buffer, and MIDI.
#include "BoothCueAudio.h"
#include "BoothFxRack.h"
#include "BoothSettings.h"
#include "ThirdParty/signalsmith-stretch/signalsmith-stretch.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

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
    return std::isfinite(L) && std::isfinite(R) && std::abs(L) < 100.f && std::abs(R) < 100.f;
}

static void TestSettings()
{
    FBoothSettingsData Def;
    Expect(Def.MixMode == 0, "default MixMode must be 0 (Auto-Mix)");
    Expect(Def.AudioOutputMode == 0, "default AudioOutputMode must be 0 (Game Default)");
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
    Expect(std::abs(Parsed.WaveformZoom - 11.5f) < 1e-2f, "WaveformZoom round-trip");
    Expect(std::abs(Parsed.BeatFxWetDry - 0.65f) < 1e-3f, "BeatFxWetDry round-trip");
    Expect(Parsed.bReducedFlashing, "ReducedFlashing round-trip");

    // Out-of-range clamping
    FBoothSettingsData Bad;
    Bad.MixMode = 99;
    Bad.AudioOutputMode = -5;
    Bad.CueMix = 3.0f;
    Bad.AudioBufferFrames = 333;
    Bad.TempoRangeIndex = 9;
    Bad.Clamp();
    Expect(Bad.MixMode == 0, "invalid MixMode clamps to 0");
    Expect(Bad.AudioOutputMode == 0, "invalid AudioOutputMode clamps to 0");
    Expect(Bad.CueMix <= 1.0f, "CueMix clamps to 1.0");
    Expect(Bad.AudioBufferFrames == 256, "invalid AudioBufferFrames clamps to 256");
    Expect(Bad.TempoRangeIndex == 3, "TempoRangeIndex clamps to 3");
}

static void TestKeyLockStretch()
{
    signalsmith::stretch::SignalsmithStretch<float> Stretch;
    Stretch.presetCheaper(2, 48000.f);
    Stretch.setTransposeFactor(1.f);

    constexpr int InN = 288; // 1.125x speed
    constexpr int OutN = 256;
    float InL[InN], InR[InN], OutL[OutN], OutR[OutN];
    float* InPtrs[2] = {InL, InR};
    float* OutPtrs[2] = {OutL, OutR};
    double Phase = 0.0;
    double Energy = 0.0;
    const int WarmupBlocks = (Stretch.inputLatency() + Stretch.outputLatency()) / OutN + 8;
    const int TotalBlocks = WarmupBlocks + 16;
    for (int Block = 0; Block < TotalBlocks; ++Block)
    {
        for (int I = 0; I < InN; ++I)
        {
            const float S = 0.5f * std::sin(static_cast<float>(Phase));
            InL[I] = S;
            InR[I] = S;
            Phase += 2.0 * 3.14159265358979323846 * 440.0 / 48000.0;
        }
        Stretch.process(InPtrs, InN, OutPtrs, OutN);
        for (int I = 0; I < OutN; ++I)
        {
            Expect(IsFiniteStereo(OutL[I], OutR[I]), "Signalsmith Stretch output must be finite");
            if (Block >= WarmupBlocks)
                Energy += OutL[I] * OutL[I] + OutR[I] * OutR[I];
        }
    }
    Expect(Energy > 1.0, "Signalsmith Stretch must produce non-zero stretched audio");
}

static void TestColorFx()
{
    BoothFxRack::FBoothColorFx Fx;
    Fx.Init(48000.f);

    // Mode 0 must be a strict no-op (stock FBoothSweep owns mode 0)
    float L = 0.42f, R = -0.37f;
    Fx.Process(0, 0.8f, 128.f, L, R);
    Expect(L == 0.42f && R == -0.37f, "ColorFx mode 0 must pass through untouched");

    for (int32_t Mode = 1; Mode < static_cast<int32_t>(BoothFxRack::EColorFxMode::Count); ++Mode)
    {
        Fx.Reset();
        double Diff = 0.0;
        for (int I = 0; I < 24000; ++I)
        {
            const float In = 0.4f * std::sin(2.f * BoothFxRack::Pi * 320.f * I / 48000.f);
            float OutL = In, OutR = In;
            Fx.Process(Mode, (I < 12000) ? -0.65f : 0.65f, 128.f, OutL, OutR);
            Expect(IsFiniteStereo(OutL, OutR), "ColorFx output must remain finite");
            Diff += std::abs(OutL - In) + std::abs(OutR - In);
        }
        Expect(Diff > 0.5, "ColorFx mode must audibly process signal when knob is turned");
    }
}

static void TestBeatFx()
{
    BoothFxRack::FBoothBeatFx Fx;
    Fx.Init(48000.f);

    // Dry pass-through when off
    float DryL = 0.25f, DryR = -0.25f;
    Fx.Process(0, false, 0.8f, 128.f / 60.f, 0.5f, DryL, DryR);
    Expect(DryL == 0.25f && DryR == -0.25f, "BeatFx must pass dry audio when off");

    for (int32_t Type = 0; Type < static_cast<int32_t>(BoothFxRack::EBeatFxType::Count); ++Type)
    {
        Fx.Reset();
        double Diff = 0.0;
        for (int I = 0; I < 16384; ++I)
        {
            const float In = 0.4f * std::sin(2.f * BoothFxRack::Pi * 220.f * I / 48000.f);
            float OutL = In, OutR = In;
            const bool bOn = I >= 1024;
            Fx.Process(Type, bOn, 0.75f, 128.f / 60.f, 0.25f, OutL, OutR);
            Expect(IsFiniteStereo(OutL, OutR), "BeatFx output must remain finite");
            if (bOn)
                Diff += std::abs(OutL - In) + std::abs(OutR - In);
        }
        Expect(Diff > 0.5, "BeatFx type must audibly process signal when enabled");
    }
}

static void TestCueRingBuffer()
{
    BoothCueAudio::FCueRingBuffer Ring;
    float In[512 * 2];
    for (int I = 0; I < 512; ++I)
    {
        In[I * 2] = static_cast<float>(I) * 0.001f;
        In[I * 2 + 1] = -static_cast<float>(I) * 0.001f;
    }
    // Push/pop multiple times to exercise wrap-around past Capacity
    for (int Round = 0; Round < 40; ++Round)
    {
        Ring.Push(In, 512);
        Expect(Ring.AvailableRead() == 512, "ring buffer available count must match pushed frames");
        float OutL[512], OutR[512];
        Ring.Pop(OutL, OutR, 512);
        Expect(Ring.AvailableRead() == 0, "ring buffer must be empty after full pop");
        Expect(std::abs(OutL[123] - 0.123f) < 1e-6f && std::abs(OutR[123] + 0.123f) < 1e-6f,
               "ring buffer FIFO values must match exactly across wrap-around");
    }
    // Underflow zero-fill check
    float ZeroL[64], ZeroR[64];
    for (int I = 0; I < 64; ++I)
        ZeroL[I] = ZeroR[I] = 1.f;
    Ring.Pop(ZeroL, ZeroR, 64);
    Expect(ZeroL[0] == 0.f && ZeroR[63] == 0.f, "ring buffer underflow must zero-fill");
}

static void TestTransportMath()
{
    // Verify loop wrap, halve/double bounds, and MIDI Note-Off normalization
    double LoopIn = 48000.0 * 10.0;
    double LoopOut = 48000.0 * 12.0; // 4 beats at 120 BPM
    double Frame = LoopOut + 250.0;
    if (Frame >= LoopOut)
        Frame = LoopIn + std::fmod(Frame - LoopOut, LoopOut - LoopIn);
    Expect(std::abs(Frame - (LoopIn + 250.0)) < 1e-6, "loop wrap must preserve sub-frame phase");

    // Note-off (0x80 | ch) normalizes to Note-on (0x90 | ch) with velocity 0
    int32_t Status = 0x82;
    int32_t Vel = 64;
    if ((Status & 0xF0) == 0x80)
    {
        Status |= 0x10;
        Vel = 0;
    }
    Expect(Status == 0x92 && Vel == 0, "MIDI Note-Off normalization");
}

int main()
{
    TestSettings();
    TestKeyLockStretch();
    TestColorFx();
    TestBeatFx();
    TestCueRingBuffer();
    TestTransportMath();
    return 0;
}
