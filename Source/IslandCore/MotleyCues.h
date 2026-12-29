// Three rules. Nothing sweeps. The red (floods, lines, letters) never flashes: it fades, rises once, or leaves.
// Fast light is warm white and gold and never more than 5 a second, with calm lights at most 2 soft swells a
// second. The bassline plays the lamps (BoothPulse.h): every note of the pattern has its own part of the lamp wall
// and of each heap, so a line that repeats draws the same picture again and again, and it throws gold on the
// people. A pluck has the lamp tree and the zigzag to itself. A roll climbs over the wall hit by hit. The drop is
// red and gold together. Without lanes everything is as it was before.
#pragma once
#ifndef BOOTH_BENCH
#include "BoothLights.h"
#endif

struct FMotleyCues
{
    enum EHeap
    {
        Wall,
        ByStage,
        Long,
        Tree
    }; // A, C1, C2, C3 on the plan

    struct FEvening
    {
        float Groove = .60f, Quiet = .50f, Break = .42f, Build = .26f, Dark = .16f, Drop = .50f;
    }; // how much of the evening light is left in each part, the way a camera closes when lamps come on. Measured
       // on Dec 23 with 1 in every break: groove 84, break 86, build 89, drop 99 of 255, so daylight drowned the
       // show. These are first guesses from the drawings

    struct FAsk
    {
        FBoothLights::EStage Stage = FBoothLights::Idle;
        float Beat = 0, To = 1000, Since = 1000, Size = .65f, Bps = 2.1f, Clock = 0;
        bool bCalm = false;
        FSongPattern Play;
        float Heard = 1;
        bool bKnown = false, bDrums = true, bLow = true;
        FEvening Evening;
    }; // To, Since: beats. Since is 1000 outside a drop. Clock: seconds, for when nothing plays. Play: what repeats
       // right now. Heard: how much of the bass the mixer lets through. bKnown: patterns were found in this song.
       // bDrums, bLow: a kick or a bassline plays, whether it repeats or not. Known, no lane and neither of them: a
       // quiet part

    float Flood = .35f, Zig = 0, Orange = 0, Word = 0, Line = 0, Key = 0, Desk = 0, Sky = 1,
          Gold[4] =
              {}; // F, B, D2, E1, G, H. Desk: the amber one of the two lamps on the DJ and the gear, it plays
                  // along, on top of Key. Key: the red one, and the least the amber one does. Sky: what is left of
                  // the evening. Gold: the light the wall and the three heaps throw on people, 1 is the drop
    bool bBlack = false, bSmall = false;

    static float Rnd(int32 A, int32 B)
    {
        uint32 H = uint32(A) * 73856093u ^ uint32(B) * 19349663u;
        H ^= H >> 13;
        H *= 0x5bd1e995u;
        H ^= H >> 15;
        H *= 0x5bd1e995u;
        H ^= H >> 13;
        return float(H & 0xffff) / 65535.f;
    }

    static float Ease(float X) { return FMath::SmoothStep(0.f, 1.f, X); }

    static float Swell(float Beat, float Every) { return .5f - .5f * FMath::Cos(Beat * 2 * PI / Every); }

