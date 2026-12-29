// Who plays what: the bassline runs down the trusses towards the crowd, one truss a note. The curtains of light on
// the side walls answer the pluck and do nothing else then. The hung frames are the drums: the kick, and before a
// drop every hit of the roll, more frames the nearer it comes. The lamps on the side walls catch the snare. Red
// never flashes: the red air holds still and only sinks and rises slowly. What pulses is gold, amber or white. That
// is also why a pulse is gold in the air: added to red it leaves the red as strong as it was.
#pragma once
#ifndef BOOTH_BENCH
#include "BoothLights.h"
#endif

struct FFugueCues
{
    struct FAsk
    {
        FBoothLights::EStage Stage = FBoothLights::Idle;
        float To = 1000, Bps = 2.1f, Bass = 1, Clock = 0;
        bool bCalm = false;
        int32 Trusses = 6;
    }; // To: beats to the drop. Bass: how much of the low end the mixer lets through, 0 to 1. Clock: seconds, for
       // when nothing plays

    struct FDo
    {
        float Level = 0, Speed = 5, Wide = 1;
        FVector To = FVector(0, 0, 0);
        FLinearColor Color;
    }; // To: which way it points, any length. All zero: the way it hangs. Wide: how thick the beam is, a note is
       // thicker than a lamp that is only on

    static constexpr float Top = .70f; // nothing before a drop is brighter than this part of it

    // ---- the whole room. Glow: the steady coloured air. Flood: light that pulses over the dance floor, in
    // FloodColor. White: the white hit of a drop, which also reaches the guests, so it is for the first hit
    float Glow = 0, Flood = 0, White = 0, Punch = 0;
    FLinearColor A = FLinearColor(1, .045f, .025f), B = FLinearColor(.72f, .90f, 1),
                 Note = FLinearColor(.72f, .90f, 1), Hook = FLinearColor(1, .45f, .14f),
                 FloodColor = FLinearColor(1, .76f, .37f);

    static FLinearColor Red() { return FLinearColor(1, .045f, .025f); }

    static FLinearColor Ice() { return FLinearColor(.72f, .90f, 1); }

    static FLinearColor WarmWhite() { return FLinearColor(1, .90f, .76f); }

    static FLinearColor Amber() { return FLinearColor(1, .45f, .14f); }

    static FLinearColor Gold() { return FLinearColor(1, .76f, .37f); }

    // the deep colours of a drop, far from the red of the groove. Orange stops just short of the share of red (.8)
    // from which a pulse counts as a red flash
    static FLinearColor Blue() { return FLinearColor(.03f, .19f, 1); }

    static FLinearColor Orange() { return FLinearColor(1, .26f, .015f); }

    static FLinearColor Magenta() { return FLinearColor(1, .03f, .52f); }

    static float Rnd(int32 X, int32 Y)
    {
        uint32 H = uint32(X) * 73856093u ^ uint32(Y) * 19349663u;
        H ^= H >> 13;
        H *= 0x5bd1e995u;
        H ^= H >> 15;
        return float(H & 0xffff) / 65535.f;
    }

    static float Ease(float X) { return FBoothPulse::Ease(X); }

    static bool IsRed(const FLinearColor& C) { return C.R > .75f * (C.R + C.G + C.B); }

    /** The white hits of a drop, 0 to 1. On = beats since the drop. The first is up in a fifth of a beat, full for
     * a beat, gone by beat 2.4 (lights/0021). When a line plays it is gone by beat 1.6, or it would hide the first
     * notes. With no pattern to follow: dark until beat 4, then a short hit on every beat up to 16, the strongest
     * on each bar's one (0018, 0023). Every = 2 for songs over 132 a minute. Calm lights: only the first, softer */
    static float HitAt(float On, int32 Every, bool bCalm, bool bFirstOnly)
    {
        if (On < 0 || On >= (bCalm || bFirstOnly ? 4 : 16))
            return 0;
        const float Hold = bFirstOnly ? .7f : 1.3f, Out = bFirstOnly ? .9f : 1.1f;
        if (On < 4)
            return (bCalm ? .45f : 1.f) * (On < .2f    ? On / .2f
                                           : On < Hold ? 1.f
                                                       : FMath::Square(FMath::Max(0.f, 1 - (On - Hold) / Out)));
        const int32 N = FMath::FloorToInt(On);
        if (N % Every)
            return 0;
        const float X = On - N;
        return (N % 4 ? .62f : .85f) * (X < .18f ? 1.f : FMath::Exp(-(X - .18f) * 9));
    }

