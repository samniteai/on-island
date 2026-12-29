// Per-person choice on a shared music clock. No skeletal actors, no random calls on Tick.
#pragma once

namespace BoothGroove
{
    enum ERoom
    {
        IslandCore,
        Fugue,
        Wyrd,
        Motley,
        Orrery,
        Loft,
        Hillside
    };

    struct FRoom
    {
        float Lift, Rest, Climb, Jump;
        int Accent, Second;
    };

    // Art direction based on the venue reference sheets, not census percentages.
    constexpr FRoom Rooms[] = {
        {.94f, .02f, .85f, .018f, 34, 35}, // IslandCore: pocket and short two-steps
        {1.04f, -.04f, 1.05f, .027f, 33, 36}, // Terrace: heels and shoulders
        {.86f, .08f, .80f, .009f, 35, 32}, // Daylight: loose, social
        {.93f, .00f, .86f, .012f, 36, 34}, // Garden: pockets of single-arm accents
        {1.14f, -.03f, 1.12f, .042f, 33, 27}, // Large room: more punctuation
        {.81f, -.03f, .84f, .004f, 34, 33}, // Enclosed red room: stay tucked
        {.80f, .10f, .75f, .003f, 32, 35}, // Hillside: slow weight transfer
    };

    inline unsigned Scramble(unsigned n)
    {
        n ^= n >> 16;
        n *= 0x7feb352du;
        n ^= n >> 15;
        n *= 0x846ca68bu;
        return n ^ (n >> 16);
    }

    inline float Unit(unsigned n)
    {
        return (Scramble(n) >> 8) * (1.f / 16777216.f);
    }

    inline float Min(float a, float b)
    {
        return a < b ? a : b;
    }

    inline float Max(float a, float b)
    {
        return a > b ? a : b;
    }

    inline float Clamp(float x)
    {
        return Min(1.f, Max(0.f, x));
    }

    struct FSpace
    {
        float Left = 110, Right = 110, Front = 110, Back = 110;

        // Inputs are relative centimetres in the dancer's own frame. Reserve
        // the other torso and a little more room for the pair's near arms.
        void Add(float right, float forward, float scale)
        {
            const float r = right < 0 ? -right : right, f = forward < 0 ? -forward : forward;
            float& side = right < 0 ? Left : Right;
            float& depth = forward < 0 ? Back : Front;
            if (r > .58f * f && f < 41 * scale)
                side = Min(side, r - 22 * scale + Max(0, f - 18 * scale) * .67f);
            if (f > .58f * r && r < 42 * scale)
                depth = Min(depth, f - 19 * scale + Max(0, r - 21 * scale) * .7f);
        }
    };

    struct FStyle
    {
        unsigned Seed = 0, Group = 0;
        FSpace Space;
        ERoom Room = IslandCore;
        bool Regular = false, Woman = false, Booth = false, Guest = false;
        int StageSlot = -1; // ROOM TWO, centre podium 0..3 and five right-step leads 4..8

        float Phase() const
        {
            // All 16 starts, including opposite foot leads, with a small stable
            // human delay. A continuous per-person clock stays intact in a fade.
            return float(Scramble(Seed + 93) % 16) + .06f - Unit(Seed + 7) * .23f;
        }

        unsigned Phrase(float beat) const
        {
            const int count = (Seed % 4 == 1) ? 32 : 16;
            const float t = (beat - float((Scramble(Seed + 101) % 6) * 2)) / count;
            return unsigned(int(t) - int(t < float(int(t))));
        }
    };

    struct FCue
    {
        float Beat, Energy, Size, Since, Until, Tension, Progress;
        bool Playing, Intro, Outro, Break, Build, Hold, Kick, Bass;
    };

    enum EAction
    {
        Rest,
        Quiet,
        Hands,
        Peak,
        Wait,
        Clap
    };