    void Step(const FAsk& In, float Dt)
    {
        const FBoothLights::EStage Was = Q.Stage;
        const float Ran = FMath::Abs(In.Beat - Q.Beat);
        Q = In;
        bCalm = Q.bCalm;
        if (Q.Stage == FBoothLights::Idle)
            Q.Beat = Q.Clock * .5f;
        if (In.Stage == FBoothLights::Break && (Was == FBoothLights::Drop || Was == FBoothLights::Groove) &&
            Ran < 6)
        {
            Pause += Dt * Q.Bps;
            if (Pause < .6f)
                Q.Stage = Was;
        }
        else
            Pause = 0; // between two parts the song can look like a break for a quarter of a beat: everything would
                       // dip and jump back, a flash nobody asked for
        bIdle = Q.Stage == FBoothLights::Idle;
        bBreak = Q.Stage == FBoothLights::Break;
        bBuild = Q.Stage == FBoothLights::Build;
        bBlack = Q.Stage == FBoothLights::Black;
        bDrop = Q.Stage == FBoothLights::Drop;
        bSmall = Q.Size < .55f;
        bLate = bDrop && Q.Since >= 64;
        Hush = bBuild && Q.Since < 1000 ? 0.f : FBoothLights::Dark(Q.Size);
        Out = !bBlack && bBuild && bCalm ? Ease(Q.To - Hush)
              : bBlack                   ? 0.f
                       : 1.f; // calm: the dark before a drop is reached over its last beat, not at once
        Listen(Ran, Dt);
        if (Was != Q.Stage && (bBreak || (bBuild && Was != FBoothLights::Break)))
            From = FMath::Max(Flood, .2f);
        // ---- the red on the walls
        const float
            Beats = Dt * Q.Bps,
            Late = Ease((Q.Since - 16) / 48),
            Goal = bBlack || bBreak || bBuild ? 0.f
                   : bDrop                    ? (Q.Since < 1.6f ? 1.f
                                                 : Q.Since < 16 ? .9f
                                                                : FMath::Lerp(.8f, .6f, Late)) *
                                 (bSmall ? .7f : 1.f)
                   : bIdle
                       ? .35f
                       : (.45f + .06f * FMath::Sin(Q.Beat * PI / 8)) * FMath::Lerp(.33f, 1.f, Body) +
                             .08f * Hail; // a quiet part keeps a third of the red, the rest comes with the bassline
        const float Up = bDrop ? (bCalm ? Beats * 2 : Dt / .07f) : Beats / (bLine && InFor < 8 ? 2 : 8),
                    Down = bBlack   ? 1.f
                           : bBreak ? From * Beats / (bCalm ? 16 : 8)
                           : bBuild ? From * Beats / 8
                                    : Beats / 8;
        Flood = Ran > 6 && Was != FBoothLights::Idle
                    ? Goal
                    : Flood + FMath::Clamp(Goal - Flood, -Down,
                                           Up); // after a jump in the song there is nothing to fade from
        // ---- the evening
        const FEvening& E = Q.Evening;
        const float Left = bIdle    ? 1.f
                           : bBlack ? E.Dark
                           : bBreak ? E.Break
                           : bBuild ? FMath::Lerp(E.Build, E.Break, Ease((Q.To - Hush) / 24))
                           : bDrop  ? E.Drop
                                    : FMath::Lerp(E.Quiet, E.Groove, Body),
                    Dim = bBlack  ? Dt * 9
                          : bDrop ? Dt * 2
                                  : Beats / 12,
                    Lit = bDrop   ? (bCalm ? Beats * 2 : Dt / .07f)
                          : bIdle ? Dt / 3
                                  : Beats / (bLine && InFor < 8 ? 2 : 8);
        Sky = Ran > 6 && Was != FBoothLights::Idle ? Left : Sky + FMath::Clamp(Left - Sky, -Dim, Lit);
        // ---- one of each
        const float D = bDrop && Q.Since < 16 ? 1.f : .8f,
                    Off8 = (bBuild ? Ease((Q.To - 7) / (bCalm ? 2 : 1)) : 1.f);
        Zig = Out * (bBreak                                  ? .8f
                     : bBuild                                ? .8f * Off8
                     : bDrop && !bLate                       ? D
                     : bCalm || FMath::Fmod(Q.Beat, 8.f) < 7 ? .85f
                                                             : 0.f);
        Orange = Out * (bBuild ? .7f * Ease((Q.To - Hush) / FMath::Max(1.f, 8 - Hush)) : bDrop && !bLate ? D : .7f);
        Word = Out * (bBreak ? .5f : bBuild ? .5f * Ease((Q.To - 16) / 6) : bDrop && !bLate ? D : .7f);
        Line = Out * (bBreak ? .3f : bBuild ? .3f * Ease((Q.To - 20) / 6) : bDrop && !bLate ? D : .7f);
        Key = Out * (bBreak            ? .3f
                     : bBuild          ? FMath::Lerp(.15f, .3f, Ease((Q.To - 16) / 8))
                     : bDrop && !bLate ? .6f
                                       : .5f);
        if (bHook && !bBlack && !(bDrop && Q.Since < 1.6f))
            Zig =
                Out * FMath::Lerp(.35f, 1.f, HookAll); // the zigzag goes with the pluck, it never leaves altogether
        Desk = !bLine && !bHammer && !(bDrop && Q.bKnown)
                   ? 0.f
                   : Out * FMath::Max(
                               bDrop ? FMath::Max(After, Q.Since < 1.6f ? (bCalm ? Ease(Q.Since * 2) : 1.f) : 0.f)
                                     : 0.f,
                               bHammer ? .1f + (.2f + .5f * Q.Play.RollGo) * RollAll
                               : bLine ? .12f + Amp * 1.3f * LineAll
                                       : 0.f); // up with every note, so the table in front of you says it too
        // ---- gold on the people
        const float Bang = !bDrop || !Q.bKnown
                               ? 0.f
                               : (bSmall ? .75f : 1.f) * (Q.Since < 1.6f ? (bCalm ? Ease(Q.Since * 2) : 1.f)
                                                          : bCalm        ? 1 - Ease((Q.Since - 1.6f) / 6)
                                                                         : FMath::Exp(-(Q.Since - 1.6f) * .9f)),
                    Foot = bLine || bHammer ? 0.f
                                            : Kicks * (bDrop   ? .5f * Ease((Q.Since - 1) / 1.5f)
                                                       : bCalm ? .09f
                                                               : .16f);
        for (int32 H = 0; H < 4; ++H)
        {
            const float Side = H == Wall ? 1.f : FMath::Lerp(1.f, bCalm ? 1.f : .3f, H == Long ? 1 - Side0 : Side0);
            float G =
                bLine ? Amp * Side * (.16f + .84f * LineAll) * (bDrop ? .85f * Ease((Q.Since - 1) / 1.5f) : .72f)
                      : 0.f;
            if (H == Tree && bHook)
                G = AmpHook * HookAll *
                    .8f; // notes from the left half of the picture light the people from the left
            if (bHammer)
                G = RollAll * (.10f + .42f * Q.Play.RollGo) * (bCalm ? .6f : 1.f) * (H == ByStage ? .4f : 1.f);
            Gold[H] = bBlack || bIdle ? 0.f : Out * FMath::Max(FMath::Max(G, Foot), FMath::Max(Bang, .62f * Hail));
        }
    }

