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

    // ---- Pioneer RMX-1000 Multi-FX DSP Engine (Scene FX, 3-Band Isolator FX, X-Pad Drum Roll, Release FX Lever)
    enum class ERmxSceneMode : int32_t
    {
        BpfEcho = 0,
        Noise = 1,
        SpiralUp = 2,
        ReverbUp = 3,
        CrushEcho = 4,
        SpiralDown = 5,
        ReverbDown = 6,
        HpfLpfEcho = 7,
        Count = 8
    };

    inline const char* RmxSceneModeName(int32_t Mode)
    {
        switch (static_cast<ERmxSceneMode>(Mode))
        {
        case ERmxSceneMode::Noise: return "NOISE";
        case ERmxSceneMode::SpiralUp: return "SPIRAL UP";
        case ERmxSceneMode::ReverbUp: return "REVERB UP";
        case ERmxSceneMode::CrushEcho: return "CRUSH ECHO";
        case ERmxSceneMode::SpiralDown: return "SPIRAL DN";
        case ERmxSceneMode::ReverbDown: return "REVERB DN";
        case ERmxSceneMode::HpfLpfEcho: return "HPF/LPF ECHO";
        case ERmxSceneMode::BpfEcho:
        default: return "BPF ECHO";
        }
    }

    enum class ERmxIsoMode : int32_t
    {
        Cut = 0,
        Add = 1,
        Trans = 2,
        Roll = 3,
        Count = 4
    };

    inline const char* RmxIsoModeName(int32_t Mode)
    {
        switch (static_cast<ERmxIsoMode>(Mode))
        {
        case ERmxIsoMode::Add: return "ADD";
        case ERmxIsoMode::Trans: return "TRANS";
        case ERmxIsoMode::Roll: return "ROLL";
        case ERmxIsoMode::Cut:
        default: return "CUT";
        }
    }

    enum class ERmxXPadVoice : int32_t
    {
        Kick = 0,
        Snare = 1,
        Clap = 2,
        HiHat = 3,
        Count = 4
    };

    inline const char* RmxXPadVoiceName(int32_t Voice)
    {
        switch (static_cast<ERmxXPadVoice>(Voice))
        {
        case ERmxXPadVoice::Snare: return "SNARE";
        case ERmxXPadVoice::Clap: return "CLAP";
        case ERmxXPadVoice::HiHat: return "HI-HAT";
        case ERmxXPadVoice::Kick:
        default: return "KICK";
        }
    }

    enum class ERmxReleaseMode : int32_t
    {
        VinylBrake = 0,
        Echo = 1,
        Backspin = 2,
        Count = 3
    };

    inline const char* RmxReleaseModeName(int32_t Mode)
    {
        switch (static_cast<ERmxReleaseMode>(Mode))
        {
        case ERmxReleaseMode::Echo: return "ECHO";
        case ERmxReleaseMode::Backspin: return "BACKSPIN";
        case ERmxReleaseMode::VinylBrake:
        default: return "VINYL BRAKE";
        }
    }

    struct FRmxParams
    {
        int32_t SceneMode = 0; // 0..7 ERmxSceneMode
        float SceneDepth = 0.f; // 0..1 central rotary knob (0 = bypass)
        float SceneSub = 0.5f; // 0..1 sub-parameter (time/resonance/filter polarity)

        int32_t IsoMode = 0; // 0..3 ERmxIsoMode
        float IsoLow = 0.5f; // 0..1 (0.5 = unity/bypass)
        float IsoMid = 0.5f; // 0..1 (0.5 = unity/bypass)
        float IsoHigh = 0.5f; // 0..1 (0.5 = unity/bypass)

        bool bXPadOn = false;
        int32_t XPadVoice = 0; // 0..3 Kick/Snare/Clap/HiHat
        float XPadPos = 0.5f; // 0..1 horizontal touch bar -> division (1, 1/2, 1/4, 1/8)
        float XPadPitch = 0.f; // -12..+12 semitones real-time pitch glide

        bool bReleaseHeld = false;
        int32_t ReleaseMode = 0; // 0: VinylBrake, 1: Echo, 2: Backspin

        bool IsAnyActive() const
        {
            return SceneDepth > 0.005f || std::abs(IsoLow - 0.5f) > 0.01f || std::abs(IsoMid - 0.5f) > 0.01f ||
                   std::abs(IsoHigh - 0.5f) > 0.01f || bXPadOn || bReleaseHeld;
        }
    };

    /** Full Pioneer RMX-1000 DSP engine. Preallocates all buffers in Prepare(); strictly zero heap allocs in Process(). */
    struct FBoothRmx1000
    {
        float Rate = 48000.f;
        bool bInit = false;

        // Live history ring (4.2 s) kept warm while bypassed in Manual Mix for Vinyl Brake / Backspin / Echo
        std::vector<float> HistL, HistR;
        int32_t HistWrite = 0;

        // Scene FX delay / spiral / echo ring (2.2 s) + 4 reverb combs
        std::vector<float> SceneBufL, SceneBufR;
        int32_t SceneWrite = 0;
        double SpiralReadA = 0.0;
        double SpiralReadB = 0.0;
        float SpiralPhase = 0.f;
        float SceneSvfIc1[2] = {};
        float SceneSvfIc2[2] = {};
        float CrushHoldL = 0.f, CrushHoldR = 0.f;
        float CrushPhase = 0.f;
        uint32_t RngState = 0x51a7c3d9u;
        float SceneWet = 0.f;
        std::vector<float> Comb[4];
        int32_t CombAt[4] = {};
        float CombLp[4] = {};

        // 3-Band Isolator crossover + per-band roll buffers (0.55 s each)
        float IsoLoLp[2] = {};
        float IsoHiLp[2] = {};
        float IsoTransPhase = 0.f;
        std::vector<float> IsoRollL[3], IsoRollR[3];
        int32_t IsoRollWrite[3] = {};
        int32_t IsoRollPos[3] = {};
        int32_t IsoRollLen[3] = {};
        bool bIsoRollLatched[3] = {};

        // X-Pad beat-synced drum voices (Kick, Snare, Clap, HiHat) pre-rendered in Prepare()
        static constexpr int32_t DrumSamples = 14400; // 0.30 s at 48 kHz
        std::vector<float> DrumWave[4];
        bool bXPadClocked = false;
        double XPadLastBeat = 0.0;
        float XPadVoicePos = 0.f;
        float XPadVoiceEnv = 0.f;
        float XPadStepNow = 1.f;
        int32_t XPadActiveVoice = 0;

        // Release FX lever state (Vinyl Brake, Echo, Backspin)
        bool bWasReleaseHeld = false;
        bool bResetRequested = false;
        double ReleaseRead = 0.0;
        float ReleaseSpeed = 1.f;
        float ReleaseEnv = 0.f;
        float ReleaseEchoL = 0.f, ReleaseEchoR = 0.f;
        int32_t ReleaseTailRemain = 0;

        static inline float Sanitize(float X)
        {
            return std::isfinite(X) ? ClampF(X, -2.f, 2.f) : 0.f;
        }

        void Prepare(float InRate)
        {
            Rate = InRate > 8000.f ? InRate : 48000.f;
            const int32_t HistN = static_cast<int32_t>(Rate * 4.2f);
            HistL.assign(HistN, 0.f);
            HistR.assign(HistN, 0.f);

            const int32_t SceneN = static_cast<int32_t>(Rate * 2.2f);
            SceneBufL.assign(SceneN, 0.f);
            SceneBufR.assign(SceneN, 0.f);

            const int32_t CombLens[4] = {
                static_cast<int32_t>(Rate * 0.0297f),
                static_cast<int32_t>(Rate * 0.0371f),
                static_cast<int32_t>(Rate * 0.0411f),
                static_cast<int32_t>(Rate * 0.0487f),
            };
            for (int32_t I = 0; I < 4; ++I)
                Comb[I].assign(std::max(64, CombLens[I]), 0.f);

            const int32_t IsoN = std::max(256, static_cast<int32_t>(Rate * 0.55f));
            for (int32_t B = 0; B < 3; ++B)
            {
                IsoRollL[B].assign(IsoN, 0.f);
                IsoRollR[B].assign(IsoN, 0.f);
            }

            RenderDrumVoices();
            Reset();
            bInit = true;
        }

        void Init(float InRate) { Prepare(InRate); }

        void RenderDrumVoices()
        {
            const int32_t N = std::max(1024, static_cast<int32_t>(Rate * 0.28f));
            uint32_t Seed = 0x19e3779bu;
            auto NextNoise = [&]() -> float {
                Seed ^= Seed << 13;
                Seed ^= Seed >> 17;
                Seed ^= Seed << 5;
                return static_cast<float>(static_cast<int32_t>(Seed)) * (1.f / 2147483648.f);
            };
            for (int32_t V = 0; V < 4; ++V)
                DrumWave[V].assign(N, 0.f);

            double KickPhase = 0.0;
            float HpPrev = 0.f, HpOut = 0.f;
            for (int32_t I = 0; I < N; ++I)
            {
                const double T = static_cast<double>(I) / static_cast<double>(Rate);
                const float White = NextNoise();

                // 0: Punchy club Kick
                const double KickHz = 50.0 + 115.0 * std::exp(-T / 0.014);
                KickPhase += 2.0 * static_cast<double>(Pi) * KickHz / static_cast<double>(Rate);
                const float KickEnv = static_cast<float>(std::exp(-T / 0.065) * (1.0 - std::exp(-T / 0.0005)));
                DrumWave[0][I] = std::tanh(1.5f * static_cast<float>(std::sin(KickPhase)) * KickEnv) * 0.72f;

                // 1: Snare (body + crisp wire noise)
                const float SnareBody = static_cast<float>(std::sin(2.0 * Pi * 188.0 * T) * std::exp(-T / 0.032));
                const float SnareWire = White * static_cast<float>(std::exp(-T / 0.055));
                DrumWave[1][I] = std::tanh((SnareBody * 0.65f + SnareWire * 0.55f) * 1.2f) * 0.65f;

                // 2: Multi-burst Hand Clap (3 micro-transients at 0, 11ms, 22ms + tail)
                float ClapBurst = 0.f;
                for (double Off : {0.0, 0.011, 0.022})
                    if (T >= Off)
                        ClapBurst += static_cast<float>(std::exp(-(T - Off) / 0.009));
                const float ClapTail = T >= 0.022 ? static_cast<float>(std::exp(-(T - 0.022) / 0.055)) : 0.f;
                DrumWave[2][I] = std::tanh(White * (ClapBurst * 0.35f + ClapTail * 0.45f)) * 0.62f;

                // 3: Crisp closed/tight Hi-Hat (high-passed metallic noise)
                HpOut = 0.85f * (HpOut + White - HpPrev);
                HpPrev = White;
                const float HatEnv = static_cast<float>(std::exp(-T / 0.026));
                DrumWave[3][I] = std::tanh(HpOut * HatEnv * 1.4f) * 0.52f;
            }
        }

        void ClearSceneAndTails()
        {
            SceneWet = 0.f;
            std::memset(SceneSvfIc1, 0, sizeof(SceneSvfIc1));
            std::memset(SceneSvfIc2, 0, sizeof(SceneSvfIc2));
            CrushHoldL = CrushHoldR = CrushPhase = 0.f;
            SpiralReadA = SpiralReadB = 0.0;
            SpiralPhase = 0.f;
            std::fill(SceneBufL.begin(), SceneBufL.end(), 0.f);
            std::fill(SceneBufR.begin(), SceneBufR.end(), 0.f);
            for (int32_t I = 0; I < 4; ++I)
            {
                std::fill(Comb[I].begin(), Comb[I].end(), 0.f);
                CombAt[I] = 0;
                CombLp[I] = 0.f;
            }
            for (int32_t B = 0; B < 3; ++B)
            {
                bIsoRollLatched[B] = false;
                IsoRollPos[B] = 0;
                IsoRollLen[B] = 0;
            }
            bXPadClocked = false;
            XPadVoiceEnv = 0.f;
            ReleaseEchoL = ReleaseEchoR = 0.f;
            ReleaseTailRemain = 0;
        }

        void Reset()
        {
            HistWrite = 0;
            SceneWrite = 0;
            std::fill(HistL.begin(), HistL.end(), 0.f);
            std::fill(HistR.begin(), HistR.end(), 0.f);
            std::memset(IsoLoLp, 0, sizeof(IsoLoLp));
            std::memset(IsoHiLp, 0, sizeof(IsoHiLp));
            IsoTransPhase = 0.f;
            for (int32_t B = 0; B < 3; ++B)
            {
                std::fill(IsoRollL[B].begin(), IsoRollL[B].end(), 0.f);
                std::fill(IsoRollR[B].begin(), IsoRollR[B].end(), 0.f);
                IsoRollWrite[B] = 0;
            }
            bWasReleaseHeld = false;
            bResetRequested = false;
            ReleaseRead = 0.0;
            ReleaseSpeed = 1.f;
            ReleaseEnv = 0.f;
            ClearSceneAndTails();
        }

        bool IsTailActive() const
        {
            return SceneWet > 0.001f || XPadVoiceEnv > 0.001f || ReleaseTailRemain > 0 || bWasReleaseHeld;
        }

        /** True once immediately after Release FX lever release so caller can reset UI/atomic RMX params cleanly. */
        bool ConsumeReleaseReset()
        {
            const bool bVal = bResetRequested;
            bResetRequested = false;
            return bVal;
        }

        /** Minimal bypassed history warm-up (2 writes + ring wrap) in Mode == 1. */
        inline void RecordHistory(float InL, float InR)
        {
            const int32_t HistN = static_cast<int32_t>(HistL.size());
            if (HistN <= 0)
                return;
            HistL[HistWrite] = InL;
            HistR[HistWrite] = InR;
            if (++HistWrite >= HistN)
                HistWrite = 0;
        }

        inline float NextNoiseSample()
        {
            RngState ^= RngState << 13;
            RngState ^= RngState >> 17;
            RngState ^= RngState << 5;
            return static_cast<float>(static_cast<int32_t>(RngState)) * (1.f / 2147483648.f);
        }

        /** Process one stereo sample through Isolator -> Scene FX -> X-Pad -> Release FX Lever.
            Strictly zero heap allocations; bounded finite output. */
        void Process(const FRmxParams& P, float BeatsPerSec, double BeatNow, float& L, float& R)
        {
            if (!bInit)
                Prepare(Rate);

            const int32_t HistN = static_cast<int32_t>(HistL.size());
            const int32_t SceneN = static_cast<int32_t>(SceneBufL.size());
            const float SafeBps = ClampF(BeatsPerSec > 0.5f ? BeatsPerSec : 2.0667f, 0.5f, 4.5f);

            const float DryInL = Sanitize(L);
            const float DryInR = Sanitize(R);
            const int32_t CurHist = HistWrite;
            HistL[CurHist] = DryInL;
            HistR[CurHist] = DryInR;
            HistWrite = (CurHist + 1) % HistN;

            // Detect Release FX lever rising and falling edges
            const bool bRelEdgeUp = P.bReleaseHeld && !bWasReleaseHeld;
            const bool bRelEdgeDown = !P.bReleaseHeld && bWasReleaseHeld;
            bWasReleaseHeld = P.bReleaseHeld;

            if (bRelEdgeUp)
            {
                ReleaseRead = static_cast<double>(CurHist);
                ReleaseSpeed = (static_cast<ERmxReleaseMode>(P.ReleaseMode) == ERmxReleaseMode::Backspin) ? -0.6f : 1.0f;
                ReleaseEnv = 1.f;
                ReleaseTailRemain = static_cast<int32_t>(Rate * 0.75f);
            }
            if (bRelEdgeDown)
            {
                // Clean reset of active RMX FX on Release FX lever release!
                ClearSceneAndTails();
                ReleaseEnv = 0.f;
                bResetRequested = true;
                L = DryInL;
                R = DryInR;
                return;
            }

            float SigL = DryInL;
            float SigR = DryInR;

            // ---- 1. 3-Band Isolator FX (Cut / Add / Trans / Roll)
            const float KLow = ClampF(P.IsoLow, 0.f, 1.f);
            const float KMid = ClampF(P.IsoMid, 0.f, 1.f);
            const float KHigh = ClampF(P.IsoHigh, 0.f, 1.f);
            const bool bIsoActive =
                std::abs(KLow - 0.5f) > 0.008f || std::abs(KMid - 0.5f) > 0.008f || std::abs(KHigh - 0.5f) > 0.008f;
            if (bIsoActive)
            {
                const float AlphaLo = 1.f - std::exp(-2.f * Pi * 250.f / Rate);
                const float AlphaHi = 1.f - std::exp(-2.f * Pi * 2500.f / Rate);
                IsoLoLp[0] += (SigL - IsoLoLp[0]) * AlphaLo;
                IsoLoLp[1] += (SigR - IsoLoLp[1]) * AlphaLo;
                IsoHiLp[0] += (SigL - IsoHiLp[0]) * AlphaHi;
                IsoHiLp[1] += (SigR - IsoHiLp[1]) * AlphaHi;

                float BandL[3] = {IsoLoLp[0], IsoHiLp[0] - IsoLoLp[0], SigL - IsoHiLp[0]};
                float BandR[3] = {IsoLoLp[1], IsoHiLp[1] - IsoLoLp[1], SigR - IsoHiLp[1]};
                const float Knobs[3] = {KLow, KMid, KHigh};
                const auto IsoMode = static_cast<ERmxIsoMode>(P.IsoMode);

                IsoTransPhase += (SafeBps * 2.f) / Rate;
                if (IsoTransPhase >= 1.f)
                    IsoTransPhase -= 1.f;
                const float Gate = IsoTransPhase < 0.5f ? 1.f : 0.06f;

                float OutIsoL = 0.f, OutIsoR = 0.f;
                for (int32_t B = 0; B < 3; ++B)
                {
                    const int32_t RN = static_cast<int32_t>(IsoRollL[B].size());
                    const float K = Knobs[B];
                    const float Dev = std::abs(K - 0.5f) * 2.f; // 0..1 away from center
                    if (IsoMode == ERmxIsoMode::Cut)
                    {
                        const float G = K <= 0.5f ? (K * 2.f) * (K * 2.f) : (1.f + (K - 0.5f) * 1.4f);
                        OutIsoL += BandL[B] * G;
                        OutIsoR += BandR[B] * G;
                    }
                    else if (IsoMode == ERmxIsoMode::Add)
                    {
                        if (K < 0.5f)
                        {
                            const float G = (K * 2.f);
                            OutIsoL += BandL[B] * G;
                            OutIsoR += BandR[B] * G;
                        }
                        else
                        {
                            const float Drive = 1.f + (K - 0.5f) * 4.f;
                            OutIsoL += std::tanh(BandL[B] * Drive) * 1.15f;
                            OutIsoR += std::tanh(BandR[B] * Drive) * 1.15f;
                        }
                    }
                    else if (IsoMode == ERmxIsoMode::Trans)
                    {
                        const float G = LerpF(1.f, Gate, Dev);
                        OutIsoL += BandL[B] * G;
                        OutIsoR += BandR[B] * G;
                    }
                    else // ERmxIsoMode::Roll
                    {
                        const bool bOnBand = Dev > 0.12f;
                        if (bOnBand && !bIsoRollLatched[B])
                        {
                            const float DivBeat = K > 0.5f ? 0.25f : 0.5f;
                            IsoRollLen[B] =
                                std::max(64, std::min(RN - 2, static_cast<int32_t>((DivBeat / SafeBps) * Rate)));
                            IsoRollPos[B] = 0;
                            bIsoRollLatched[B] = true;
                        }
                        else if (!bOnBand)
                        {
                            bIsoRollLatched[B] = false;
                        }

                        if (bIsoRollLatched[B])
                        {
                            const int32_t Len = std::max(64, IsoRollLen[B]);
                            const int32_t Idx = (IsoRollWrite[B] - Len + IsoRollPos[B] + RN) % RN;
                            IsoRollPos[B] = (IsoRollPos[B] + 1) % Len;
                            OutIsoL += LerpF(BandL[B], IsoRollL[B][Idx], Dev);
                            OutIsoR += LerpF(BandR[B], IsoRollR[B][Idx], Dev);
                        }
                        else
                        {
                            IsoRollL[B][IsoRollWrite[B]] = BandL[B];
                            IsoRollR[B][IsoRollWrite[B]] = BandR[B];
                            IsoRollWrite[B] = (IsoRollWrite[B] + 1) % RN;
                            OutIsoL += BandL[B];
                            OutIsoR += BandR[B];
                        }
                    }
                }
                SigL = std::tanh(OutIsoL);
                SigR = std::tanh(OutIsoR);
            }

            // ---- 2. Scene FX (8 Build-Up / Breakdown modes)
            const float Depth = ClampF(P.SceneDepth, 0.f, 1.f);
            const float Sub = ClampF(P.SceneSub, 0.f, 1.f);
            SceneWet += (Depth - SceneWet) * 0.004f;
            if (SceneWet > 0.0008f)
            {
                const auto SMode = static_cast<ERmxSceneMode>(P.SceneMode);
                const float BeatSec = 1.f / SafeBps;
                const float EchoDiv = LerpF(0.25f, 1.0f, Sub);
                const int32_t EchoSamples =
                    std::max(64, std::min(SceneN - 4, static_cast<int32_t>(BeatSec * EchoDiv * Rate)));
                const int32_t ReadIdx = (SceneWrite - EchoSamples + SceneN) % SceneN;

                // Helper SVF filter for BPF/HPF/LPF Scene FX
                auto RunSvf = [&](float InL, float InR, float Hz, float Q, float& OutL, float& OutR, int32_t Polarity) {
                    const float SafeHz = ClampF(Hz, 45.f, Rate * 0.42f);
                    const float G = std::tan(Pi * SafeHz / Rate);
                    const float K = 1.f / ClampF(Q, 0.5f, 6.f);
                    const float A1 = 1.f / (1.f + G * (G + K));
                    const float A2 = G * A1;
                    const float A3 = G * A2;
                    float In[2] = {InL, InR};
                    float Out[2] = {};
                    for (int32_t C = 0; C < 2; ++C)
                    {
                        const float V3 = In[C] - SceneSvfIc2[C];
                        const float V1 = A1 * SceneSvfIc1[C] + A2 * V3;
                        const float V2 = SceneSvfIc2[C] + A2 * SceneSvfIc1[C] + A3 * V3;
                        SceneSvfIc1[C] = 2.f * V1 - SceneSvfIc1[C];
                        SceneSvfIc2[C] = 2.f * V2 - SceneSvfIc2[C];
                        if (Polarity == 0) Out[C] = V2; // LPF
                        else if (Polarity == 1) Out[C] = V1; // BPF
                        else Out[C] = In[C] - K * V1 - V2; // HPF
                    }
                    OutL = Out[0];
                    OutR = Out[1];
                };

                switch (SMode)
                {
                case ERmxSceneMode::BpfEcho:
                {
                    const float Hz = 240.f * std::pow(24.f, SceneWet);
                    float FL = 0.f, FR = 0.f;
                    RunSvf(SceneBufL[ReadIdx], SceneBufR[ReadIdx], Hz, 1.4f + Sub * 2.f, FL, FR, 1);
                    const float Fb = 0.35f + 0.48f * SceneWet;
                    SceneBufL[SceneWrite] = std::tanh(SigL + FL * Fb);
                    SceneBufR[SceneWrite] = std::tanh(SigR + FR * Fb);
                    SigL = std::tanh(SigL + FL * SceneWet * 0.9f);
                    SigR = std::tanh(SigR + FR * SceneWet * 0.9f);
                    break;
                }
                case ERmxSceneMode::Noise:
                {
                    const float N = NextNoiseSample() * (0.28f + 0.32f * Sub);
                    const float Hz = 280.f * std::pow(32.f, SceneWet);
                    float NL = 0.f, NR = 0.f;
                    RunSvf(N, N * 0.95f, Hz, 2.2f + Sub * 2.5f, NL, NR, 1);
                    SceneBufL[SceneWrite] = SigL;
                    SceneBufR[SceneWrite] = SigR;
                    SigL = std::tanh(SigL * (1.f - 0.35f * SceneWet) + NL * SceneWet);
                    SigR = std::tanh(SigR * (1.f - 0.35f * SceneWet) + NR * SceneWet);
                    break;
                }
                case ERmxSceneMode::SpiralUp:
                case ERmxSceneMode::SpiralDown:
                {
                    const bool bUp = (SMode == ERmxSceneMode::SpiralUp);
                    const double PitchStep = bUp ? (1.0 + 0.45 * SceneWet) : (1.0 - 0.38 * SceneWet);
                    const double Win = std::max(1024.0, static_cast<double>(EchoSamples));
                    SpiralPhase += static_cast<float>(std::abs(PitchStep - 1.0) / Win);
                    if (SpiralPhase >= 1.f)
                        SpiralPhase -= 1.f;
                    SpiralReadA += PitchStep;
                    SpiralReadB += PitchStep;
                    while (SpiralReadA >= SceneN) SpiralReadA -= SceneN;
                    while (SpiralReadA < 0.0) SpiralReadA += SceneN;
                    while (SpiralReadB >= SceneN) SpiralReadB -= SceneN;
                    while (SpiralReadB < 0.0) SpiralReadB += SceneN;

                    auto ReadInterp = [&](double Pos, float& OL, float& OR) {
                        const int32_t I0 = static_cast<int32_t>(Pos) % SceneN;
                        const int32_t I1 = (I0 + 1) % SceneN;
                        const float Frac = static_cast<float>(Pos - std::floor(Pos));
                        OL = LerpF(SceneBufL[I0], SceneBufL[I1], Frac);
                        OR = LerpF(SceneBufR[I0], SceneBufR[I1], Frac);
                    };
                    float AL = 0.f, AR = 0.f, BL = 0.f, BR = 0.f;
                    ReadInterp(SpiralReadA, AL, AR);
                    ReadInterp(SpiralReadB, BL, BR);
                    const float WA = 0.5f - 0.5f * std::cos(2.f * Pi * SpiralPhase);
                    const float WB = 1.f - WA;
                    const float TapL = AL * WA + BL * WB;
                    const float TapR = AR * WA + BR * WB;
                    const float Fb = 0.32f + 0.48f * SceneWet;
                    SceneBufL[SceneWrite] = std::tanh(SigL + TapL * Fb);
                    SceneBufR[SceneWrite] = std::tanh(SigR + TapR * Fb);
                    SigL = std::tanh(LerpF(SigL, SigL * 0.7f + TapL * 0.9f, SceneWet));
                    SigR = std::tanh(LerpF(SigR, SigR * 0.7f + TapR * 0.9f, SceneWet));
                    break;
                }
                case ERmxSceneMode::ReverbUp:
                case ERmxSceneMode::ReverbDown:
                {
                    const bool bUp = (SMode == ERmxSceneMode::ReverbUp);
                    const float Mono = (SigL + SigR) * 0.5f;
                    const float Fb = ClampF(0.55f + 0.36f * SceneWet, 0.f, 0.92f);
                    const float Damp = bUp ? 0.78f : 0.32f;
                    float RevL = 0.f, RevR = 0.f;
                    for (int32_t I = 0; I < 4; ++I)
                    {
                        const int32_t CN = static_cast<int32_t>(Comb[I].size());
                        const float Tap = Comb[I][CombAt[I]];
                        CombLp[I] = Tap * Damp + CombLp[I] * (1.f - Damp);
                        Comb[I][CombAt[I]] = std::tanh(Mono + CombLp[I] * Fb);
                        CombAt[I] = (CombAt[I] + 1) % CN;
                        if (I & 1) RevR += Tap * 0.42f;
                        else RevL += Tap * 0.42f;
                    }
                    float FiltL = RevL, FiltR = RevR;
                    const float Cutoff = bUp ? (300.f * std::pow(22.f, SceneWet)) : (9000.f * std::pow(0.04f, SceneWet));
                    RunSvf(RevL, RevR, Cutoff, 1.2f, FiltL, FiltR, bUp ? 2 : 0);
                    SceneBufL[SceneWrite] = SigL;
                    SceneBufR[SceneWrite] = SigR;
                    SigL = std::tanh(LerpF(SigL, SigL * (bUp ? 0.75f : 0.45f) + FiltL, SceneWet));
                    SigR = std::tanh(LerpF(SigR, SigR * (bUp ? 0.75f : 0.45f) + FiltR, SceneWet));
                    break;
                }
                case ERmxSceneMode::CrushEcho:
                {
                    const float StepRate = LerpF(1.f, 22.f, SceneWet);
                    CrushPhase += 1.f;
                    if (CrushPhase >= StepRate)
                    {
                        CrushPhase -= StepRate;
                        const float Levels = LerpF(64.f, 5.f, SceneWet);
                        CrushHoldL = std::round(SigL * Levels) / Levels;
                        CrushHoldR = std::round(SigR * Levels) / Levels;
                    }
                    const float TapL = SceneBufL[ReadIdx];
                    const float TapR = SceneBufR[ReadIdx];
                    const float Fb = 0.30f + 0.48f * Sub;
                    SceneBufL[SceneWrite] = std::tanh(CrushHoldL + TapL * Fb);
                    SceneBufR[SceneWrite] = std::tanh(CrushHoldR + TapR * Fb);
                    SigL = std::tanh(LerpF(SigL, CrushHoldL * 0.7f + TapL * 0.7f, SceneWet));
                    SigR = std::tanh(LerpF(SigR, CrushHoldR * 0.7f + TapR * 0.7f, SceneWet));
                    break;
                }
                case ERmxSceneMode::HpfLpfEcho:
                default:
                {
                    const bool bHpf = (Sub >= 0.5f);
                    const float Hz = bHpf ? (90.f * std::pow(60.f, SceneWet)) : (14000.f * std::pow(0.02f, SceneWet));
                    float FL = 0.f, FR = 0.f;
                    RunSvf(SceneBufL[ReadIdx], SceneBufR[ReadIdx], Hz, 1.3f, FL, FR, bHpf ? 2 : 0);
                    const float Fb = 0.35f + 0.48f * SceneWet;
                    SceneBufL[SceneWrite] = std::tanh(SigL + FL * Fb);
                    SceneBufR[SceneWrite] = std::tanh(SigR + FR * Fb);
                    SigL = std::tanh(LerpF(SigL, SigL * 0.6f + FL, SceneWet));
                    SigR = std::tanh(LerpF(SigR, SigR * 0.6f + FR, SceneWet));
                    break;
                }
                }
                SceneWrite = (SceneWrite + 1) % SceneN;
            }
            else
            {
                SceneBufL[SceneWrite] = SigL;
                SceneBufR[SceneWrite] = SigR;
                SceneWrite = (SceneWrite + 1) % SceneN;
            }

            // ---- 3. X-Pad FX (Beat-synced Kick / Snare / Clap / Hi-Hat rolls + real-time pitch glide)
            if (P.bXPadOn && std::isfinite(BeatNow))
            {
                static constexpr double PerBeatTable[4] = {1.0, 2.0, 4.0, 8.0}; // 1, 1/2, 1/4, 1/8 beat
                const int32_t DivSlot = static_cast<int32_t>(ClampF(P.XPadPos * 3.99f, 0.f, 3.f));
                const double PerBeat = PerBeatTable[DivSlot];
                const double NowGrid = BeatNow * PerBeat;
                const double Edge = std::floor(NowGrid);
                const bool bRebase = !bXPadClocked || BeatNow < XPadLastBeat || (BeatNow - XPadLastBeat) > 0.05;
                const bool bFire = bRebase ? ((NowGrid - Edge) < 0.04 * PerBeat) : (XPadLastBeat * PerBeat < Edge);
                if (bFire)
                {
                    XPadActiveVoice = std::max(0, std::min(3, P.XPadVoice));
                    XPadVoicePos = 0.f;
                    XPadVoiceEnv = 1.f;
                }
                XPadLastBeat = BeatNow;
                bXPadClocked = true;
            }
            else
            {
                bXPadClocked = false;
            }

            const float TargetStep = std::pow(2.f, ClampF(P.XPadPitch, -12.f, 12.f) / 12.f);
            XPadStepNow += (TargetStep - XPadStepNow) * 0.008f;
            if (XPadVoiceEnv > 0.001f)
            {
                const auto& Wave = DrumWave[XPadActiveVoice];
                const int32_t WN = static_cast<int32_t>(Wave.size());
                const int32_t I0 = static_cast<int32_t>(XPadVoicePos);
                if (I0 >= 0 && I0 + 1 < WN)
                {
                    const float Frac = XPadVoicePos - static_cast<float>(I0);
                    const float Hit = LerpF(Wave[I0], Wave[I0 + 1], Frac) * XPadVoiceEnv;
                    SigL = std::tanh(SigL + Hit);
                    SigR = std::tanh(SigR + Hit);
                    XPadVoicePos += XPadStepNow;
                }
                else
                {
                    XPadVoiceEnv = 0.f;
                }
                if (!P.bXPadOn)
                    XPadVoiceEnv *= 0.996f;
            }

            // ---- 4. Release FX Lever (Vinyl Brake, Echo, Backspin)
            if (P.bReleaseHeld)
            {
                const auto RMode = static_cast<ERmxReleaseMode>(P.ReleaseMode);
                if (RMode == ERmxReleaseMode::VinylBrake)
                {
                    const float Decel = 1.f / std::max(128.f, Rate * 0.55f);
                    ReleaseSpeed = std::max(0.f, ReleaseSpeed - Decel);
                    ReleaseRead += static_cast<double>(ReleaseSpeed);
                    while (ReleaseRead >= HistN) ReleaseRead -= HistN;
                    while (ReleaseRead < 0.0) ReleaseRead += HistN;
                    const int32_t I0 = static_cast<int32_t>(ReleaseRead) % HistN;
                    const int32_t I1 = (I0 + 1) % HistN;
                    const float Frac = static_cast<float>(ReleaseRead - std::floor(ReleaseRead));
                    const float Env = ClampF(ReleaseSpeed * 4.f, 0.f, 1.f);
                    SigL = LerpF(HistL[I0], HistL[I1], Frac) * Env;
                    SigR = LerpF(HistR[I0], HistR[I1], Frac) * Env;
                }
                else if (RMode == ERmxReleaseMode::Backspin)
                {
                    const float Decel = 1.f / std::max(128.f, Rate * 0.65f);
                    ReleaseEnv = std::max(0.f, ReleaseEnv - Decel);
                    // Rapid spin-up backward (-0.6 -> -3.4) then decay smoothly to 0
                    const float TargetBack = -3.4f * std::sin(Pi * ReleaseEnv);
                    ReleaseSpeed += (TargetBack - ReleaseSpeed) * 0.01f;
                    ReleaseRead += static_cast<double>(ReleaseSpeed);
                    while (ReleaseRead >= HistN) ReleaseRead -= HistN;
                    while (ReleaseRead < 0.0) ReleaseRead += HistN;
                    const int32_t I0 = static_cast<int32_t>(ReleaseRead) % HistN;
                    const int32_t I1 = (I0 + 1) % HistN;
                    const float Frac = static_cast<float>(ReleaseRead - std::floor(ReleaseRead));
                    SigL = LerpF(HistL[I0], HistL[I1], Frac) * ClampF(ReleaseEnv * 2.5f, 0.f, 1.f);
                    SigR = LerpF(HistR[I0], HistR[I1], Frac) * ClampF(ReleaseEnv * 2.5f, 0.f, 1.f);
                }
                else // ERmxReleaseMode::Echo (mute dry, echo trailing capture)
                {
                    const int32_t EchoSamples =
                        std::max(64, std::min(SceneN - 4, static_cast<int32_t>((0.5f / SafeBps) * Rate)));
                    const int32_t ReadIdx = (SceneWrite - EchoSamples + SceneN) % SceneN;
                    const float TapL = SceneBufL[ReadIdx];
                    const float TapR = SceneBufR[ReadIdx];
                    ReleaseEchoL = std::tanh(TapL * 0.72f);
                    ReleaseEchoR = std::tanh(TapR * 0.72f);
                    const int32_t PrevW = (SceneWrite - 1 + SceneN) % SceneN;
                    SceneBufL[PrevW] = ReleaseEchoL;
                    SceneBufR[PrevW] = ReleaseEchoR;
                    SigL = ReleaseEchoL;
                    SigR = ReleaseEchoR;
                }
            }

            L = Sanitize(SigL);
            R = Sanitize(SigR);
        }
    };
}
