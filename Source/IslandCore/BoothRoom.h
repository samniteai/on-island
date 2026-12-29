// The club itself, as an echo: a room about 25 by 17 metres and 8 high, full of people. First the separate bounces
// off the ceiling, the side walls and the back wall, then a dense tail of a second and a half that loses its top
// first, the way air and clothes swallow it. The kick stays out of it, or the whole room turns to mud. A club under
// the open sky (Open = 1) has no such room: one short bounce off the shell of the stage, then a late, soft slap off
// the buildings across the terrace, and next to no tail.
#pragma once
#include "CoreMinimal.h"
#include <atomic>

struct FBoothRoom
{
    // ROOM SIX. Mirror the monitor about each room plane in game cm.
    // The direct sound already reaches the rail through the dry path. Odd
    // taps take the opposite input, matching the crossfeed in Run().
    static int32 LoftTap(int32 Side, int32 N, int32 InRate)
    {
        const float SourceY = ((Side + N) & 1) ? 131.f : -131.f;
        const float WallY = Side ? 490.f : -845.f;
        // Roof, back glazing, both monitors on this side wall, rear corner,
        // then the far wall via the roof so the ray clears the open passage.
        const float X = N == 1 || N == 4 ? 2.f * -590 + 33 : N == 5 ? 2.f * 1540 + 33 : -33.f;
        const float Y = N >= 2 && N <= 4 ? 2.f * WallY - SourceY : SourceY;
        const float Z = N == 0 || N == 5 ? 2.f * 342 - 140 : 140.f;
        const float Direct = FMath::Sqrt(FMath::Square(301.f) + FMath::Square(131.f) + FMath::Square(28.f));
        const float Path = FMath::Sqrt(FMath::Square(X + 334.f) + FMath::Square(Y) + FMath::Square(Z - 168.f));
        return FMath::RoundToInt((Path - Direct) * InRate / 34300.f);
    }

    void Init(int32 InRate, float Seconds = 1.55f, float InSkyScale = 1.f, bool bLoft = false,
              float InTravelSky = -1.f)
    {
        Rate = InRate;
        SkyScale = InSkyScale;
        const float K = Rate / 48000.f;
        static const int32 Long[8] = {1433, 1601, 1867, 2053, 2251, 2399, 2617, 2903},
                           Mix[2][4] = {{229, 173, 613, 449}, {251, 191, 571, 487}};
        static const float Bounce[2][6] = {{13.7f, 29.3f, 43.1f, 61.7f, 83.9f, 117.3f},
                                           {17.9f, 34.7f, 39.7f, 67.3f, 91.1f, 123.1f}},
                           Yard[2][3] = {{11.3f, 149.f, 243.f}, {14.9f, 131.f, 228.f}};
        static const float Level[2][6] = {{.62f, .50f, .42f, .36f, .30f, .34f},
                                          {.56f, .47f, .39f, .31f, .23f, .16f}};
        for (int32 N = 0; N < 6; ++N)
            How[N] = Level[bLoft ? 1 : 0][N];
        // At 192 kHz the longest feedback line and the far-wall path would
        // wrap into the first few milliseconds. Grow only this room's rings.
        Size = 8192;
        if (bLoft)
            while (Size <= Long[7] * K + 1.f)
                Size *= 2;
        for (int32 I = 0; I < 8; ++I)
        {
            Len[I] = FMath::RoundToInt(Long[I] * K);
            Line[I].Init(0.f, Size);
            Low[I] = 0;
            Keep[I] = FMath::Pow(10.f, -3.f * Len[I] / (Rate * Seconds));
        }
        for (int32 S = 0; S < 2; ++S)
        {
            Past[S].Init(0.f, Size * 2);
            for (int32 N = 0; N < 6; ++N)
            {
                Tap[S][N] = bLoft ? LoftTap(S, N, Rate) : FMath::RoundToInt(Bounce[S][N] * .001f * Rate);
            }
            for (int32 N = 0; N < 3; ++N)
                TapOpen[S][N] = FMath::Min(Size * 2 - 1, FMath::RoundToInt(Yard[S][N] * .001f * Rate));
            Slap[S] = 0;
            for (int32 N = 0; N < 4; ++N)
            {
                Smear[S][N].Init(0.f, FMath::RoundToInt(Mix[S][N] * K));
                SmearAt[S][N] = 0;
            }
            Cut1[S] = Cut2[S] = Top[S] = Soft[S] = 0;
        }
        Bass = 1 - FMath::Exp(-2 * PI * (bLoft ? 185.f : 150.f) / Rate);
        Air = 1 - FMath::Exp(-2 * PI * (bLoft ? 5900.f : 6500.f) / Rate);
        Wall = 1 - FMath::Exp(-2 * PI * (bLoft ? 3650.f : 4200.f) / Rate);
        Damp = 1 - FMath::Exp(-2 * PI * (bLoft ? 5250.f : 7000.f) / Rate);
        Haze = 1 - FMath::Exp(-2 * PI * 2600.f / Rate);
        TravelSky = InTravelSky;
        Sky = SkyTarget();
        At = 0;
        Swing = 0;
    }

