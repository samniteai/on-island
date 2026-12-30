// Order: trim, compressor, drive, split at 115 Hz, boom and decay and their own ceiling on the lows, crunch, scoop,
// damp and transients on the rest, output, dry/wet, and the sine at the very end.

// Safe on the sound thread: no memory taken, no locks, no files. Set() may be called there too, at the start of a
// block; every change glides.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstring>

struct FBoothDrumBusSettings
{
    float Trim = -.31f; // dB, -70 to 0
    float Comp = 0; // 0 or 1
    float Drive = 0; // %, 0 to 100
    float Type = 0; // 0 soft, 1 medium, 2 hard
    float Crunch = 0; // %, 0 to 100
    float Damp = 9200; // Hz, 500 to 20000
    float Transients = 0; // -1 to 1
    float Boom = 37; // %, 0 to 100
    float Freq = 43.6f; // Hz, 30 to 90
    float Decay = 100; // %, 0 to 100
    float Mix = 100; // %, 0 to 100
    float Output = 0; // dB, -40 to 3
    float Overload = 1;
    float On = 1; // 0: the booth sounds as it did before
    float Level = 0; // dB on top of what comes out, for the booth only
    float Ride = 0; // where loud lows start to be held back, 1 = full. 0 turns it off
    float Weight = 0; // dB on the lows after their own ceiling
    // ---- MEASURED, all at Boom 37 %, Decay 100 %
    float BoomRing = .162f; // seconds until a quiet boom is 60 dB down
    float BoomDepth = .953f; // how much of the ringing low pass is taken out of the lows. It sounds like adding:
                             // at 43.6 Hz it comes out 8.5 dB up when quiet and 6.5 dB up at a drop
    float LowRoof = .815f; // the lows' own ceiling, 1 = full
    float Scoop = -4.68f; // dB at 704 Hz, always there

    /** One line of the text file: a name and a number. False if the name means nothing here. */
    bool Read(const char* Name, float Value)
    {
        const struct
        {
            const char* Key;
            float* To;
            float Least, Most;
        } Lines[] = {{"trim_db", &Trim, -70, 0},
                     {"comp", &Comp, 0, 1},
                     {"drive", &Drive, 0, 100},
                     {"type", &Type, 0, 2},
                     {"crunch", &Crunch, 0, 100},
                     {"damp_hz", &Damp, 500, 20000},
                     {"transients", &Transients, -1, 1},
                     {"boom", &Boom, 0, 100},
                     {"freq_hz", &Freq, 30, 90},
                     {"decay", &Decay, 0, 100},
                     {"mix", &Mix, 0, 100},
                     {"output_db", &Output, -40, 3},
                     {"crunch_from_overload", &Overload, 0, 3},
                     {"on", &On, 0, 1},
                     {"booth_level_db", &Level, -12, 6},
                     {"ride", &Ride, 0, 4},
                     {"weight_db", &Weight, 0, 6},
                     {"measured_boom_ring_s", &BoomRing, .03f, 2},
                     {"measured_boom_depth", &BoomDepth, 0, 2},
                     {"measured_low_roof", &LowRoof, .2f, 4},
                     {"measured_scoop_db", &Scoop, -12, 0}};

        for (const auto& Line : Lines)
            if (!std::strcmp(Line.Key, Name))
            {
                if (Value == Value)
                    *Line.To = std::min(Line.Most, std::max(Line.Least, Value));
                return true;
            }
        return false;
    }
};

