// ROOM TWO. Four joined 120 cm boxes opposite the booth, plus the top
// tread of the stepped right-hand dance floor. All figures in centimetres.
#pragma once
#include "BoothGroove.h"

namespace BoothPodium
{
    // Centre marks correspond to the four explicit dancer anchors in
    // layout_people.json. Never recruit a floor guest directly below them.
    struct FMark
    {
        float AnchorX, AnchorY, X, Y, Yaw, Scale;
        float Phase, Lag; // beats, stable through every blend
    };

    constexpr FMark Stage[] = {
        {1686.2f, -62.4f, 1687, -28, -161, 1.010f, -.04f, .02f},
        {1801.4f, -57.6f, 1774, -84, 151, 1.037f, .93f, .08f},
        {1746.2f, 62.4f, 1748, 83, -153, 1.020f, 1.89f, .04f},
        {1866.2f, 56.4f, 1862, 27, 164, .987f, 14.98f, .11f},
    };

    inline int Find(double x, double y, double z)
    {
        if (z > 47 && z < 49)
        {
            for (int i = 0; i < 4; ++i)
            {
                const auto& p = Stage[i];
                const double dx = x - p.AnchorX, dy = y - p.AnchorY;
                if (dx * dx + dy * dy < 9.)
                    return i;
            }
        }
        // Alternating leaders at the lip of the raised floor. The neighbours
        // between them dance as themselves. Skip the booth and both galleries.
        if (z > -15 && z < -13 && y > 439 && y < 448)
        {
            constexpr float Treads[] = {189, 395, 611, 845, 1113};
            for (int i = 0; i < 5; ++i)
                if (x > Treads[i] - 3 && x < Treads[i] + 3)
                    return i + 4;
        }
        return -1;
    }

    inline int Move(int slot, const BoothGroove::FCue& cue, int drop)
    {
        const bool side = slot >= 4;
        const int lane = slot & 3;
        if (!cue.Playing)
            return lane % 2 ? 32 : 31;
        const int beat = cue.Beat > 0.f ? int(cue.Beat) : 0;
        const int pair = lane ^ ((drop & 1) * 2);
        const int eight = beat / 8;
        const int clock = (eight + lane + int(side)) & 3;
        const bool relax = (cue.Intro && !cue.Bass && cue.Energy < .55f) || (cue.Outro && cue.Progress > .30f) ||
                           (cue.Break && cue.Until > 16);
        if (relax)
        {
            // The body carries time through a break. One wrist still marks
            // the count, another dancer finishes transferring weight.
            constexpr int Settle[] = {32, 36, 37, 34};
            return Settle[clock];
        }
        if (cue.Build || cue.Until <= 16 || cue.Hold)
        {
            constexpr int Climb[] = {34, 38, 37, 36};
            constexpr int Lift[] = {21, 38, 19, 37};
            constexpr int Prepare[] = {21, 40, 38, 37};
            if (cue.Until > 8)
                return Climb[clock];
            // Stagger the front pair. Let the 1.5-beat shader fade lift
            // one dancer into the return, with the others answering later.
            if (cue.Until <= 1.5f && cue.Size > .54f && !side)
                return Prepare[pair];
            return side ? Climb[(clock + 1) & 3] : Lift[pair];
        }
        if (cue.Since < 16)
        {
            // A reply in the next bar, then lower the high hands in turn.
            // Slots 40 and 41 open and return within the recorded loop.
            // Slot 39 keeps a vertical pulse with both hands close in.
            constexpr int Release[][4] = {{21, 40, 41, 39}, {39, 23, 38, 24}, {34, 36, 40, 21}, {38, 34, 39, 36}};
            constexpr int Small[][4] = {{38, 21, 34, 39}, {39, 34, 37, 36}, {34, 36, 38, 24}, {37, 38, 33, 34}};
            const int bar = cue.Since < 4 ? 0 : cue.Since < 8 ? 1 : cue.Since < 12 ? 2 : 3;
            return side || cue.Size < .54f ? Small[bar][pair] : Release[bar][pair];
        }
        // Four-count exchanges layered over alternating eight-count phrases.
        // Two dancers change at a time. The opposite pair finish their sweep.
        constexpr int Groove[][4] = {{34, 36, 35, 38}, {34, 23, 35, 26}, {38, 23, 34, 26}, {38, 35, 34, 36},
                                     {40, 35, 28, 36}, {40, 34, 28, 38}, {36, 34, 24, 38}, {36, 36, 24, 38}};
        const int section = beat / 32;
        const int role = (lane + ((section / 2) & 3)) & 3;
        const int row = ((beat / 4) + (side ? 1 : 0)) & 7;
        const int gesture = Groove[row][role];
        if ((side || cue.Energy < .32f) && BoothGroove::Up(gesture))
            return 37;
        return gesture;
    }
}
