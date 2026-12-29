// The idea of this club: the red holds, the notes are candlelight. The tent over the crowd beats with the bassline
// and its picture jumps outward with every note, the main beams play the notes one bundle after the other along the
// arch, the small heads answer the pluck in ice, flat over the heads, the warm pairs climb up the arch with a roll,
// hit by hit. A drop turns the whole tent into a colour that wasn't there before, ice or gold, and plays the line
// with whole arches: near, middle, far. A song without a pattern gets the show it had before. Two kinds of light.
// Big: the tent, the washes, the soft light, the wide heads. All of it goes up and down together with one number,
// Beat, which counts its own flashes (Guard). Small: one bundle, one arch, one pair. They take turns, so they may
// follow every note.
#pragma once
#ifndef BOOTH_BENCH
#include "BoothLights.h"
#endif

struct FWyrdCues
{
    enum EFilm
    {
        Ripples,
        Embers,
        Nebula,
        Fire
    };

    struct FAsk
    {
        FSongMoment M;
        FBoothLights::EStage Stage = FBoothLights::Idle;
        float To = 1000, Bps = 2.1f, Heard = 1, Clock = 0;
        bool bCalm = false;
    }; // To: beats to the drop. Heard: how much of the bass the mixer lets through, 0 to 1. Clock: seconds, for
       // when nothing plays

    struct FLamp
    {
        float Level = 0, Pan = 0, Down = 27, Speed = 5;
        FLinearColor Color;
    }; // Pan: degrees to the DJ's right. Down: degrees below level. Speed: how fast a head turns there

    struct FLook
    {
        FLinearColor Air, Ray, Note;
        int32 Film;
    }; // Air: what holds, mostly red. Ray: the beams. Note: the big light that beats, never a deep red

    // ---- the whole place
    FLinearColor Air = FLinearColor(1, .045f, .04f), Ray = FLinearColor(1, .30f, .16f),
                 Note = FLinearColor(1, .60f, .34f), Hit = FLinearColor(1, .86f, .88f);
    float Hold = 0, Beat = 0, White = 0, Kick = 0; // the light that holds, the light that beats, the white hit of a
                                                   // drop, the kick (small lamps only while a bassline plays)
    int32 Film = Ripples;
    float FilmLevel = .5f, Push = 0; // the picture on the tent, how bright, and how much faster it runs right now
    float Ribs = 0, Run = 0, Sculpt = 0, Poles = 0, RunHard = 0;
    FLinearColor Tint = FLinearColor(1, .045f, .04f); // the bars on the ribs, how far the light has run through
                                                      // them, the two sculptures, the stripes on the tent poles
    bool bDrop = false, bBlack = false, bDark = false, bBreak = false, bCalm = false, bBass = false, bPluck = false,
         bRoll = false, bLed = false,
         bHits = false; // bLed: a pattern leads the show. bHits: the first beats of a drop, when the light stands
                        // in the air and the people stay dim

    static float Ease(float X) { return FMath::SmoothStep(0.f, 1.f, X); }

    static float Rnd(int32 A, int32 B)
    {
        uint32 H = uint32(A) * 73856093u ^ uint32(B) * 19349663u;
        H ^= H >> 13;
        H *= 0x5bd1e995u;
        H ^= H >> 15;
        return float(H & 0xffff) / 65535.f;
    }

    static float Even(const FLinearColor& C) { return FMath::Min(1.f, 1.1f / (C.R + C.G + C.B)); }

    static FLinearColor Red() { return FLinearColor(1, .045f, .04f); }

    static FLinearColor Ember() { return FLinearColor(1, .30f, .16f); }

    static FLinearColor Amber() { return FLinearColor(1, .22f, .10f); }

    static FLinearColor WarmHit() { return FLinearColor(1, .64f, .40f); }

    static FLinearColor ColdHit() { return FLinearColor(1, .86f, .88f); }

    static FLinearColor Blue() { return FLinearColor(.11f, .41f, 1); }

    static FLinearColor Ice() { return FLinearColor(.70f, .86f, 1); }

    static FLinearColor GreenWhite() { return FLinearColor(.80f, 1, .86f); }

    static FLinearColor Wine() { return FLinearColor(.62f, .04f, .30f); }

    static FLinearColor Bulb() { return FLinearColor(1, .60f, .30f); }

    static FLinearColor Candle() { return FLinearColor(1, .60f, .34f); }

    static FLinearColor Electric() { return FLinearColor(.03f, .34f, 1.35f); }

    static FLinearColor Violet() { return FLinearColor(1.0f, .06f, 1.15f); }

    static FLook Look(int32 K)
    {
        switch (K)
        {
        case 0:
            return {Red(), Ember(), Candle(), Ripples};
        case 1:
            return {Red(), GreenWhite(), Candle(), Fire};
        case 2:
            return {Amber(), WarmHit(), WarmHit(), Embers};
        case 3:
            return {Blue(), Ice(), Ice(), Nebula};
        case 4:
            return {Wine(), Ice(), FLinearColor(1, .62f, .66f), Fire};
        case 5:
            return {Electric(), FLinearColor(.42f, .72f, 1), FLinearColor(.80f, .93f, 1),
                    Nebula}; // the drop in electric blue, ice on the notes
        default:
            return {Violet(), FLinearColor(.45f, .80f, 1), FLinearColor(.80f, .93f, 1),
                    Nebula}; // the drop in magenta and violet, the beams in ice blue against it
        }
    }

    /** One note as light in the full show: a hard front, then about half of it for as long as the note rings, gone
     * before the next one. So a line without gaps still beats. Gap: beats from this note to the next */
    static float Ring(float Strong, float Ago, float Long, float Gap)
    {
        if (Strong <= 0 || Ago > 40)
            return 0;
        const float Keep = FMath::Clamp(Long, .12f, FMath::Max(.12f, Gap - .22f)), S = .55f + .45f * Strong;
        const auto Body = [](float X) {
            return .50f * (1 - .12f * FMath::Min(X, 4.f)) + .50f * FMath::Exp(-X * 4.5f);
        };
        return S * (Ago < Keep ? Body(Ago) : Body(Keep) * FMath::Exp(-(Ago - Keep) * 7));
    }