    inline int Choose(const FStyle& d, const FCue& m, EAction action, int base, int raised, int calm, float eager)
    {
        const FRoom& r = Rooms[d.Room];
        const unsigned phrase = d.Phrase(m.Beat);
        const unsigned change = Scramble(d.Seed ^ (phrase * 0x9e3779b9u));
        const float pick = Unit(change + 41), personality = Unit(d.Seed + 14);
        const float local = Unit(d.Group ^ (phrase * 137u));
        const int quiet = personality < .28f ? 31 : personality < .65f ? 32 : calm;
        if (!m.Playing)
            return Unit(d.Seed + 2) < .24f ? 31 : quiet;
        if (m.Hold)
            return action == Hands || action == Clap ? raised : (pick < .63f ? 31 : quiet);
        if (m.Outro && m.Progress > .25f + .64f * personality)
            return quiet;
        if (m.Intro && !m.Bass && m.Energy < .55f)
            return pick < .66f ? quiet : 33;
        if (action == Clap)
            return d.Booth || personality < .69f ? 11 : 22;
        if (action == Peak || action == Hands)
        {
            if (m.Since < 14 && !d.Booth)
            {
                if (m.Size > .72f && !d.Guest && eager > .45f && Unit(d.Seed + 47) < r.Jump)
                    return pick < .64f ? 9 : 8;
                if (m.Size < .32f)
                    return pick < .7f ? 39 : 37;
                if (pick < .17f && m.Size > .68f)
                    return 41;
                if (pick < .47f)
                    return 40;
                if (pick < .72f || d.Room == Loft)
                    return 39;
            }
            if (d.Booth)
                return pick < .35f ? 11 : pick < .72f ? 37 : 20;
            if (m.Build || m.Until < 24)
                return pick < .37f ? 38 : pick < .6f ? 37 : raised;
            return pick < .27f ? 40 : raised;
        }
        if (action == Quiet || action == Wait)
            return quiet;
        if (m.Break || m.Build || m.Until < 32)
        {
            const float climb = Clamp(Max(m.Tension, 1.f - m.Until / 32) * r.Climb);
            if (m.Until < 20 && pick < climb * .56f)
                return personality < .14f ? 33 : personality < .31f ? 34 : d.Booth || personality < .70f ? 37 : 38;
            if (m.Break && !m.Kick && !m.Bass && pick < .73f - .34f * climb)
                return quiet;
            return pick < .42f ? 34 : pick < .76f ? 33 : base;
        }
        if (m.Since < 10 + 9 * personality && m.Size > .30f &&
            pick < (.11f + .27f * m.Size) * (.68f + .32f * eager))
            return 39;
        if (d.Booth)
            return pick < .25f ? 33 : pick < .51f ? 34 : pick < .72f ? 37 : base;
        // A few neighbours attend to the same accent. Each keeps a personal
        // lead foot and pole of the swing, and most continue their own phrase.
        if (pick < .17f)
            return local < .5f ? r.Accent : r.Second;
        if (pick < .43f)
            return base;
        if (pick < .62f)
            return personality < .48f ? 34 : 36;
        if (pick < .82f)
            return personality < .34f ? 28 : personality < .66f ? 35 : 33;
        return m.Energy < .35f ? 32 : (change & 1u) ? 27 : 25;
    }

    inline bool Up(int clip)
    {
        return clip == 5 || clip == 6 || (clip >= 8 && clip <= 10) || clip == 19 || (clip >= 21 && clip <= 24) ||
               clip == 40 || clip == 41;
    }

    inline bool Everyday(int clip)
    {
        return (clip >= 0 && clip <= 4) || clip == 12 || (clip >= 25 && clip <= 39);
    }

#include "BoothStep.inl"
#include "BoothReach.inl"

    inline float Overlap(const FStyle& d, int clip)
    {
        const auto& reach = Reach(d.Woman, clip);
        const auto& low = reach.Low;
        const auto& s = d.Space;
        const auto& upper = reach.High;
        const float a = Max(0, Max(low.Left, upper.Left - 7) - s.Left),
                    b = Max(0, Max(low.Right, upper.Right - 7) - s.Right);
        const float c = Max(0, Max(low.Front, upper.Front - 7) - s.Front),
                    e = Max(0, Max(low.Back, upper.Back - 7) - s.Back);
        return Max(Max(a, b), Max(c, e)) + .18f * (a + b + c + e);
    }

    inline int Fit(const FStyle& d, int want, bool moving)
    {
        if (want == 7 || !d.Regular)
            return want;
        const bool high = Up(want);
        if (moving)
            return (d.Seed & 1u) ? 31 : 32;
        if (d.Booth && (want == 12 || want == 29 || want == 30 || want == 20))
            want = (d.Seed & 1u) ? 31 : 32;
        const float initial = Overlap(d, want);
        if (initial <= 1 && !(d.Booth && high))
            return want;
        const bool slow = want == 31 || want == 32 || want == 12 || want == 29 || want == 30;
        const int other[] = {slow ? 32 : 33,
                             slow ? 31 : 34,
                             slow ? (d.Booth ? 31 : 29) : 37,
                             slow   ? (d.Booth ? 32 : 30)
                             : high ? 39
                                    : 28,
                             slow               ? (d.Booth ? 31 : 12)
                             : high && !d.Booth ? 22
                                                : 3,
                             slow ? 32 : (d.Seed % 4u == 1 ? 31 : 32),
                             slow ? 31 : 39};
        float best = initial + (high ? 3.f : 0.f) + ((d.Booth && high) ? 80.f : 0.f);
        int take = want;
        for (int i = 0; i < 7; ++i)
        {
            const int c = other[i];
            const float loss =
                Overlap(d, c) + (i == 5 && !slow ? 6.f : 2.8f) + 10.f * Unit(d.Seed + c * 89u + want);
            if (loss < best)
            {
                best = loss;
                take = c;
            }
        }
        return take;
    }
}