    /** Everything else with a plug: 1, and 0 in the dark before a drop. */
    float Rest() const { return Out; }

    /** A real lamp: up at once, and a thread that glows on for a moment. In the dark before a drop it is simply
     * out. */
    float Glow(float Is, float Want, float Dt) const
    {
        return bBlack && !bCalm ? 0.f : Is + (Want - Is) * FMath::Min(1.f, Dt * (Want > Is ? 45.f : 16.f));
    }

    /** One lamp of the wall behind the DJ. Col 0 to 39 from the DJ's left, Row 0 to 4 from below. */
    float Lamp(int32 Col, int32 Row) const
    {
        const float B = Q.Beat, In = FMath::Frac(B), S = Q.Since;
        const int32 N = Col * 5 + Row;
        if (bBlack)
            return 0;
        if (bHammer)
            return Out * Climb((Row + 1 - FMath::Abs(Col * 2 - 39) / 40.f) /
                               5); // from the ends of the lowest row to the middle, then the next row
        if (bLine && !(bDrop && S < 1.6f))
            return Out * FMath::Max(Note(Lines, Parts, bTwo, Col * Parts / 40,
                                         Row < 2   ? 0
                                         : Row > 2 ? 1
                                                   : 2,
                                         Amp, LineAll),
                                    FMath::Max(.66f * Hail, After));
        if ((bStill || bBare) && !bBreak)
            return Out * Fading(B, bBare ? 4 : 8, 2,
                                [&](int32 K) { return Rnd(N, K + 300) < (bBare ? .10f : .055f) ? .45f : 0.f; });
        if (bBreak || (bBuild && Q.To > 16))
        {
            const float Few = Fading(B, 8, 2, [&](int32 K) { return Rnd(N, K + 300) < .045f ? .5f : 0.f; });
            if (bCalm)
                return Few * (bBuild ? Ease((Q.To - 16) / 4) : 1.f);
            if (bBreak)
                return Q.To <= 96 && Q.To < 900
                           ? FMath::Max(
                                 Few,
                                 .45f * FMath::Max(0.f, 1 - FMath::Abs(Col - (FMath::Frac(B / 8) * 44 - 2)) / 1.2f))
                           : Few; // one column wanders across
            const float Every = Q.To > 24 ? 4 : 2, T = FMath::Fmod(B, Every);
            return Few * .5f + (Rnd(N, 77) < .14f ? .6f * FMath::Exp(-T * 1.6f) : 0.f);
        }
        if (bBuild)
        {
            if (bCalm)
            {
                const float Near = 1 - (Q.To - Hush) / 16;
                return Out * FMath::Lerp(.10f, .40f, Near) * Swell(Q.To - Hush, Q.To > 8 ? 4 : 2);
            }
            if (Q.To > 8 || bSmall)
                return (Col < 20) == (FMath::FloorToInt(B) % 2 == 0)
                           ? (bSmall && Q.To <= 8 ? .45f : .35f) * FMath::Exp(-In * 1.1f)
                           : 0.f; // left half, right half
            const float Half = 2 * Q.Bps <= 4.95f ? .5f : 1.f;
            return FMath::Fmod(B, Half) < .25f
                       ? FMath::Lerp(.8f, .3f, FMath::Clamp((Q.To - Hush) / (8 - Hush), 0.f, 1.f))
                       : 0.f; // on every half beat. A song too fast for 5 a second (from about 149 beats a minute)
                              // gets whole beats
        }
        if (bDrop && S < 16)
        {
            const float Top = bSmall ? .7f : 1.f;
            if (S < 1.6f)
                return Top * (bCalm ? Ease(S * 2) : 1.f);
            if (bCalm)
                return Top * FMath::Lerp(1.f, .15f, Ease((S - 1.6f) / 6.4f));
            const float T = FMath::Fmod(S, 2.f), Hit = T < .3f ? 1.f : FMath::Exp(-(T - .3f) * 2.4f);
            return FMath::Max((bSmall ? .5f : 1.f) * Hit, Rnd(N, FMath::FloorToInt(S)) < .12f ? .5f : 0.f);
        }
        if (bDrop && !bLate)
        {
            const bool bSoft = S >= 32;
            const float T = FMath::Fmod(S, 8.f),
                        Full = bCalm || (bSmall && bSoft)
                                   ? 0.f
                                   : (bSoft ? .6f : 1.f) * (T < 1 ? FMath::Exp(-T * 1.8f) : 0.f);
            return FMath::Max(Full, Fading(S,
                                           bCalm   ? 8
                                           : bSoft ? 4
                                                   : 2,
                                           bCalm ? 1 : .15f, [&](int32 K) {
                                               return Form(Col, Row, K) ? (bSoft ? .40f : .60f) : 0.f;
                                           }));
        }
        return Fading(B, bCalm || bIdle ? 8 : 2, bCalm || bIdle ? 1 : .15f, [&](int32 K) {
            const float R = Rnd(K, 5);
            return (R < .6f   ? Rnd(N, K) < .08f + .09f * Rnd(K, 9)
                    : R < .8f ? (Col + Row + K * 7) % 20 == 0 || (Col - Row + K * 11) % 40 == 0
                              : Row == K % 5 && (Col + K * 13) % 40 < 14)
                       ? .8f
                       : 0.f;
        });
    }