struct FBoothDrumBus
{
    // ---- MEASURED
    static constexpr float LowSplit = 115.1f, HighSplit = 7961.f; // Hz, both 24 dB an octave
    static constexpr float LowGain = .891f, MidGain = 1.256f,
                           HighGain = .851f; // of the three bands (LowGain at Boom 37 %)
    static constexpr float ScoopAt = 703.9f, ScoopWide = .505f; // Hz, and how wide (Q)
    static constexpr float BoomLean = 7.85e-4f; // how a loud boom holds itself back
    // ---- GUESS
    static constexpr float DriveDb = 30.f, DriveBack = .55f,
                           HardBass = 4.f; // dB of push at 100 %, how much of it is taken back afterwards, and the
                                           // bass boost of the hard type (dB)
    static constexpr float CompAt = .18f, CompRatio = 3.f,
                           CompMake = 2.f; // where the compressor starts (-15 dB), its ratio and its makeup (6 dB)
    static constexpr float RideStay = .015f, RideBack = .080f, RideIn = .003f, RideOut = .004f;
    // ---- how it sits in the game
    static constexpr float Full = 1.f;
    static constexpr float Over = 4.6f; // MEASURED: how many dB that song goes over full at its loudest. Every 1 of
                                        // "crunch_from_overload" above 1 pushes in as many again
    static constexpr int Times = 4, Taps = 24,
                         Early =
                             Taps; // oversampling, filter length per phase, and the delay of one stage in samples
    static constexpr int Latency = 2 * Early; // of the whole box, in samples: 1 ms at 48 kHz

    void Init(float InRate)
    {
        Rate = InRate;
        std::memset(&S, 0, sizeof(S));
        Kernel();
        Slide = 1 - std::exp(-1 / (.030f * Rate));
        Fast = std::exp(-1 / (.0008f * Rate));
        bFresh = true;
        Near = Peak = Insert = 0;
        Set(Is); // Unreal starts the sound, and with it this, after the text file was read
    }

    /** From the text file, before or after Init. Everything glides there in some 100 ms; the drive type switches at
     * once. */
    void Set(const FBoothDrumBusSettings& In)
    {
        Is = In;
        const auto Db = [](float D) {
            return std::pow(10.f, D / 20);
        };
        const float B = In.Boom / 37,
                    Less = std::min(
                        1.f,
                        B); // only 37 % is measured. Below it the boom fades away, above it it rings longer: GUESS
        Goal[Trim] = Db(In.Trim);
        Goal[Comp] = In.Comp > .5f ? 1.f : 0.f;
        Goal[Drive] = Db(In.Drive * .01f * DriveDb);
        Goal[Back] = Db(-In.Drive * .01f * DriveDb * DriveBack);
        Goal[Crunch] = In.Crunch * .01f;
        Goal[Damp] = 1 - std::exp(-6.2831853f * In.Damp / Rate);
        Goal[Shape] = In.Transients;
        Goal[Freq] = In.Freq;
        Goal[Ring] = std::max(.5f, In.BoomRing * 3.14159265f * In.Freq / 6.9078f * std::max(1.f, B));
        Goal[Boom] = In.BoomDepth * Less;
        Goal[Low] = 1 + (LowGain - 1) * Less;
        Goal[LowTop] = In.LowRoof;
        Goal[Dip] = In.Scoop;
        Goal[Mids] = MidGain;
        Goal[Highs] = HighGain;
        Goal[Swell] = 1.57079633f;
        Goal[Decay] = 1 - In.Decay * .01f;
        Goal[Mix] = In.Mix * .01f;
        Goal[Out] = Db(In.Output);
        Goal[Push] = Db(std::max(0.f, In.Overload - 1) * Over);
        Goal[Bite] = std::min(1.f, In.Overload);
        Goal[Ride] = In.Ride > 0 ? 1.f : 0.f;
        Goal[Weight] = Db(In.Weight);
        Goal[Level] = Db(In.Level);
        Type = int(In.Type + .5f);
        bOn = In.On > .5f;
    }

    bool Active() const { return bOn; }

