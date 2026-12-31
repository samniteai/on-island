// A loop on one deck. The sound does the jumping, so it is exact to the sample, whatever the picture is doing.
#pragma once
#include <cmath>

struct FBoothLoop
{
    double From = 0, To = 0; // places in the song: frames for the sound, seconds for the picture
    bool bOn = false; // off with a length left: RELOOP can bring it back

    bool Any() const { return To > From; }

    /** Past the end: how far to go back, so that the beat runs on. 0 if there is nothing to do. */
    double Over(double At) const
    {
        return bOn && Any() && At >= To ? (To - From) * (std::floor((At - To) / (To - From)) + 1) : 0;
    }

    /** The picture's clock can be on the other side of the jump for a moment. The short way round, not the long
     * one. */
    double Near(double Off) const
    {
        const double Long = To - From;
        return bOn && Any() ? Off - Long * std::round(Off / Long) : Off;
    }

    /** Where a loop of so many beats starts when you press now: on the nearest beat, or part of one if it is short.
     */
    static double Snap(double Beat, double Long)
    {
        const double Grid = Long < 1 ? Long : 1;
        return std::round(Beat / Grid) * Grid;
    }
};
