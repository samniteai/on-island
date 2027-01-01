// One side of the mixer: a song on a deck, played at any speed, with the three EQ knobs, the trim and the fader.
// Two of these make a mix.
#pragma once
#include "CoreMinimal.h"
#include "BoothSong.h"
#include "BoothFxRack.h"
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wshadow"
#pragma clang diagnostic ignored "-Wsign-conversion"
#endif
#include "ThirdParty/signalsmith-stretch/signalsmith-stretch.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
#include <atomic>

struct FBoothSplit // cuts sound in two at one pitch, steep enough that a killed bass is really gone (24 dB an
                   // octave, and the halves add back up)
{
    float G = 0, A1 = 0, A2 = 0, A3 = 0;
    static constexpr float K = 1.41421356f;
    float S[3][2] = {};

    void Set(float Hz, float Rate)
    {
        G = FMath::Tan(PI * Hz / Rate);
        A1 = 1 / (1 + G * (G + K));
        A2 = G * A1;
        A3 = G * A2;
    }

    FORCEINLINE void One(int32 N, float In, float& Lo, float& Hi)
    {
        float* Z = S[N];
        const float V3 = In - Z[1], V1 = A1 * Z[0] + A2 * V3, V2 = Z[1] + A2 * Z[0] + A3 * V3;
        Z[0] = 2 * V1 - Z[0];
        Z[1] = 2 * V2 - Z[1];
        Lo = V2;
        Hi = In - K * V1 - V2;
    }

    FORCEINLINE void Run(float In, float& Lo, float& Hi)
    {
        float L, H, X;
        One(0, In, L, H);
        One(1, L, Lo, X);
        One(2, H, X, Hi);
    }
};

struct FBoothSweep // the filter knob: down is a low pass, up is a high pass, the middle lets everything through. 24
                   // dB an octave with a little ring at the edge
{
    float At = 0, Wet = 0;
    int32 Left = 0;

    struct FCut
    {
        float G = 0, K = 1, A1 = 0, A2 = 0, A3 = 0;

        void Set(float Hz, float Rate, float Ring)
        {
            G = FMath::Tan(PI * FMath::Min(Hz, Rate * .45f) / Rate);
            K = Ring;
            A1 = 1 / (1 + G * (G + K));
            A2 = G * A1;
            A3 = G * A2;
        }
    } Cut[4];

    float S[2][4][2] = {};

    static float LowHz(float X) { return 20000 * FMath::Pow(70 / 20000.f, FMath::Clamp(-X, 0.f, 1.f)); }

    static float HighHz(float X) { return 12 * FMath::Pow(9000 / 12.f, FMath::Clamp(X, 0.f, 1.f)); }

    /** Once per sample, before the two sides. False: the knob is in the middle and nothing has to be done. */
    FORCEINLINE bool Step(float Goal, float Rate)
    {
        At += (Goal - At) * .0022f;
        const bool bOn = FMath::Abs(Goal) > .001f || FMath::Abs(At) > .004f;
        Wet += ((bOn ? 1.f : 0.f) - Wet) * .004f;
        if (!bOn && Wet < .0005f)
        {
            if (Wet > 0)
            {
                Wet = 0;
                Left = 0;
                FMemory::Memzero(S, sizeof(S));
            }
            return false;
        }
        if (--Left <= 0)
        {
            Left = 16;
            const float Lo = LowHz(At), Hi = HighHz(At);
            Cut[0].Set(Lo, Rate, 1.54f);
            Cut[1].Set(Lo, Rate, .55f);
            Cut[2].Set(Hi, Rate, 1.54f);
            Cut[3].Set(Hi, Rate, .55f);
        }
        return true; // both cuts always run, so passing through the middle never clicks
    }

    FORCEINLINE float Run(int32 C, float In)
    {
        float X = In;
        for (int32 N = 0; N < 4; ++N)
        {
            const FCut& Q = Cut[N];
            float* Z = S[C][N];
            const float V3 = X - Z[1], V1 = Q.A1 * Z[0] + Q.A2 * V3, V2 = Z[1] + Q.A2 * Z[0] + Q.A3 * V3;
            Z[0] = 2 * V1 - Z[0];
            Z[1] = 2 * V2 - Z[1];
            X = N < 2 ? V2 : X - Q.K * V1 - V2;
        }
        return FMath::Lerp(In, X, Wet);
    }
};

/** One 12 dB/octave Butterworth high-pass per channel. The manual sweep rings at its edge,
    so use the flat crossover here to keep the attack and avoid a boost in the low mids. */
struct FBoothLift
{
    FBoothSplit Cut;
    float Target = 0, Wet = 0;