    /** One lamp of a heap. Group 0 to 7, N its number, Far: 0 in the middle of the heap to 1 at its edge. Along:
     * its place in the heap from the DJ's left to the right, in the tree from below, 0 to 1. */
    float Bulb(int32 Heap, int32 Group, int32 N, float Far, float Along) const
    {
        const float B = Q.Beat, S = Q.Since;
        const int32 Id = Heap * 1000 + N;
        const float Own = .75f + .25f * Rnd(Id, 1);
        if (bBlack)
            return 0;
        if (bHammer)
            return Heap == ByStage ? .25f * Climb(Along) : Out * Climb(Along);
        if (!(bDrop && S < 1.6f))
        {
            if (Heap == Tree && bHook)
                return Out * FMath::Max(Note(Hooks, HookParts, false,
                                             FMath::Min(HookParts - 1, FMath::FloorToInt(Along * HookParts)), 2,
                                             AmpHook, HookAll),
                                        After);
            if (bLine)
                return Out *
                       FMath::Max(Note(Lines, Parts, bTwo, FMath::Min(Parts - 1, FMath::FloorToInt(Along * Parts)),
                                       N & 1, Amp, LineAll),
                                  FMath::Max(.66f * Hail, After));
        }
        if (bDrop && S < 16)
        {
            const float Top = bSmall ? .7f : 1.f;
            if (S < 1.6f)
                return Top * (bCalm ? Ease(S * 2) : 1.f);
            if (bCalm)
                return Top * Own * Fading(S, 4, 1, [&](int32 K) { return (Group + K) % 2 ? .85f : .35f; });
            return Top * Own *
                   FMath::Lerp(
                       .22f, 1.f,
                       FMath::SmoothStep(
                           .35f, .75f,
                           .5f + .5f * FMath::Cos((S / 2 - Far * .6f) * 2 *
                                                  PI))); // rings run outwards from the middle, one every two beats
        }
        const float Many = bBreak            ? .10f
                           : bStill          ? .13f
                           : bBare           ? .22f
                           : bDrop && !bLate ? (S < 32 ? .70f : .55f)
                                             : (bIdle ? .34f : .46f) + (Heap == Tree ? .15f : 0.f),
                    Slow = bBreak                     ? 4
                           : bCalm || bIdle || bStill ? 8
                           : bBare                    ? 2
                                                      : 1,
                    Soft = bBreak || bStill ? 1
                           : bCalm || bIdle
                               ? .5f
                               : .25f; // one of the eight groups is thrown again every beat. The tree stands in
                                       // plain view 11 m from the DJ, so in a groove it carries more of the picture
        const auto Thrown = [&](float Share) {
            return Fading(B / Slow - Group, 8, Soft,
                          [&](int32 K) { return Rnd(Id, K * 8 + Group) < Share ? 1.f : 0.f; });
        };
        if (bBuild && !bStill &&
            !bBare) // in a song whose notes are known the roll does this, and before it a build is quiet
        {
            const float Left = Heap == Tree ? 24 + Group : 16 + 2 * Group, Fade = bCalm ? 2.f : .7f;
            if (Heap != Long)
                return .4f * Own * Thrown(.4f) * Ease((Q.To - Left) / Fade);
            const bool bOn = Rnd(Id, 3) < .6f;
            if (bCalm)
                return Out * (bOn ? Own * FMath::Lerp(.05f, .3f, Ease((Q.To - 6) / 20)) : 0.f);
            if (Q.To > 16)
            {
                const float Every = Q.To > 24 ? 4 : 2;
                return bOn ? Own * (.12f + .5f * FMath::Exp(-FMath::Fmod(B, Every) * 1.6f)) : 0.f;
            }
            if (Q.To > 8 || bSmall)
                return bOn ? Own * .6f *
                                 (FMath::Fmod(B, 2.f) >= 1 ? FMath::Exp(-(FMath::Fmod(B, 2.f) - 1) * 1.6f) : 0.f)
                           : 0.f; // the answer on every second beat
            const float T = FMath::Frac(B);
            return T >= .75f ? Own * FMath::Lerp(.8f, .3f, FMath::Clamp((Q.To - Hush) / (8 - Hush), 0.f, 1.f))
                             : 0.f; // once a beat, between two flashes of the wall
        }
        if (bBreak && Q.To < 900)
            return Own * FMath::Max(.5f * Thrown(Many),
                                    .35f * Thrown(.4f) *
                                        Ease((64 - 4 * Group - Q.To) /
                                             3)); // they come back quietly, one group more every four beats
        return Out * Own * (bBreak || bStill || bBare ? .5f : bDrop && !bLate ? .85f : .8f) * Thrown(Many);
    }

