// What repeats in a song, as every light show reads it: the notes of the kick, the bassline, the plucks and the
// snares, and the hammering before a drop. BoothPattern.h finds them when a song loads, FBoothSong::At fills them
// in for one moment. Plain C++ without engine objects, so the benches in tools/lights run this very file.
// Everything counts in beats of the song you hear and is worked out from the moment alone: a skip or a photograph
// is always right at once.
#pragma once
#ifndef BOOTH_BENCH
#include "CoreMinimal.h"
#endif

struct FSongHit
{
    float Strong = 0, Ago = 1000, NextStrong = 0, Next = 1000;
}; // the last hit and the next one: how strong (0 to 1), how many beats ago, how many beats until it comes

struct FSongNote
{
    float Strong = 0, Ago = 1000;
    int32 Step = 0;
}; // one of the last few notes and its place in the pattern

/** One thing that repeats. Bars is 0 while it doesn't play or doesn't repeat: then nothing else in here counts. */
struct FSongLane
{
    FSongHit All; // every note. For small lamps that take turns
    FSongHit Five; // the same notes, thinned to at most 5 a second, the strongest kept, the same ones in every
                   // repeat. For big light, full show
    FSongHit Two; // thinned to at most 2 a second. For big light when the lights are calm
    FSongNote Past[4]; // the last four notes, newest first, so a lamp can fade out while its neighbour already has
                       // the next note
    float Long = 0; // how long the newest note rings, in beats
    int32 Steps = 0, Bars = 0; // how many notes one repeat has, and how many bars it lasts: 1, 2 or 4
    float Since = 1000, Sure = 0; // beats since this pattern came in (it starts again when the notes change), and
                                  // how alike the repeats are, 0 to 1

    bool On() const { return Bars > 0; }
};

struct FSongPattern
{
    FSongLane Kick, Bass, Pluck,
        Snare; // Pluck: the synth stab, pluck or chord that sticks out. Snare: snares and claps
    FSongLane Roll; // kicks or snares hammering before a drop. Steps: how many hits it has in all. Only filled
                    // while it runs
    float RollGo = 0, RollRate = 0; // how far through the roll, 0 to 1, and how many hits a beat it has now
    float Busy =
        0; // 0 only voices, pads or a few hats, 1 kick, bassline and a hook together. Quiet parts must look quiet
};

/** Turns notes into light. Full show: up on the note, down before the next. Calm: it swells just before the note,
 * so it stands at its brightest exactly on it, and fades slowly. */
struct FBoothPulse
{
    static float Ease(float X)
    {
        X = X < 0 ? 0 : X > 1 ? 1 : X;
        return X * X * (3 - 2 * X);
    }

    static float Size(float Strong)
    {
        return Strong * (1.6f - .6f * Strong);
    } // soft notes are lifted a little: a note you can hear has to be a light you can see

    static float Rings(float Long, float Fall)
    {
        return Long > .4f ? FMath::Max(.35f, FMath::Min(Fall, 1.05f / Long)) : Fall;
    } // a long note glows as long as it rings: a third is left when it ends

    static float Hard(const FSongHit& H, float Fall = 2.4f)
    {
        return H.Ago > 40 ? 0 : Size(H.Strong) * FMath::Exp(-H.Ago * Fall);
    }

    static float Soft(const FSongHit& H, float Rise, float Fall)
    {
        return FMath::Max(Size(H.Strong) * (1 - Ease(H.Ago / Fall)), Size(H.NextStrong) * Ease(1 - H.Next / Rise));
    } // Rise, Fall: beats

    /** For light that fills the room. Bps: beats a second. */
    static float Room(const FSongLane& L, bool bCalm, float Bps)
    {
        if (!L.On())
            return 0;
        const FSongHit& H = bCalm ? L.Two : L.Five;
        const float Long = FMath::Abs(H.Ago - L.Past[0].Ago) < .02f
                               ? L.Long
                               : 0; // Long belongs to the newest note, which may be one that was thinned out here
        return bCalm ? Soft(H, .16f * Bps, FMath::Max(.50f * Bps, Long)) : Hard(H, Rings(Long, 2.4f));
    }

    /** For lamp group K of Of that take the notes in turn: note 1 the first group, note 2 the second. Small light
     * only. Calm: a lamp starts to swell before its note, stands at its brightest on it and is still fading when
     * its neighbour has the next. */
    static float Turn(const FSongLane& L, bool bCalm, int32 K, int32 Of,
                      float Fall = 0) // Fall: beats a calm lamp takes to fade. 0: as long as the pattern is loose,
                                      // so that a fast line stays a walk from lamp to lamp and doesn't blur
    {
        if (!L.On() || Of < 1)
            return 0;
        float V = 0;
        if (Fall <= 0)
            Fall = FMath::Clamp(6.4f * L.Bars / FMath::Max(1, L.Steps), .6f, 1.5f);
        for (int32 I = 0; I < 4; ++I)
        {
            const FSongNote& N = L.Past[I];
            if (N.Ago < 40 && N.Step % Of == K)
                V = FMath::Max(V, Size(N.Strong) * (bCalm ? 1 - Ease(N.Ago / FMath::Max(Fall, I ? 0.f : L.Long))
                                                          : FMath::Exp(-N.Ago * (I ? 2.2f : Rings(L.Long, 2.2f)))));
        }
        if (bCalm && L.All.Next < .4f && (L.Past[0].Step + 1) % FMath::Max(1, L.Steps) % Of == K)
            V = FMath::Max(V, Size(L.All.NextStrong) * Ease(1 - L.All.Next / .4f));
        return V;
    }
};