    FORCEINLINE bool Step()
    {
        if (Target == 0 && Wet == 0)
            return false;
        Wet += (Target - Wet) * .002f; // also smooth abrupt changes such as cancelling a mix
        if (Target == 0 && Wet < .0001f)
        {
            Wet = 0;
            FMemory::Memzero(Cut.S, sizeof(Cut.S));
            return false;
        }
        return true;
    }

    FORCEINLINE float Run(int32 C, float In)
    {
        float Lo, Hi;
        Cut.One(C, In, Lo, Hi);
        return FMath::Lerp(In, Hi, Wet);
    }
};

// One pass, on the opening record alone. Time belongs to the record so
// pausing, level loads and block boundaries cannot advance the envelope.
// A single bilinear low-pass keeps the half-wet sum free of a phase notch.
struct FBoothOpeningFilter
{
    double First = 0, InvSpan = 0;
    float Progress = 1.f, Wet = 0.f, Hz = 0.f, Alpha = 0.f, State[2] = {};
    int32 Left = 0;

    void Arm(double StartFrame, double EndFrame)
    {
        *this = {};
        if (EndFrame <= StartFrame)
            return;
        First = StartFrame;
        InvSpan = 1. / (EndFrame - StartFrame);
        Progress = 0.f;
        Wet = .5f;
        Hz = 480.f;
    }

    FORCEINLINE bool Step(double Frame, float Rate)
    {
        if (Progress >= 1.f)
            return false;
        Progress = FMath::Clamp(float((Frame - First) * InvSpan), Progress, 1.f);
        if (Progress >= 1.f)
        {
            Wet = Hz = 0.f;
            return false;
        }
        Wet = .5f * (1.f - FMath::SmoothStep(.5f, 1.f, Progress));
        if (--Left <= 0)
        {
            Left = 16;
            Hz = FMath::Min(.45f * Rate, 480.f * FMath::Pow(37.5f, Progress));
            const float G = FMath::Tan(PI * Hz / Rate);
            Alpha = G / (1.f + G);
        }
        return true;
    }

    FORCEINLINE float Run(int32 Channel, float In)
    {
        const float Change = (In - State[Channel]) * Alpha;
        const float Low = State[Channel] + Change;
        State[Channel] = Low + Change;
        return FMath::Lerp(In, Low, Wet);
    }
};

/** Optional Master Tempo / Key Lock time-stretcher powered by MIT Signalsmith Stretch.
    Lazily allocated only when Key Lock is enabled on a deck, so stock Auto-Mix has zero overhead. */
struct FBoothKeyLock
{
    static constexpr int32 OutBlock = 256;
    static constexpr int32 MaxInBlock = 1024;
    signalsmith::stretch::SignalsmithStretch<float> Stretch;
    float ConfiguredRate = 0.f;
    float InBuf[2][MaxInBlock] = {};
    float OutBuf[2][OutBlock] = {};
    int32 ReadAt = OutBlock;

    void Ensure(float Rate)
    {
        if (FMath::IsNearlyEqual(ConfiguredRate, Rate, 1.f))
            return;
        ConfiguredRate = Rate;
        Stretch.presetCheaper(2, Rate);
        Stretch.setTransposeFactor(1.f);
        Reset();
    }

    void Reset()
    {
        Stretch.reset();
        ReadAt = OutBlock;
    }
};

struct FBoothVoice
{
    // set from the game or the controller, read by the sound
    std::atomic<bool> bRun{false}, bHand{false}; // playing, and a hand on the platter
    std::atomic<float> Tempo{1.f}, Bend{0.f}, Trim{1.f}, High{1.f}, Mid{1.f}, Low{1.f}, Fader{1.f}, Cross{1.f},
        Color{0.f}; // Color is the filter knob, -1 to 1
    std::atomic<float> AutoLift{0.f}; // only the outgoing record, never the room or the new kick
    std::atomic<double> Push{0}; // seconds of record moved by hand and not played yet
    // opt-in Manual DJ controls (inert by default in Mode == 0)
    std::atomic<bool> bKeyLock{false}, bCuePfl{false}, bSlipMode{false};
    std::atomic<bool> bKillHigh{false}, bKillMid{false}, bKillLow{false};
    std::atomic<int32> ColorFxMode{0}; // 0: stock FBoothSweep, 1..6: BoothFxRack::EColorFxMode
    std::atomic<bool> bLoopActive{false}, bLoopRoll{false};
    std::atomic<double> LoopInFrame{-1.0}, LoopOutFrame{-1.0};
    // told back
    std::atomic<double> Heard{0}, SlipHeard{-1.0};
    std::atomic<float> Speed{0.f}, Loud{0.f};
    // only touched while the sound's lock is held
    TSharedPtr<FBoothSong> Song;
    double Frame = 0;
    double SlipFrame = -1.0;