    /** The big light of one lane, thinned: at most 5 flashes a second, calm 2. Calm: it swells up to the note and
     * sinks slowly */
    float Room(const FSongLane& L) const
    {
        const FSongHit& H = bCalm ? L.Two : L.Five;
        const float Long = FMath::Abs(H.Ago - L.All.Ago) < .01f ? L.Long : 0.f;
        if (!bCalm)
            return Ring(H.Strong, H.Ago, Long, H.Ago + H.Next);
        const float Rise = .20f * Q.Bps,
                    Fall = FMath::Clamp(H.Ago + H.Next - Rise, .3f * Q.Bps, FMath::Max(.65f * Q.Bps, Long));
        const auto S = [](float V) {
            return V > 0 ? .55f + .45f * V : 0.f;
        };
        return FMath::Max(
            H.Ago < 40 ? S(H.Strong) * (1 - Ease(H.Ago / Fall)) * (.70f + .30f * FMath::Exp(-H.Ago * 2)) : 0.f,
            H.Next < 40 ? S(H.NextStrong) * Ease(1 - H.Next / Rise) : 0.f);
    }

    /** How many groups of lamps a line needs, so that every repeat draws the same picture */
    static int32 Groups(const FSongLane& L)
    {
        return L.Steps < 4 ? FMath::Max(1, L.Steps) : L.Steps % 4 && L.Steps % 3 == 0 ? 3 : 4;
    }

    /** Too many notes a second for whole arches (full show 4.6, calm 1.9): then every arch plays the line in
     * bundles, a quarter of the lamps at a time, and the view as a whole stays level */
    bool Quick(const FSongLane& L) const { return L.Steps * Q.Bps > L.Bars * 4 * (bCalm ? 1.9f : 4.6f); }

    /** Notes a second */
    float Rate(const FSongLane& L) const { return L.Steps * Q.Bps / (FMath::Max(1, L.Bars) * 4); }

    /** FBoothPulse::Turn, and the group that has the note keeps it until the next one takes over: the light walks,
     * and the place as a whole stays level */
    static float Walk(const FSongLane& L, int32 K, int32 Of)
    {
        const float V = FBoothPulse::Turn(L, true, K, Of);
        return L.On() && L.Past[0].Ago < 4 && L.Past[0].Step % Of == K
                   ? FMath::Max(V, FBoothPulse::Size(L.Past[0].Strong) * FBoothPulse::Ease(L.All.Next / .4f))
                   : V;
    }

    /** Calm: the arches take the notes in turn, near, middle, far, and swell into each one. A line too quick for
     * that is split along the arches as well, so no lamp comes more than about once a second */
    float Calm(const FSongLane& L, int32 Row, int32 N, int32 Many) const
    {
        if (L.Steps < 3)
            return Walk(L, Row % FMath::Max(1, L.Steps), FMath::Max(1, L.Steps));
        const int32 Parts = FMath::Clamp(FMath::FloorToInt(Rate(L) / 3.4f) + 1, 1, 4);
        return Walk(L, N * Parts / Many * 3 + Row - 1, Parts * 3);
    }

    /** Small lamps in turns: group K of Of. All: a place in the pattern that takes every group at once, -1 none */
    float Turn(const FSongLane& L, int32 K, int32 Of, int32 All = -1) const
    {
        float V = 0;
        const float Gap = L.All.Ago + L.All.Next, Slow = FMath::Clamp(Of * Gap * .9f, .6f, 1.6f);
        for (int32 I = 0; I < 4; ++I)
        {
            const FSongNote& N = L.Past[I];
            if (N.Ago > 40 || N.Strong <= 0 || (N.Step % Of != K && N.Step % Of != All))
                continue;
            const float S = .55f + .45f * N.Strong, Keep = I ? 0.f : FMath::Min(L.Long, 2.f);
            V = FMath::Max(V, bCalm
                                  ? S * FMath::Min(1.f, .45f + N.Ago * 5) * (1 - Ease((N.Ago - .6f * Keep) / Slow))
                              : I ? S * .78f * FMath::Exp(-N.Ago * 4.2f)
                                  : Ring(N.Strong, N.Ago, L.Long, Gap));
        }
        if (bCalm && L.Steps > 0 && L.All.Next < .3f)
        {
            const int32 Next = (L.Past[0].Step + 1) % L.Steps % Of;
            if (Next == K || Next == All)
                V = FMath::Max(V, (.55f + .45f * L.All.NextStrong) * .5f * Ease(1 - L.All.Next / .3f));
        } // calm: it comes up a little before the note
        return V;
    }

    /** The white hits of a drop, 0 to 1. On = beats since the drop. The first is up in a fifth of a beat and holds
     * for a beat and a half (measured: .4 to 1.2 seconds), with a bassline to show for one beat. After that a short
     * one every second beat up to 16, but only when no pattern leads. Calm lights: only the first, softer */
    float HitAt(float On) const
    {
        if (On < 0 || On >= (bCalm || bLed ? 4 : 16))
            return 0;
        const float Keep = bLed ? .9f : 1.6f, Fade = bLed ? .9f : 1.4f;
        if (On < 4)
            return (bCalm ? .50f : 1.f) * (On < .2f    ? .4f + 3 * On
                                           : On < Keep ? 1.f
                                                       : FMath::Square(FMath::Max(0.f, 1 - (On - Keep) / Fade)));
        const int32 N = FMath::FloorToInt(On);
        if (N % 2)
            return 0;
        const float Past = On - N;
        return (N % 4 ? 0.f : .4f) * (Past < .18f ? 1.f : FMath::Exp(-(Past - .18f) * 7));
    }

