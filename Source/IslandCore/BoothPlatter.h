#pragma once
#include <cmath>

// A visual follower. Sound, cue positions and controller state belong to the live player.
struct FBoothPlatter
{
    double Angle = 0, Speed = 0;
    bool bSeenRunning = false;

    bool Step(double Dt, double Target, double Film = -1.)
    {
        if (Film >= 0. && std::isfinite(Film))
        {
            // Frame capture may jump or revisit a frame.
            Angle = std::fmod(200. * Film, 360.);
            Speed = 1.;
            return true;
        }
        if (!(Dt > 0.) || !std::isfinite(Dt))
            return false;
        if (!std::isfinite(Target) || std::abs(Target) < .0005)
            Target = 0.;
        if (Target == 0. && Speed == 0.)
            return false;
        // 33 1/3 rpm = 200 deg/s. Integrate the motor curve over the frame
        // so the acceleration and the brake travel agree at 30 and 120 fps.
        const double Tau = Target == 0. ? .105 : .067;
        const double Response = 1. - std::exp(-Dt / Tau);
        const double Travel = Target * Dt + (Speed - Target) * Tau * Response;
        Angle = std::fmod(Angle + 200. * Travel, 360.);
        Speed += (Target - Speed) * Response;
        if (Target == 0. && std::abs(Speed) < .0005)
            Speed = 0.;
        return true;
    }
};
