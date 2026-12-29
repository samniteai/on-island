// Variations for the ordinary floor. Reuse the existing pose atlas, contact
// checks and continuous foot clock. No animation actors or runtime audio work.
#pragma once
#include "BoothGroove.h"
#include <cmath>

namespace BoothFloorRhythm
{
    // Stable neighbours on the same level. The first voice rotates over
    // time. Role depends on the phrase and never on wardrobe or body type.
    struct FCircle
    {
        unsigned Seed = 0;
        unsigned char Seat = 0, Count = 0;
        signed char Bearing[4] = {}; // hundredths of a radian, visible partners only
    };

    inline unsigned Start(float phase)
    {
        return unsigned(int(phase + .5f)) & 15u;
    }

    // Once at placement. If a neighbour already has the same lead, keep
    // the fractional layback but choose a free count in the 16-beat loop.
    inline float Separate(float phase, unsigned seed, unsigned occupied)
    {
        const unsigned original = Start(phase);
        if (!(occupied & (1u << original)))
            return phase;
        const unsigned stride = ((seed >> 17) & 15u) | 1u;
        for (unsigned n = 1; n < 16; ++n)
        {
            const unsigned place = (original + n * stride) & 15u;
            if (!(occupied & (1u << place)))
                return phase - float(original) + float(place);
        }
        return phase;
    }

    // Soft step, kick, answering shoulder, first gesture, answering gesture.
    // Clip numbers match the two existing 42-clip atlases.
    struct FRoom
    {
        int Drift, Pulse, Turn, Call, Reply;
        float Join, Lead;
    };

    constexpr FRoom Rooms[] = {
        {35, 34, 36, 38, 34, .22f, 2.50f}, // IslandCore, two-step into a cross-body sweep
        {36, 33, 34, 38, 39, .24f, 2.00f}, // terrace, heels and a knee-led rebound
        {32, 35, 36, 36, 35, .18f, 3.50f}, // daylight pool, broader side steps
        {35, 36, 34, 38, 36, .28f, 3.00f}, // Garden, one elbow up, shoulders answer
        {36, 33, 38, 38, 39, .26f, 1.75f}, // large room, quick return to the kick
        {34, 33, 36, 37, 34, .21f, 2.00f}, // indoor rail behind the first row
        {32, 35, 34, 34, 36, .15f, 4.00f} // hillside, weight across eight counts
    };
    static_assert(sizeof(Rooms) / sizeof(*Rooms) == BoothGroove::Hillside + 1);

    // Calculate once per frame from the existing deck analysis. Sonically
    // sparse passages can have a grid but should not launch a group cheer.
    struct FPhrase
    {
        unsigned Key;
        float Age;
        bool Low, Backbeat, Hook, Entry, Return, Roll;
    };

    // On an existing glance, favour the person who cues the group. If
    // they are behind us, look toward someone else in peripheral vision.
    inline float Glance(const FCircle& circle, const FPhrase& phrase, unsigned seed)
    {
        if (circle.Count > 1)
        {
            unsigned who = BoothGroove::Scramble(circle.Seed ^ phrase.Key) % circle.Count;
            for (int i = 0; i < circle.Count; ++i)
            {
                if (circle.Bearing[who])
                    return circle.Bearing[who] * .01f;
                if (++who == circle.Count)
                    who = 0;
            }
        }
        return seed & 1u ? -.28f : .28f;
    }

    template <typename Pattern> inline FPhrase Listen(const BoothGroove::FCue& m, const Pattern& p, int drop)
    {
        // Beat already has the song's first downbeat offset. Re-anchor to a
        // real return for its first four bars, even after skipping into a song.
        const bool back = m.Since >= 0 && m.Since < 16.f;
        const int section = int(std::floor(m.Beat / 32.f));
        const auto audible = [](const auto& line) {
            return line.On() && line.Sure >= .45f;
        };
        const bool snare = audible(p.Snare), hook = audible(p.Pluck), bass = audible(p.Bass);
        const bool low = m.Bass || m.Kick || bass || audible(p.Kick);
        const bool entry =
            (hook && p.Pluck.Since < 8) || (bass && p.Bass.Since < 8) || (snare && p.Snare.Since < 8);
        return {back ? 0x6f24d23bu + unsigned(drop) * 43u : unsigned(section) * 0x9e3779b9u,
                back ? m.Since : m.Beat - section * 32.f,
                low,
                snare,
                hook,
                entry,
                back,
                p.Roll.On()};
    }

    inline int Move(const BoothGroove::FStyle& d, const FCircle& circle, const BoothGroove::FCue& m,
                    const FPhrase& p, BoothGroove::EAction action, int choice)
    {
        using namespace BoothGroove;
        if (!d.Regular || d.StageSlot >= 0 || d.Booth || d.Guest || !m.Playing || m.Intro || m.Outro || m.Hold ||
            m.Until < 5 || choice == 7 || action != Rest)
            return choice;

        const FRoom& room = Rooms[d.Room];
        const unsigned stamp = Scramble(d.Seed + 0x61b83u + d.Phrase(m.Beat) * 239u);
        const float taste = Unit(d.Seed + 903u);
        // Thin out with the bass. A roll can draw a forearm up just before
        // the existing blackout, without setting off a cheer in the break.
        if (m.Break || m.Build || m.Until < 24.f || !p.Low)
        {
            if (p.Roll && m.Until < 16 && Unit(stamp) < .27f)
                return taste < .56f || d.Room == Loft ? 37 : 38;
            if (!p.Low && !m.Build && m.Until > 16 && Unit(stamp) < .46f)
                return taste < .35f ? 31 : 32;
            return choice;
        }

        const bool strong = p.Return && m.Size > .58f;
        if (circle.Count > 1)
        {
            // Each group has a possible two- or three-bar exchange somewhere
            // in eight bars. Most skip it. After a drop this moves earlier.
            const unsigned key = Scramble(circle.Seed ^ p.Key);
            const float threshold = room.Join * (strong ? 1.65f : p.Entry ? 1.26f : .78f);
            if (Unit(key + 37u) < threshold)
            {
                const bool first = key % circle.Count == circle.Seat;
                const float start = p.Return ? 0.f : 4.f * float((key >> 8) % 5u);
                const unsigned partner = d.Seed + key;
                const float lag = first ? 0.f : room.Lead + 1.25f * Unit(partner + 2u);
                const float age = p.Age - start - lag;
                if (age >= 0 && age < 7.f + 1.8f * Unit(partner + 17u))
                {
                    const bool tight = Min(d.Space.Left, d.Space.Right) < 31.f || d.Space.Front < 34.f;
                    const float take = Unit(partner + 97u);
                    if (first)
                    {
                        if (strong && !tight && d.Room != Loft && take < .54f)
                            return 40;
                        if (p.Backbeat && take < .24f)
                            return 11;
                        return tight && room.Call == 38 ? 37 : room.Call;
                    }
                    if (strong && (d.Room == Orrery || d.Room == Fugue || take < .33f))
                        return 39;
                    if (p.Backbeat && take < .22f)
                        return 11;
                    return take < .72f ? room.Reply : room.Turn;
                }
            }
        }

        // Keep individual foot leads and the existing dynamic range. During
        // free dancing some follow the low line and some the offbeat accents.
        if (p.Return || Unit(stamp + 11u) > .43f)
            return choice;
        if (p.Hook && taste < .34f)
            return room.Turn;
        if (p.Backbeat && taste > .82f)
            return d.Room == Loft ? 37 : 36;
        return (taste < .24f || (stamp & 3u) == 0) ? room.Drift : room.Pulse;
    }
}
