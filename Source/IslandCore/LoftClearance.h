#pragma once
#include "BoothGroove.h"

namespace LoftClearance
{
    // Step back 7–14 cm on the same steps. Preserve the 45 cm minimum
    // between floor marks, including the staggered second row.
    constexpr float StandX[] = {145, 147, 149, 149, 148, 143, 149};
    constexpr float Height[] = {.97f, 1.01f, 1.033f, .98f, 1.025f, 1.010f, .992f};
    // The cap ends at X 111 and the acoustic grille at X 111.6.
    constexpr float Boundary = 113.f;

    // Floor collision resolution accounts for neighbours, not architecture.
    // Keep the ordinary beat, gesture and phase unless a clip spans the wall.
    // The seven stationary marks all face -X. Include fingertips above the cap.
    inline int ClearClip(const BoothGroove::FStyle& Dancer, int Clip)
    {
        const auto Fits = [&](int Id) {
            const auto& R = BoothGroove::Reach(Dancer.Woman, Id);
            return BoothGroove::Max(R.Low.Front, R.High.Front) <= Dancer.Space.Front;
        };
        if (Fits(Clip))
            return Clip;
        if (BoothGroove::Up(Clip))
            return Fits(6) ? 6 : 22;
        return Fits(32) && (Dancer.Seed & 1u) ? 32 : 31;
    }
}
