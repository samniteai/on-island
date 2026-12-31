// Exercise the beat effects with clicks and tones. No audio device is involved.
#include "BoothBeatFx.h"
#include <cassert>

static constexpr int Rate = 48000, Block = 480;
static constexpr double PerBeat = .5; // 120 bpm

struct Rig
{
    FBoothBeatFx fx;
    long at = 0;

    Rig(int kind, float beats, float depth)
    {
        fx.Init(Rate);
        fx.Kind = kind;
        fx.Beats = beats;
        fx.Depth = depth;
        fx.bOn = true;
    }

    template <class F> std::vector<float> play(double seconds, F source, double perBeat = PerBeat)
    {
        std::vector<float> out;
        for (long end = at + long(seconds * Rate); at < end;)
        {
            fx.Begin(at / (perBeat * Rate), perBeat);
            for (int i = 0; i < Block; ++i, ++at)
            {
                float l = source(at), r = l;
                fx.Run(l, r, true);
                assert(std::isfinite(l) && std::isfinite(r));
                out.push_back(l);
            }
        }
        return out;
    }
};

static float silence(long)
{
    return 0;
}

static float tone(long i)
{
    return .5f * std::sin(i * 2 * 3.14159265f * 220 / Rate);
}

static float peak(const std::vector<float>& x, size_t from, size_t to)
{
    float most = 0;
    for (size_t i = from; i < to && i < x.size(); ++i)
        most = std::max(most, std::abs(x[i]));
    return most;
}

static void echo()
{
    Rig rig(FBoothBeatFx::Echo, .5f, .5f);
    const auto out = rig.play(2, [](long i) { return i == 4800 ? 1.f : 0.f; });
    const size_t half = size_t(PerBeat / 2 * Rate);
    assert(out[4800] == 1.f); // the song itself is untouched
    assert(peak(out, 4801, 4800 + half - 2) == 0);
    const float first = peak(out, 4800 + half - 2, 4800 + half + 3),
                second = peak(out, 4800 + 2 * half - 2, 4800 + 2 * half + 3);
    assert(first > .4f && second > .15f && second < first);

    // Switched off, it rings out and then rests. Cut, it is gone at once.
    rig.play(.5, tone);
    rig.fx.bOn = false;
    assert(peak(rig.play(.5, silence), 0, Rate) > .05f);
    rig.play(25, silence);
    assert(!rig.fx.Busy());
    rig.fx.bOn = true;
    rig.play(1, tone);
    rig.fx.bOn = false;
    rig.fx.bCut = true;
    assert(peak(rig.play(.1, silence), Rate / 50, Rate) == 0 && !rig.fx.Busy());

    // An echo longer than its memory is halved, so it is still in time.
    Rig slow(FBoothBeatFx::Echo, 4, 1);
    const auto late = slow.play(5, [](long i) { return i == 0 ? 0.f : i == 4800 ? 1.f : 0.f; }, 1.5);
    assert(peak(late, 4800 + 3 * Rate - 2, 4800 + 3 * Rate + 3) > .5f);
}

static void trans()
{
    Rig rig(FBoothBeatFx::Trans, 1, 1);
    const auto out = rig.play(2, tone);
    for (int beat = 0; beat < 4; ++beat)
    {
        const size_t from = size_t(beat * PerBeat * Rate), half = size_t(PerBeat / 2 * Rate);
        assert(peak(out, from + 1000, from + half - 1000) > .49f);
        assert(peak(out, from + half + 1000, from + 2 * half - 100) < .01f);
    }
}

static void level()
{
    // Loud, for a long time, at full depth: nothing runs away, and switching never clicks.
    for (int kind = 0; kind < FBoothBeatFx::Kinds; ++kind)
    {
        Rig rig(kind, .25f, 1);
        const auto out = rig.play(20, tone);
        assert(peak(out, 0, out.size()) < 3.f);
        float step = 0, last = out.back();
        for (int next = 0; next < 2 * FBoothBeatFx::Kinds; ++next)
        {
            rig.fx.Kind = next % FBoothBeatFx::Kinds;
            rig.fx.Beats = next % 2 ? .5f : .25f;
            for (float x : rig.play(.3, tone))
            {
                step = std::max(step, std::abs(x - last));
                last = x;
            }
        }
        assert(step < .15f);
        rig.fx.bOn = false;
        rig.play(40, silence);
        assert(!rig.fx.Busy());
    }

    Rig off(FBoothBeatFx::Echo, 1, 1);
    off.fx.bOn = false;
    const auto dry = off.play(.1, tone);
    for (size_t i = 0; i < dry.size(); ++i)
        assert(dry[i] == tone(long(i)));
}

int main()
{
    FBoothBeatFx early; // asked for before it has its memory: stays out of the way
    early.bOn = true;
    early.Begin(0, PerBeat);
    assert(!early.Busy());
    echo();
    trans();
    level();
}
