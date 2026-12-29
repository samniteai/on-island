// Exercise virtual lamps with known events. No audio device or lighting hardware is involved.
#include "BoothAccents.h"
#include <cassert>

static FBoothAccents sample(const FBoothAccentTrack& track, double time, float speed = 1.f, float bass = 1.f,
                            float snare = 1.f, bool calm = false)
{
    FBoothAccents lights;
    track.Read(lights, time, speed, bass, snare, calm);
    return lights;
}

static bool dark(const FBoothAccents& lights)
{
    for (const auto& lamp : lights.Bank)
        if (lamp.Bass != 0.f || lamp.Snare != 0.f)
            return false;
    return true;
}

static void playback()
{
    FBoothAccentTrack track;
    assert(dark(sample(track, 1.0)));
    track.Add(true, 1.0, 1.f, 0.f);
    track.Add(false, 1.0, 1.f, 0.f);

    const auto hit = sample(track, 1.0);
    assert(hit.Bank[0].Bass == 1.f && hit.Bank[7].Bass == 1.f);
    assert(hit.Bank[0].Snare == 1.f && hit.Bank[7].Snare == 0.f);
    assert(hit.Bank[1].Snare > 0.f && hit.Bank[1].Snare < 1.f);
    assert(sample(track, 1.0, 1.f, 0.f).Bank[0].Snare == 1.f);
    assert(sample(track, 1.0, 1.f, 0.f).Bank[0].Bass == 0.f);
    assert(dark(sample(track, 1.0, 1.f, 0.f, 0.f)));
    assert(dark(sample(track, 1.0, 0.f)));

    // The fade follows the playback clock. Seeking back before the hit clears the bank.
    assert(sample(track, 1.25, 2.f).Bank[0].Bass == sample(track, 1.125).Bank[0].Bass);
    assert(dark(sample(track, 1.4)));
    assert(dark(sample(track, 0.9)));
}

static void calmMode()
{
    FBoothAccentTrack track;
    track.Add(true, 2.0, 1.f, 0.f);
    const auto calm = [&](double time) {
        return sample(track, time, 1.f, 1.f, 1.f, true).Bank[0].Bass;
    };

    // A softer peak with a lead-in and a longer release.
    assert(calm(1.8) == 0.f);
    assert(calm(1.9) > 0.f && calm(1.9) < calm(2.0));
    assert(calm(2.0) < sample(track, 2.0).Bank[0].Bass);
    assert(calm(2.4) > 0.f && dark(sample(track, 2.4)));
    assert(calm(2.7) == 0.f);
}

static void snareChase()
{
    FBoothAccentTrack track;
    track.Add(false, 1.0, .25f, 0.f);
    track.Add(false, 1.01, .75f, 0.f);
    track.Add(false, 1.02, .5f, 0.f);
    assert(track.Snare.size() == 1);
    assert(sample(track, 1.01).Bank[0].Snare == .75f);

    // A merged detection consumes one step. The chase turns around at both ends.
    int time = 2;
    for (int expected : {1, 2, 3, 4, 5, 6, 7, 6, 5, 4, 3, 2, 1, 0})
    {
        track.Add(false, time, 1.f, 0.f);
        assert(sample(track, time).Bank[expected].Snare == 1.f);
        ++time;
    }
}

int main()
{
    playback();
    calmMode();
    snareChase();
}