    /** The red drops on the wall by the door. Group 0 is the farthest, 7 the nearest, the orange piece hangs
     * between 3 and 4. */
    float Drop(int32 Group) const
    {
        const float Off = FMath::Abs(Group - 3.5f) / 3.5f, S = Q.Since;
        if (bBreak)
            return .4f;
        if (bBuild)
            return Out * .4f * Ease((Q.To - 30 + 2 * Group) / 2);
        if (bBlack)
            return 0;
        if (!bDrop || bLate)
            return .7f + .1f * FMath::Sin(Q.Beat * PI / 8 - Group * .6f);
        if (S < 16)
            return S < 1.6f ? 1.f
                            : FMath::Lerp(.91f, 1.f,
                                          Ease((S - 1.6f - 1.6f * Off) / .6f) +
                                              (S < 2.2f ? 1 - Ease((S - 1.6f) / .6f) : 0.f));
        return .7f + .25f * FMath::Sin(S * PI / 8 - Group * .7f); // rises on the drop, then fills up once from the
                                                                  // middle outwards. Never on and off
    }

    /** The sign on the roof, one letter each. It is what everybody films, so it is never off: in a build the
     * letters sink one by one, in the dark before a drop they still glow. */
    float Letter(int32 N) const
    {
        return bBlack                  ? .3f
               : bBreak                ? .8f
               : bBuild                ? FMath::Lerp(.6f, .8f, Ease((Q.To - 16 - 1.4f * N) / 1.5f))
               : bDrop && Q.Since < 64 ? (Q.Since < 16 ? 1.f : .92f)
                                       : .9f;
    }

private:
    FAsk Q;
    bool bIdle = true, bBreak = false, bBuild = false, bDrop = false, bLate = false, bCalm = false;
    float Hush = 0, Out = 1, From = .45f, Pause = 0;
    // ---- what repeats, as light. bLine: a bassline plays. bHook: a pluck. bHammer: a roll. bStill: a quiet part.
    // bBare: a kick and nothing under it
    bool bLine = false, bHook = false, bHammer = false, bStill = false, bBare = false, bTwo = false;
    int32 Parts = 1, HookParts = 1;
    float Lines[8][2] = {}, Hooks[8][2] = {}, LineAll = 0, HookAll = 0, RollAll = 0, Kicks = 0, Amp = 0,
          AmpHook = 0, Hail = 0, After = 0, Body = 1, Side0 = .5f, InFor = 1000, Gone = 1000;