    void Step(const FSongMoment& Moment, const FAsk& Ask, float Dt)
    {
        M = Moment;
        Q = Ask;
        bCalm = Q.bCalm;
        const float Ran = M.Beat - BeatWas;
        BeatWas = M.Beat;
        const bool bJump = FMath::Abs(Ran) > 6;
        const FSongPattern& P = M.Play;
        Beat = FMath::FloorToInt(M.Beat);
        In = M.Beat - Beat;
        T = M.bPlaying ? M.Beat : Q.Clock * .6f;
        Since = M.BeatsSinceDrop;
        Every = Q.Bps > 2.21f ? 2 : 1;
        On = Since < 3
                 ? Since
                 : M.Beat -
                       FMath::RoundToFloat(
                           M.Beat - Since); // On: the first hit comes at once, the others on the beats of the song,
                                            // also when the DJ made the drop with the bass knob between two beats
        bDrop = Q.Stage == FBoothLights::Drop;
        bBlack = Q.Stage == FBoothLights::Black;
        bDark = bBlack || Q.Stage == FBoothLights::Build;
        bBreak =
            Q.Stage == FBoothLights::Break ||
            (bDark &&
             (M.Part == ESongPart::Breakdown ||
              M.Part ==
                  ESongPart::Build)); // a build that comes out of a break keeps the break's colour and has no beams

        // ---- what plays a pattern now
        const bool bGo = M.bPlaying && !bBlack;
        Heard = FMath::SmoothStep(.1f, .4f, Q.Bass);
        bLine = bGo && P.Bass.On() && Heard > .02f;
        bHook = bGo && P.Pluck.On();
        bDrum = bGo && P.Kick.On() && Heard > .02f;
        bClap = bDrum && P.Snare.On();
        bRoll = bGo && P.Roll.On() && !bDrop;
        bLead = bDrop && (bLine || bDrum);
        Lead = bLine || !bDrum ? P.Bass : P.Kick;
        const bool bAny = bLine || bHook || bClap || bDrum || bRoll;
        bKnown = M.bPlaying && ((bKnown && !bJump) || bAny || P.Busy > 0);
        Climb = bRoll ? FMath::Clamp(P.RollGo, 0.f, 1.f) : 0.f;
        const float Tight = P.RollRate * Q.Bps;
        Steady = bRoll ? FMath::SmoothStep(5.f, 12.f, Tight) : 0.f;
        Turns = FMath::Clamp(FMath::CeilToInt(Tight / 4.9f), 1,
                             5); // Tight: hits a second. Turns: so many groups take them in turn that no lamp goes
                                 // on more than 5 times a second
        // the bassline comes in after at least 8 beats without one, or the DJ gives it back: that moment hits
        if (bJump)
        {
            Entry = bLine && P.Bass.Since < 4 ? M.Beat - P.Bass.Since : -1000;
            Without = 0;
        }
        else if (!bLine || Heard < .5f)
        {
            Without += FMath::Max(0.f, Ran);
            bInWas = false;
        }
        else
        {
            if (!bInWas && Without >= 8)
                Entry = M.Beat - (P.Bass.Since < 1 ? P.Bass.Since : 0.f);
            Without = 0;
        }
        if (bLine && Heard >= .5f)
            bInWas = true;
        const float E = M.Beat - Entry;
        Come = !bLine || bDrop || bRoll || E < 0 || E > 6 ? 0.f
               : bCalm                                    ? .75f * Ease(E / .8f + .2f) * (1 - Ease((E - .8f) / 4))
               : E < .5f                                  ? 1.f
                                                          : FMath::Exp(-(E - .5f) * 1.3f);
        Note0 = bLine ? Body(P.Bass) * Heard : 0.f;
        Lead0 = bLead ? Body(Lead) * Heard : 0.f;
        Roll0 = bRoll ? FMath::Lerp(FBoothPulse::Room(P.Roll, bCalm, Q.Bps), .8f, bCalm ? .6f : .5f * Steady) : 0.f;
        Clap0 = !bClap  ? 0.f
                : bCalm ? FBoothPulse::Room(P.Snare, true, Q.Bps)
                        : FBoothPulse::Hard(P.Snare.All, 3.2f);
        Thud = FMath::Max(M.Low, Thud - Dt * .9f);
        Punch = !M.bPlaying ? 0.f
                : bDrum     ? Heard * (bCalm ? .5f : 1.f) * FBoothPulse::Room(P.Kick, bCalm, Q.Bps)
                            : (bCalm ? .25f + .25f * FMath::Cos(In * 2 * PI) : FMath::Exp(-In * 3.4f)) *
                              FMath::SmoothStep(.22f, .55f, Thud);

        // ---- how light the room is
        const bool bNews = M.Energy > 0 || M.Drops > 0 || M.bKick || M.bBass, bThin = bNews && !M.bKick && !M.bBass;
        const float Big = M.DropSize > 0 ? M.DropSize : .7f; // bNews: is the arc of the song filled in
        Hold = bLead
                   ? 1 - Ease((On - 32) / 16)
                   : 0.f; // the first 32 beats of a drop with a pattern: the colour on the floor holds between two
                          // notes. Seen on the films of 23 December: nearly dark between notes, the drop fell under
                          // its own build. Held in warm white, the room looked as if the house lights were on
        Full = bAny || P.Busy > 0 ? FMath::Lerp(.5f, 1.f, FMath::SmoothStep(.10f, .45f, P.Busy))
               : bThin            ? .5f
                                  : 1.f;
        float Level = .5f, Dip = 0;
        Blink = 1;
        Wild = 0;
        bHalves = false;
        Strike = 0; // Full: a part with only voices, hats or a pad stays quiet, so that the bassline has something
                    // to come out of
        if (!M.bPlaying)
        {
            Level = .30f;
            Full = 1;
            Dip = .40f;
        }
        else if (bBlack)
            Level = Blink = 0;
        else if (bDrop)
        {
            Wild = (On < 32 ? 1.f : On < 64 ? .8f : .6f) * FMath::Lerp(.75f, 1.f, Big);
            Level = On < 16 ? (bCalm ? .60f : .04f) : On < 48 ? .80f : .62f;
            if (bLead)
                Level = .18f;
            Dip = bLead ? 0.f : .38f;
        } // without a pattern the light of the first 16 beats comes from the hits, not from here. With one it stays
          // low, because this light reaches guests and stone: Flood carries the colour
        else
        {
            Level = (bBreak ? .28f
                            : (M.Part == ESongPart::Intro || M.Part == ESongPart::Outro ? .40f : .50f) *
                                  (M.Energy > 0 ? FMath::Lerp(.75f, 1.15f, M.Energy) : 1.f)) *
                    (bBreak ? 1.f : Full);
            Dip = bBreak || bDark ? 0.f : .40f;
            if (bDark)
                Level *= FMath::Lerp(1.f, .05f,
                                     FMath::SmoothStep(0.f, 1.f, (32 - Q.To) / 20.f) * FMath::Lerp(.65f, 1.f, Big));
            else if (bRoll)
                Level *= FMath::Lerp(
                    .8f, .3f,
                    Climb); // from 32 beats out the room sinks, nearly dark by 12. A small drop sinks less
            if (bDark && Q.To <= 8 && !bRoll && bKnown)
            {
                Strike = bDrum || bClap ? FMath::Max(Punch, Clap0) : 0.f;
                Blink = FMath::Max(.14f, Strike);
            } // we know what plays: the lamps go with it, and if nothing hammers the columns only stand there and
              // the room holds its breath
            else if (bDark && Q.To <= 8 && !bRoll)
            {
                if (bCalm)
                {
                    Blink = .3f;
                    Strike = .5f;
                }
                else
                {
                    bHalves = Q.To <= 4 && Every == 1;
                    Blink = Strike = Beat % Every ? 0.f : In < (Q.To <= 4 ? .5f : .38f) ? 1.f : 0.f;
                }
            } // no pattern found: on, off, on, off by the beat. In the last bar the two halves of the room take
              // turns. The red air stays down, the lamps and the gold do it
        }
        Sink = bDark ? FMath::Clamp((Q.To - 10) / 20, 0.f, 1.f) : 1.f;

        // ---- colours: red nearly all night with ice-white beams, now and then the whole room in ice or amber. The
        // break opens the red a little, so that faces can be read. A drop is white for its first two beats and then
        // one deep colour that holds: blue, orange or magenta by turns, another one after 64 beats, with ice-white
        // notes and a second colour on the walls and frames. X the air, Y the beams, Z the beams of a note, W the
        // curtains when they answer the pluck
        struct FPair
        {
            FLinearColor X, Y, Z, W;
        };

        const FPair Pairs[] = {{Red(), Ice(), Ice(), Amber()},
                               {Red(), FLinearColor(1, .10f, .04f), Gold(), Ice()},
                               {Ice(), Red(), WarmWhite(), Amber()},
                               {Amber(), Gold(), WarmWhite(), Ice()},
                               {FLinearColor(1, .15f, .10f), Ice(), Ice(), Amber()},
                               {Magenta(), Orange(), Ice(), Orange()},
                               {Blue(), Orange(), Ice(), Orange()},
                               {Orange(), Blue(), Ice(), Blue()}};
        static const int32 Order[] = {0, 1, 0, 0, 3, 0, 1, 0};
        Pal = bBreak ? 4 : bDark ? 0 : Order[(M.Look / 2) % 8];
        if (bDrop)
            Pal =
                Since < 16 && !bLead && !bCalm ? 0 : 5 + (M.DropNumber + 2 * FMath::Max(0, int32(Since / 64))) % 3;
        const FPair& C = Pairs[Pal];
        const float Mix = bJump ? 1.f : FMath::Min(1.f, Dt * (bDrop ? 30.f : 4.f));
        A = FMath::Lerp(A, C.X, Mix);
        B = FMath::Lerp(B, C.Y, Mix);
        Note = C.Z;
        Hook = C.W;
        if (bDrop && Since < 16 && !bLead)
            Note = WarmWhite();
        if (IsRed(A) || bCalm || bLine)
            Dip = FMath::Min(
                Dip,
                .07f /
                    FMath::Max(.07f,
                               Level)); // red doesn't flash, and calm lights don't either: then the air holds still
        const float Goal = Level * (1 - Dip + Dip * (bDrop ? FMath::Exp(-In * 2.6f) : Punch));
        if (bJump || (Goal > Glow && (bDrop || bDark || In < .2f)))
            Glow = Goal;
        else
            Glow += (Goal - Glow) * FMath::Min(1.f, Dt * (bDark ? 26.f : 10.f));
        if (bBlack)
            Glow = 0;

        // ---- the light that pulses over the floor.
        const float Soft = bCalm ? .45f : 1.f;
        float Want = 0;
        FloodColor = Gold();
        if (bLead)
        {
            Want = FMath::Lerp(.66f, .86f, Hold) + (IsRed(A) ? 0.f : .12f * Lead0 * Soft);
            FloodColor = A;
        } // one deep colour that holds. The notes are in the beams, not in here
        else if (bRoll)
        {
            Want = FMath::Lerp(.10f, .62f, Climb) * Roll0 * (bCalm ? .7f : 1.f);
            FloodColor = FMath::Lerp(Gold(), WarmWhite(), Climb);
        }
        else if (bDark && Q.To <= 8)
            Want = (bHalves ? .30f : .45f) * Strike * (bCalm ? .4f : 1.f);
        else if (bLine)
            Want = FMath::Max(.34f * Note0 * Soft * (bBreak ? .6f : 1.f) * Sink * FMath::Lerp(.8f, 1.f, Full),
                              .72f * Come * (bCalm ? .6f : 1.f));
        else if (!bDrop)
            Want = .10f * Punch * Full * Sink;
        Flood = bBlack ? 0.f : Lag(Flood, Want, Dt);
        const float First = M.bPlaying && bDrop ? HitAt(On, Every, bCalm, bLead) : 0.f;
        White = Hit = First; // white is for the first two beats only
    }

