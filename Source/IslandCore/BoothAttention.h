// Independent of the animation clips. These small movements share neither
// their phase nor their random stream with the DJ, lighting or speech.
#pragma once
#include "BoothGroove.h"

namespace BoothAttention
{
    struct FExchange
    {
        int First, Second;
        unsigned Key;
        float FirstAngle, SecondAngle;
    };

    // A side glance, not a full swivel. Reject guests behind one another.
    inline float Glance(float bearing)
    {
        const float angle = bearing < 0 ? -bearing : bearing;
        if (angle < 20.f || angle > 116.f)
            return 0.f;
        const float amount = BoothGroove::Min(43.f, angle * .63f);
        return (bearing < 0 ? -amount : amount) * .01745329252f;
    }

    inline float Ease(float x)
    {
        x = BoothGroove::Clamp(x);
        return x * x * (3.f - 2.f * x);
    }

    // One dancer initiates. The other notices and returns the look. The
    // initiator and timing vary between exchanges even for a fixed pair.
    inline void Exchange(unsigned key, float seconds, float& a, float& b)
    {
        using BoothGroove::Unit;
        a = b = 0.f;
        const float span = 11.f + 7.f * Unit(key);
        const float time = seconds + span * Unit(key + 1u);
        const unsigned cycle = unsigned(time / span);
        const unsigned event = key + cycle * 971u;
        const float age = time - span * cycle - 2.8f * Unit(event + 2u);
        if (age <= 0.f || age > 3.4f)
            return;
        const float reply = age - (.32f + .38f * Unit(event + 3u));
        const float length = 1.25f + .78f * Unit(event + 4u);
        const float lead = Ease(age / .46f) * Ease((length - age) / .55f);
        const float answer = Ease(reply / .4f) * Ease((length + .1f - reply) / .5f);
        const bool reverse = Unit(event + 5u) < .5f;
        a = reverse ? answer : lead;
        b = reverse ? lead : answer;
    }

    // If a priority cue interrupts, ease back within a quarter of a second.
    inline float Approach(float from, float to, float dt)
    {
        const float step = BoothGroove::Min(.05f, dt) * 3.1f;
        return from < to ? BoothGroove::Min(from + step, to) : BoothGroove::Max(from - step, to);
    }

    // Project the separation of two neighbours onto their line of centres.
    // Only respond to rapid closure just outside the contact solver's radius.
    inline double SeparationStep(double distance, double closing, double dt)
    {
        if (distance <= 36. || distance >= 52. || closing <= 24.)
            return 0.;
        const double shortfall = 36. + closing * .12 - distance;
        if (shortfall <= 0.)
            return 0.;
        const double response = shortfall * 1.8;
        return dt * (response < 12. ? response : 12.);
    }
}
