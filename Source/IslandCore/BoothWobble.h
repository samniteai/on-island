// What the drinks do to the sound: a filter that slowly closes a little and opens again, like someone resting a
// finger on the filter knob. You hear the hats go soft and come back. It never gets muffled, never moves the pitch
// or the timing, and the bass and the voices stay as they are.
#pragma once
#include "CoreMinimal.h"
#include <atomic>

struct FBoothWobble
{
    static inline std::atomic<float> Drunk{0.f}; // 0 sober, 1 = seven shots
    static constexpr float
        Deep = 2.2f,
        Curve = 1.4f,
        Swell = 11.f; // how far it closes at seven shots (octaves down from 18 kHz: 2.2 is 3.9 kHz), how much of
                      // that waits for the later shots, and how long one closing and opening takes (seconds)

    void Run(float* Out, int32 Num, int32 Rate)
    {
        const float Goal = Drunk;
        if (Goal < .0005f && Lv < .0005f)
        {
            Lv = 0;
            return;
        }
        for (int32 I = 0; I + 1 < Num; I += 2)
        {
            Lv += (Goal - Lv) * (1.f / (Rate * .6f));
            if ((I & 31) == 0) // new filter setting every 16 samples
            {
                Phase += 16.0 / Rate / Swell;
                Phase -= FMath::FloorToDouble(Phase);
                const float Shut = .5f - .5f * FMath::Cos(2 * PI * float(Phase));
                // lowest point of the swell: 16 kHz at one shot, 11 kHz at three, 3.9 kHz at seven. At the top it
                // is all the way open
                const float Hz = FMath::Clamp(18000.f * FMath::Pow(2.f, -Deep * Shut * FMath::Pow(Lv, Curve)),
                                              200.f, Rate * .42f);
                G = FMath::Tan(PI * Hz / Rate);
                A1 = 1 / (1 + G * (G + K));
                A2 = G * A1;
                A3 = G * A2;
                Wet = FMath::Min(1.f, Lv * 12);
            }
            for (int32 C = 0; C < 2; ++C)
            {
                const float In = Out[I + C], V3 = In - S2[C], V1 = A1 * S1[C] + A2 * V3,
                            V2 = S2[C] + A2 * S1[C] + A3 * V3;
                S1[C] = 2 * V1 - S1[C];
                S2[C] = 2 * V2 - S2[C];
                Out[I + C] = FMath::Lerp(In, V2, Wet);
            }
        }
    }

private:
    static constexpr float K = 1.41421356f; // no ring at the edge
    double Phase = 0;
    float Lv = 0, G = 1, A1 = .3f, A2 = .3f, A3 = .3f, Wet = 0, S1[2] = {}, S2[2] = {};
};