    /** One sample of both sides. Booth: 1 between the monitors, where all of it is heard, 0 out in the room, where
       the song comes through as it is. On the way out the knobs themselves go to nothing. Fading from one sound to
       the other would hollow it: the box turns the phase of the bass, and half of each took 5 dB out at 150 Hz. */
    inline void Run(float& L, float& R, float Booth)
    {
        if (!bOn)
        {
            Near = 0;
            return;
        }
        // Keep the filters warm but return the original samples during the menu and flight.
        // A short, latency-matched handoff precedes the existing 60 ms parameter glide.
        Insert = std::clamp(Insert + (Booth > 0 ? 1.f : -1.f) / (.008f * Rate), 0.f, 1.f);
        Near += (Booth - Near) * Slide * .5f;
        if ((S.Count++ & 15) == 0)
            Block();
        float In[2] = {L, R}, X[2];
        for (int C = 0; C < 2; ++C)
        {
            if (Broken(In[C]))
                In[C] = 0;
            X[C] = In[C] * (1 / Full);
            S.Dry[C][S.Count & Hold] = X[C];
            X[C] = X[C] * Now.V[Trim] + Tiny;
        }
        // a fixed compressor, before the distortion
        if (Now.V[Comp] > .001f)
        {
            const float Loud = std::max(std::fabs(X[0]), std::fabs(X[1]));
            S.Hear += (Loud - S.Hear) * (Loud > S.Hear ? CompUp : CompDown);
            const float G = (S.Hear > CompAt ? std::pow(S.Hear / CompAt, 1 / CompRatio - 1) : 1.f) * CompMake,
                        K = 1 + (G - 1) * Now.V[Comp];
            X[0] *= K;
            X[1] *= K;
        }
        float Lows[2], Rest[2];
        for (int C = 0; C < 2; ++C)
        {
            float Hi, Lp, Bp;
            if (Type == 2)
            {
                S.Shelf[C].Run(X[C], Bass, Lp, Bp);
                X[C] += Lp * HardMore;
            }
            float Up[Times];
            S.Drive[C].Raise(X[C], K4, Up);
            if (Type || Now.V[Drive] > 1.0001f)
                for (float& U : Up)
                    U = Bend(U * Now.V[Drive], C) * Now.V[Back];
            X[C] = S.Drive[C].Lower(Up, K4);
            Cross(S.Split[C], X[C], AtLow, Lows[C], Rest[C]);
            // ---- the lows: what is left when a ringing low pass is taken out of them
            float& B = S.Boom[C][0];
            float& M = S.Boom[C][1];
            B += Turn * (Lows[C] - B * Loss - M);
            M += Turn * B;
            M -= M * std::min(.5f, M * M * Lean);
            Lows[C] = (Lows[C] - M * Now.V[Boom]) * Now.V[Low];
            // ---- the rest: crunch, the scoop and damp
            float Mid;
            Cross(S.Top[C], Rest[C], AtHigh, Mid, Hi);
            S.Dip[C].Run(Mid, Dish, Lp, Bp);
            Mid += Bp * DishGain;
            if (Now.V[Crunch] > .0005f)
            {
                const float A = 1 + 7 * Now.V[Crunch], W = std::sin(std::max(-4.7f, std::min(4.7f, Mid * A)));
                Mid += (W * (.35f + .65f / A) - Mid) * Now.V[Crunch];
            }
            S.Damp[C] += (Mid * Now.V[Mids] + Hi * Now.V[Highs] - S.Damp[C]) * Now.V[Damp];
            Rest[C] = S.Damp[C];
        }
        const float Deep = std::max(std::fabs(Lows[0]), std::fabs(Lows[1])),
                    Thin = std::max(std::fabs(Rest[0]), std::fabs(Rest[1]));
        S.Env = std::max(Deep, S.Env * EnvFall);
        S.Peak = std::max(S.Env, S.Peak * TopFall);
        if (S.Env < 1e-6f)
            S.Env = 0;
        if (S.Peak < 1e-6f)
            S.Peak = 0;
        S.Quick = std::max(Thin, S.Quick * Fast);
        S.Hit += (S.Quick - S.Hit) * (S.Quick > S.Hit ? HitUp : HitDown);
        S.Slow += (S.Quick - S.Slow) * (S.Quick > S.Slow ? SlowUp : SlowDown);
        if (Deep >= S.Crest)
        {
            S.Crest = Deep;
            S.Stay = Stay;
        }
        else if (S.Stay > 0)
            --S.Stay;
        else
            S.Crest -= S.Crest * CrestFall;
        S.Under += (Down - S.Under) * (Down > S.Under ? DownFast : UpFast);
        const float Held = Short * (1 - S.Under);
        for (int C = 0; C < 2; ++C)
        {
            // ---- the lows bend under their own ceiling, everything adds up, and the sum bends under full
            const float LowIn = Lows[C] * Held, Bent = Now.V[LowTop] / Now.V[Push];
            X[C] = ((LowIn + (Bent * Sine(LowIn / Bent) - LowIn) * Now.V[Bite]) * Now.V[Weight] + Rest[C] * Snap) *
                   Now.V[Out];
            const float Mixed = S.Dry[C][(S.Count - Early) & Hold];
            X[C] = Mixed + (X[C] - Mixed) * Now.V[Mix];
            Peak = std::max(Peak * .9999f, std::fabs(X[C] * Now.V[Push]));
            float Up[Times];
            S.Over[C].Raise(X[C] * Now.V[Push] * Now.V[Swell], K4, Up);
            for (float& U : Up)
                U += (Sine(U) - U) * Now.V[Bite];
            (C ? R : L) = S.Over[C].Lower(Up, K4) * Settle * Full * Now.V[Level];
            if (Insert < 1.f)
            {
                const float Clean = S.Dry[C][(S.Count - Latency) & Hold] * Full;
                float& Out = C ? R : L;
                Out = Insert == 0.f ? Clean : Clean + (Out - Clean) * Insert;
            }
        }
    }

