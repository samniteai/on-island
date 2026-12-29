#pragma once
#include "BoothGroove.h"
#include <cmath>

namespace LoftPulse
{
    // One clock for the visible fingers, their contact shadows and the wrist
    // solve. All distances in cm, angles in degrees. A zero pose is the exact
    // wrap authored on the parapet, with no residual oscillation.
    struct FPose
    {
        float Lift, Back, Side, Rise, Pitch, Yaw, Roll;
    };

    inline float Ease(float x)
    {
        x = BoothGroove::Clamp(x);
        return x * x * (3.f - 2.f * x);
    }

    inline FPose Hand(int seat, bool left, float beat, float drive)
    {
        // Short overlapping holds, independently timed even on the two
        // double grips. Vary the length and the free gesture each phrase.
        constexpr float start[] = {.15f, 11.13f, 5.05f, 2.6f, 14.01f, 8.61f, 12.76f};
        const float t = beat - start[seat] - ((seat == 2 || seat == 5) && left ? 1.14f : 0.f);
        const int cycle = int(std::floor(t / 16.f));
        const float local = t - cycle * 16.f;
        const unsigned seed = unsigned(2 * seat + left) + unsigned(cycle) * 31u;
        const float end = 3.62f + 1.76f * BoothGroove::Unit(seed + 712u);
        const float lift = Ease((local - end) / 1.12f) * Ease((16.f - local) / 1.42f);
        if (lift <= 0.f)
            return {};
        // Leave the edge vertically before drawing back. On return the
        // fingers have to pass the front face before they can fold down.
        const float swing = Ease((lift - .22f) / .78f);
        const float side = left ? 1.f : -1.f;
        const float lag = BoothGroove::Unit(seed + 93u);
        const float phase = 6.2831853f * (beat - .06f - .35f * lag);
        const float pump = .5f + .5f * std::cos(phase * ((seed % 3u) == 0 ? .5f : 1.f));
        const float high = .5f + .5f * std::sin(phase * .125f + 6.28f * lag);
        const float energy = drive * (.34f + .66f * high);
        const float reach = energy * (.52f + .48f * pump);
        // The closest pairs drift inward on release. Turn the palm
        // upright at different rates instead of matching a neighbour's arc.
        const bool narrow = seat >= 1 && seat <= 3;
        const float turn = BoothGroove::Unit(seed + 29u);
        return {lift,
                (5.f + 6.f * high) * swing,
                side * swing * ((narrow ? -1.6f : 1.6f) + 2.3f * std::sin(phase * .25f + seat)),
                lift * 8.f + swing * (3.f + 26.f * reach),
                -swing * (33.f + 25.f * turn + reach * (49.f - 22.f * turn)),
                swing * side * (3.f + 8.f * std::sin(phase * .25f + lag)),
                swing * side * (5.f + 16.f * energy + 11.f * turn)};
    }

    inline int Move(int seat, const BoothGroove::FCue& cue)
    {
        if (!cue.Playing)
            return seat % 2 ? 31 : 32;
        const int bar = int(std::floor((cue.Beat + .85f * (seat % 3)) / 4.f));
        const unsigned choice = BoothGroove::Scramble(unsigned(bar) * 311u + unsigned(seat) * 43u);
        if (cue.Hold || (cue.Break && !cue.Bass && !cue.Kick && cue.Until > 12))
            return (choice & 1u) ? 33 : 34;
        // Narrow overhead loops, shoulder hits and knee rebounds keep the
        // front in motion even when the back of the room settles.
        constexpr int groove[] = {39, 40, 8, 39, 33, 9, 40, 39, 8, 34};
        constexpr int rush[] = {8, 9, 39, 40, 9, 8, 39, 8};
        if (cue.Since < 12.f || cue.Build || cue.Until < 8.f)
            return rush[choice % 8u];
        return groove[choice % 10u];
    }
}