    /** Works the lanes out for this moment. Only four things are remembered: how long the bass has been away, how
     * long it is back, and two slow ones (Body, Side0). */
    void Listen(float Ran, float Dt)
    {
        const FSongPattern& P = Q.Play;
        const bool bJump = Ran > 6, bWas = bLine, bAny = !bIdle && !bBlack;
        const float Step = bJump ? 0.f : Ran;
        bLine = bAny && P.Bass.On() && P.Bass.All.Ago < 16 && Q.Heard > .02f;
        bHook = bAny && P.Pluck.On() && P.Pluck.All.Ago < 16;
        bHammer = bAny && P.Roll.On() && !(bDrop && Q.Since < 8);
        if (bLine)
        {
            InFor = bJump ? P.Bass.Since : bWas ? InFor + Step : Gone >= 8 ? 0.f : 1000.f;
            Gone = 0;
        }
        else if (!bBlack)
        {
            Gone = bJump ? 1000.f : Gone + Step;
            InFor = 1000;
        } // the bass comes in after a quiet part: that moment is a hit
        const bool bSpare = Q.bKnown && !bLine && !bHammer && !bDrop && !Q.bLow && !bIdle,
                   bFoot = P.Kick.On() || Q.bDrums;
        bStill = bSpare && !bFoot;
        bBare = bSpare && bFoot;
        const float Here = !bSpare && !bLine ? 1.f : bLine ? Q.Heard : bBare ? .35f * Q.Heard : 0.f;
        After = !bDrop || Q.Since < 1.6f ? 0.f
                                         : (bSmall ? .7f : 1.f) * (bCalm ? 1 - Ease((Q.Since - 1.6f) / 5)
                                                                         : FMath::Exp(-(Q.Since - 1.6f) * 1.8f));
        Body = bJump ? Here : Body + FMath::Clamp(Here - Body, -Ran / 8, Ran / 1.5f);
        Hail = !bLine || bDrop || InFor > 7 ? 0.f
                                            : Q.Heard * (bCalm ? Ease(InFor / .8f) * (1 - Ease((InFor - 1) / 6))
                                                         : InFor < .5f ? 1.f
                                                                       : FMath::Exp(-(InFor - .5f) * 1.2f));
        Kicks = P.Kick.On() ? Q.Heard * FBoothPulse::Room(P.Kick, bCalm, Q.Bps) : 0.f;
        LineAll = FBoothPulse::Room(P.Bass, bCalm, Q.Bps);
        HookAll = FBoothPulse::Room(P.Pluck, bCalm, Q.Bps);
        RollAll = FBoothPulse::Room(P.Roll, bCalm, Q.Bps);
        const float S = Q.Since, Busy = FMath::Clamp(P.Busy, 0.f, 1.f),
                    Near = bBuild ? Ease((Q.To - Hush) / 16) : 1.f,
                    Part = bDrop ? (S < 16   ? 1.f
                                    : S < 64 ? .88f
                                             : .75f) *
                                       (bSmall ? .75f : 1.f)
                           : bBuild ? FMath::Lerp(.3f, .5f, Near)
                           : bBreak ? .5f
                                    : FMath::Lerp(.52f, .64f, Busy);
        Amp = Part * Q.Heard * (bCalm ? Ease((InFor - .5f) / 1.5f) : 1.f);
        AmpHook = Part; // calm: when the bass comes in, first the one big swell, then the notes
        if (bLine)
        {
            Parts = FMath::Clamp(P.Bass.Steps, 1, 8);
            bTwo = P.Bass.Steps > 8;
            Share(P.Bass, Lines, Parts);
            const float Goal = Parts > 1 ? float(P.Bass.Past[0].Step % Parts) / (Parts - 1) : .5f;
            Side0 += (Goal - Side0) * (bJump ? 1.f : FMath::Min(1.f, Dt * (bCalm ? 5.f : 14.f)));
        }
        if (bHook)
        {
            HookParts = FMath::Clamp(P.Pluck.Steps, 1, 4);
            Share(P.Pluck, Hooks, HookParts);
        }
    }