    /** A real lamp: up at once, down fast enough to be gone before the next note. */
    float Lag(float Is, float Want, float Dt) const
    {
        return bBlack ? 0.f
                      : Is + (Want - Is) * FMath::Min(1.f, Dt * (Want > Is ? (bCalm ? 20.f : 60.f)
                                                                 : bCalm   ? 8.f
                                                                 : Fast()  ? 30.f
                                                                           : 12.f));
    }

    /** Truss Row, 0 nearest the DJ, and its head H, 0 to 3 from the DJ's left. I: any number of its own. */
    FDo Head(int32 I, int32 Row, int32 H) const
    {
        FDo O;
        const int32 N = FMath::Max(1, Q.Trusses), Look = M.Look % 5;
        const float U = (H - 1.5f) / 1.5f, V = N > 1 ? float(Row) / (N - 1) : 0;
        float X = 0, Y = U * 5, Lv = 0;
        O.Color = A; // X, Y: degrees away from straight down, X towards the far end, Y to the DJ's right
        const bool bSlow = bCalm, bHits = bDrop && Since < 16 && !bCalm;
        if (bHits && !bLead)
        {
            Picture(FMath::FloorToInt(On + .5f), I, Row, U, X, Y);
            O.Speed = 40;
            Lv = White;
            O.Color = WarmWhite();
        } // a new picture for every hit, taken up in the dark
        else if (bDrop)
        {
            const int32 Sub = FMath::Max(0, int32((Since - 16) / 16)) % (bSlow || bLead ? 5 : 6);
            const float Tw = Swing();
            O.Speed = bCalm && bLead ? 3 : 14;
            if (bHits)
            {
                Picture(FMath::FloorToInt(On / 4 + .02f), I, Row, U, X, Y);
                O.Speed = 40;
            } // with a pattern a picture lasts a bar, so the line runs through it whole
            else if (Sub == 0)
            {
                Y = U * 38;
                X = 12 * FMath::Sin(Tw * PI / 2);
                Lv = (Beat * 2 + int32(In * 2)) % N == Row ? 1.f : .30f;
            } // truss by truss down the room, twice a beat
            else if (Sub == 1)
            {
                Y = 46 * FMath::Sin(Tw * PI / 2 + U * 1.3f);
                X = 24 * FMath::Cos(Tw * PI / 2 + V * 4);
                Lv = .85f;
            }
            else if (Sub == 2)
            {
                Y = -U * 42;
                X = 18 * FMath::Sin(Tw * PI / 4 + V * 3);
                Lv = (H + int32(M.Beat * (bSlow ? 1 : 2))) % 2 ? 1.f : .06f;
            } // crossed, neighbours taking turns
            else if (Sub == 3)
            {
                Y = 32 * FMath::Sin(Tw * PI + H * 1.57f);
                X = 32 * FMath::Cos(Tw * PI + H * 1.57f);
                Lv = .9f;
            } // circles
            else if (Sub == 4)
            {
                Y = U * 14;
                X = -38 + 60 * FMath::Frac(Tw / 2 + V * .5f);
                Lv = .5f + (bSlow ? .1f : .5f) * FMath::Exp(-In * 4);
            } // the whole roof rolls over the crowd
            else
            {
                Y = (Rnd(I, Beat) - .5f) * 90;
                X = (Rnd(Beat, I) - .5f) * 60;
                Lv = Rnd(I * 3, int32(M.Beat * 2)) > .45f ? 1.f : 0.f;
                O.Speed = 30;
            } // chaos: every head jumps somewhere else on the beat
            Lv *= FMath::Lerp(.62f, 1.f, Wild);
            O.Color = (Row + H) % 3 == 0 && !IsRed(B) ? B : IsRed(A) ? Note : A; // red beams would flash red
            if (bLead)
            {
                const float Base = .32f, W = Wave(Lead, Row) * Heard;
                Lv = FMath::Max(Base + (1.5f * FMath::Lerp(.70f, 1.f, Wild) - Base) * W, Hit);
                O.Color = FMath::Lerp(A, Note, FMath::Min(1.f, FMath::Max(W * 1.6f, Hit)));
                O.Wide = 1 + 1.85f * W;
            } // the roof is open and glows in the colour of the room, and the note is still where it was before the
              // drop: on its own truss
        }
        else if (bRoll)
        {
            Y = U * FMath::Lerp(30.f, 0.f, Climb);
            X = -14 * (1 - Climb);
            O.Speed = 6;
            O.Color = FMath::Lerp(Note, WarmWhite(), Climb);
            Lv = float(N - 1 - Row) / N <= .10f + Climb ? FMath::Lerp(.22f, Top, Climb) * Roll0 : 0.f;
        } // white columns closing in: from the far end one truss more with every sixth of the roll
        else if (bDark && (!bLine || Q.To <= 8))
        {
            const float U2 = FMath::Clamp((32 - Q.To) / 32, 0.f, 1.f);
            Y = U * FMath::Lerp(20.f, 0.f, U2);
            Lv = Q.To <= 8 ? Top : bBreak ? 0.f : FMath::Max(0.f, .5f - U2) * (Row % 2 ? 0.f : 1.f);
            O.Color = Ice();
            O.Speed = 3;
            Lv *= Half(H < 2);
            if (bBlack)
            {
                Y = U * 38;
                O.Speed = 40;
            }
        } // white columns, straight down (lights/0021). In the black they turn to the drop's first picture
        else if (bLine) // the bassline: one truss a note, away from the DJ and towards the crowd. Every truss has
                        // its own fan, wider and leaning nearer the farther it hangs, so that from the decks the
                        // last looks as big as the first. The heads hold still for 32 beats: the same line draws
                        // the same picture
        {
            if (Look % 3 == 0)
            {
                Y = U * (9 + 41 * V);
                X = -8 - 22 * V;
            }
            else if (Look % 3 == 1)
            {
                Y = -U * (20 + 32 * V);
                X = -10 - 20 * V;
            }
            else
            {
                Y = U * (9 + 14 * V) + (Row > 2 ? 1 : -1) * (13 + 17 * V);
                X = -6 - 24 * V;
            } // open, crossed, or the near half leaning left and the far half right, by turns
            O.Speed = 4;
            O.Color = Note;
            Lv = FMath::Max(Top * (bBreak ? .7f : 1.f) * FMath::Lerp(.35f, 1.f, Sink) * Wave(M.Play.Bass, Row) *
                                Heard,
                            Top * Come);
            O.Wide = 1 + Lv;
        }
        else if (bBreak)
            O.Speed = 2; // beams off
        else
        {
            const bool bOuter = H == 0 || H == 3;
            Y = (bOuter ? U * 6.5f : -U * 30) * (Row % 2 ? .55f : 1.f) +
                1.5f * FMath::Sin(T * PI / 16 + V * 2); // lights/0007: the outer two lean 6 out, the inner two
                                                        // cross at 10, every other row half as much
            O.Color = B;
            Lv = Look == 2 && (Beat / 2) % 2 == 0 && !M.Play.Bass.On() && Full > .9f
                     ? (.62f + .25f * (IsRed(B) || bCalm ? 0.f : Punch)) * Glow / .62f
                     : 0.f; // two beats on, two off (lights/0020). In the other four looks the truss is dark, and
                            // always while the DJ holds a bassline back
        }
        O.To = Down(X, Y);
        O.Level = Lv;
        return O;
    }