    float SkyTarget() const
    {
        return (TravelSky < 0.f ? Open.load(std::memory_order_relaxed) : TravelSky) * SkyScale;
    }

    /** Takes one sample of each side, gives back only the echo. */
    FORCEINLINE void Run(float L, float R, float& OutL, float& OutR)
    {
        const int32 M = Size - 1, M2 = Size * 2 - 1;
        const float In[2] = {L, R};
        float X[2], Early[2] = {};
        for (int32 S = 0; S < 2; ++S)
        {
            Cut1[S] += (In[S] - Cut1[S]) * Bass;
            const float A = In[S] - Cut1[S];
            Cut2[S] += (A - Cut2[S]) * Bass;
            Top[S] += (A - Cut2[S] - Top[S]) * Air;
            X[S] = Top[S];
            Past[S][At & M2] = X[S];
        }
        for (int32 S = 0; S < 2; ++S)
        {
            float E = 0;
            for (int32 N = 0; N < 6; ++N)
                E += Past[(S + N) & 1][(At - Tap[S][N]) & M2] * How[N] * (N == 2 || N == 5 ? -1.f : 1.f);
            Soft[S] += (E - Soft[S]) * Wall;
            Early[S] = Soft[S];
        }
        Sky += (SkyTarget() - Sky) * .0005f;
        static const float HowOpen[3] = {.34f, .26f, .17f};
        if (Sky > .001f)
            for (int32 S = 0; S < 2; ++S)
            {
                float E = 0;
                for (int32 N = 0; N < 3; ++N)
                    E += Past[(S + N) & 1][(At - TapOpen[S][N]) & M2] * HowOpen[N];
                Slap[S] += (E - Slap[S]) * Haze;
                Early[S] += (Slap[S] - Early[S]) * Sky;
            }
        for (int32 S = 0; S < 2; ++S)
            for (int32 N = 0; N < 4; ++N)
            {
                TArray<float>& B = Smear[S][N];
                int32& P = SmearAt[S][N];
                const float D = B[P], V = X[S] + D * .62f;
                X[S] = D - V * .62f;
                B[P] = V;
                if (++P >= B.Num())
                    P = 0;
            }
        if ((At & 31) == 0)
        {
            Swing += 32.f / Rate;
            if (Swing > 1000)
                Swing -= 1000;
            for (int32 I = 0; I < 8; ++I)
                Drift[I] = 20.f + 20.f * FMath::Sin(2 * PI * Swing * (.31f + .083f * I) + I * 1.7f);
        } // the lines breathe a little, so nothing rings
        float Y[8];
        for (int32 I = 0; I < 8; ++I)
        {
            const float B = Len[I] - 40 + Drift[I];
            const int32 J = int32(B);
            const float T = B - J, V = FMath::Lerp(Line[I][(At - J) & M], Line[I][(At - J - 1) & M], T);
            Low[I] += (V - Low[I]) * Damp;
            Y[I] = Low[I] * Keep[I];
        }
        const float Tail = .42f * (1 - .93f * Sky);
        OutL = (Y[0] - Y[2] + Y[4] - Y[6] + .5f * (Y[1] - Y[5])) * Tail;
        OutR = (Y[1] - Y[3] + Y[5] - Y[7] + .5f * (Y[2] - Y[4])) * Tail;
        OutL += Early[0];
        OutR += Early[1];
        for (int32 H = 1; H < 8; H <<= 1)
            for (int32 I = 0; I < 8; ++I)
                if (!(I & H))
                {
                    const float A = Y[I], B = Y[I | H];
                    Y[I] = A + B;
                    Y[I | H] = A - B;
                }
        for (int32 I = 0; I < 8; ++I)
            Line[I][At & M] = Y[I] * .35355339f + X[I & 1] * (I & 2 ? -.5f : .5f);
        ++At;
    }

    static inline std::atomic<float> Around{0.f}; // ambient room amount for the crowd and the flight
    static inline std::atomic<float> Open{
        0.f}; // 0 a room with walls and a roof, 1 a stage under the open sky. Every club's show sets it when its
              // level starts (ABoothShow::OpenAir)
private:
    int32 Size = 8192;
    float SkyScale = 1.f, TravelSky = -1.f;
    float How[6] = {};
    TArray<float> Line[8], Smear[2][4], Past[2];
    int32 Len[8] = {}, SmearAt[2][4] = {}, Tap[2][6] = {}, TapOpen[2][3] = {}, Rate = 48000;
    uint32 At = 0;
    float Low[8] = {}, Keep[8] = {}, Drift[8] = {}, Cut1[2] = {}, Cut2[2] = {}, Top[2] = {}, Soft[2] = {},
          Slap[2] = {}, Sky = 0, Haze = 0, Bass = 0, Air = 0, Wall = 0, Damp = 0, Swing = 0;
};