    /** Gives the last four notes, and with calm lights the next one, to the parts of the wall. A pattern of more
     * than eight notes goes over the parts twice, first in the lower lamps, then in the upper ones. */
    void Share(const FSongLane& L, float (&To)[8][2], int32 Of) const
    {
        for (int32 K = 0; K < 8; ++K)
            To[K][0] = To[K][1] = 0;
        const auto Put = [&](int32 Step, float V) {
            float& T = To[Step % Of][(Step / Of) & 1];
            T = FMath::Max(T, V);
        };
        const float Hold = FMath::Max(.12f, L.Long);
        for (int32 I = 0; I < 4; ++I)
        {
            const FSongNote& N = L.Past[I];
            const float A = N.Ago;
            if (A > 40)
                continue;
            const float Is = .4f + .6f * N.Strong;
            if (I)
                Put(N.Step, Is * (bCalm ? 1 - Ease(A / 1.6f) : FMath::Exp(-A * 2.2f)));
            else if (A < Hold)
                Put(N.Step, Is * (1 - .3f * Ease(A / Hold)));
            else
                Put(N.Step, Is * .7f *
                                (bCalm ? 1 - Ease((A - Hold) / 1.2f)
                                       : FMath::Exp(-(A - Hold) * 4))); // the newest one glows as long as it rings
        }
        if (const float Rise = .16f * Q.Bps; bCalm && L.Steps > 0 && L.All.Next < Rise)
            Put((L.Past[0].Step + 1) % L.Steps, (.4f + .6f * L.All.NextStrong) * Ease(1 - L.All.Next / Rise));
    }