    /** A lamp on the side wall. N0: 0 to 11 along the wall, odd ones at a truss, even ones half way. 12 and up are
     * the prism's extra rays, six per odd lamp ("prism" in layout_lamps.json). */
    FDo Wall(int32 N0, bool bLeft) const
    {
        FDo O;
        const float Side = bLeft ? -1.f : 1.f;
        const int32 Look = M.Look % 5, Ray = N0 < 12 ? 0 : (N0 - 12) % 6 + 1,
                    N = N0 < 12 ? N0 : (N0 - 12) / 6 * 2 + 1;
        const bool bTruss = N % 2 == 1;
        float Drop = 0, Pan = 0, Lv = 0;
        O.Color = Ice();
        O.Speed = 4;
        const float P1 = bCalm ? 0.f : Punch;
        if (bDrop && Since < 16 && !bCalm)
        {
            const int32 K = FMath::FloorToInt(bLead ? On / 4 + .02f : On + .5f);
            Pan = 30 * FMath::Sin(K * 1.7f + N * .8f) * Side;
            Drop = 24 + 20 * FMath::Sin(K * 2.3f + N);
            Lv = Ray ? 0.f : bLead ? FMath::Max(Hit, bTruss ? .28f + .60f * Clap0 : 0.f) : White;
            O.Color = bLead ? FMath::Lerp(B, WarmWhite(), Hit) : WarmWhite();
            O.Speed = 40;
        }
        else if (bDrop)
        {
            const float Tw = Swing();
            Pan = 30 * FMath::Sin(Tw * PI / 2 + N * .8f) * Side;
            Drop = 26 + 24 * FMath::Sin(Tw * PI / 2 + N);
            Lv = Ray                                       ? 0.f
                 : bLead                                   ? (bTruss ? .28f + (bCalm ? .35f : .60f) * Clap0 : 0.f)
                 : (N + (bCalm ? Beat / 4 : Beat / 2)) % 2 ? .95f
                                                           : .25f;
            Lv = FMath::Max(Lv, Ray ? 0.f : Hit);
            O.Color = bLead ? FMath::Lerp(B, WarmWhite(), Hit) : IsRed(B) ? Note : B;
            O.Speed = 12;
        }
        else if (bDark || bBreak || bRoll)
            Lv = 0;
        else if (Look == 0)
        {
            Pan = -20 + 5 * FMath::Sin(T * PI / 32 + N);
            Drop = 60 + (Ray ? (Ray - 3.5f + (Ray > 3 ? .5f : -.5f)) * 3.4f : 0.f);
            Lv = bTruss ? .45f + .15f * P1 : 0.f;
        } // fans, slightly back to the booth (nights/0060, lights/0027)
        else if (Ray)
            Lv = 0;
        else if (Look == 1)
        {
            Pan = bTruss ? -85 : 85;
            Drop = 49;
            Lv = .55f + .2f * P1;
        } // zigzag along both walls (nights/0050)
        else if (Look == 3)
        {
            Pan = 12;
            Drop = 24;
            Lv = N == 2 || N == 3 ? .70f : 0.f;
        } // two pairs crossed over the floor (nights/0048)
        else if (Look == 4)
        {
            Drop = bTruss ? 62 : 0;
            Lv = .60f + .15f * P1;
        } // ladder: level bars and leaning posts (lights/0008)
        if (!bDrop)
        {
            Lv *= Full * Full;
            if (bLine || bHook)
                Lv = 0;
            if (bClap && !Ray && !bDark && !bRoll && bLine)
                Lv = (bTruss ? .28f : 0.f) * Clap0 * Full;
        } // one idea at a time: they go out when the trusses or the curtains play, and only catch the snare
        const double R = PI / 180;
        O.To = FVector(FMath::Sin(Pan * float(R)), -Side * FMath::Cos(Pan * float(R)), -Tan(Drop));
        O.Level = Lv;
        return O;
    }

