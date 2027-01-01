// Expanded Sound Color FX (per-deck) and beat-synced Beat FX unit (Deck 1 / Deck 2 / Master).
// Portable C++17 header: compiles both inside IslandCore (UE 5.9) and standalone in tests/check.py.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace BoothFxRack
{
    static constexpr float Pi = 3.14159265358979323846f;

    inline float ClampF(float V, float Lo, float Hi)
    {
        return V < Lo ? Lo : (V > Hi ? Hi : V);
    }

    inline float LerpF(float A, float B, float T)
    {
        return A + (B - A) * T;
    }

    enum class EColorFxMode : int32_t
    {
        ClassicFilter = 0, // Stock FBoothSweep (LPF/HPF)
        AcidFilter = 1, // Resonant 4-pole ladder filter with drive
        DubEcho = 2, // Tempo-synced feedback echo with filter coloration
        Noise = 3, // Band-passed white noise sweep
        Crush = 4, // Bitcrush + sample-rate reduction
        Gate = 5, // Rhythmic / choppy gate
        SpaceReverb = 6, // Lush shimmer reverb sweep
        Count = 7
    };

    inline const char* ColorFxName(int32_t Mode)
    {
        switch (static_cast<EColorFxMode>(Mode))
        {
        case EColorFxMode::ClassicFilter:
            return "FILTER";
        case EColorFxMode::AcidFilter:
            return "ACID";
        case EColorFxMode::DubEcho:
            return "DUB ECHO";
        case EColorFxMode::Noise:
            return "NOISE";
        case EColorFxMode::Crush:
            return "CRUSH";
        case EColorFxMode::Gate:
            return "GATE";
        case EColorFxMode::SpaceReverb:
            return "SPACE";
        default:
            return "FILTER";
        }
    }

    enum class EBeatFxType : int32_t
    {
        Echo = 0,
        Delay = 1,
        Reverb = 2,
        Flanger = 3,
        Phaser = 4,
        SlipRoll = 5,
        Trans = 6,
        VinylBrake = 7,
        Count = 8
    };

    inline const char* BeatFxName(int32_t Type)
    {
        switch (static_cast<EBeatFxType>(Type))
        {
        case EBeatFxType::Echo:
            return "ECHO";
        case EBeatFxType::Delay:
            return "DELAY";
        case EBeatFxType::Reverb:
            return "REVERB";
        case EBeatFxType::Flanger:
            return "FLANGER";
        case EBeatFxType::Phaser:
            return "PHASER";
        case EBeatFxType::SlipRoll:
            return "SLIP ROLL";
        case EBeatFxType::Trans:
            return "TRANS";
        case EBeatFxType::VinylBrake:
            return "VINYL BRAKE";
        default:
            return "ECHO";
        }
    }

    static constexpr float BeatDivisions[] = {0.125f, 0.25f, 0.5f, 0.75f, 1.0f, 2.0f, 4.0f, 8.0f};
    static constexpr int32_t NumBeatDivisions = 8;

    inline const char* BeatDivisionLabel(int32_t Idx)
    {
        static const char* Labels[NumBeatDivisions] = {"1/8", "1/4", "1/2", "3/4", "1", "2", "4", "8"};
        return Labels[Idx < 0 ? 0 : (Idx >= NumBeatDivisions ? NumBeatDivisions - 1 : Idx)];
    }

    /** Per-deck expanded Sound Color FX processor (modes 1..6; mode 0 uses stock FBoothSweep). */
    struct FBoothColorFx
    {
        static constexpr int32_t DelayMax = 48000; // 1 second max at 48 kHz
        float Rate = 48000.f;
        float Smoothed = 0.f;
        float Wet = 0.f;
        bool bInit = false;

        // Acid 4-pole ladder filter state
        float Ladder[2][4] = {};

        // Dub Echo & Space Reverb delay buffers
        std::vector<float> EchoL, EchoR;
        int32_t EchoWrite = 0;
        float EchoLp[2] = {};
        float EchoHp[2] = {};

        // Noise generator + bandpass state
        uint32_t Seed = 0x51A7F31Du;
        float NoiseBp[2][2] = {};

        // Bitcrush / sample-rate reducer state
        float CrushHold[2] = {};
        float CrushPhase = 0.f;

        // Gate LFO phase
        float GatePhase = 0.f;

        // Compact 4-comb Space reverb state
        std::vector<float> Comb[4];
        int32_t CombAt[4] = {};
        float CombLp[4] = {};

        void Init(float InRate)
        {
            Rate = InRate > 8000.f ? InRate : 48000.f;
            const int32_t BufSize = std::max(DelayMax, static_cast<int32_t>(Rate * 1.1f));
            EchoL.assign(BufSize, 0.f);
            EchoR.assign(BufSize, 0.f);
            EchoWrite = 0;
            const int32_t CombLens[4] = {
                static_cast<int32_t>(Rate * 0.0297f),
                static_cast<int32_t>(Rate * 0.0371f),
                static_cast<int32_t>(Rate * 0.0411f),
                static_cast<int32_t>(Rate * 0.0437f),
            };
            for (int32_t I = 0; I < 4; ++I)
            {
                Comb[I].assign(std::max(64, CombLens[I]), 0.f);
                CombAt[I] = 0;
                CombLp[I] = 0.f;
            }
            Reset();
            bInit = true;
        }

        void Reset()
        {
            Smoothed = 0.f;
            Wet = 0.f;
            std::memset(Ladder, 0, sizeof(Ladder));
            std::memset(EchoLp, 0, sizeof(EchoLp));
            std::memset(EchoHp, 0, sizeof(EchoHp));
            std::memset(NoiseBp, 0, sizeof(NoiseBp));
            std::memset(CrushHold, 0, sizeof(CrushHold));
            CrushPhase = 0.f;
            GatePhase = 0.f;
            std::fill(EchoL.begin(), EchoL.end(), 0.f);
            std::fill(EchoR.begin(), EchoR.end(), 0.f);
            for (int32_t I = 0; I < 4; ++I)
            {
                std::fill(Comb[I].begin(), Comb[I].end(), 0.f);
                CombAt[I] = 0;
                CombLp[I] = 0.f;
            }
        }

        inline float NextNoise()
        {
            Seed ^= Seed << 13;
            Seed ^= Seed >> 17;
            Seed ^= Seed << 5;
            return static_cast<float>(static_cast<int32_t>(Seed)) * (1.f / 2147483648.f);
        }

        // Process one stereo sample. Mode == 0 (ClassicFilter) is a no-op here (handled by stock FBoothSweep).
        void Process(int32_t Mode, float Goal, float Bpm, float& L, float& R, float Resonance = 0.35f)
        {
            if (Mode <= 0 || Mode >= static_cast<int32_t>(EColorFxMode::Count))
                return;
            if (!bInit)
                Init(Rate);

            Resonance = ClampF(Resonance, 0.f, 1.f);

            Smoothed += (Goal - Smoothed) * 0.0025f;
            const float Amt = std::abs(Smoothed);
            const bool bActive = std::abs(Goal) > 0.002f || Amt > 0.004f;
            Wet += ((bActive ? 1.f : 0.f) - Wet) * 0.004f;
            if (!bActive && Wet < 0.0005f)
                return;

            const float SafeBpm = ClampF(Bpm > 20.f ? Bpm : 124.f, 40.f, 240.f);
            const float In[2] = {L, R};
            float Out[2] = {L, R};

            switch (static_cast<EColorFxMode>(Mode))
            {
            case EColorFxMode::AcidFilter:
            {
                // 4-pole resonant Moog-style ladder: negative = resonant LPF, positive = resonant HPF
                const bool bHigh = Smoothed > 0.f;
                const float Hz = bHigh ? (60.f * std::pow(120.f, Amt)) : (18000.f * std::pow(90.f / 18000.f, Amt));
                const float Fc = ClampF(Hz / Rate, 0.001f, 0.42f);
                const float F = Fc * 1.16f;
                const float Res = ClampF(0.6f + 2.9f * Resonance + 0.35f * Amt, 0.f, 3.85f);
                for (int32_t C = 0; C < 2; ++C)
                {
                    float* S = Ladder[C];
                    const float Drive = std::tanh(In[C] * (1.f + 1.4f * Amt) - Res * S[3]);
                    S[0] += F * (Drive - S[0]);
                    S[1] += F * (S[0] - S[1]);
                    S[2] += F * (S[1] - S[2]);
                    S[3] += F * (S[2] - S[3]);
                    const float Filtered = bHigh ? (In[C] - S[3]) : S[3];
                    Out[C] = LerpF(In[C], Filtered, Wet);
                }
                break;
            }
            case EColorFxMode::DubEcho:
            {
                const int32_t BufN = static_cast<int32_t>(EchoL.size());
                const float BeatSec = 60.f / SafeBpm;
                const float DelaySec = Smoothed >= 0.f ? BeatSec * 0.75f : BeatSec * 0.5f;
                const int32_t DelaySamp = ClampF(DelaySec * Rate, 64.f, static_cast<float>(BufN - 2));
                const int32_t ReadIdx = (EchoWrite - DelaySamp + BufN) % BufN;
                const float TapL = EchoL[ReadIdx];
                const float TapR = EchoR[ReadIdx];
                const float Fb = ClampF(0.25f + 0.62f * Amt, 0.f, 0.88f);
                const float LpCut = Smoothed >= 0.f ? 0.35f : 0.14f;
                for (int32_t C = 0; C < 2; ++C)
                {
                    const float Tap = C == 0 ? TapL : TapR;
                    EchoLp[C] += (Tap - EchoLp[C]) * LpCut;
                    EchoHp[C] += (EchoLp[C] - EchoHp[C]) * 0.03f;
                    const float Colored = Smoothed >= 0.f ? (EchoLp[C] - EchoHp[C]) : EchoLp[C];
                    (C == 0 ? EchoL : EchoR)[EchoWrite] = std::tanh(In[C] + Colored * Fb);
                    Out[C] = In[C] + Colored * (Amt * 0.85f * Wet);
                }
                EchoWrite = (EchoWrite + 1) % BufN;
                break;
            }
            case EColorFxMode::Noise:
            {
                // Resonant band-passed white noise sweep
                const float CenterHz = 220.f * std::pow(32.f, ClampF((Smoothed + 1.f) * 0.5f, 0.f, 1.f));
                const float F = 2.f * std::sin(Pi * ClampF(CenterHz / Rate, 0.002f, 0.40f));
                const float Q = ClampF(0.55f - 0.43f * Resonance, 0.08f, 0.65f);
                const float Level = Amt * 0.38f * Wet;
                for (int32_t C = 0; C < 2; ++C)
                {
                    const float N = NextNoise();
                    float& Lp = NoiseBp[C][0];
                    float& Bp = NoiseBp[C][1];
                    const float Hp = N - Lp - Q * Bp;
                    Bp += F * Hp;
                    Lp += F * Bp;
                    Out[C] = In[C] + Bp * Level;
                }
                break;
            }
            case EColorFxMode::Crush:
            {
                // Sample rate decimation + bit depth reduction
                const float Step = 1.f + Amt * Amt * 24.f;
                const float Bits = LerpF(16.f, 3.5f, Amt);
                const float Levels = std::pow(2.f, Bits);
                CrushPhase += 1.f;
                if (CrushPhase >= Step)
                {
                    CrushPhase -= Step;
                    for (int32_t C = 0; C < 2; ++C)
                        CrushHold[C] = std::round(In[C] * Levels) / Levels;
                }
                for (int32_t C = 0; C < 2; ++C)
                    Out[C] = LerpF(In[C], CrushHold[C], Amt * Wet);
                break;
            }
            case EColorFxMode::Gate:
            {
                // Beat-synced rhythmic gate: rate increases with knob magnitude
                const float BeatsPerSec = SafeBpm / 60.f;
                const float Mult = Smoothed >= 0.f ? 4.f : 2.f;
                GatePhase += (BeatsPerSec * Mult) / Rate;
                if (GatePhase >= 1.f)
                    GatePhase -= 1.f;
                const float Duty = ClampF(1.f - 0.72f * Amt, 0.15f, 1.f);
                const float GateEnv = GatePhase < Duty ? 1.f : (1.f - Amt * 0.92f);
                for (int32_t C = 0; C < 2; ++C)
                    Out[C] = LerpF(In[C], In[C] * GateEnv, Wet);
                break;
            }
            case EColorFxMode::SpaceReverb:
            {
                const float Mono = (In[0] + In[1]) * 0.5f;
                const float Fb = ClampF(0.45f + 0.45f * Amt, 0.f, 0.92f);
                const float Damp = Smoothed >= 0.f ? 0.25f : 0.65f;
                float RevL = 0.f, RevR = 0.f;
                for (int32_t I = 0; I < 4; ++I)
                {
                    auto& Buf = Comb[I];
                    const int32_t N = static_cast<int32_t>(Buf.size());
                    const float Tap = Buf[CombAt[I]];
                    CombLp[I] = Tap * (1.f - Damp) + CombLp[I] * Damp;
                    Buf[CombAt[I]] = Mono + CombLp[I] * Fb;
                    CombAt[I] = (CombAt[I] + 1) % N;
                    if (I & 1)
                        RevR += Tap * 0.45f;
                    else
                        RevL += Tap * 0.45f;
                }
                const float Mix = Amt * 0.75f * Wet;
                Out[0] = In[0] * (1.f - Mix * 0.35f) + RevL * Mix;
                Out[1] = In[1] * (1.f - Mix * 0.35f) + RevR * Mix;
                break;
            }
            default:
                break;
            }

            L = Out[0];
            R = Out[1];
        }
    };

    /** Beat-synced Beat FX unit (assignable to Deck 1, Deck 2, or Master). */
    struct FBoothBeatFx
    {
        float Rate = 48000.f;
        bool bInit = false;
        bool bWasOn = false;
        float Wet = 0.f;

        // Main stereo delay / slip-roll / brake buffer (up to 4 seconds)
        std::vector<float> BufL, BufR;
        int32_t WriteAt = 0;

        // Isolated Slip Roll capture buffer (preallocated in Init/Prepare, zero allocs in Process)
        std::vector<float> RollBufL, RollBufR;
        int32_t LastType = -1;

        // Echo/Delay filter state
        float Lp[2] = {};

        // Reverb combs
        std::vector<float> Comb[4];
        int32_t CombAt[4] = {};
        float CombLp[4] = {};

        // LFO phase (Flanger, Phaser, Trans)
        float LfoPhase = 0.f;

        // 4-stage Phaser allpass state
        float Ap[2][4] = {};

        // Slip Roll capture state
        int32_t RollStart = 0;
        int32_t RollLen = 0;
        int32_t RollPos = 0;

        // Vinyl Brake deceleration state
        double BrakeRead = 0.0;
        float BrakeSpeed = 1.0f;

        void Init(float InRate)
        {
            Rate = InRate > 8000.f ? InRate : 48000.f;
            const int32_t MaxSamples = static_cast<int32_t>(Rate * 4.2f);
            BufL.assign(MaxSamples, 0.f);
            BufR.assign(MaxSamples, 0.f);
            RollBufL.assign(MaxSamples, 0.f);
            RollBufR.assign(MaxSamples, 0.f);
            WriteAt = 0;
            const int32_t CombLens[4] = {
                static_cast<int32_t>(Rate * 0.0313f),
                static_cast<int32_t>(Rate * 0.0389f),
                static_cast<int32_t>(Rate * 0.0439f),
                static_cast<int32_t>(Rate * 0.0503f),
            };
            for (int32_t I = 0; I < 4; ++I)
            {
                Comb[I].assign(std::max(64, CombLens[I]), 0.f);
                CombAt[I] = 0;
                CombLp[I] = 0.f;
            }
            Reset();
            bInit = true;
        }

        void Prepare(float InRate) { Init(InRate); }

        void Reset()
        {
            Wet = 0.f;
            bWasOn = false;
            LastType = -1;
            std::memset(Lp, 0, sizeof(Lp));
            std::memset(Ap, 0, sizeof(Ap));
            LfoPhase = 0.f;
            RollStart = RollLen = RollPos = 0;
            BrakeRead = 0.0;
            BrakeSpeed = 1.0f;
            std::fill(BufL.begin(), BufL.end(), 0.f);
            std::fill(BufR.begin(), BufR.end(), 0.f);
            std::fill(RollBufL.begin(), RollBufL.end(), 0.f);
            std::fill(RollBufR.begin(), RollBufR.end(), 0.f);
            for (int32_t I = 0; I < 4; ++I)
            {
                std::fill(Comb[I].begin(), Comb[I].end(), 0.f);
                CombAt[I] = 0;
                CombLp[I] = 0.f;
            }
        }

        /** Minimal bypassed history warm-up (2 writes + ring wrap) so first Slip Roll / Echo / Brake hits live audio. */
        inline void RecordHistory(float InL, float InR)
        {
            const int32_t BufN = static_cast<int32_t>(BufL.size());
            if (BufN <= 0)
                return;
            bWasOn = false;
            BufL[WriteAt] = InL;
            BufR[WriteAt] = InR;
            if (++WriteAt >= BufN)
                WriteAt = 0;
        }

        void Process(int32_t Type, bool bOn, float Depth, float BeatsPerSec, float DivisionBeats, float& L, float& R)
        {
            if (!bInit)
                Init(Rate);

            const float GoalWet = bOn ? ClampF(Depth, 0.f, 1.f) : 0.f;
            Wet += (GoalWet - Wet) * 0.003f;

            const int32_t BufN = static_cast<int32_t>(BufL.size());
            const float SafeBps = ClampF(BeatsPerSec > 0.5f ? BeatsPerSec : 2.0667f, 0.5f, 4.5f);
            const float DivBeats = ClampF(DivisionBeats > 0.05f ? DivisionBeats : 1.0f, 0.125f, 8.0f);
            const float DivSec = DivBeats / SafeBps;
            const int32_t DivSamples =
                static_cast<int32_t>(ClampF(DivSec * Rate, 64.f, static_cast<float>(BufN - 4)));

            // Detect rising edge of bOn for stateful capture FX (Slip Roll, Vinyl Brake)
            const bool bRisingEdge = bOn && !bWasOn;
            const bool bEnteredSlipRoll =
                bOn && static_cast<EBeatFxType>(Type) == EBeatFxType::SlipRoll && (!bWasOn || LastType != Type);
            if (bRisingEdge)
            {
                BrakeRead = static_cast<double>(WriteAt);
                BrakeSpeed = 1.0f;
            }
            if (bEnteredSlipRoll)
            {
                const int32_t RollCap = static_cast<int32_t>(RollBufL.size());
                RollLen = std::max(64, std::min(DivSamples, std::min(BufN, RollCap)));
                RollStart = (WriteAt - RollLen + BufN) % BufN;
                RollPos = 0;
                for (int32_t I = 0; I < RollLen; ++I)
                {
                    const int32_t Src = (RollStart + I) % BufN;
                    RollBufL[I] = BufL[Src];
                    RollBufR[I] = BufR[Src];
                }
            }
            bWasOn = bOn;
            LastType = Type;

            // Always keep the history buffer warm for Slip Roll / Vinyl Brake / Flanger
            const float InL = L, InR = R;
            const int32_t CurWrite = WriteAt;

            if (!bOn && Wet < 0.0005f)
            {
                BufL[CurWrite] = InL;
                BufR[CurWrite] = InR;
                WriteAt = (WriteAt + 1) % BufN;
                return;
            }

            float OutL = InL, OutR = InR;

            switch (static_cast<EBeatFxType>(Type))
            {
            case EBeatFxType::Echo:
            {
                const int32_t ReadIdx = (CurWrite - DivSamples + BufN) % BufN;
                const float TapL = BufL[ReadIdx];
                const float TapR = BufR[ReadIdx];
                Lp[0] += (TapL - Lp[0]) * 0.28f;
                Lp[1] += (TapR - Lp[1]) * 0.28f;
                const float Fb = bOn ? ClampF(0.35f + 0.45f * Depth, 0.f, 0.85f) : 0.35f;
                BufL[CurWrite] = std::tanh((bOn ? InL : 0.f) + Lp[0] * Fb);
                BufR[CurWrite] = std::tanh((bOn ? InR : 0.f) + Lp[1] * Fb);
                OutL = InL + Lp[0] * Wet;
                OutR = InR + Lp[1] * Wet;
                break;
            }
            case EBeatFxType::Delay:
            {
                // Stereo ping-pong beat delay
                const int32_t ReadL = (CurWrite - DivSamples + BufN) % BufN;
                const int32_t ReadR = (CurWrite - std::max(64, DivSamples / 2) + BufN) % BufN;
                const float TapL = BufL[ReadL];
                const float TapR = BufR[ReadR];
                const float Fb = bOn ? ClampF(0.25f + 0.42f * Depth, 0.f, 0.78f) : 0.25f;
                BufL[CurWrite] = std::tanh((bOn ? InL : 0.f) + TapR * Fb);
                BufR[CurWrite] = std::tanh((bOn ? InR : 0.f) + TapL * Fb);
                OutL = InL + TapL * Wet * 0.85f;
                OutR = InR + TapR * Wet * 0.85f;
                break;
            }
            case EBeatFxType::Reverb:
            {
                BufL[CurWrite] = InL;
                BufR[CurWrite] = InR;
                const float Mono = (InL + InR) * 0.5f;
                const float Fb = ClampF(0.55f + 0.38f * Depth, 0.f, 0.94f);
                float RevL = 0.f, RevR = 0.f;
                for (int32_t I = 0; I < 4; ++I)
                {
                    auto& Buf = Comb[I];
                    const int32_t N = static_cast<int32_t>(Buf.size());
                    const float Tap = Buf[CombAt[I]];
                    CombLp[I] = Tap * 0.65f + CombLp[I] * 0.35f;
                    Buf[CombAt[I]] = (bOn ? Mono : 0.f) + CombLp[I] * Fb;
                    CombAt[I] = (CombAt[I] + 1) % N;
                    if (I & 1)
                        RevR += Tap * 0.45f;
                    else
                        RevL += Tap * 0.45f;
                }
                OutL = LerpF(InL, InL * 0.65f + RevL, Wet);
                OutR = LerpF(InR, InR * 0.65f + RevR, Wet);
                break;
            }
            case EBeatFxType::Flanger:
            {
                LfoPhase += 1.f / (DivSec * Rate);
                if (LfoPhase >= 1.f)
                    LfoPhase -= 1.f;
                const float Mod = 0.5f + 0.5f * std::sin(2.f * Pi * LfoPhase);
                const float DelaySamp = (0.0006f + Mod * 0.0075f) * Rate;
                const int32_t D0 = static_cast<int32_t>(DelaySamp);
                const float Frac = DelaySamp - static_cast<float>(D0);
                const int32_t I0 = (CurWrite - D0 + BufN) % BufN;
                const int32_t I1 = (CurWrite - D0 - 1 + BufN) % BufN;
                const float TapL = LerpF(BufL[I0], BufL[I1], Frac);
                const float TapR = LerpF(BufR[I0], BufR[I1], Frac);
                BufL[CurWrite] = std::tanh(InL + TapL * 0.55f);
                BufR[CurWrite] = std::tanh(InR + TapR * 0.55f);
                OutL = LerpF(InL, (InL + TapL) * 0.72f, Wet);
                OutR = LerpF(InR, (InR + TapR) * 0.72f, Wet);
                break;
            }
            case EBeatFxType::Phaser:
            {
                BufL[CurWrite] = InL;
                BufR[CurWrite] = InR;
                LfoPhase += 1.f / (DivSec * Rate);
                if (LfoPhase >= 1.f)
                    LfoPhase -= 1.f;
                const float Mod = 0.5f + 0.5f * std::sin(2.f * Pi * LfoPhase);
                const float Hz = 240.f + Mod * 2400.f;
                const float T = std::tan(Pi * ClampF(Hz / Rate, 0.002f, 0.40f));
                const float A = (T - 1.f) / (T + 1.f);
                float X[2] = {InL, InR};
                for (int32_t C = 0; C < 2; ++C)
                {
                    float Y = X[C];
                    for (int32_t S = 0; S < 4; ++S)
                    {
                        const float OutAp = A * Y + Ap[C][S];
                        Ap[C][S] = Y - A * OutAp;
                        Y = OutAp;
                    }
                    X[C] = LerpF(X[C], (X[C] + Y) * 0.6f, Wet);
                }
                OutL = X[0];
                OutR = X[1];
                break;
            }
            case EBeatFxType::SlipRoll:
            {
                BufL[CurWrite] = InL;
                BufR[CurWrite] = InR;
                const int32_t RollCap = static_cast<int32_t>(RollBufL.size());
                const int32_t Len = std::max(64, std::min(RollLen, RollCap));
                const int32_t Idx = RollPos < Len ? RollPos : 0;
                RollPos = (Idx + 1) % Len;
                OutL = LerpF(InL, RollBufL[Idx], Wet);
                OutR = LerpF(InR, RollBufR[Idx], Wet);
                break;
            }
            case EBeatFxType::Trans:
            {
                BufL[CurWrite] = InL;
                BufR[CurWrite] = InR;
                LfoPhase += (SafeBps / DivBeats) / Rate;
                if (LfoPhase >= 1.f)
                    LfoPhase -= 1.f;
                const float Gate = LfoPhase < 0.5f ? 1.f : 0.05f;
                OutL = LerpF(InL, InL * Gate, Wet);
                OutR = LerpF(InR, InR * Gate, Wet);
                break;
            }
            case EBeatFxType::VinylBrake:
            {
                BufL[CurWrite] = InL;
                BufR[CurWrite] = InR;
                const float Decel = 1.f / std::max(0.08f, DivSec * Rate);
                BrakeSpeed = std::max(0.f, BrakeSpeed - Decel);
                BrakeRead += static_cast<double>(BrakeSpeed);
                while (BrakeRead >= static_cast<double>(BufN))
                    BrakeRead -= static_cast<double>(BufN);
                while (BrakeRead < 0.0)
                    BrakeRead += static_cast<double>(BufN);
                const int32_t I0 = static_cast<int32_t>(BrakeRead) % BufN;
                const int32_t I1 = (I0 + 1) % BufN;
                const float Frac = static_cast<float>(BrakeRead - std::floor(BrakeRead));
                const float BrakeL = LerpF(BufL[I0], BufL[I1], Frac) * ClampF(BrakeSpeed * 4.f, 0.f, 1.f);
                const float BrakeR = LerpF(BufR[I0], BufR[I1], Frac) * ClampF(BrakeSpeed * 4.f, 0.f, 1.f);
                OutL = LerpF(InL, BrakeL, Wet);
                OutR = LerpF(InR, BrakeR, Wet);
                break;
            }
            default:
                BufL[CurWrite] = InL;
                BufR[CurWrite] = InR;
                break;
            }

            WriteAt = (WriteAt + 1) % BufN;
            L = OutL;
            R = OutR;
        }
    };
}