    void Step(const FAsk& Ask, float Dt)
    {
        const float Was = Q.M.Beat;
        const bool bDropWas = bDrop;
        Q = Ask;
        const FSongMoment& M = Q.M;
        const FSongPattern& P = M.Play;
        const bool bJump = FMath::Abs(M.Beat - Was) > 6;
        const float Ran = bJump ? 0.f : FMath::Clamp(M.Beat - Was, 0.f, 2.f);
        bCalm = Q.bCalm;
        bDrop = Q.Stage == FBoothLights::Drop;
        bBlack = Q.Stage == FBoothLights::Black;
        bDark = bBlack || Q.Stage == FBoothLights::Build;
        bBreak = Q.Stage == FBoothLights::Break ||
                 (bDark && (M.Part == ESongPart::Breakdown || M.Part == ESongPart::Build));
        Since = M.BeatsSinceDrop;
        Big = M.DropSize > 0 ? M.DropSize : .7f;
        Whole = FMath::FloorToInt(M.Beat);
        In = M.Beat - Whole;
        No = FMath::Max(0, M.DropNumber);
        T = M.bPlaying ? M.Beat : Q.Clock * .6f;
        Every = Q.Bps > 2.21f ? 2 : 1;
        // ---- who plays
        const bool bLive = M.bPlaying && !bBlack;
        bRoll = bLive && P.Roll.On() && !(bDrop && Since < 4);
        bBass = bLive && P.Bass.On() && Q.Heard > .05f && !bRoll;
        bKick = bLive && P.Kick.On() && Q.Heard > .05f;
        bPluck = bLive && P.Pluck.On() && !bRoll;
        bSnare = bLive && P.Snare.On() && !bRoll;
        if (P.Busy > .001f || P.Kick.On() || P.Bass.On() || P.Pluck.On() || P.Snare.On() || P.Roll.On())
            Known = 128;
        else if (M.bPlaying)
            Known = bJump ? 0.f : FMath::Max(0.f, Known - Ran);
        Lead = bBass ? &P.Bass : bDrop && bKick && !bRoll ? &P.Kick : nullptr;
        if (Lead || bRoll)
        {
            Led = 1;
        }
        else
            Led = bJump ? 0.f : FMath::Max(0.f, Led - Ran / 16);
        bLed = Led > 0 && bLive; // a gap of a few bars in the line doesn't bring the old show back
        const float Full = FMath::Lerp(.7f, 1.f, FMath::SmoothStep(.15f, .5f, P.Busy));
        Thud = FMath::Max(M.Low, Thud - Dt * .9f);
        const float Punch =
            !M.bPlaying ? 0.f
            : bKick     ? Room(P.Kick) * Q.Heard
                        : FMath::SmoothStep(.22f, .55f, Thud) * (bCalm ? .6f * Tick() : FMath::Exp(-In * 3.4f));
        Kick = !bKick ? Punch
                      : Q.Heard * (bCalm ? (bBass ? .25f : 1.f) * Room(P.Kick)
                                         : FBoothPulse::Hard(P.Kick.All,
                                                             3.2f)); // calm: one thing beats at a time, and while
                                                                     // there is a bassline that is the bassline
        if (!bBass || Q.Heard < .5f)
        {
            Gone = bJump ? 1000.f : Gone + Ran;
        }
        else
        {
            if (bJump || Gone > .75f)
            {
                Enter = bJump || Gone >= 8 ? 1.f : .4f;
                Came = bJump ? P.Bass.Since : 0.f;
            }
            else
                Came += Ran;
            Gone = 0;
        } // the bassline comes in after a quiet part: that moment hits
        const float New = bBass && !bDrop && !bDark ? Enter * FMath::Exp(-Came * .8f) : 0.f;
        // ---- colours. One rules for a long time: red most of the night, then amber, blue, wine. A drop turns
        // everything electric blue or violet for 32 beats, then the other one, and never goes back to red or amber:
        // those belong to the rest of the night
        static const int32 Order[] = {0, 0, 2, 0, 4, 0, 2, 3}, Pause[] = {0, 2, 3}, Bright[] = {6, 5, 6};
        int32 Pal = bBreak ? Pause[No % 3] : Order[(M.Look / 2) % 8];
        if (bDrop)
            Pal = Since < 32            ? Bright[No % 3]
                  : Bright[No % 3] == 5 ? (int32(Since / 48) % 2 ? 5 : 6)
                                        : (int32(Since / 48) % 2 ? 6 : 5);
        const FLook Want = Look(Pal);
        const float Mix = bJump ? 1.f : FMath::Min(1.f, Dt * (bDrop && Since < 4 ? 30.f : 1.5f));
        Air = FMath::Lerp(Air, Want.Air, Mix);
        Ray = FMath::Lerp(Ray, Want.Ray, Mix);
        FLinearColor ToNote = Want.Note;
        if (bRoll)
            ToNote = FMath::Lerp(Candle(), WarmHit(), P.RollGo);
        Note = FMath::Lerp(Note, ToNote, Mix);
        Hit = FMath::Lerp(ColdHit(), Ice(), .8f);
        // ---- how light it is
        const float E = M.Energy > 0 ? FMath::Lerp(.75f, 1.15f, M.Energy) : 1.f,
                    Base = bBreak ? .13f
                                  : (M.Part == ESongPart::Intro || M.Part == ESongPart::Outro ? .42f : .52f) * E;
        float Goal = 0, Fast = 0, Wh = 0;
        Blink = 1;
        bHalves = false;
        Dim = 1;
        Wild = !bDrop ? 0.f : (Since < 32 ? 1.f : Since < 64 ? .8f : .6f) * FMath::Lerp(.75f, 1.f, Big);
        if (!M.bPlaying)
        {
            Goal = .34f;
            Dim = .65f;
        }
        else if (bBlack)
            Blink = Dim = 0;
        else if (bRoll)
        {
            const float Go = FMath::Clamp(P.RollGo, 0.f, 1.f), Quick = Ease((P.RollRate * Q.Bps - 4) / 2);
            Climb = Go;
            Fast = (.12f + .27f * Go) * Room(P.Roll) * (bCalm ? .28f : FMath::Lerp(.9f, .7f, Quick));
            Goal = .05f + Go * (bCalm ? .11f : .06f + .08f * Quick);
            Dim = .6f;
        } // up with every hit, and higher every time. Hits too quick for the eye: the place also rises steadily
          // under them
        else if (bDrop)
        {
            const float On = Since < 3 ? Since : M.Beat - FMath::RoundToFloat(M.Beat - Since);
            Wh = HitAt(On);
            Dim = FMath::Lerp(.82f, 1.f, Big) * (Since < 32 ? 1.f : Since < 64 ? .85f : .72f);
            if (bLed)
            {
                Goal = (bCalm ? .96f : .79f) * Dim;
                Fast = (bCalm ? .14f : .74f) * Dim * (Lead ? Room(*Lead) * (bBass ? Q.Heard : 1.f) : .5f * Tick());
                Fast = FMath::Max(Fast,
                                  (bCalm ? .60f : .74f) * Dim * (1 - Ease((Since - 1.2f) / (bCalm ? 1.6f : .7f))));
            } // it opens as one long light that sinks into the line
            else
            {
                Goal = (bCalm ? 1.1f : .84f) * Dim;
                Fast = (bCalm ? .22f : .36f) * Dim * FMath::Max(Tick(), 1 - Ease((Since - 1.2f) / .7f));
            }
        }
        else
        {
            Dim = Base;
            if (bDark)
                Dim *= FMath::Lerp(1.f, .05f, Ease((32 - Q.To) / 20.f) * FMath::Lerp(.65f, 1.f, Big));
            if (bDark && Q.To <= 8 && !bLed && Known > 0)
            {
                Dim = .10f;
                Goal = .10f;
            } // we know this song and nothing hammers here: only a voice, or a pad. It stays quiet, a low light and
              // a few beams that gather, so the drop has all the contrast
            else if (bDark && Q.To <= 8 && !bLed)
            {
                if (bCalm)
                {
                    Dim = .16f;
                    Goal = .16f;
                } // less flashing: a steady low light instead of on and off
                else
                {
                    Dim = .70f;
                    bHalves = Q.To <= 4 && Every == 1;
                    Blink = Whole % Every ? 0.f : In < (Q.To <= 4 ? .5f : .38f) ? 1.f : 0.f;
                    Goal = .05f;
                    Fast = .30f * Blink * (bHalves ? .6f : 1.f);
                } // on, off, on, off. In the last bar left and right take turns, so no part of it flashes faster
                  // than the beat
            }
            else if (bBass)
            {
                const float K = bBreak || bDark ? .6f : 1.f;
                Goal = Dim * (bCalm && !bBreak ? .50f : .36f) + .14f * New;
                Fast = ((bCalm ? .12f : .50f) * E * K + .10f * New) * Full * Q.Heard * Room(P.Bass);
            }
            else
            {
                Goal = Dim * (bBreak || bDark ? 1.f : .70f);
                Fast = bBreak || bDark ? 0.f : Dim * .08f * Punch;
            }
        }
        Hold += (Goal - Hold) *
                (bJump || bBlack || (bDrop && Since < 4) ? 1.f : FMath::Min(1.f, Dt * (bDark ? 14.f : 5.f)));
        const float Most = FMath::Max(Fast, Wh), Kept = Guard(Most, Dt, bJump || (bDrop && !bDropWas));
        Beat = Most > 0 ? Fast * Kept / Most : 0.f;
        White = Most > 0 ? Wh * Kept / Most : 0.f;
        bHits = bDrop && Since < (bLed ? 3 : 16) && !bCalm;
        // ---- the picture on the tent
        const float Open = bDrop ? .3f * FMath::Exp(-FMath::Max(0.f, Since - 1) * .45f) * (bCalm ? .6f : 1.f) : 0.f;
        Film = bDrop                          ? Want.Film
               : bRoll                        ? int32(Embers)
               : bBreak                       ? (No % 2 ? int32(Nebula) : int32(Fire))
               : bLed && Want.Film == Ripples ? int32(Embers)
                                              : Want.Film;
        const float ToFilm = bBlack             ? 0.f
                             : !M.bPlaying      ? .55f
                             : bRoll            ? .08f + (bCalm ? .12f : .16f) * Climb
                             : bBreak && !bDark ? .20f
                             : bDrop            ? (Air.R > .4f ? .28f : .14f)
                             : bBass            ? .30f
                             : bDark            ? .30f * FMath::Min(1.f, Dim / .20f) * Blink
                                                : .45f;
        FilmHold += (ToFilm - FilmHold) * (bBlack || bJump ? 1.f : FMath::Min(1.f, Dt * (bDrop ? 20.f : 3.f)));
        FilmLevel =
            bBlack
                ? 0.f
                : FilmHold + Open + .35f * New +
                      Beat * (bDrop ? .10f
                              : Film == Ripples || Film == Embers
                                  ? (bCalm ? .12f : .22f)
                                  : .60f); // ripples and embers are nearly pure red: they jump outward with the
                                           // notes and hardly get brighter. The light on the cloth does the beating
        const float Jolt = Film == Embers ? 1.6f : Film == Fire ? 2.4f : 5.f;
        Push = 0;
        if (const FSongLane* L = bRoll ? &P.Roll : Lead)
            Push = Jolt * 6 * Q.Bps * FMath::Clamp(L->All.Ago + L->All.Next, .2f, 1.f) *
                   FMath::Exp(-L->All.Ago * 6) * (bBass ? Q.Heard : 1.f) * (bCalm ? .04f : .6f);
        if (bDrop && Since < 2)
            Push +=
                (bCalm ? 1 : 8) * (1 - Since / 2); // every note throws the picture outward, the drop most of all
        // ---- the bars on the ribs, the sculptures, the poles
        if (const FSongLane* L = bRoll ? &P.Roll : Lead)
        {
            const int32 S = FMath::Max(1, L->Steps), Laps = FMath::Max(1, FMath::FloorToInt(S / 8.f + .5f));
            const float At = L->Past[0].Step + Ease(L->Past[0].Ago / (bCalm ? .6f : .35f));
            Run = bRoll ? 4096 - At : 8 * Laps * (1 - At / S);
        } // the light runs one step further out through the ribs with every note, and is back where it began when
          // the line is
        else
            Run = FMath::Fmod(Run + Dt * Q.Bps * (bCalm ? .25f : bDrop ? 1.f : .5f), 4096.f);
        const float Glow = Hold + Beat;
        Ribs = FMath::Max(White, bLed ? .16f + 1.1f * Beat : Glow);
        Sculpt = bLed ? (bDrop || bBass ? .46f + .12f * Kick : .34f + .36f * Kick) : Glow * (bDrop ? 1.3f : 1.f);
        Poles = bLed ? .20f + 1.1f * Beat : Glow * (.7f + .3f * Punch);
        RunHard = (bDrop || bLed) && !bCalm ? 1.f : 0.f;
        Tint = bDrop ? FMath::Lerp(Air, Ray, .35f) : bLed ? FMath::Lerp(Air, Note, .8f) : Air;
        if (bBlack)
            Ribs = Sculpt = Poles = 0;
    }