    FBoothOpeningFilter Opening;

    void Load(TSharedPtr<FBoothSong> S)
    {
        Song = S;
        Frame = 0;
        SlipFrame = -1.0;
        Heard = 0;
        SlipHeard = -1.0;
        Push = 0;
        Old = 0;
        Spin = 0;
        Home = -1;
        AutoLift = 0;
        Lift = {};
        Set = 0;
        Opening = {};
        bLoopActive = false;
        bLoopRoll = false;
        LoopInFrame = -1.0;
        LoopOutFrame = -1.0;
        if (KeyLock)
            KeyLock->Reset();
        ColorFx.Reset();
    }

    void Seek(double Sec)
    {
        if (!Song)
            return;
        const double To = FMath::Clamp(Sec, 0.0, Song->Seconds) * Song->SampleRate;
        Heard = To / Song->SampleRate;
        if (!bRun && Spin > .0005f)
            Home = To;
        else
            Jump(To);
    } // a deck that is still slowing down goes there once it stands

    void Jump(double To)
    {
        if (Spin > .01f)
        {
            OldAt = Frame;
            Old = 1;
        }
        Frame = To;
        Home = -1;
        if (KeyLock)
            KeyLock->Reset();
    }

    void Begin(float Rate)
    {
        if (Rate != Set)
        {
            Set = Rate;
            Lift.Cut.Set(108.f, Rate);
            for (int32 C = 0; C < 2; ++C)
            {
                Bot[C].Set(230, Rate);
                Top[C].Set(2600, Rate);
            }
            if (ColorFx.bInit)
                ColorFx.Init(Rate);
        }
        P = Song ? Song->Pcm.GetData() : nullptr;
        Ch = Song ? Song->Channels : 2;
        Frames = Song ? Song->Pcm.Num() / Ch : 0;
        Step = Song ? double(Song->SampleRate) / Rate : 1;
        SongBpm = Song && Song->Bpm > 20.f ? Song->Bpm : 124.f;
        bGo = bRun && Song;
        bHeld = bHand;
        if (Home >= 0 && (bGo || bHeld))
            Jump(Home);
        Lift.Target = bGo ? AutoLift.load(std::memory_order_relaxed) : 0.f;
        Goal[0] = bKillLow.load(std::memory_order_relaxed) ? 0.f : Low.load();
        Goal[1] = bKillMid.load(std::memory_order_relaxed) ? 0.f : Mid.load();
        Goal[2] = bKillHigh.load(std::memory_order_relaxed) ? 0.f : High.load();
        Goal[3] = Trim;
        Goal[4] = FMath::Pow(Fader.load(), 1.4f) * Cross;
        Sum = 0;
        Count = 0;
        Want = Tempo + Bend;
        Todo = Push.exchange(0);
        bWantKeyLock = bKeyLock.load(std::memory_order_relaxed);
        ActiveColorMode = ColorFxMode.load(std::memory_order_relaxed);
        if (bWantKeyLock && !KeyLock)
            KeyLock = MakeUnique<FBoothKeyLock>();
        if (bWantKeyLock && KeyLock)
            KeyLock->Ensure(Rate);
        if (ActiveColorMode > 0 && !ColorFx.bInit)
            ColorFx.Init(Rate);
    }