    /** One sheet of the curtains down the side walls. N: 0 nearest the DJ to 19. */
    FDo Sheet(int32 N, bool bLeft) const
    {
        FDo O;
        const int32 Look = M.Look % 5;
        O.Color = Pal == 2 || bLead ? B : A;
        float Lv = 0;
        const float Red2 = bCalm ? 0.f : .07f * Punch;
        if (bHook) // the pluck: one side answers the other, the near half before the far half. Each note opens from
                   // the DJ outwards, and in between they are dark
        {
            const float Amp = bDrop    ? 1.f
                              : bRoll  ? .5f * (1 - Climb)
                              : bDark  ? .5f * Sink
                              : bBreak ? .50f
                                       : FMath::Lerp(.55f, Top, Full);
            O.Color = Hook;
            Lv = FMath::Max(Amp * Answer(M.Play.Pluck, N, bLeft), .6f * Hit);
            if (Hit > .1f)
                O.Color = FMath::Lerp(Hook, WarmWhite(), Hit);
            O.Level = Lv;
            return O;
        }
        if (bDrop && Since < 16 && !bCalm && !bLead)
        {
            Lv = .5f * White;
            O.Color = WarmWhite();
        }
        else if (bDrop)
        {
            const float K = M.Beat * (IsRed(O.Color) || bCalm ? .5f : 2.f), F = FMath::Frac(K);
            const auto Is = [&](int32 G) {
                return (N + G) % 4 < 2 ? .8f : .2f;
            };
            const int32 G = FMath::FloorToInt(K);
            Lv = FMath::Lerp(Is(G), Is(G + 1), IsRed(O.Color) || bCalm ? Ease(F) : 0.f) * (bLead ? .60f : 1.f);
            if (bLead && Hit > 0)
            {
                Lv = FMath::Max(Lv, .5f * Hit);
                O.Color = FMath::Lerp(B, WarmWhite(), Hit);
            }
        } // two sheets on, two down, walking along the wall. Red ones walk slowly and melt into each other
        else if (bRoll)
            Lv = 0;
        else if (bDark)
        {
            Lv = Q.To <= 8 ? .5f * FMath::Min(Half(bLeft), Strike) : 0.f;
            O.Color = Ice();
        }
        else if (bBreak)
        {
            O.Color = FMath::Lerp(Amber(), Gold(), .35f);
            O.Speed = 2;
            Lv = (N % 2 ? .30f : .10f) * (.75f + .25f * FMath::Sin(T * PI / 8 - N * .16f));
        } // the break: the floor sinks away and the walls glow warm, a slow swell rolls along them, once in 16
          // beats
        else
            Lv = (Look == 0 ? (N % 4 == 1 ? .80f : .08f) + Red2 : .08f) * (bLine ? .6f : 1.f) *
                 Full; // red all night. In the groove one sheet in four stands out (nights/0057)
        O.Level = Lv;
        return O;
    }