    /** One moving head. Row 1 the wide ones on arch 1, 2 the main beams, 3 the small ones. N of Many, from the DJ's
     * left */
    FLamp Head(int32 Row, int32 N, int32 Many, int32 Id) const
    {
        const FSongPattern& P = Q.M.Play;
        const float U = 2.f * N / (Many - 1) - 1;
        const bool bWide = Row == 1, bSmall = Row == 3, bLeft = N * 2 < Many;
        const int32 Pair = FMath::Min(N, Many - 1 - N), Pairs = FMath::Max(1, (Many + 1) / 2);
        FLamp O;
        O.Pan = U * 24;
        O.Down = bWide ? 34 : 27;
        O.Color = Air;
        if (bBlack)
        {
            O.Pan = U * 46;
            O.Speed = 40;
            return O;
        } // in the black they turn to the drop's first picture
        const auto Red = [&](float Keep, float Beats) {
            O.Level = Keep + Beats;
            O.Color = (Air * Keep + Note * Beats) * (1 / FMath::Max(O.Level, .001f));
        }; // the red holds, the notes come on top in their own colour
        if (bPluck && bSmall) // the pluck: a flat fan of ice just over the heads, from the middle outwards. These
                              // lamps do nothing else while there is one
        {
            const int32 Of = Groups(P.Pluck);
            const float V = Turn(P.Pluck, (Pairs - 1 - Pair) * Of / Pairs, Of);
            O.Pan = U * (34 + 12 * V);
            O.Down = 13 - 4 * V;
            O.Speed = 12;
            O.Level = V * (bDrop ? 1.f : bBreak || bDark ? .55f : .85f);
            O.Color = !bDrop && Air.B > .6f && Air.R < .5f ? Candle() : Ice();
            return O;
        }
        if (bRoll) // from the outside in, one pair more every few hits, and with every hit the other half of them
        {
            const float Came2 = FMath::Clamp(2 + Climb * Pairs - Pair, 0.f, 1.f);
            O.Color = Note;
            O.Speed = 6;
            O.Pan = U * FMath::Lerp(30.f, 12.f, Climb);
            O.Down = bWide ? 34 : FMath::Lerp(33.f, 20.f, Climb);
            if (bWide)
            {
                Red(.10f + .20f * Climb, .8f * Beat);
                return O;
            }
            if (bSmall)
                return O;
            const float V = Turn(P.Roll, N % 2, 2);
            O.Level = Came2 * (.35f + .65f * Climb) * (bCalm ? .35f + .55f * V : .12f + .88f * V);
            return O;
        }
        if (bHits) // a new picture for every second beat, with a pattern for every bar
        {
            const float On = Since < 3 ? Since : Q.M.Beat - FMath::RoundToFloat(Q.M.Beat - Since);
            const int32 Shot = FMath::FloorToInt((On + .5f) / 4), K = Shot % 4;
            O.Speed = Since < 1 ? 40 : 14;
            if (K == 0)
                O.Pan = U * 46;
            else if (K == 1)
            {
                O.Pan = -U * 40;
                O.Down += 8;
            }
            else if (K == 2)
            {
                O.Pan = (Row + N) % 2 ? 32 : -32;
                O.Down -= 6;
            }
            else
            {
                O.Pan = (Rnd(Id, Shot) - .5f) * 100;
                O.Down = 14 + 36 * Rnd(Shot, Id);
            }
            O.Level = FMath::Max(White, bLed ? 0.f : bWide ? .45f : .66f + .10f * Kick);
            O.Color = FMath::Lerp(Ray, Hit, .6f * White);
            if (!bLed)
                return O;
        }
        if (bDrop)
        {
            const int32 Sub = FMath::Max(0, int32((Since - 16) / 16)) % (bCalm ? 5 : 6),
                        Beats = Whole / (bCalm ? 4 : 1);
            const float Pace = bCalm ? .06f : .2f;
            float Lv = 0; // without a pattern, and calm: everything slower
            if (!bHits)
                O.Speed = bCalm ? 2 : bLed ? 10 : 14;
            if (!bHits)
            {
                if (bLed && Since < 16)
                {
                    O.Pan = U * (Row == 2 ? 46 : 38);
                    O.Down = bWide ? 40 : bSmall ? 14 : 27;
                    O.Pan += 5 * FMath::Sin(T * PI / 8 + Row);
                } // near, middle, far: every arch has its own part of the floor, so a line walks through the crowd
                else if (Sub == 0)
                {
                    O.Pan = U * 40;
                    O.Down += 9 * FMath::Sin(Pace * T * PI / 2);
                    Lv = Beats % 3 == Row - 1 ? 1.f : bCalm ? .70f : .40f;
                } // arch by arch, one a beat
                else if (Sub == 1)
                {
                    O.Pan = 40 * FMath::Sin(Pace * T * PI / 2 + U * 1.3f);
                    O.Down += 10 * FMath::Cos(Pace * T * PI / 2 + Row * 1.3f);
                    Lv = .85f;
                }
                else if (Sub == 2)
                {
                    O.Pan = -U * 44;
                    O.Down += 10 * FMath::Sin(T * PI / 4 + Row);
                    Lv = (N + Beats) % 2 ? 1.f : bCalm ? .45f : .06f;
                } // crossed, neighbours taking turns
                else if (Sub == 3)
                {
                    O.Pan = U * 14 + 26 * FMath::Sin(Pace * T * PI + N * 1.57f);
                    O.Down += 13 * FMath::Cos(Pace * T * PI + N * 1.57f);
                    Lv = .9f;
                } // circles
                else if (Sub == 4)
                {
                    O.Pan = U * 26;
                    O.Down = 60 - 44 * FMath::Frac(T / (bCalm ? 8 : 2) + Row * .33f);
                    Lv = .5f + .5f * Tick();
                } // the light rolls out over the crowd
                else
                {
                    O.Pan = (Rnd(Id, Whole) - .5f) * 100;
                    O.Down = 12 + 40 * Rnd(Whole, Id);
                    Lv = Rnd(Id * 3, int32(Q.M.Beat * 2)) > .45f ? 1.f : 0.f;
                    O.Speed = 30;
                } // every head jumps somewhere else on the beat
            }
            if (bCalm && !bLed)
            {
                O.Pan = U * 40 + 3 * FMath::Sin(T * PI / 32);
                O.Down = bWide ? 34 : 27;
            } // calm: the fan never crosses over itself, only the levels change
            if (bLed) // one arch a note. The first note of four takes all of them
            {
                float V = .4f;
                if (Lead && bCalm)
                    V = Q.Heard * Calm(*Lead, Row, N, Many);
                else if (Lead)
                {
                    const int32 Of = Groups(*Lead);
                    V = Quick(*Lead) ? Turn(*Lead, (N * Of / Many + Row) % Of, Of)
                        : Of == 1    ? Turn(*Lead, 0, 1)
                        : Of == 2    ? (bWide ? FMath::Max(Turn(*Lead, 0, 2), Turn(*Lead, 1, 2))
                                              : Turn(*Lead, bPluck ? 0 : Row - 2, 2, bPluck ? 1 : -1))
                        : Of == 3    ? Turn(*Lead,
                                         Row == 2 ? 0
                                            : bWide  ? 1
                                                     : 2,
                                            3)
                                     : Turn(*Lead,
                                         Row == 2 ? 1
                                            : bWide  ? 3
                                                     : 2,
                                            4, bPluck && Row == 2 ? 2 : 0);
                    if (Of == 4 && bPluck && Row == 2 && !Quick(*Lead))
                        V = FMath::Max(V, Turn(*Lead, 0, 4));
                    V *= bBass ? Q.Heard : 1.f;
                    if (!bCalm)
                        V = FMath::Max(V, 1 - Ease((Since - 1.2f) / .7f));
                }
                O.Level = FMath::Max(O.Level, (bCalm                  ? .10f + .80f * V
                                               : Lead && Quick(*Lead) ? .40f + .42f * V
                                                                      : .38f + .50f * V) *
                                                  Dim * (bWide ? (bCalm ? 1.f : .75f) : 1.f));
                O.Color = FMath::Lerp(bWide ? FMath::Lerp(Air, Ray, .6f) : Ray, Hit, .6f * White);
                return O;
            }
            O.Level = Lv * FMath::Lerp(.62f, 1.f, Wild) * (bWide ? .7f : 1.f) * (bCalm ? .75f : .85f);
            O.Color = (Row + N) % 3 == 0 || Air.G + Air.B < .25f ? Ray : Air;
            return O; // a deep red never goes on and off
        }
        const float Half = !bHalves ? Blink : (bLeft == (Whole % 2 == 0)) ? Blink : 0.f;
        if (bDark) // they gather to one bundle straight ahead
        {
            const float Near = FMath::Clamp((32 - Q.To) / 32, 0.f, 1.f);
            O.Pan = U * FMath::Lerp(24.f, 10.f, Near);
            O.Down = bWide ? 34 : 24;
            O.Speed = 3;
            const bool bLast = Q.To <= 8 && !bLed;
            O.Level = (bLast   ? (Known > 0 ? (Row == 2 && Pairs - 1 - Pair < 2 ? .16f : 0.f)
                                            : (bCalm ? .25f : .55f) * (Row == 2 ? 1.f : .4f))
                       : bWide ? .4f * (1 - Near)
                               : 0.f) *
                      Half;
            O.Color = bLast ? Ray : Air;
            if (bBass && Row == 2)
            {
                const int32 Of = Groups(P.Bass);
                O.Level = FMath::Max(O.Level, .5f * (1 - .5f * Near) * Q.Heard * Turn(P.Bass, N * Of / Many, Of));
                O.Color = Ray;
            }
            return O;
        }
        if (bBass) // the line, along the arch: every note its own bundle, the same bundle in every repeat. Three
                   // ways to lay it out, a new one every 32 beats. The heads nod up with their note
        {
            if (bSmall)
            {
                O.Pan = U * 34;
                O.Down = 13;
                return O;
            }
            if (bWide)
            {
                O.Pan = U * 28 + 6 * FMath::Sin(T * PI / 16 + U * 2);
                Red(.26f * (bBreak ? .7f : 1.f), 1.0f * Beat);
                return O;
            }
            const int32 Of = bCalm ? FMath::Clamp(FMath::FloorToInt(Rate(P.Bass)) + 1, Groups(P.Bass), Pairs)
                                   : Groups(P.Bass),
                        Way = Q.M.Look % 3,
                        K = Way == 0 ? N * Of / Many : (Way == 1 ? Pair : Pairs - 1 - Pair) * Of / Pairs;
            const float V = bCalm ? Walk(P.Bass, K, Of) : Turn(P.Bass, K, Of);
            O.Pan = U * (Way == 1 ? -26 : 26);
            O.Down = bCalm ? 26 : 30 - 9 * V;
            O.Speed = bCalm ? 2 : 14;
            O.Level = (Quick(P.Bass) ? (bCalm ? .28f + .30f * V * Q.Heard : .24f + .42f * V * Q.Heard)
                                     : .05f + .90f * V * Q.Heard) *
                      (bBreak ? .6f : 1.f);
            O.Color = Ray;
            return O;
        }
        if (bBreak)
        {
            O.Pan = U * 30;
            O.Down = bWide ? 40 : 22;
            O.Level = bWide ? .20f : Row == 2 && N % 4 == 1 ? .22f : 0.f;
            O.Color = bWide ? Air : Ray;
            O.Speed = 1.5f;
            return O;
        } // a few fixed beams, nothing moves: the tent has the stage
        const int32 Shape = Q.M.Look % 5;
        const float Slow = FMath::Sin(T * PI / 16 + U * 2);
        O.Speed = 2;
        O.Color = bWide ? Air : Ray;
        if (bWide)
        {
            O.Pan = U * 28 + 10 * Slow;
            Red(.45f, .15f * Kick);
        }
        else if (Shape == 0)
        {
            O.Pan = U * 22 + 4 * Slow;
            O.Down += 3 * Slow;
            O.Level = bSmall ? 0.f : .38f + .22f * Kick;
        } // one row of parallel beams, hardly moving (lights/0015)
        else if (Shape == 1)
        {
            O.Pan = -U * 18 + 3 * Slow;
            O.Level = bSmall ? .38f + .22f * Kick : .16f;
        } // two rows, crossed (0014)
        else if (Shape == 3)
        {
            O.Pan = 0;
            O.Down += 4;
            O.Level = !bSmall && (N + Whole / 2) % 2 ? .55f : 0.f;
        } // straight ahead, neighbours taking turns every two beats
        else if (Shape == 4)
        {
            O.Pan = U * 44;
            O.Down = bSmall ? 34 : 17;
            O.Level = .30f + .15f * Kick;
        } // wide open. In shape 2 only the bars on the ribs run
        O.Level *= Dim / .52f;
        return O;
    }

