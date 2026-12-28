// Slow, seeded eddies in the first few metres of the room, relative to the decks.
#pragma once
#include "BoothGroove.h"
#include <cmath>

namespace BoothAir
{
    constexpr int Count = 16;
    static_assert(Count <= 32, "Each mote owns one bit of VisibleMotes");
    struct FMote { float X, Y, Z, Diameter, Fade; };

    inline float Ramp(float X)
    {
        X = BoothGroove::Clamp(X);
        return X * X * (3.f - 2.f * X);
    }

    inline FMote At(unsigned Seed, float Seconds, float Outside)
    {
        using BoothGroove::Unit;
        const float Period = 7.f + 6.f * Unit(Seed);
        const float Turns = Seconds / Period + Unit(Seed + 1);
        const unsigned Cycle = unsigned(Turns);
        const float Age = Turns - float(Cycle);
        // Reposition in the dark. Even the shortest pass has a one second fade.
        const float Fade = Ramp(Age / .16f) * Ramp((.54f - Age) / .19f);
        if (Fade <= 0.f) return {};
        const unsigned Key = Seed + 1327u * Cycle;
        const float X = 34.f + 342.f * Unit(Key + 2), Y = 660.f * Unit(Key + 3) - 330.f;
        const float T = Seconds * .49f + .011f * Y;  // neighbouring flecks share a current
        const float Wave = Seconds * .84f + .013f * X + Unit(Key + 4);
        return {
            X + 11.f * std::sin(T),
            Y + 15.f * std::cos(T) + (Age - .27f) * Period * (4.f + 9.f * Outside),
            79.f + 119.f * Unit(Key + 5) + 6.f * std::sin(Wave),
            3.6f + 2.4f * Unit(Key + 6), Fade
        };
    }

    inline float DistanceFade(float Cm)
    {
        return Ramp((Cm - 105.f) / 80.f) * Ramp((690.f - Cm) / 200.f);
    }

    inline float Scatter(float Along, float Length, float Radius, float OffSquared)
    {
        if (Along < 18.f || Along >= Length) return 0.f;
        const float U = Along / Length;
        const float Width = 5.f + 1.2f * Radius * U;
        return Ramp(1.f - OffSquared / (Width * Width)) * Ramp((1.f - U) * 6.f);
    }
}