    FORCEINLINE void Add(float& L, float& R, float* OutPflL = nullptr, float* OutPflR = nullptr)
    {
        if (!P)
            return;
        if (bHeld || FMath::Abs(Todo) > 1e-6)
        {
            const double Now = Todo / (.022 * Set);
            Todo -= Now;
            Move = Now * Set;
            if (!bHeld)
                Move += bGo ? Want : 0;
            Spin += (float(Move) - Spin) * .02f;
        } // by hand: spread each nudge over a fiftieth of a second
        else
            Spin += ((bGo ? Want : 0.f) - Spin) * (bGo ? .004f : .0012f); // starts at once, stops like a platter
        for (int32 N = 0; N < 5; ++N)
            Now4[N] += (Goal[N] - Now4[N]) * .0015f;

        // Track background slip playhead when Slip Mode or Loop Roll is active
        if (bGo && (bSlipMode.load(std::memory_order_relaxed) || bLoopRoll.load(std::memory_order_relaxed)))
        {
            if (SlipFrame < 0.0)
                SlipFrame = Frame;
            SlipFrame += Step * Want;
            if (SlipFrame >= double(Frames - 2))
                SlipFrame = double(Frames - 2);
        }
        else if (!bSlipMode.load(std::memory_order_relaxed) && !bLoopRoll.load(std::memory_order_relaxed))
        {
            SlipFrame = -1.0;
        }

        if (FMath::Abs(Spin) < .0005f)
        {
            if (Home >= 0)
                Jump(Home);
            return;
        }

        // Loop wrap with 12 ms anti-click crossfade via Jump()
        if (bLoopActive.load(std::memory_order_relaxed) && Spin > 0.f)
        {
            const double InF = LoopInFrame.load(std::memory_order_relaxed);
            const double OutF = LoopOutFrame.load(std::memory_order_relaxed);
            if (OutF > InF + 128.0 && Frame >= OutF)
                Jump(InF + FMath::Fmod(Frame - OutF, OutF - InF));
        }

        const int64 F = FMath::FloorToInt64(Frame);
        if (F < 1 || F + 2 >= Frames)
        {
            if (Frame < 1)
                Frame = FMath::Max(1.0, Frame + Step * Spin);
            else if (F + 2 >= Frames)
            {
                bRun = false;
                if (Spin < 0)
                    Frame += Step * Spin;
            }
            return;
        }

        float X[2];
        const bool bUseStretch = bWantKeyLock && KeyLock && !bHeld && Spin > 0.2f && Spin < 3.0f &&
                                 FMath::Abs(Spin - 1.f) >= 0.0005f;
        if (bUseStretch)
        {
            if (KeyLock->ReadAt >= FBoothKeyLock::OutBlock)
            {
                const int32 InCount =
                    FMath::Clamp(FMath::RoundToInt(FBoothKeyLock::OutBlock * Spin * Step), 16,
                                 FBoothKeyLock::MaxInBlock);
                const bool bLoop = bLoopActive.load(std::memory_order_relaxed);
                const double InF = LoopInFrame.load(std::memory_order_relaxed);
                const double OutF = LoopOutFrame.load(std::memory_order_relaxed);
                for (int32 K = 0; K < InCount; ++K)
                {
                    if (bLoop && OutF > InF + 128.0 && Frame >= OutF)
                        Frame = InF + FMath::Fmod(Frame - OutF, OutF - InF);
                    const int64 Fi = FMath::Clamp(FMath::FloorToInt64(Frame), int64(0), Frames - 1);
                    const int16* Smp = P + Fi * Ch;
                    KeyLock->InBuf[0][K] = float(Smp[0]);
                    KeyLock->InBuf[1][K] = float(Smp[Ch > 1 ? 1 : 0]);
                    Frame += 1.0;
                }
                float* InPtrs[2] = {KeyLock->InBuf[0], KeyLock->InBuf[1]};
                float* OutPtrs[2] = {KeyLock->OutBuf[0], KeyLock->OutBuf[1]};
                KeyLock->Stretch.process(InPtrs, InCount, OutPtrs, FBoothKeyLock::OutBlock);
                KeyLock->ReadAt = 0;
            }
            X[0] = KeyLock->OutBuf[0][KeyLock->ReadAt];
            X[1] = KeyLock->OutBuf[1][KeyLock->ReadAt];
            ++KeyLock->ReadAt;
        }
        else
        {
            if (KeyLock && KeyLock->ReadAt < FBoothKeyLock::OutBlock)
                KeyLock->Reset();
            const float T = Frame - F;
            const int16* Q = P + (F - 1) * Ch;
            for (int32 C = 0; C < 2; ++C)
            {
                const int32 O = C ? Ch - 1 : 0;
                const float A = Q[O], B = Q[O + Ch], D = Q[O + 2 * Ch], E = Q[O + 3 * Ch], M0 = (D - A) * .5f,
                            M1 = (E - B) * .5f;
                X[C] = (((2 * B - 2 * D + M0 + M1) * T + (3 * D - 3 * B - 2 * M0 - M1)) * T + M0) * T + B;
            }
            Frame += Step * Spin;
        }

        if (Old > 0)
        {
            const int64 G = FMath::FloorToInt64(OldAt);
            if (G > 0 && G + 2 < Frames)
                for (int32 C = 0; C < 2; ++C)
                {
                    const int32 O = C ? Ch - 1 : 0;
                    X[C] = FMath::Lerp(
                        X[C], FMath::Lerp(float(P[G * Ch + O]), float(P[(G + 1) * Ch + O]), float(OldAt - G)), Old);
                }
            OldAt += Step * Spin;
            Old -= 1 / (.012f * Set);
        } // after a jump the old spot fades out under the new one
        if (Opening.Step(Frame, Set))
            for (int32 C = 0; C < 2; ++C)
                X[C] = Opening.Run(C, X[C]);
        const bool bLift = Lift.Step();
        const float ColorGoal = Color.load(std::memory_order_relaxed);
        const bool bSweep = ActiveColorMode == 0 && Sweep.Step(ColorGoal, Set);
        const float Gain = FMath::Min(1.f, FMath::Abs(Spin) * 12) / 32768.f;
        const bool bFlat = FMath::Abs(Now4[0] - 1) + FMath::Abs(Now4[1] - 1) + FMath::Abs(Now4[2] - 1) < .002f;
        Eq += ((bFlat ? 0.f : 1.f) - Eq) * .002f;
        float MixOut[2];
        for (int32 C = 0; C < 2; ++C)
        {
            const float In = X[C] * Gain;
            float Lo, Rest, Md, Hi;
            Bot[C].Run(In, Lo, Rest);
            Top[C].Run(Rest, Md, Hi);
            float Mix = FMath::Lerp(In, Lo * Now4[0] + Md * Now4[1] + Hi * Now4[2], Eq) * Now4[3];
            if (bSweep)
                Mix = Sweep.Run(C, Mix);
            MixOut[C] = Mix;
        }
        if (ActiveColorMode > 0)
            ColorFx.Process(ActiveColorMode, ColorGoal, SongBpm * FMath::Max(0.25f, Want), MixOut[0], MixOut[1]);
        for (int32 C = 0; C < 2; ++C)
        {
            float Mix = MixOut[C];
            if (bLift)
                Mix = Lift.Run(C, Mix);
            Sum += Mix * Mix;
            if (OutPflL && OutPflR && bCuePfl.load(std::memory_order_relaxed))
            {
                if (C == 0)
                    *OutPflL += Mix;
                else
                    *OutPflR += Mix;
            }
            (C ? R : L) += Mix * Now4[4];
        }
        ++Count;
    }