    float Insert = 0.f;
    float Near = 0; // how much of it is heard right now, 0 to 1. The loudness stage behind it gives way by as much
    FBoothDrumBusSettings Is;
    float Peak = 0; // how far over full the sum goes before the last bend, 1 = full. For the tests

private:
    enum EKnob
    {
        Trim,
        Comp,
        Drive,
        Back,
        Crunch,
        Damp,
        Shape,
        Boom,
        Low,
        LowTop,
        Dip,
        Freq,
        Ring,
        Decay,
        Mix,
        Out,
        Push,
        Bite,
        Level,
        Mids,
        Highs,
        Swell,
        Ride,
        Weight,
        Knobs
    };

    struct FKnobs
    {
        float V[Knobs] = {};

        float& operator[](int N) { return V[N]; }
    } Goal, Set2, Now;

    static constexpr unsigned Hold = 127;
    static constexpr float Tiny = 1e-18f; // Tiny keeps the filters out of the slow, almost-zero numbers

    struct FCut
    {
        float A1 = 0, A2 = 0, A3 = 0, K = 1;

        void Set(float Hz, float InRate, float InK)
        {
            const float G = std::tan(3.14159265f * std::min(Hz, InRate * .45f) / InRate);
            K = InK;
            A1 = 1 / (1 + G * (G + K));
            A2 = G * A1;
            A3 = G * A2;
        }
    };

    struct FTwo
    {
        float Z[2];

        inline void Run(float In, const FCut& Q, float& Lo, float& Band)
        {
            const float V3 = In - Z[1], V1 = Q.A1 * Z[0] + Q.A2 * V3, V2 = Z[1] + Q.A2 * Z[0] + Q.A3 * V3;
            Z[0] = 2 * V1 - Z[0];
            Z[1] = 2 * V2 - Z[1];
            Lo = V2;
            Band = V1;
        }
    }; // a two-pole filter that may be turned while it runs

    /** Cuts sound in two, 24 dB an octave each way; the halves add back up. */
    static inline void Cross(FTwo* T, float In, const FCut& Q, float& Lo, float& Hi)
    {
        float L1, B1, L2, B2, L3, B3;
        T[0].Run(In, Q, L1, B1);
        T[1].Run(L1, Q, L2, B2);
        const float H1 = In - Q.K * B1 - L1;
        T[2].Run(H1, Q, L3, B3);
        Lo = L2;
        Hi = H1 - Q.K * B3 - L3;
    }

    /** The bend itself: a quarter of a sine up to full, flat from there. The curve is good to 4 millionths. */
    static inline float Sine(float X)
    {
        const float T = std::max(-1.57079633f, std::min(1.57079633f, X)), Q = T * T;
        return T * (1 + Q * (-.16666657f + Q * (.0083330255f + Q * (-1.9807414e-4f + Q * 2.6019031e-6f))));
    }