    /** Frames 0 to 9: the square lamp in each hung bar, even ones on the left, from the DJ to the far end. 10 and
     * 11: the blinders over the booth. They only follow the white hits. */
    FDo Frame(int32 Fr) const
    {
        FDo O;
        O.Speed = 30;
        const int32 Row = Fr / 2, Tick2 = int32(M.Beat * 2);
        const bool bRun = bDrop && !bLead && !bCalm && Since >= 16 && Since < 48;
        O.Color = White > .04f || bRun ? WarmWhite() : FLinearColor(1, .60f, .25f);
        O.Level = White;
        if (Fr >= 10 || bBlack)
            return O;
        float Lv = 0;
        const float Warm = (bBreak ? .12f : .22f) * (M.bPlaying ? Full : 1.f);
        if (bRoll) // every hit of the roll: first only the far pair, then pair after pair towards the DJ. Too fast
                   // for one lamp: left and right take turns, then more groups. When it only blurs they glow and
                   // climb
        {
            const bool bIn = (4 - Row) / 5.f <= .10f + Climb;
            const int32 G = Turns == 2 ? Fr % 2 : Fr % Turns;
            const float Hits = FBoothPulse::Turn(M.Play.Roll, bCalm, G, Turns);
            O.Color = FMath::Lerp(FLinearColor(1, .60f, .25f), WarmWhite(), Climb);
            Lv = bIn ? FMath::Lerp(.35f, .95f, Climb) * FMath::Lerp(Hits, 1.f, bCalm ? .45f : .35f * Steady) : 0.f;
        }
        else if (bLead)
        {
            Lv = bDrum ? .18f + 1.05f * Heard * FBoothPulse::Turn(M.Play.Kick, bCalm, Row % 2, 2) : .30f;
            O.Color = FMath::Lerp(B, WarmWhite(), White);
        } // the kick: near, far, near, far
        else if (bRun)
            Lv = (Fr + Tick2) % 4 == 0 ? .8f * FMath::Exp(-FMath::Frac(M.Beat * 2) * 5) : 0.f;
        else if (bDrop)
            Lv = Since < 16 && !bCalm ? 0.f : Warm;
        else if (bDark)
            Lv = Q.To <= 8 ? 0.f : Warm * FMath::Clamp((Q.To - 12) / 20, 0.f, 1.f);
        else
            Lv = bDrum ? .5f * Warm + .40f * Heard *
                                          (bCalm ? FBoothPulse::Room(M.Play.Kick, true, Q.Bps)
                                                 : FBoothPulse::Hard(M.Play.Kick.All, 3))
                       : Warm;
        O.Level = FMath::Max(White, FMath::Max(Lv, Top * Come));
        return O;
    }

