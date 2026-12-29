// While a guest says a line, the music makes a little room where words live (around 2 kHz). At rest it changes
// nothing, not one bit. It also measures how loud the music is there, so the line can sit just right against it
// (BoothTalk.h)
#pragma once
#include "CoreMinimal.h"
#include <atomic>

struct FBoothDip
{
    static inline std::atomic<float> Want{0}, Music{0},
        MusicAll{0}; // Want: how much to take off, 0 to 1 of the band. Music: its power from 500 Hz to 4 kHz,
                     // before the master limiter. MusicAll: the same for everything, weighed like an ear

    void Run(float& L, float& R, int32 Rate)
    {
        if (Hz != Rate)
        {
            Hz = Rate;
            const float W = 2 * PI * 2000 / Rate, A = FMath::Sin(W) / (2 * .7f);
            B0 = A / (1 + A);
            C1 = -2 * FMath::Cos(W) / (1 + A);
            C2 = (1 - A) / (1 + A);
        }
        // A 4 dB dip starts with only 0.000051 at 48 kHz. Snapping this
        // to zero on attack prevents the filter from ever engaging.
        const float Target = Want.load();
        Now += (Target - Now) * (1 / (.15f * Hz));
        if (Target == 0 && Now < 1e-4f)
            Now = 0;
        float* X[2] = {&L, &R};
        for (int32 C = 0; C < 2; ++C)
        {
            const float In = *X[C], Y = B0 * In + S[C][0];
            S[C][0] = S[C][1] - C1 * Y;
            S[C][1] = -B0 * In - C2 * Y;
            if (Now > 0)
                *X[C] = In - Now * Y;
        }
    }

private:
    int32 Hz = 0;
    float Now = 0, B0 = 0, C1 = 0, C2 = 0, S[2][2] = {};
};

/** Power from 500 Hz to 4 kHz, over about a second and a half: how much there is to talk against. */
struct FBoothBand
{
    float Power = 0, All = 0; // All: every pitch, weighed roughly like the usual loudness measure

    FORCEINLINE void Add(float L, float R, int32 Rate)
    {
        if (Hz != Rate)
        {
            Hz = Rate;
            H = 1 - FMath::Exp(-2 * PI * 430 / Rate);
            D = 1 - FMath::Exp(-2 * PI * 50 / Rate);
            U = 1 - FMath::Exp(-2 * PI * 1500 / Rate);
            T = 1 - FMath::Exp(-2 * PI * 5200 / Rate);
        }
        const float In[2] = {L, R};
        float P = 0, E = 0;
        for (int32 C = 0; C < 2; ++C)
        {
            float V = In[C];
            Deep[C] += (V - Deep[C]) * D;
            const float W = V - Deep[C];
            Up[C] += (W - Up[C]) * U;
            const float Q = W + .58f * (W - Up[C]);
            E += Q * Q * .5f;
            for (int32 K = 0; K < 2; ++K)
            {
                Lo[C][K] += (V - Lo[C][K]) * H;
                V -= Lo[C][K];
            }
            for (int32 K = 0; K < 2; ++K)
            {
                Hi[C][K] += (V - Hi[C][K]) * T;
                V = Hi[C][K];
            }
            P += V * V * .5f;
        }
        Power += (P - Power) * (1 / (1.5f * Hz));
        All += (E - All) * (1 / (1.5f * Hz));
    }

private:
    int32 Hz = 0;
    float H = 0, T = 0, D = 0, U = 0, Deep[2] = {}, Up[2] = {}, Lo[2][2] = {}, Hi[2][2] = {};
};
