#pragma once
#include <algorithm>
#include <cmath>

// Read the existing grid. Keep all decisions in source time, including
// when the record is being pitched, scrubbed or held on cue.
namespace BoothPhase
{
    struct FDisplay
    {
        int Beat = 0; // 1..4, zero outside a usable grid
        float Progress = 0.f;
        int Remaining = 0; // beats to the next marked section, zero if unknown
    };

    inline FDisplay Read(const double* Times, const unsigned char* Numbers, int Count, double Now, double Next)
    {
        FDisplay Result;
        if (Count < 2 || !Times || !Numbers || !std::isfinite(Now) || Now < Times[0])
            return Result;
        const int I = int(std::upper_bound(Times, Times + Count, Now) - Times) - 1;
        if (I < 0 || Numbers[I] < 1 || Numbers[I] > 4)
            return Result;
        const double Interval = I + 1 < Count ? Times[I + 1] - Times[I] : Times[I] - Times[I - 1];
        if (Interval < .05 || Now - Times[I] >= Interval)
            return Result;
        Result.Beat = Numbers[I];
        Result.Progress = float((Now - Times[I]) / Interval);
        if (Next > Now && Next <= Times[Count - 1] + .025)
        {
            // Section labels can be rounded to milliseconds on export.
            const double* Hit = std::lower_bound(Times + I + 1, Times + Count, Next - .025);
            if (Hit != Times + Count && std::abs(*Hit - Next) <= .025)
                Result.Remaining = int(Hit - Times) - I;
        }
        return Result;
    }
}
