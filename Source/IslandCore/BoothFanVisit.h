#pragma once

namespace BoothFan
{
    // One clock per world. A skipped arrival only advances the camera's clock.
    struct FVisit
    {
        static constexpr double Duration = 75.;
        double Start = -1.;
        double Age = 0.;

        constexpr bool Update(double Now, bool bWaiting)
        {
            if (Start < 0.)
            {
                if (bWaiting)
                    return false;
                Start = Now;
            }
            if (Now - Start > Age)
                Age = Now - Start;
            return true;
        }

        constexpr bool Left() const { return Age >= Duration; }
    };
}