    static inline bool Broken(float X)
    {
        unsigned U;
        std::memcpy(&U, &X, 4);
        return (U & 0x7f800000u) == 0x7f800000u;
    } // no number at all. Asked of the bits, because Unreal's fast maths lets the compiler skip isfinite

    struct FOver // four times the rate and back, straight in phase
    {
        float A[2 * Taps + 2], B[2 * (Taps * Times + 4)];
        int At, Bt;

        inline void Raise(float In, const float* K, float* Up)
        {
            constexpr int N = Taps + 1;
            At = At ? At - 1 : N - 1;
            A[At] = A[At + N] = In;
            const float* X = A + At;
            float Sum[Times] = {};
            for (int I = 0; I < Taps; ++I)
                for (int P = 0; P < Times; ++P)
                    Sum[P] +=
                        K[I * Times + P] *
                        X[I]; // four at a time, so the compiler can do them at once without Unreal's fast maths
            Sum[0] += K[Taps * Times] * X[Taps];
            for (int P = 0; P < Times; ++P)
                Up[P] = Sum[P] * Times;
        }

        inline float Lower(const float* Up, const float* K)
        {
            constexpr int N = Taps * Times + 4;
            for (int P = 0; P < Times; ++P)
            {
                Bt = Bt ? Bt - 1 : N - 1;
                B[Bt] = B[Bt + N] = Up[P];
            }
            const float* X = B + Bt + Times - 1;
            float Sum[4] = {};
            for (int I = 0; I < Taps * Times; I += 4)
                for (int P = 0; P < 4; ++P)
                    Sum[P] += K[I + P] * X[I + P];
            return Sum[0] + Sum[1] + Sum[2] + Sum[3] +
                   K[Taps * Times] *
                       X[Taps * Times]; // read at the first of the four, so there and back is exactly Taps samples
        }
    };

    struct FState
    {
        float Dry[2][Hold + 1];
        FOver Drive[2], Over[2];
        FTwo Shelf[2], Split[2][3], Top[2][3], Dip[2];
        float Boom[2][2], Damp[2], Lim[2];
        float Hear, Env, Peak, Quick, Hit, Slow, Crest, Under;
        int Stay;
        unsigned Count;
    } S;

    float K4[Taps * Times + 1] = {}, Rate = 48000, Slide = 0, Fast = 0, CompUp = 0, CompDown = 0, EnvFall = 0,
                            TopFall = 0, HitUp = 0, HitDown = 0, SlowUp = 0, SlowDown = 0, LimFall = 0, Short = 1,
                            Snap = 1, HardMore = 0, Turn = 0, Loss = 0, Lean = 0, DishGain = 0, Settle = 1,
                            Down = 0, DownFast = 0, UpFast = 0, CrestFall = 0;
    int Type = 0, Stay = 0;
    bool bOn = true, bFresh = true;
    FCut Bass, AtLow, AtHigh, Dish;

    void Kernel() // a windowed sinc: flat to 19 kHz, silent from 29 kHz
    {
        constexpr int N = Taps * Times;
        double Sum = 0;
        const double Hz = .5 / Times;
        const auto Bessel = [](double X) {
            double T = 1, Y = 1;
            for (int I = 1; I < 30; ++I)
            {
                T *= X / (2 * I) * X / (2 * I);
                Y += T;
            }
            return Y;
        };
        for (int I = 0; I <= N; ++I)
        {
            const double T = I - N / 2,
                         W = Bessel(7. * std::sqrt(std::max(0., 1 - T * T / (N * N / 4.)))) / Bessel(7.),
                         V = I == N / 2 ? 2 * Hz
                                        : std::sin(2 * 3.141592653589793 * Hz * T) / (3.141592653589793 * T);
            K4[I] = float(V * W);
            Sum += K4[I];
        }
        for (float& K : K4)
            K = float(K / Sum);
    }