    /** Group 0 the lamps over the booth, 1 the followspots on the dancers. */
    FDo Key(int32 Group) const
    {
        FDo O;
        // Keep the centre dancers legible between the white hits. A steady
        // amber key leaves the room's blackout and reduced-flash cues intact.
        if (bBlack)
            O.Level = 0.f;
        else if (!Group)
            O.Level = bDark ? .42f : .6f;
        else if (bDrop && Since < 16 && !bCalm)
            O.Level = .46f;
        else
            O.Level = bLead    ? .20f
                      : bDark  ? .60f * FMath::Clamp((Q.To - 20) / 12, 0.f, 1.f)
                      : bRoll  ? .5f * (1 - Climb)
                      : bBreak ? .75f
                               : .55f * FMath::Lerp(.7f, 1.f, Full);
        O.Color = Group ? FLinearColor(1, .66f, .28f) : FLinearColor(1, .78f, .56f);
        return O;
    }

    /** The slope floods, and the light on the crowd: the steady air, the white hit and the pulse, each in its own
     * colour. Air: how much of Glow. */
    FLinearColor Room(float Air, float Whites) const
    {
        return A * Air + WarmWhite() * (White * Whites) + FloodColor * Flood;
    }

    bool Fast() const
    {
        return bDrop || bDark || bRoll || bLine || bHook || bDrum;
    } // the lamps have to be out again before the next note
private:
    FSongMoment M;
    FAsk Q;
    FSongLane Lead;
    bool bCalm = false, bDrop = false, bBlack = false, bDark = false, bBreak = false, bHalves = false,
         bLine = false, bHook = false, bClap = false, bDrum = false, bRoll = false, bLead = false, bInWas = false,
         bKnown = false;
    int32 Beat = 0, Every = 1, Pal = 0, Turns = 1;
    float In = 0, T = 0, Since = 1000, On = 1000, Heard = 1, Climb = 0, Steady = 0, Come = 0, Entry = -1000,
          Without = 0, BeatWas = 0, Thud = 0, Full = 1, Blink = 1, Wild = 0, Strike = 0, Sink = 1, Hit = 0,
          Note0 = 0, Lead0 = 0, Hold = 0, Roll0 = 0,
          Clap0 = 0; // Note0, Lead0, Roll0, Clap0: the light of the whole room for that line, 0 to 1. Come: the
                     // bassline has just come in

    static float Tan(float Deg)
    {
        const float R = FMath::Clamp(Deg, -70.f, 70.f) * PI / 180;
        return FMath::Sin(R) / FMath::Cos(R);
    }

    static FVector Down(float X, float Y) { return FVector(Tan(X), Tan(Y), -1); }

    static float Loud(float Strong)
    {
        return .35f + .65f * FMath::Clamp(Strong, 0.f, 1.f);
    } // a soft note is still a note

    float Swing() const
    {
        return T * (bLead ? (bCalm ? .05f : .15f) : bCalm ? .25f : .5f);
    } // how far the beams of a drop have swung, in beats. A beam that sweeps past is a flash for the spot it
      // passes, so with a pattern the heads drift, in calm lights they all but hold still, and it is the notes that
      // run from truss to truss

    float Half(bool bLeft) const { return !bHalves ? Blink : bLeft == (Beat % 2 == 0) ? Blink : 0.f; }

