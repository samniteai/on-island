// Exercise loop arithmetic. No song or audio device is involved.
#include "BoothLoop.h"
#include <cassert>

static bool near(double a, double b)
{
    return std::abs(a - b) < 1e-9;
}

int main()
{
    FBoothLoop loop{100, 140, true};
    assert(loop.Over(139.5) == 0);
    assert(loop.Over(140) == 40);
    assert(near(loop.Over(141.25), 40)); // the part past the end is kept, so the beat runs on
    assert(near(230 - loop.Over(230), 110)); // halved under the playhead: still on the beat, inside the loop

    // The picture may be on the other side of the jump. Correct it the short way.
    assert(near(loop.Near(-39), 1));
    assert(near(loop.Near(39), -1));
    assert(near(loop.Near(3), 3));

    loop.bOn = false;
    assert(loop.Any() && loop.Over(200) == 0 && loop.Near(-39) == -39);
    assert(!FBoothLoop().Any());

    // Whole beats for long loops, parts of a beat for short ones.
    assert(FBoothLoop::Snap(16.4, 4) == 16 && FBoothLoop::Snap(16.6, 4) == 17);
    assert(FBoothLoop::Snap(16.4, .5) == 16.5 && FBoothLoop::Snap(16.3, .25) == 16.25);
}