    void Block() // every 16 samples: glide the knobs, set the filters
    {
        // Every knob where it does nothing, in the order of EKnob. -1: stays,
        // it has nothing to do by then.
        static constexpr float Nothing[Knobs] = {1,  0, 1, 1, 0, 1, 0, 0, 1, -1, 0, -1,
                                                 -1, 0, 1, 1, 1, 0, 1, 1, 1, 1,  0, 1};
        const float G = bFresh ? 1 : 1 - std::pow(1 - Slide, 16.f);
        for (int N = 0; N < Knobs; ++N)
        {
            Set2.V[N] += (Goal.V[N] - Set2.V[N]) * G;
            Now.V[N] = Nothing[N] < 0 ? Set2.V[N] : Nothing[N] + (Set2.V[N] - Nothing[N]) * Near;
        }
        bFresh = false;
        const auto Pole = [this](float Sec) {
            return 1 - std::exp(-1 / (Sec * Rate));
        };
        constexpr float Root = 1.41421356f;
        CompUp = Pole(.002f);
        CompDown = Pole(.090f);
        EnvFall = 1 - Pole(.030f);
        TopFall = 1 - Pole(.450f);
        HitUp = Pole(.0008f);
        HitDown = Pole(.025f);
        SlowUp = Pole(.025f);
        SlowDown = Pole(.160f);
        LimFall = std::exp(-1 / (.004f * Rate * Times));
        Stay = int(RideStay * Rate);
        CrestFall = Pole(RideBack);
        DownFast = Pole(RideIn);
        UpFast = Pole(RideOut);
        if (S.Crest < 1e-6f)
            S.Crest = 0;
        if (S.Under < 1e-6f)
            S.Under = 0;
        Down = Now.V[Ride] > 0 && S.Crest > Is.Ride ? 1 - std::pow(Is.Ride / S.Crest, Now.V[Ride]) : 0.f;
        Bass.Set(90, Rate, Root);
        AtLow.Set(LowSplit, Rate, Root);
        AtHigh.Set(HighSplit, Rate, Root);
        HardMore = std::pow(10.f, HardBass / 20) - 1;
        Turn = 6.2831853f * Now.V[Freq] / Rate;
        Loss = 1 / Now.V[Ring];
        Lean = BoomLean * 44100 / Rate;
        const float A = std::pow(10.f, Now.V[Dip] / 40);
        Dish.Set(ScoopAt, Rate, 1 / (A * ScoopWide));
        DishGain = (A * A - 1) / (A * ScoopWide);
        Settle = std::pow(Now.V[Push], -.75f); // more crunch shouldn't also mean much louder, or much quieter
        Short = Now.V[Decay] < .001f || S.Peak < 1e-4f
                    ? 1.f
                    : std::pow(std::max(S.Env / S.Peak, 1e-3f),
                               3 * Now.V[Decay]); // below 100 % the tail of every low note falls faster, its front
                                                  // stays. GUESS
        const float T = Now.V[Shape];
        if (std::fabs(T) < .001f || S.Slow < 1e-5f)
            Snap = 1;
        else
        {
            const float Way = std::log2(std::max(1e-3f, S.Hit / S.Slow)), Front = std::max(0.f, Way),
                        Tail = std::max(0.f, -Way);
            Snap = std::exp2(std::max(-3.f, std::min(1.5f, std::fabs(T) * .9f * Front + T * .8f * Tail)));
        } // up: more front and more tail. Down: more front, less tail. GUESS
    }

    inline float Bend(
        float X, int C) // GUESS, all three. With drive at 0 the soft one does nothing at all: that much is measured
    {
        if (Type == 1)
        {
            S.Lim[C] = std::max(std::fabs(X), S.Lim[C] * LimFall);
            return S.Lim[C] > .7f ? X * (.7f + .3f * (1 - 1 / (1 + (S.Lim[C] - .7f) / .3f))) / S.Lim[C] : X;
        } // medium: a limiter so quick that it bends the wave itself
        if (Type == 2)
            return std::max(-1.f, std::min(1.f, X)); // hard: a plain clip
        const float K = 1 - 1 / (Now.V[Drive] * Now.V[Drive]);
        return X + (Sine(X * 1.57079633f) - X) * K; // soft: the same sine as at the end
    }
};