    /** Light that rings as long as its note: up at once, holds at about two thirds (Holds) while the note lasts,
     * then gone. */
    static float Ring(float Ago, float Long, float Holds = .74f)
    {
        Long = FMath::Max(Long, .12f);
        const auto Body = [=](float X) {
            return FMath::Max(FMath::Exp(-X * 2.2f), Holds * (1 - .27f * X / Long));
        };
        return Ago < 0 ? 0.f : Ago <= Long ? Body(Ago) : Body(Long) * FMath::Exp(-(Ago - Long) * 6);
    }

    /** The same for the light of the whole room. It holds lower, or between long notes there would be no beat left
     * to see. It takes at most five notes a second, two when calm. */
    float Body(const FSongLane& L) const
    {
        const float V = FBoothPulse::Room(L, bCalm, Q.Bps);
        return bCalm || FMath::Abs(L.Five.Ago - L.All.Ago) > .02f
                   ? V
                   : FMath::Max(V, Loud(L.Five.Strong) * Ring(L.Five.Ago, L.Long, .45f));
    }

    /** Calm lights: how a note fades. Slowly, but no slower than the line runs, or the whole roof would only glow.
     */
    static float Sinks(const FSongLane& L, float Ago, int32 K)
    {
        return 1 - Ease((Ago - (K ? 0.f : .7f * FMath::Min(L.Long, 2.f))) /
                        FMath::Clamp(4.8f * L.Bars / FMath::Max(1, L.Steps), .6f, 1.5f));
    }

    /** Which trusses play note number Step of a line of Steps: the notes share out the room from the DJ to the far
     * end. One note alone takes all six, two take three each, four take 1, 2, 2 and 1. More notes than trusses:
     * several equal runs down the room. Late: in beats, for a big group that opens from the DJ outwards. */
    bool Takes(int32 Step, int32 Steps, int32 Row, float& Late) const
    {
        const int32 N = FMath::Max(1, Q.Trusses);
        int32 R = FMath::Max(1, Steps);
        if (R > N)
        {
            R = N;
            for (int32 D = N - 1; D >= 4; --D)
                if ((D - Steps % D) % D < (R - Steps % R) % R)
                    R = D;
        } // the length that leaves the shortest gap in the last run
        const int32 At = Step % R;
        Late = R * 2 <= N ? (Row - At * N / R) * (bCalm ? .16f : .08f) : 0.f;
        return At == FMath::FloorToInt(Row * float(R - 1) / FMath::Max(1, N - 1) + .5f);
    }

    /** How bright truss Row is from the notes of a line. Calm: it swells before its note, stands brightest on it
     * and sinks slowly while the next truss comes up, so the run is a wave and nothing flashes. */
    float Wave(const FSongLane& L, int32 Row) const
    {
        float V = 0, Late = 0;
        for (int32 K = 0; K < 4; ++K)
        {
            const FSongNote& N = L.Past[K];
            if (N.Ago > 40 || !Takes(N.Step, L.Steps, Row, Late) || N.Ago < Late)
                continue;
            const float Ago = N.Ago - Late;
            V = FMath::Max(V, Loud(N.Strong) * (bCalm ? Sinks(L, Ago, K) : Ring(Ago, K ? .2f : L.Long)));
        }
        if (bCalm && L.All.Next < 40 && Takes((L.Past[0].Step + 1) % FMath::Max(1, L.Steps), L.Steps, Row, Late))
            V = FMath::Max(V, Loud(L.All.NextStrong) * Ease(1 - (L.All.Next + Late) / (.18f * Q.Bps)));
        return V;
    }

    /** The same for the curtains: one note alone takes both walls, two take a wall each, more take half a wall
     * each. */
    float Answer(const FSongLane& L, int32 Sheet, bool bLeft) const
    {
        const auto Mine = [&](int32 Step, float& Late) {
            const bool bSplit = L.Steps > 2;
            Late = (bSplit ? Sheet % 10 : Sheet) * .018f;
            return L.Steps < 2 || (bLeft == (Step % 2 == 0) && (!bSplit || Sheet / 10 == Step / 2 % 2));
        };
        float V = 0, Late = 0;
        for (int32 K = 0; K < 4; ++K)
        {
            const FSongNote& N = L.Past[K];
            if (N.Ago > 40 || !Mine(N.Step, Late) || N.Ago < Late)
                continue;
            const float Ago = N.Ago - Late;
            V = FMath::Max(V, Loud(N.Strong) * (bCalm ? Sinks(L, Ago, K) : Ring(Ago, K ? .2f : L.Long)));
        }
        if (bCalm && L.All.Next < 40 && Mine((L.Past[0].Step + 1) % FMath::Max(1, L.Steps), Late))
            V = FMath::Max(V, Loud(L.All.NextStrong) * Ease(1 - (L.All.Next + Late) / (.18f * Q.Bps)));
        return V;
    }

    static void Picture(int32 K, int32 I, int32 Row, float U, float& X, float& Y)
    {
        const int32 P = K % 4;
        if (P == 0)
            Y = U * 38;
        else if (P == 1)
        {
            Y = -U * 44;
            X = -18;
        }
        else if (P == 2)
        {
            Y = Row % 2 ? 30 : -30;
            X = 14;
        }
        else
        {
            Y = (Rnd(I, K) - .5f) * 90;
            X = (Rnd(K, I) - .5f) * 60;
        }
    }
};