    /** One of the lamps that don't move. Row 0 the bulbs of the warm pairs along arch 2, 1 the flat panels, 2 the
     * low bars beside the white wall. N of Many, from the DJ's left */
    FLamp Fixed(int32 Row, int32 N, int32 Many) const
    {
        const FSongPattern& P = Q.M.Play;
        FLamp O;
        O.Speed = 30;
        O.Color = FMath::Lerp(Bulb(), Hit, White);
        if (bBlack)
            return O;
        const bool bLeft = N * 2 < Many;
        const float Low = bDark ? FMath::Clamp((Q.To - 12) / 20, 0.f, 1.f) : 1.f,
                    Half = !bHalves                      ? Blink
                           : (bLeft == (Whole % 2 == 0)) ? Blink
                                                         : 0.f;
        const bool bLast = bDark && Q.To <= 8 && !bLed && Known <= 0;
        if (Row == 0) // it draws the arch: always a little on, everything on a hit
        {
            const int32 Pair = N / 2, Up = FMath::Min(Pair, Many / 2 - 1 - Pair), Side = FMath::Max(1, Many / 4);
            O.Level = FMath::Max(.6f * White, .11f * Low);
            if (bRoll) // the roll climbs the arch from both feet, a step with every hit: the hits left, right,
                       // left, right
            {
                const float Top = Side * (P.Roll.Past[0].Step + Ease(P.Roll.Past[0].Ago / .2f)) /
                                  FMath::Max(1, P.Roll.Steps),
                            On = FMath::Clamp(Top + 1 - Up, 0.f, 1.f),
                            Tip = FMath::Max(0.f, 1 - FMath::Abs(Top - Up) / 1.5f),
                            V = Turn(P.Roll, bLeft ? 0 : 1, 2);
                O.Level =
                    On * (bCalm ? .22f + .35f * Climb + .35f * Tip : .14f + (.35f + .5f * Climb) * V + .2f * Tip);
                return O;
            }
            if (bDrop && Lead)
            {
                const int32 Of = Groups(*Lead);
                O.Level =
                    FMath::Max(O.Level, .05f + .50f * Dim * Turn(*Lead, Pair * Of / FMath::Max(1, Many / 2), Of));
            } // and the line runs along it
            else if (bDrop && !bCalm && !bLed && Since >= 16 && Since < 48)
                O.Level = FMath::Max(O.Level, (N + int32(Q.M.Beat * 4)) % 6 < 2 ? .45f : .06f);
            else if (bLast)
                O.Level += .3f * Half * (bCalm ? .3f : 1.f);
            if (bSnare && Pair % 2 == P.Snare.Past[0].Step % 2)
                O.Level = FMath::Max(
                    O.Level,
                    (bDrop ? .6f : .34f) * FMath::SmoothStep(.2f, .5f, P.Busy) *
                        (bCalm ? FBoothPulse::Soft(P.Snare.All, .2f, .9f)
                               : FBoothPulse::Hard(P.Snare.All, 3.f))); // claps: every second pair twinkles
            if (bBass && !bDrop && Came < 6)
                O.Level = FMath::Max(O.Level, .5f * Enter * FMath::Exp(-Came * 1.1f));
            return O; // the bassline comes in: the whole arch lights up once
        }
        if (Row == 1)
        {
            O.Level = FMath::Max(White, bLast && !bCalm                                         ? .55f * Half
                                        : bRoll && !bCalm && (N % 2 == P.Roll.Past[0].Step % 2) ? .8f * Beat * Climb
                                                                                                : 0.f);
            return O;
        } // only for the hits, the end of a roll and the last eight beats
        const float Keep = bLed ? .16f + .35f * Hold : .55f * Hold,
                    Beats = bLed ? (bDrop   ? .10f
                                    : bBass ? .25f
                                            : .45f) *
                                       Kick
                                 : .55f * Beat,
                    W = .8f * White;
        O.Level = FMath::Max(.001f, Keep + Beats + W);
        O.Color = (Air * Keep + (bDrop ? Ray : Ember()) * Beats + Hit * W) * (1 / O.Level);
        return O; // the kick lives down here while the bassline has the rest
    }

