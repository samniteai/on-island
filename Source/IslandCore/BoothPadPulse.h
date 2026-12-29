#pragma once
#include "BoothPadDevice.h"
#include <cmath>

// All times from the deck are in beats. Use wall time only to limit the duty
// cycle and drop stale frames. Never chase missed events after a jump.
struct FBoothPadPulse
{
    double LastFrame = -1., LastHit = -1.;
    float LastBeat = 0.f, LastOnset = -1.e6f;

    template <typename TMoment> BoothPadDevice::ECue Step(const TMoment& M, double Now)
    {
        using ECue = BoothPadDevice::ECue;
        if (!M.bPlaying || !std::isfinite(M.Beat))
        {
            *this = {};
            return ECue::None;
        }
        const bool bJump =
            LastFrame >= 0. && (Now - LastFrame > .25 || M.Beat + .05f < LastBeat || M.Beat - LastBeat > .60f);
        LastFrame = Now;
        LastBeat = M.Beat;
        if (bJump)
        {
            LastOnset = M.Beat;
            LastHit = Now;
            return ECue::None;
        }
        if (Now - LastHit < .18)
            return ECue::None;

        // A single broad accent at the drop, then four bars that settle.
        // The existing kick lane follows syncopation. The fallback requires
        // evidence of bass at a beat boundary and stays quiet on breaks.
        const bool bDrop = M.BeatsSinceDrop >= 0.f && M.BeatsSinceDrop < .14f;
        const bool bKickLane = M.Play.Kick.On();
        const float Age =
            bDrop ? M.BeatsSinceDrop : (bKickLane ? M.Play.Kick.All.Ago : M.Beat - std::floor(M.Beat));
        if (!(Age >= 0.f && Age < .14f))
            return ECue::None;
        if (!bDrop && (bKickLane ? M.Play.Kick.All.Strong < .18f : (!M.bKick && M.Low < .42f)))
            return ECue::None;
        const float Onset = M.Beat - Age;
        if (std::abs(Onset - LastOnset) < .14f)
            return ECue::None;
        LastOnset = Onset;
        LastHit = Now;
        const bool bAccent =
            M.BeatsSinceDrop >= 0.f && M.BeatsSinceDrop < 16.f && (M.BeatsSinceDrop < 4.f || M.BeatInBar == 1);
        return bDrop ? ECue::Drop : (bAccent ? ECue::Accent : ECue::Beat);
    }
};
