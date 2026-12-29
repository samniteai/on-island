// Sound that sits around your head, best on headphones. Every speaker, the crowd, the smoke jets and the pour have
// a place in the room; each ear hears them with its own delay and its own head shadow, so they stay put while you
// turn and walk. Nothing ever moves by itself: between the booth monitors the music sits dead centre, and only
// turning your head shifts it. The head model is the public one by Brown and Duda (1998): a round head, plus the
// small echoes of the outer ear.
#pragma once
#include "CoreMinimal.h"
#include <atomic>

struct FBooth8D
{
    static inline std::atomic<float> X{0}, Y{0}, Z{170}, Yaw{0}, Pitch{0},
        Roll{0}; // where your head is, cm and radians, set every frame
    static inline std::atomic<int32> Mode{1}; // 0 plain stereo, 1 every sound stays at its place in the room

    struct FHead
    {
        FVector3f At, Ahead, Right, Up;

        FHead() : At(X, Y, Z)
        {
            const FRotationMatrix44f M(FRotator3f(FMath::RadiansToDegrees(Pitch.load()),
                                                  FMath::RadiansToDegrees(Yaw.load()),
                                                  FMath::RadiansToDegrees(Roll.load())));
            Ahead = M.GetUnitAxis(EAxis::X);
            Right = M.GetUnitAxis(EAxis::Y);
            Up = M.GetUnitAxis(EAxis::Z);
        }

        FVector3f Way(const FVector3f& W) const
        {
            return FVector3f(W | Ahead, W | Right, W | Up).GetSafeNormal(1e-6f, FVector3f(1, 0, 0));
        }

        FVector3f To(const FVector3f& P) const
        {
            FVector3f D = P - At;
            const float Far = D.Size();
            if (Far < 40)
                D += Ahead * (40 - Far);
            return Way(D);
        }
    };
};

/** One spot that makes sound. Aim it once per block, then feed it sample by sample. */
struct FBoothSpot
{
    /** Shade: how hard the head and the outer ear color it. Late: how much later the far ear hears it. 1 is a real
     * head. The music between the monitors takes less of both: with the full delay two speakers cancel each other
     * around 700 Hz and it sounds thin. */
    void Aim(const FVector3f& D, float Gain, int32 Frames, float Rate, float Shade = 1, float Late = 1)
    {
        Fold = .28f * Shade;
        const float Az = FMath::Atan2(D.Y, D.X), El = FMath::Asin(FMath::Clamp(D.Z, -1.f, 1.f)),
                    A = .0875f / 343.f * Rate, W = 2 * 343.f / .0875f, K = 2 * Rate, Rear = FMath::Max(0.f, -D.X);
        static const float PA[5] = {1, 5, 5, 5, 5}, PB[5] = {2, 4, 7, 11, 13}, PD[5] = {1, .5f, .5f, .5f, .5f};
        Low = (W - K) / (W + K);
        for (int32 E = 0; E < 2; ++E)
        {
            const FVector3f Ear(-.17f, E ? .985f : -.985f, 0);
            const float Th = FMath::Acos(FMath::Clamp(D | Ear, -1.f, 1.f)),
                        Al = 1 + Shade * (.05f + .95f * FMath::Cos(Th / 2.618f * PI));
            float G[Many];
            G[0] = 3 + Late * (A + (Th < HALF_PI ? -A * FMath::Cos(Th) : A * (Th - HALF_PI)));
            G[1] = (W + Al * K) / (W + K) * Gain;
            G[2] = (W - Al * K) / (W + K) * Gain;
            G[3] = .55f * Rear * Shade;
            for (int32 P = 0; P < 5; ++P)
                G[4 + P] = G[0] + (PA[P] * FMath::Cos(Az * .5f) * FMath::Sin(PD[P] * (HALF_PI - El)) + PB[P]) *
                                      Rate / 44100.f;
            for (int32 N = 0; N < Many; ++N)
            {
                if (!bAimed)
                    V[E][N] = G[N];
                Go[E][N] = (G[N] - V[E][N]) / FMath::Max(1, Frames);
            }
        }
        bAimed = true;
        Dull = 1 - FMath::Exp(-2 * PI * 4200.f / Rate);
    }

    FORCEINLINE void Add(float In, float& L, float& R)
    {
        Buf[At] = In;
        L += Side(0);
        R += Side(1);
        At = (At + 1) & (Size - 1);
    }

private:
    static constexpr int32 Size = 128, Many = 9;
    float Buf[Size] = {}, V[2][Many] = {}, Go[2][Many] = {}, X1[2] = {}, Y1[2] = {}, Lp[2] = {}, Low = 0,
          Dull = .4f, Fold = .28f;
    int32 At = 0;
    bool bAimed = false;

    FORCEINLINE float Read(float D) const
    {
        const int32 N = int32(D);
        const float T = D - N;
        return FMath::Lerp(Buf[(At - N) & (Size - 1)], Buf[(At - N - 1) & (Size - 1)], T);
    }

    FORCEINLINE float Side(int32 E)
    {
        float* Q = V[E];
        for (int32 N = 0; N < Many; ++N)
            Q[N] += Go[E][N];
        static const float Echo[5] = {.5f, -1, .5f, -.25f, .25f};
        float S = Read(Q[0]);
        for (int32 P = 0; P < 5; ++P)
            S += Fold * Echo[P] * Read(Q[4 + P]);
        const float O = Q[1] * S + Q[2] * X1[E] - Low * Y1[E];
        X1[E] = S;
        Y1[E] = O;
        Lp[E] += (O - Lp[E]) * Dull;
        return FMath::Lerp(O, Lp[E], Q[3]);
    }
};