    /** The real lamps that wash the crowd (0), the white wall (1) and the plants (2). Share: how much of the show
     * lands there, Plants: the warm light they always keep */
    FLamp Wash(int32 Group, float Share, float Plants) const
    {
        FLamp O;
        const float Warm = Group == 2 ? Plants : 0.f, Soft = Group ? White : .22f * White,
                    K = (Group == 1 ? .8f
                         : Group    ? 1.f
                                    : .85f) *
                        Share,
                    Low = bDrop && Since < 16 ? (bLed ? .8f : .6f) : 1.f, Keep = Hold * K * Low * Even(Air),
                    Beats = Beat * K * Low * Even(Note);
        if (bBlack)
            return O;
        O.Level = FMath::Max(.001f, Keep + Beats + Soft + Warm);
        O.Color = (Air * Keep + Note * Beats + Hit * Soft + Bulb() * Warm) * (1 / O.Level);
        return O;
    }

    /** The show's light as one colour: on the cloth, in the air, on the people */
    FLinearColor Held() const
    {
        return FMath::Lerp(Air, Candle(), !bDrop && Air.R > .8f ? .12f : 0.f);
    } // the red that holds, a little warmer: a deeper one hops over the line to "deep red" and back with every hit

    /** The cloth is the colour of sand and swallows three quarters of the blue (.514 .386 .243): ice came out beige
     * on it and blue came out grey (pictures/lighting/after2). So in a drop it gets that back, and a note there is
     * the drop's own colour, brighter, with a little ice in it */
    FLinearColor OnCloth() const
    {
        const FLinearColor C = Held() * (Hold * .8f) +
                               (bDrop ? FMath::Lerp(Note, Air, .55f) : Note) * (Beat * .95f) + Hit * (White * .8f);
        return bDrop ? FLinearColor(C.R * 1.7f, C.G * 2.2f, C.B * 3.4f) : C;
    }