    /** One lamp while a line plays. Half: 0 or 1, 2 belongs to both. Everything glows a little with every note, the
     * note's own part shines. */
    float Note(const float (&Is)[8][2], int32 Of, bool bHalves, int32 Part, int32 Half, float Full, float All) const
    {
        const float Low = bDrop ? (Q.Since < 16 ? .10f : .07f) : .065f,
                    More = Of < 2  ? 1.f
                           : bCalm ? .09f
                           : bDrop ? .18f
                                   : .14f,
                    Mine = !bHalves || (Half > 1 && !bCalm) ? FMath::Max(Is[Part][0], Is[Part][1])
                                                            : Is[Part][Half & 1];
        return Full * FMath::Max(Of < 2 ? 0.f : Mine, FMath::Min(1.f, Low + More * All));
    }

    /** The roll: At is the lamp's place on the way up, 0 to 1. Every hit pushes the bright edge one step on. A lamp
     * comes on once, when the edge reaches it, and glows with the hits behind it. With calm lights they only
     * breathe: there the climbing says it, and the gold on the people. */
    float Climb(float At) const
    {
        const FSongLane& L = Q.Play.Roll;
        const float Of = FMath::Max(4, L.Steps),
                    Edge = float(L.Past[0].Step + (bCalm ? Ease(L.Past[0].Ago / .15f) : 1.f)) / Of,
                    Back = Edge - At, Go = Q.Play.RollGo;
        if (Back < 0)
            return 0;
        return FMath::Max((.42f + .24f * Go) * FMath::Exp(-Back * 7),
                          .06f + .20f * Go +
                              RollAll * (bCalm ? .09f : (.08f + .32f * Go) * Ease((Back - .04f) / .16f)));
    }

    /** A picture that changes every so many beats, with a soft change that takes Soft of them. */
    template <class F> static float Fading(float Beat, float Every, float Soft, F&& Pic)
    {
        const float X = Beat / Every;
        const int32 K = FMath::FloorToInt(X);
        const float T = (X - K) * Every / FMath::Max(.01f, Soft), Now = Pic(K);
        return T >= 1 ? Now : FMath::Lerp(Pic(K - 1), Now, T);
    }

    /** Large shapes for the wall after the drop. */
    static bool Form(int32 Col, int32 Row, int32 K)
    {
        const int32 V = K & 1;
        switch (int32(Rnd(K, 21) * 5.99f))
        {
        case 0:
            return (Col / 5 + V) % 2 == 0;
        case 1:
            return (Row + V) % 2 == 0;
        case 2:
            return (Col / 4 + Row / 2 + V) % 2 == 0;
        case 3:
            return (FMath::Abs(Col * 2 - 39) / 2 + Row * 2 + V * 5) % 10 < 5;
        case 4:
            return (Col + Row * 2 + V * 5) % 10 < 5;
        default:
            return (FMath::Abs(Col * 2 - 39) < 20) == (V == 0);
        }
    }
};
