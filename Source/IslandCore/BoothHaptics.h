#pragma once

struct FSongMoment;

// One local DJ. The caller gates playback by camera, mute and master levels.
struct FBoothHaptics
{
    static void Tick(const FSongMoment& Moment, bool bAudible);
    static void Stop();
};