    FLinearColor InAir(float Share) const
    {
        const float Low = Share * (bDrop ? 1.35f : 1.f) * (bDrop && Since < 16 ? (bLed ? .9f : .75f) : 1.f);
        return Held() * (Hold * Low * Even(Air)) + Note * (Beat * Low * Even(Note) * .7f);
    }

    /** How a lamp gets from one level to the next: up at once, down softly, in the black at once */
    float Glide(float Is, float To, float Dt) const
    {
        return bBlack ? 0.f
                      : Is + (To - Is) * FMath::Min(1.f, Dt * (To > Is         ? (bCalm && bLed ? 20.f : 60.f)
                                                               : bCalm && bLed ? 9.f
                                                               : bDrop || bDark || bLed ? 30.f
                                                                                        : 12.f));
    }

private:
    FAsk Q;
    const FSongLane* Lead = nullptr;
    bool bKick = false, bSnare = false, bHalves = false, bUp = false;
    int32 Whole = 0, No = 0, Every = 1, Ups = 0;
    float Since = 1000, In = 0, T = 0, Big = .7f, Thud = 0, Led = 0, Known = 0, Gone = 1000, Came = 1000, Enter = 0,
          Climb = 0, Blink = 1, Dim = 1, Wild = 0, FilmHold = .5f, Lo = 0, Hi = 0, Raw = 0;
    bool bSkip = false;
    double Now = 0, When[5] = {-10, -10, -10, -10, -10};

