#pragma once
#include "BoothGroove.h"

namespace LoftClearance
{
    // Stand-in for the measured forward reach of each clip, in centimetres.
    constexpr float Ahead = 50.f;
    // The cap ends at X 111 and the acoustic grille at X 111.6.
    constexpr float Boundary = 113.f;

    // Floor collision resolution accounts for neighbours, not architecture.
    // Keep the ordinary beat, gesture and phase unless a clip spans the wall.
    inline int ClearClip(const BoothGroove::FStyle& Dancer, float X, float Scale, int Clip)
    {
        const float Room = (X - Boundary) / Scale;
        if (Dancer.Room != BoothGroove::Loft || Room < 0 || Room >= 67)
            return Clip;
        const auto Fits = [&](int Id) {
            return Id >= 0 && Ahead <= Room;
        };
        if (BoothGroove::Up(Clip))
        {
            const bool Seen = (Dancer.Woman ? 171 : 176) * Scale - 62 > 172 - .279f * (X + 52);
            if (Seen && Fits(Clip))
                return Clip;
            if (Seen && Fits(22))
                return 22;
        }
        else if (Fits(Clip))
            return Clip;
        if (Clip == 12 || Clip == 29 || Clip == 30)
            return Dancer.Seed & 1u ? 32 : 31;
        const int Other[] = {39, 34, 37, 33};
        for (unsigned I = 0; I < 4; ++I)
        {
            const int Id = Other[(Dancer.Seed + Clip + I) % 4];
            if (Fits(Id))
                return Id;
        }
        return 31;
    }
}
