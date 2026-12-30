#pragma once
#include "CoreMinimal.h"
#include "BoothGroove.h"

// Small, irregular glances and weight shifts for the guards.
namespace BoothGuard
{
    constexpr float Held = 268435456.f;
    constexpr int Stand = 31, Shift = 32;
    constexpr float AimsAside = .166f;
    struct FPost
    {
        unsigned Seed = 0, Glances = 0;
        float Left = 4.f;
        explicit FPost(unsigned Index = 0) : Seed(BoothGroove::Scramble(Index * 193u + 71u))
        {
            Left = 3.f + 5.f * BoothGroove::Unit(Seed);
        }
        unsigned Key() const { return Seed + 977u * Glances; }
        bool Next(float Dt)
        {
            if ((Left -= Dt) > 0.f)
                return false;
            ++Glances;
            Left = 3.6f + 4.8f * BoothGroove::Unit(Key() + 3u);
            return true;
        }
        float Look(float From) const
        {
            using BoothGroove::Unit;
            const bool bAhead = Unit(Key()) < .3f, bCross = Unit(Key() + 1u) < .7f;
            const float Size = bAhead ? .12f * Unit(Key() + 2u) : .28f + .34f * Unit(Key() + 2u);
            const float To = (From < 0.f) == bCross ? Size : -Size;
            return BoothGroove::Min(From + .5f, BoothGroove::Max(From - .5f, To));
        }
        int Stance(int Now) const { return BoothGroove::Unit(Key() + 4u) < .25f ? Stand + Shift - Now : Now; }
    };
}

// Stand-in for the measured palm position.
inline FVector BoothGuardPalm(float)
{
    return FVector(40, 25, 150);
}