    /** The kick as the old show had it, for a drop nobody plays a pattern in. Calm: every second beat, and soft */
    float Tick() const { return bCalm ? .75f + .25f * FMath::Cos(Q.M.Beat * PI) : FMath::Exp(-In * 2.6f); }

    /** The last word on flashing: never more than 5 rises of the big light in any second, calm 2, whatever the
     * song, the DJ's loops or a scratch do. bFree: a drop always comes through */
    float Guard(float V, float Dt, bool bFree)
    {
        constexpr float Step = .06f;
        Now += Dt;
        const int32 Most = bCalm ? 2 : bDrop && Since < 4 ? 4 : 5;
        if (bUp)
        {
            Raw = V;
            Hi = FMath::Max(Hi, V);
            if (Hi - V > Step)
            {
                bUp = false;
                Lo = V;
            }
            return V;
        }
        Lo = FMath::Min(Lo, V);
        const bool bNew = V > Raw + .02f;
        Raw = V;
        if (V - Lo <= Step)
        {
            bSkip = false;
            return V;
        }
        if (bNew)
            bSkip = false;
        if (!bFree && (bSkip || Now - When[(Ups + 4) % 5] < .2 || Now - When[(Ups + 5 - Most) % 5] < 1))
        {
            bSkip = true;
            return Lo + Step;
        } // a note that comes too soon is left out, not shown late
        When[Ups % 5] = Now;
        ++Ups;
        bUp = true;
        Hi = V;
        return V;
    }
};