    void End()
    {
        if (FMath::Abs(Todo) > 1e-6)
        {
            double Was = Push.load();
            while (!Push.compare_exchange_weak(Was, Was + Todo))
            {
            }
        }
        if (Song)
        {
            Heard = (Home >= 0 ? Home : Frame) / Song->SampleRate;
            SlipHeard = SlipFrame >= 0.0 ? (SlipFrame / Song->SampleRate) : -1.0;
        }
        Speed = Spin;
        Loud = Count ? FMath::Sqrt(Sum / Count) : 0.f;
    }

    void Shove(double Sec)
    {
        double Was = Push.load();
        while (!Push.compare_exchange_weak(Was, Was + Sec))
        {
        }
    }

    /** How much of this deck reaches the room, 0 to 1. */
    float Reaches() const
    {
        return bRun ? FMath::Pow(Fader.load(), 1.4f) * Cross * FMath::Min(1.f, Trim.load()) : 0.f;
    }

    /** How much of its bass is left, 0 to 1: the low knob and the filter together. */
    float Bass() const
    {
        const float LVal = bKillLow.load(std::memory_order_relaxed) ? 0.f : Low.load();
        return FMath::Min(1.f, LVal) * (1 - FMath::SmoothStep(.22f, .55f, Color.load()));
    }

    /** The filter knob, 0 to 1 on the unit: a small dead spot in the middle, so centre is really off. */
    static float Tint(float V)
    {
        const float X = V * 2 - 1, A = FMath::Abs(X);
        return A < .03f ? 0.f : FMath::Sign(X) * (A - .03f) / .97f;
    }

    static float Knob(float V)
    {
        return V < .5f ? FMath::Square(V * 2) : 1 + (V - .5f) * 2;
    } // EQ and trim: nothing, normal in the middle, twice as loud (6 dB) at the end
private:
    FBoothLift Lift;
    const int16* P = nullptr;
    int32 Ch = 2;
    int64 Frames = 0;
    double Home = -1, Step = 1, Todo = 0, Move = 0, OldAt = 0;
    float Old = 0;
    bool bGo = false, bHeld = false, bWantKeyLock = false;
    int32 ActiveColorMode = 0;
    float Set = 0, Want = 1, Spin = 0, Eq = 0, Sum = 0, SongBpm = 124.f, Goal[5] = {1, 1, 1, 1, 1},
          Now4[5] = {1, 1, 1, 1, 1};
    int32 Count = 0;
    FBoothSplit Bot[2], Top[2];
    FBoothSweep Sweep;
    BoothFxRack::FBoothColorFx ColorFx;
    TUniquePtr<FBoothKeyLock> KeyLock;
};
