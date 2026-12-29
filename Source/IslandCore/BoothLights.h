// Almost everything is worked out straight from "how many beats to the drop" and "how many beats since it", not
// from what happened a moment ago. So a skip, a cancelled drop or a photograph at any beat is always right at once.
#pragma once
#ifndef BOOTH_BENCH
#include "CoreMinimal.h"
#include "BoothSong.h"
#endif

struct FLampSpot
{
    int32 Kind = 0, Set = 0, Num = 0, Of = 1;
    float Side = 1, Rank = 0, Across = 0;
    FVector At, Aim;
}; // Set: where it hangs (below). Num, Of: which one of its set. Rank 0 to 1: early lamps come on when the song is
   // thin, late ones only when it is full. Across: 0 far left, 1 far right

struct FLampNow
{
    float Level = 0;
    FLinearColor Color;
    FVector To;
    float Pan = 0, Tilt = 0, Zoom = 1, Speed = 4;
    bool bSnap = false;
}; // To: the point it aims at. bSnap: goes out at once instead of fading

struct FBoothLights
{
    enum EKind
    {
        Beam,
        Wash,
        Strobe,
        Laser,
        Key,
        Down
    }; // the same order as EBoothFixture

    enum ESet
    {
        Arc,
        Rear,
        Ladder,
        Far
    }; // round the ceiling, behind the DJ, up the sides, the far end

    enum EStage
    {
        Idle,
        Groove,
        Break,
        Build,
        Black,
        Drop
    };

    enum EPose
    {
        Rest,
        Cross,
        Straight,
        Wide,
        Star,
        Lean,
        Flat,
        Booth
    }; // Flat: a roof of light just over the heads. Booth: straight into the DJ's eyes, one beat at a time

    enum ECeil
    {
        Lava,
        Wires,
        Plain,
        Rings,
        Checker,
        Streaks,
        Flicker
    }; // what the ceiling panels show. Same numbers in M_Panel

    enum EBars
    {
        Dots,
        Run,
        Rows,
        Swap,
        Full
    }; // and the light bars between them. Same numbers in M_Bar

    struct FPaint
    {
        FLinearColor Main, Warm, Tone, Spark;
    }; // the air, the beams, the panels, and the lamps of the plucks: a colour nothing else has at that time

    struct FScene
    {
        const TCHAR* Name;
        uint8 Pose[4];
        float Every, Sweep, StrobeAt, Strobe;
        uint8 Flash, Ceil, Bars, Style;
        bool bLaser;
    }; // Every: beats a pose lasts. Strobe: beats of it at the biggest size. Flash: 0 white, 1 half white half
       // colour, 2 colour only. Style: 0 neighbours take turns, 1 all together with dips, 2 runs round the room, 3
       // sweeps

    // ---- what the room does now
    EStage Stage = Idle;
    float Room = 0, White = 0, Punch = 0, KeyLight = .5f, LaserLight = 0, Front[2] = {}, Low[2] = {}, Back = 0,
          Heat = 0, Size = 0, Go = 1000;
    bool bSnap = false;
    int32 Scene = 0, Pair = 0;
    FLinearColor Main = FLinearColor(1.f, 0.105f, 0.026f), Warm = FLinearColor(1.f, 0.39f, 0.05f),
                 Tone = FLinearColor(1.f, 0.085f, 0.018f), Ceil = FLinearColor(0, .3f, 0, 0),
                 Bars = FLinearColor(0, .05f, 0, 0), Rim = FLinearColor(1.f, 0.105f, 0.026f),
                 Spark = FLinearColor(.70f, .88f, 1.f),
                 Glow = FLinearColor(1.f, 0.39f,
                                     0.05f); // Glow: the beams, Warm itself, but paler in a red room so that they
                                             // stand out against it. Rim: the washes. In a red room they are gold
                                             // or white and carry the notes, because red itself may not flash. Ceil
                                             // and Bars: how far along, how bright, which picture, how white
    TArray<FLampSpot> Spots;

    void Place(int32 Kind, const FVector& At, const FVector& Aim)
    {
        FLampSpot L;
        L.Kind = Kind;
        L.At = At;
        L.Aim = Aim;
        L.Side = At.Y < 0 ? -1.f : 1.f;
        L.Set = At.X < 0 ? Rear : At.X > 1000 ? Far : FMath::Abs(At.Y) > 650 ? Ladder : Arc;
        Spots.Add(L);
    }

    void Sort() // numbers the lamps and says which come on first, left and right always as a pair
    {
        for (int32 I = 0; I < Spots.Num(); ++I)
        {
            FLampSpot& L = Spots[I];
            int32 N = 0, Of = 0;
            for (int32 J = 0; J < Spots.Num(); ++J)
                if (Spots[J].Kind == L.Kind && Spots[J].Set == L.Set)
                {
                    if (J < I)
                        ++N;
                    ++Of;
                }
            L.Num = N;
            L.Of = Of;
        }
        for (FLampSpot& L : Spots)
        {
            int32 Less = 0, Same = 0;
            for (const FLampSpot& O : Spots)
                if (O.Kind == L.Kind && O.Set == L.Set)
                {
                    if (O.At.Y < L.At.Y - 1)
                        ++Less;
                    else if (O.At.Y < L.At.Y + 1)
                        ++Same;
                }
            L.Across = L.Set == Ladder ? (L.Side < 0 ? .04f : .96f) : (Less + .5f * Same) / FMath::Max(1, L.Of);
        }
        static const float First[] = {.02f, .34f, .55f, .60f};
        for (FLampSpot& L : Spots)
        {
            const int32 P = L.Set == Rear || L.Set == Far ? FMath::Min(L.Num, L.Of - 1 - L.Num)
                            : L.Set == Ladder             ? L.Num % 4
                                                          : L.Num / 2;
            const float F = First[L.Set];
            L.Rank = F + (1 - F) * FMath::Frac(P * .618f + .1f);
        }
    }

    static uint32 Mix(uint32 A, uint32 B)
    {
        uint32 H = A * 2654435761u ^ (B + 0x9e3779b9u + (A << 6) + (A >> 2));
        H ^= H >> 15;
        H *= 2246822519u;
        H ^= H >> 13;
        H *= 3266489917u;
        return H ^ (H >> 16);
    }

    static const FPaint& Paint(int32 K)
    {
        static const FPaint P[] = {
            {FLinearColor(1.f, 0.105f, 0.026f), FLinearColor(1.f, 0.39f, 0.05f), FLinearColor(1.f, 0.085f, 0.018f),
             FLinearColor(.70f, .88f,
                          1.f)}, // red with gold beams, measured from the nights of July and August 2026
            {FLinearColor(1.f, 0.060f, 0.018f), FLinearColor(0.80f, 0.90f, 1.f), FLinearColor(1.f, 0.050f, 0.012f),
             FLinearColor(1.f, .56f, .10f)}, // red with cool white shafts
            {FLinearColor(1.f, 0.330f, 0.070f), FLinearColor(1.f, 0.66f, 0.34f), FLinearColor(1.f, 0.240f, 0.030f),
             FLinearColor(.40f, .78f, 1.f)}, // amber
            {FLinearColor(0.03f, 0.13f, 1.0f), FLinearColor(0.35f, 0.76f, 1.f), FLinearColor(0.05f, 0.13f, 0.9f),
             FLinearColor(1.f, .62f, .18f)}, // deep blue with ice
            {FLinearColor(0.80f, 0.04f, 0.42f), FLinearColor(0.05f, 0.62f, 0.80f),
             FLinearColor(0.85f, 0.06f, 0.42f), FLinearColor(1.f, .88f, .66f)}, // magenta with cyan beams
            {FLinearColor(1.f, 0.320f, 0.030f), FLinearColor(0.07f, 0.26f, 1.f), FLinearColor(1.f, 0.240f, 0.020f),
             FLinearColor(1.f, .95f, .88f)}, // amber with blue beams
            {FLinearColor(0.02f, 0.62f, 0.72f), FLinearColor(1.f, 0.30f, 0.05f), FLinearColor(1.f, 0.16f, 0.02f),
             FLinearColor(1.f, .92f, .80f)}, // teal with orange
            {FLinearColor(0.74f, 0.95f, 0.92f), FLinearColor(1.f, 0.84f, 0.62f), FLinearColor(0.86f, 0.95f, 1.f),
             FLinearColor(1.f, .50f, .10f)}}; // white haze, only for the first four beats of a white drop
        return P[K >= 0 && K < 8 ? K : 0];
    }

    /** The paint of the first bars of a drop: always deep and vivid, and never the family of colours that was there
     * before. Its own pair when that is a new one, otherwise another. Pale gold or cream air looked like mud in the
     * game, however bright the meter said it was. */
    static int32 Vivid(int32 Now, int32 Before, int32 Which)
    {
        static const uint8 Family[7] = {0, 0, 1, 2, 3, 1, 4}, Of[5][2] = {{4, 3}, {4, 6}, {4, 5}, {3, 6}, {4, 1}};
        const int32 K = Now == 0   ? 1
                        : Now == 2 ? 5
                                   : FMath::Clamp(Now, 0, 6),
                    F = Family[FMath::Clamp(Before, 0, 6)];
        return Family[K] != F ? K : Of[F][Which & 1]; // red, amber, blue, magenta, teal
    }

    static const FScene& Show(int32 K) // six ways to play a drop
    {
        static const FScene S[] = {
            {TEXT("whiteout"),
             {Star, Wide, Cross, Booth},
             1,
             0,
             1,
             6,
             0,
             Checker,
             Rows,
             0,
             true}, // cream flash, a long strobe, white beams in a V, a new pose every beat
            {TEXT("black to red"),
             {Cross, Wide, Straight, Wide},
             2,
             5,
             0,
             0,
             2,
             Plain,
             Full,
             1,
             false}, // no strobe at all: the room is black, then it is red
            {TEXT("late strobe"),
             {Straight, Cross, Lean, Cross},
             2,
             4,
             4,
             3,
             1,
             Streaks,
             Swap,
             0,
             false}, // the flash, a dark breath, then the strobe
            {TEXT("colour bloom"),
             {Straight, Star, Wide, Flat},
             2,
             16,
             8,
             2,
             1,
             Plain,
             Run,
             3,
             false}, // one white frame, then the new colour blooms a beat later
            {TEXT("runner"), {Lean, Cross, Lean, Wide}, 1, 3, 1, 4, 0, Rings, Rows, 2, true}, // light runs round
                                                                                              // the room and out
                                                                                              // over the ceiling
            {TEXT("ballyhoo"), {Wide, Star, Flat, Cross}, 2, 26, 1, 5, 0, Rings, Swap, 3, true}}; // every head
                                                                                                  // sweeps
        return S[K % 6];
    }

    /** How long the room goes black before a drop, in beats. */
    static float Dark(float Big) { return Big < .3f ? 0.f : Big < .55f ? .5f : Big < .88f ? 1.f : 2.f; }

    /** Bps: beats a second. Song: the same number for the same song every time. Bass: how much of the low end the
     * mixer lets through, 0 to 1. bCalm: no strobes, never more than two full-room flashes a second. The full show
     * stays at five, and red at one. */
    void Step(const FSongMoment& M, float Bps, uint32 Song, float Bass, bool bCalm, float Dt)
    {
        const float Was = Beat;
        Beat = M.Beat;
        if (Seed != Song)
            bSeen = false;
        Seed = Song;
        Calm = bCalm;
        Bps1 = Bps;
        const float Ran = FMath::Clamp(Beat - Was, 0.f, 2.f);
        In = FMath::Frac(Beat);
        Whole = FMath::FloorToInt(Beat);
        Idling += Dt;
        const bool bPlay = M.bPlaying,
                   bNews = M.Energy > 0 || M.Tension > 0 || M.Drops > 0 || M.bKick ||
                           M.bBass; // is the arc of the song filled in? Without it the parts have to do
        const float Heard = FMath::SmoothStep(.1f, .4f, Bass),
                    Kick0 = Heard * (bNews                                                          ? float(M.bKick)
                                     : M.Part == ESongPart::Breakdown || M.Part == ESongPart::Build ? 0.f
                                                                                                    : 1.f),
                    Bass0 = bNews ? Heard * float(M.bBass)
                                  : Kick0 * float(M.Part != ESongPart::Intro && M.Part != ESongPart::Outro);
        const bool bJump = FMath::Abs(Beat - Was) > 6;
        if (bJump)
        {
            KickIn = Kick0;
            BassIn = BassWas = Bass0;
            Idling = 0;
        } // somebody jumped to another place: nothing to fade from
        KickIn += FMath::Clamp(Kick0 - KickIn, -Ran * .5f, Ran * .5f);
        BassIn += FMath::Clamp(Bass0 - BassIn, -Ran * .25f,
                               Ran); // a missing hit or a one-beat gap in the bass doesn't count
        // ---- what repeats in the song, note by note (BoothPulse.h). While a bassline plays it leads: room,
        // ceiling and beams go with its notes, and the kick keeps to the columns and the light bars
        Play = M.Play;
        const bool bLine = bPlay && Play.Bass.On(),
                   bBusy = bSeen = bSeen || Play.Busy > 0 || Play.Kick.On() || Play.Bass.On() || Play.Snare.On();
        const float Line0 = bLine ? Heard : 0.f;
        if (bJump)
            Taken = bLine ? Play.Bass.Since : 1000.f;
        else if (bLine && Line <= 0)
            Taken = 0;
        else
            Taken += Ran;
        Line = bJump || Line0 > Line ? Line0 : FMath::Max(Line0, Line - Ran * .5f);
        if (Line > BassIn)
            BassIn = Line;
        if (bJump)
            SinceBass = bLine ? Play.Bass.Since : 1000.f;
        const float Rapid = Play.Bass.Steps / FMath::Max(4.f, 4.f * Play.Bass.Bars) * Bps,
                    Thin = Calm ? 1.f : FMath::Lerp(1.f, .62f, FMath::SmoothStep(2.4f, 4.8f, Rapid));
        Note = bLine ? FBoothPulse::Room(Play.Bass, Calm, Bps) * Heard : 0.f;
        Ear = Heard;
        Nth = Play.Bass.Past[0].Step;
        Takes = FMath::Clamp(Play.Bass.Steps, 1, 4);
        if (Calm && bLine && Taken < 6 && M.Part != ESongPart::Drop)
            Note = FMath::Max(
                Note,
                Heard *
                    FMath::Exp(
                        -FMath::Max(0.f, Taken - .6f) *
                        .55f)); // calm: when the notes take over from the kick, the light stays up into the next
                                // one. Else the last kick and the first two notes are three flashes within a second
        // Rapid: notes a second. A room that jumps four times a second for minutes is tiring: the faster the line,
        // the more of it the small lamps carry
        const float Low0 = bBusy ? FMath::Lerp(.5f, 1.f, FMath::SmoothStep(.08f, .40f, Play.Busy)) : 1.f;
        bPluck = bPlay && Play.Pluck.On();
        Loud = bBusy ? FMath::Lerp(.6f, 1.f, FMath::SmoothStep(.08f, .5f, Play.Busy)) : 1.f;
        Clap = bPlay
                   ? (Calm ? FBoothPulse::Soft(Play.Snare.Two, .3f, .9f) : FBoothPulse::Hard(Play.Snare.Five, 4)) *
                         float(Play.Snare.On())
                   : 0.f;
        if (int32(M.Part) != PartWas)
        {
            PartWas = int32(M.Part);
            LookFrom = M.Look;
        }
        if (M.Look < LookFrom)
            LookFrom = M.Look;
        if (M.Look != LookWas)
        {
            LookWas = M.Look;
            SinceLook = 0;
        }
        else
            SinceLook += Ran;
        const bool bDrop = bPlay && M.Part == ESongPart::Drop,
                   bEdge = M.Part == ESongPart::Intro || M.Part == ESongPart::Outro;
        Since = bDrop ? M.BeatsSinceDrop : 1000;
        const int32 Block = M.Look - LookFrom;
        const float E = M.Energy > 0 ? M.Energy : bDrop ? .95f : bEdge ? .35f : .6f;

        // ---- was this drop made by the DJ, with the bass knob? The song didn't see it coming, and the music never
        // jumped
        const float Jump = FMath::Abs(M.Seconds - SecondsWas);
        SecondsWas = M.Seconds;
        if (bDrop && !bDropWas)
        {
            bOwn = GoWas > 1.5f && Jump < .5f && Since < 1;
            OwnSize = .45f + .5f * FMath::Min(1.f, Away / 32);
        }
        if (!bDrop)
            bOwn = false;
        if (bDrop || (KickIn > .9f && BassIn > .9f))
            Away = 0;
        else
            Away += Ran;
        // ---- how far to the drop, on whole beats of the song. A countdown that stands still means the DJ is
        // holding the bass back: keep the room on edge until it comes
        Go = bPlay && M.BeatsToDrop < 100 ? FMath::Max(0.f, FMath::RoundToFloat(Beat + M.BeatsToDrop) - Beat)
                                          : 1000.f;
        const bool bStill = Ran > 0 && Go < 100 && FMath::Abs(M.BeatsToDrop - ToWas) < .0001f;
        Held = bStill ? Held + Ran : M.BeatsToDrop == ToWas ? Held : 0;
        ToWas = M.BeatsToDrop;
        if (Held > .5f)
            Go = 16 - FMath::Fmod(Beat, 8.f);
        GoWas = M.BeatsToDrop;
        bDropWas = bDrop;
        const int32 Number = FMath::Max(1, M.DropNumber);
        Size = bOwn ? OwnSize : M.DropSize > 0 ? M.DropSize : .65f;
        const float Big =
            FMath::Clamp(Size + .10f * (Number - 1), 0.f, 1.f); // the second drop goes further than the first
        float Reach =
            bDrop ? (Since > 8 ? 4.f : 0.f)
                  : FMath::Clamp(M.BreakBeats > 0 ? M.BreakBeats : 32.f, 8.f, 32.f) *
                        (Big < .3f ? .5f
                                   : 1.f); // how many beats out the build starts: 32, or as long as the break is
        const bool bRoll = bPlay && Play.Roll.On() && M.BeatsToDrop < 100 && Since > 8;
        if (bRoll)
            Reach =
                FMath::Max(Reach, FMath::Min(16.f, M.BeatsToDrop)); // hammering with a drop behind it is a build,
                                                                    // also when it is a short one inside a drop
        const float Hush = bDrop ? 0.f : Dark(Big);
        const bool bBuild = bPlay && FMath::Min(Go, M.BeatsToDrop) <= Reach;
        if (bBuild)
            Go = FMath::Min(Go, Reach);

        // ---- colours: one pair stays, and only a drop changes it
        const int32 Past = bDrop                                           ? Number
                           : M.BeatsSinceDrop < 900 && M.BeatsToDrop > 900 ? FMath::Max3(1, M.Drops, M.DropNumber)
                                                                           : FMath::Max(0, M.DropNumber - 1);
        const int32 At = FMath::FloorToInt(FMath::Max(0.f, M.Seconds * Bps - M.BeatsSinceDrop) / 8 + .5f);
        if (!bOwn && Bass > .3f)
            Pair = PairAfter(Past);
        if (bDrop)
        {
            Scene = SceneOf(Pair, bOwn || !M.DropNumber ? int32(Mix(Seed, At) & 1023) : Number);
            if (!bOwn && Number > 1 && Scene == SceneOf(PairAfter(Number - 1), Number - 1))
                Scene = SceneOf(Pair, Number + 1);
        }
        const bool bFirst = bDrop && Since < (Big > .6f ? 32 : 16);
        const int32 Before = bOwn ? Pair : PairAfter(Past - 1);
        const bool bHaze = bFirst && Scene == 0 && Since < 4;
        const int32 New = bHaze    ? 7
                          : bFirst ? Vivid(Pair, Before, bOwn ? At : Number + int32(Seed & 1))
                                   : Pair; // white haze looks grey when it stays: four beats of it, then the colour
        const FScene& S = Show(Scene);
        const FPaint& P = Paint(New);
        const float Blend = (bDrop && Since < 2) || Idling < .5f ? 1.f : FMath::Min(1.f, Dt * (bFirst ? 5.f : .9f));
        Main = FMath::Lerp(Main, P.Main, Blend);
        Warm = FMath::Lerp(Warm, P.Warm, Blend);
        Tone = FMath::Lerp(Tone, P.Tone, Blend);
        Spark = FMath::Lerp(Spark, P.Spark, Blend);
        Red = FMath::SmoothStep(.78f, .82f, Main.R / FMath::Max(.01f, Main.R + Main.G + Main.B));
        Glow = FMath::Lerp(Warm, FLinearColor(1.f, .80f, .55f), .38f * Red);
        Rim = FMath::Lerp(Main, Glow,
                          Red); // a red room: at most one change of red a second is allowed, so the red only holds
                                // and breathes, and everything that pulses in it does so in the colour of the beams

        // ---- the kick: sharp on the beat, gone before the next, and only while there is one to hear
        const bool bHalf = Calm && (Bps > 1.95f || bDrop);
        Hit = bHalf ? FMath::Frac(Beat / 2) * 2 : In;
        Kicks = FMath::Max(M.Low, Kicks - Dt * .9f);
        Punch = bPlay ? FMath::Exp(-Hit * 3.2f) * FMath::SmoothStep(.22f, .55f, Kicks) * Heard : 0.f;
        if (bPlay && Play.Kick.On())
            Punch =
                Heard * (Calm ? FBoothPulse::Soft(Play.Kick.Two, .2f, 1.2f)
                              : FBoothPulse::Hard(Play.Kick.Five, 3.2f)); // the hits themselves, when we know them
        const float Two = .5f - .5f * FMath::Cos(Beat * PI), Four = .5f - .5f * FMath::Cos(Beat * PI / 2),
                    Eight = .5f - .5f * FMath::Cos(Beat * PI / 4);
        Rate = FMath::Max(
            1.f, FMath::FloorToFloat(
                     5 / FMath::Max(.5f, Bps))); // flashes a beat, never more than 5 a second: two at house tempo
        Heat = 0;
        LaserLight = 0;
        bSnap = false;
        Flash = Fine = FFlash();
        Pose = Rest;
        Turn = 1;
        Open = .25f;
        Style = 0;
        Swing = 4;
        float Goal = 0, Hold = -1, Wh = 0, Fr = .2f, Lo = 0;
        Ceil = FLinearColor(Beat, .3f, Lava, 0);
        Bars = FLinearColor(FMath::Frac(Beat / 2), .05f, Dots, 0);

        if (!bPlay)
        {
            Stage = Idle;
            Goal = .10f + .03f * FMath::Sin(Idling);
            KeyLight = .5f;
            Fr = .5f;
            Ceil.G = .22f;
        }
        else if (bBuild && Go <= Hush && Held <= .5f)
        {
            Stage = Black;
            bSnap = true;
            KeyLight = .22f;
            Ceil.G = Bars.G = 0;
            Open = 0;
        } // nothing at all. The decks and their screens are the only light
        else if (bBuild)
        {
            Stage = Build;
            Climb = 1 - Go / FMath::Max(1.f, Reach);
            const float Still =
                1 - KickIn; // Still: is the kick gone too? With the drums running the room only dims
            Goal = FMath::Lerp(.075f + .09f * Punch, .042f, Still) *
                   FMath::Lerp(1.f, 1 - .68f * FMath::SmoothStep(0.f, .55f, Climb),
                               bDrop ? .3f : FMath::Lerp(.7f, 1.f, Still));
            KeyLight = FMath::Lerp(.42f, .28f, Climb);
            const float Long = bDrop ? 2.f : Big > .6f ? 16.f : Big > .3f ? 8.f : 4.f;
            Ceil = FLinearColor(Beat, .07f * (1 - Climb) + .015f, Wires, 0);
            if (bRoll) // the hits themselves: every one of them is a flash, stronger and stronger. When they come
                       // faster than five a second the room takes every second one, and the lamps still take them
                       // all, in turn
            {
                const FSongLane& R = Play.Roll;
                Up = FMath::Clamp(Play.RollGo, 0.f, 1.f);
                const float Amp = FMath::Lerp(.16f, .56f, Up * Up) * FMath::Lerp(.6f, 1.f, Big);
                Climbed = Climb = FMath::Max(Climb, Up);
                Flash.Take(R, Calm ? R.Two : R.Five);
                Fine.Take(R, R.All);
                Flash.bHard = !Calm;
                bSnap = !Calm;
                Open = 1;
                Goal = FMath::Lerp(Goal, .12f, Up);
                Hold = Goal;
                Flash.Env = Calm ? FBoothPulse::Soft(R.Two, .16f * Bps, .5f * Bps)
                            : Flash.E < FMath::Min(.30f, Flash.P * .46f)
                                ? .6f + .4f * FBoothPulse::Size(R.Five.Strong)
                                : 0.f;
                Wh = (Calm ? .30f : Flash.K % 3 != 1 ? 1.f : .25f) * Amp * Flash.Env;
                Goal += (Calm ? .35f : Flash.K % 3 == 1 ? 1.1f : .3f) * Amp * Flash.Env;
                Ceil = FLinearColor(Fine.K, .12f + .9f * Amp * (Calm ? 1.f : Flash.Env), Flicker, 0);
                Bars = FLinearColor(Fine.K, (.25f + Amp) * (Calm ? .6f : Flash.Env), Swap, 0);
                Fr = Flash.K % 4 == 1 ? .8f : .1f;
            }
            else if (bBusy && Play.Busy < .15f && KickIn < .5f &&
                     BassIn < .5f) // only a voice or a pad, in a song whose notes we know: nothing pulses, a low
                                   // light that holds. FlashEvery is 0
            {
                Goal = FMath::Lerp(.060f, .045f, Climb);
                Hold = Goal;
                Flash.P = 0;
                Open = .14f + .16f * Climb;
                Ceil.G = .03f;
                Swing = 1.2f;
            }
            else if (Go > Long) // small bright things in a dark room: narrow beams that climb one step with every
                                // pulse, every 4th beat, then every 2nd, then every one
            {
                const float Every = Calm || Go > Long + (Reach - Long) * .5f ? (Go > Long + 4 ? 4.f : 2.f)
                                    : Go > Long + 4                          ? 2.f
                                                                             : 1.f;
                Flash.Set(Go, Every, 0);
                Flash.Env = FMath::Exp(-Flash.E * (Every > 3 ? .9f : Every > 1.5f ? 1.5f : 2.6f));
                Climbed = (Reach - Flash.K * Every) / FMath::Max(1.f, Reach - Long);
                Open = .13f + 1.15f * Climb;
                Ceil.G += .10f * Flash.Env * Climb;
                Bars = FLinearColor(FMath::Min(1.f, Flash.E / Every * 1.2f), .10f + .35f * Climb, Run, 0);
                Goal += .02f * Flash.Env * Climb;
                Fine = Flash;
            }
            else // on and off, faster and faster: every beat, every half, and at the end the lamps take turns twice
                 // as fast while the room keeps to the halves
            {
                const float Step = Go > Long / 2   ? 1.f
                                   : Go > Long / 4 ? .5f
                                                   : .25f,
                            Fast = FMath::Max(Step, 1 / Rate),
                            Amp =
                                FMath::Lerp(.12f, .55f, FMath::Square(1 - Go / Long)) * FMath::Lerp(.55f, 1.f, Big);
                Climbed = 1;
                Up = 1 - Go / Long;
                Flash.Set(Go, Calm ? 2.f : Fast, 0);
                Fine.Set(Go, Calm ? 2.f : Step, 0);
                Flash.bHard = !Calm;
                Hold = Goal;
                Flash.Env = Calm                       ? FMath::Exp(-Flash.E * 2.2f)
                            : Fast > .9f               ? (Flash.E < .30f ? 1.f : 0.f)
                            : Flash.E < Flash.P * .46f ? 1.f
                                                       : 0.f;
                bSnap = !Calm;
                Open = 1;
                if (!Calm)
                {
                    Wh = Flash.K % 3 != 1 ? Amp * Flash.Env : 0;
                    Goal += (Flash.K % 3 == 1 ? 1.1f : .25f) * Amp * Flash.Env;
                }
                else
                {
                    Wh = .28f * Amp * Flash.Env;
                    Goal += .16f * Flash.Env;
                }
                Ceil = FLinearColor(Calm ? FMath::FloorToFloat(Go / 2) : Flash.K, .12f + .9f * Amp * Flash.Env,
                                    Flicker, 0);
                Bars = FLinearColor(Flash.K, (.25f + Amp) * Flash.Env, Swap, 0);
                Fr = Flash.K % 4 == 1 ? .8f : .1f;
            }
        }
        else if (bDrop)
        {
            Stage = Drop;
            Heat = FMath::Lerp(.62f, 1.f, Big) * (1 - .45f * FMath::SmoothStep(32.f, 64.f, Since));
            KeyLight = .34f;
            Open = 1;
            const float Slow = Since < 32 && Heat > .7f ? 1.f : Since < 64 ? 2.f : 4.f;
            Style = Since < 64 ? S.Style : (LookWas + int32(Seed & 3)) & 3;
            Swing = 13;
            const int32 N = FMath::FloorToInt((Beat - FMath::RoundToFloat(Beat - Since)) /
                                                  (Line > .5f ? FMath::Max(4.f, S.Every * Slow) : S.Every * Slow) +
                                              .001f);
            Pose = S.Pose[(N + (Seed >> 4)) & 3];
            Turn = N & 1 ? 1.f : -1.f;
            Sweep = S.Sweep * (Since < 64 ? 1.f : .4f);
            if (Pose == Booth && Since > 32)
                Pose = Star;
            const float Beats =
                            FMath::Lerp(FMath::Exp(-Hit * (Style == 1 ? 1.1f : 2.3f)) * (Whole % 4 ? .85f : 1.f),
                                        Note * (.4f + .6f * Thin), Line),
                        Most = FMath::Lerp(Style == 1 ? .72f : .60f, .74f, Line);
            High = 1 - FMath::SmoothStep(28.f, 36.f, Since);
            Goal = .09f + Heat * (.36f * High + (Most - .16f * High) * Beats);
            Hold = .09f + Heat * (.30f + .24f * High +
                                  .08f * Eight); // High: for its first 32 beats a drop stands on a clearly higher
                                                 // floor than any groove and pulses up from there
            const int32 Turn2 = Line > .5f ? Nth & 1 : Whole & 1;
            bQuick = Big > .75f && Since < 32 && !Calm;
            if (Calm && Style == 2)
                Style = 3;
            Fr = Heat * (Since < 32 ? .8f : .45f);
            Lo = Since < 32 ? .75f * Heat : .2f;
            Ceil = FLinearColor(Line > .5f && S.Ceil == Checker ? Nth + .5f : Beat,
                                .35f + .65f * Heat * FMath::Lerp(Beats, .4f, Red), S.Ceil, 0);
            Bars = FLinearColor(S.Bars == Run ? FMath::Frac(Beat) : Beat * 2, .35f + .65f * Heat, S.Bars, 0);
            // the bang on beat 0: everything there is, for about a beat
            if (Since < 1.4f)
            {
                const bool bTwice = S.Flash == 1 && !Calm;
                const float Bang = Since < .45f ? 1.f : FMath::Exp(-(Since - .45f) * 4.2f),
                            W = S.Flash == 0 || Calm ? 1.f
                                : bTwice ? .75f * (Since < .14f ? 1.f : FMath::Exp(-(Since - .14f) * 9.f))
                                         : .06f;
                Wh = FMath::Lerp(.55f, 1.f, Big) * W * (bTwice ? 1.f : Bang) * (Calm ? .7f : 1.f);
                Goal = FMath::Max(Goal * (bTwice ? .35f : 1.f),
                                  bTwice && Scene == 3 ? FMath::SmoothStep(.8f, 1.3f, Since) : Bang);
                Lo = Fr = 1;
                Ceil.G = FMath::Max(Ceil.G, Goal);
                Hold = Goal;
                if (!bTwice)
                {
                    Pose = Star;
                    Sweep = 0;
                }
                Style = 1;
            }
            // the strobe: straight after it, twice a beat. Over a bassline it flashes with the notes instead
            const float Lasts = S.Strobe * FMath::Lerp(.4f, 1.f, Big);
            bool bStrobe = S.Strobe > 0 && Since >= S.StrobeAt && Since < S.StrobeAt + Lasts;
            float From = S.StrobeAt, Amp = FMath::Lerp(.6f, .95f, Big);
            if (!bStrobe && Big > .4f && Since > 12)
            {
                const float Phrase = FMath::Fmod(Since, Since < 64 ? 16.f : 32.f), Last = Since < 64 ? 16.f : 32.f;
                if (Phrase >= Last - 1)
                {
                    if (Line <= .5f)
                    {
                        bStrobe = true;
                        From = Since - Phrase + Last - 1;
                        Amp *= .75f;
                    }
                }
                else if (Phrase < 1 && !Calm)
                    Wh = FMath::Max(
                        Wh, .6f * (Line > .5f ? Note * FMath::Exp(-Phrase * 1.5f) : FMath::Exp(-Phrase * 4)));
            } // the last beat of a phrase, and a hit on the first of the next. Under a bassline no strobe there: it
              // left the room dark for a beat when no note fell in it
            if (bStrobe)
            {
                if (Line > .5f && Play.Bass.On())
                    Flash.Take(Play.Bass, Play.Bass.Five);
                else
                    Flash.Up(Since - From, 1 / Rate);
                Fine = Flash;
                Flash.bHard = !Calm;
                Flash.Env = Calm ? (Line > .5f ? Note : FMath::Exp(-Hit * 2.f))
                            : Flash.E < FMath::Min(.36f, Flash.P * .46f) && Flash.E <= Since - From + .01f ? 1.f
                                                                                                           : 0.f;
                const float Floor = Calm ? 0.f : Line * FMath::Lerp(.20f, .07f, Red);
                if (!Calm)
                {
                    bSnap = true;
                    Hold = .04f + .5f * Floor;
                    Goal = .04f + Floor + (.31f - .5f * Floor) * Flash.Env;
                } // Floor: over a bassline the room pulses, it doesn't switch off between two notes. Red may not
                  // come and go with it, so there it is lower
                Wh = FMath::Max(Wh,
                                Flash.Env * Amp * (Calm ? .35f * FMath::SmoothStep(0.f, 2.f, Since - From) : 1.f));
                if (!Calm)
                    Ceil = FLinearColor(Flash.K, FMath::Max(Flash.Env, Line * FMath::Lerp(.24f, .10f, Red)),
                                        Flicker, 0); // a note that was ringing when the strobe began doesn't flash:
                                                     // that would be one between two notes
            }
            if (Scene == 2 && Since > 1.4f && Since < 13)
                Goal *= FMath::Lerp(
                    .6f, 1.f,
                    FMath::SmoothStep(4.f, 13.f, Since)); // measured once: blue that took nine beats to fill the
                                                          // room. Only a little of that: a drop has to stay bright
            if (S.bLaser && Big > .84f && (Number >= M.Drops || Big > .97f) && Since >= 2 && Since < 34)
                LaserLight =
                    Whole % 8 < 6 ? .8f : 0.f; // rare: only the biggest, and normally only the last one of a song
            Front[0] = Turn2 ? .25f : 1.f;
            Front[1] = Turn2 ? 1.f : .25f;
        }
        else if (M.Part == ESongPart::Breakdown || M.Part == ESongPart::Build
                     ? !bNews || KickIn < .6f || BassIn < .6f
                     : bNews && KickIn < .3f && BassIn < .3f &&
                           !bEdge) // a break: the DJ's own light, a beam or two that hold still, a slow single hit
                                   // now and then
        {
            Stage = Break;
            KeyLight = .5f;
            const float Late = FMath::SmoothStep(.12f, .5f, M.Tension), E8 = FMath::Fmod(Beat, 16.f),
                        Hit8 = KickIn < .5f ? (E8 < 8     ? FMath::Exp(-FMath::Max(0.f, E8 - 1) * 1.6f)
                                               : E8 >= 10 ? .6f * FMath::Exp(-FMath::Max(0.f, E8 - 11) * 1.6f)
                                                          : 0.f)
                                            : 0.f;
            Single = Go > 34 ? Hit8 * (bBusy && Play.Busy < .35f ? .35f : 1.f) : 0.f;
            Goal = FMath::Max(.042f + .02f * Late * Four, FMath::Lerp(.26f, .12f, Late) * Single) +
                   .06f * KickIn * Punch;
            Goal = Goal * Low0 + .17f * Note * Thin;
            Hold = .05f + .07f * Line + .02f * Eight;
            Fr = .1f;
            Open = .13f + .12f * Late;
            Breath = FMath::Lerp(.14f + .16f * Eight, .08f + .34f * Four, Late);
            Ceil = FLinearColor(Beat, .05f + .05f * Late * Four, Wires, 0);
            Bars.G = .02f;
            Swing = 1.2f;
        }
        else
        {
            Stage = Groove;
            const float Full = BassIn;
            const uint32 H = Mix(
                Seed, 300 + LookWas); // the first bassline opens the picture up, every 32 beats it gets a little
                                      // richer, and after a drop it never goes back to how the song began
            Rich = FMath::Clamp(Full * (.30f + (Past ? .38f : 0.f) + .12f * FMath::Min(Block, 4) + .5f * (E - .5f)),
                                0.f, 1.f);
            Open = FMath::Lerp(.13f + .07f * FMath::Min(Block, 2) + .12f * E, .42f + .5f * Rich, Full);
            if (M.Part == ESongPart::Outro)
                Open *= 1 - .6f * M.PartProgress;
            Goal = FMath::Lerp(.045f + .025f * Four, .070f + .045f * Two + .03f * Rich, Full) +
                   Punch * FMath::Lerp(.06f, .15f + .10f * Rich, Full);
            Goal = FMath::Lerp(Goal * FMath::Lerp(Low0, 1.f, Full),
                               .065f + .02f * Rich + Note * Thin * (.32f + .14f * Rich) + .03f * Punch, Line);
            Hold = FMath::Lerp(.045f, .13f + .06f * Rich, Full) + .03f * Eight;
            if (Go < 64 && Big > .3f && Reach < 32)
                Goal *= .8f;
            KeyLight = .5f;
            Fr = .14f + .12f * Rich;
            Swing = 3.2f;
            static const uint8 Quiet[] = {Rest, Straight, Rest, Wide},
                               Some[] = {Cross, Rest, Wide, Lean, Straight, Star, Cross, Flat};
            Pose = Full < .5f ? Quiet[H & 3] : Some[H & 7];
            if (Rich > .45f && SinceLook >= 16)
                Pose = Some[(H >> 3) & 7];
            Style = Full < .5f ? 1 : (H >> 6) % 3;
            Turn = H & 512 ? 1.f : -1.f;
            Sweep = 3 + 3 * Rich;
            if (BassIn > .5f && BassWas <= .5f)
                SinceBass = bLine && Play.Bass.Since < 2 ? Play.Bass.Since : 0.f;
            else
                SinceBass += Ran;
            if (SinceBass < 6)
            {
                const float In0 =
                    Calm ? FMath::Exp(-FMath::Max(0.f, SinceBass - .6f) * .55f) : FMath::Exp(-SinceBass * 1.7f);
                Goal = FMath::Max(Goal + .42f * In0 * (1 - .6f * Line), .72f * Line * In0);
                Hold += .40f * In0;
                Wh = .22f * FMath::Exp(-SinceBass * 3.f);
                Fr = FMath::Max(Fr, .5f * FMath::Exp(-SinceBass));
            } // calm: it stays open into the next note, else the last kick, the entry and that note are three
              // flashes within a second.      // the bassline comes in: a flood that fades over a beat and a half,
              // like the warm-up drops
            if (Full > .5f && LookWas % 2 && SinceLook < 3 && E > .5f && !Calm)
                Wh = FMath::Max(Wh, .45f * FMath::Exp(-SinceLook * 2.6f)); // white is rare: once every 64 beats
            Ceil = FLinearColor(Beat, FMath::Lerp(.14f + .10f * Four, .26f + .16f * Two + .25f * Punch, Full),
                                Full < .5f          ? Lava
                                : (H >> 9) % 5 == 0 ? Wires
                                : (H >> 9) % 5 == 1 ? Plain
                                                    : Lava,
                                0);
            if (Line > .5f)
            {
                Ceil.G = FMath::Lerp(.12f + .72f * Note * (.5f + .5f * Thin), .42f, Red);
                Ceil.B = Red > .5f || (H >> 9) % 3 == 0 ? Checker : (H >> 9) % 3 == 1 ? Plain : Lava;
                if (Ceil.B == Checker)
                    Ceil.R = Nth + .5f;
            }
            Bars = FLinearColor(FMath::Frac(Beat / (Rich > .6f ? 2 : 4)), .05f + .30f * Rich,
                                Rich > .5f ? Run : Dots, 0);
            Bars.G += .30f * Line * Punch;
        }
        BassWas = BassIn;
        // up at once, down softly. When it has to be hard, down at once too
        const auto Go2 = [&](float& X, float To) {
            X += (To - X) * (To > X || bSnap ? 1.f : FMath::Min(1.f, Dt * 14));
        };
        Go2(Edge, Goal);
        if (Red > .01f && Hold >= 0)
        {
            const float To = FMath::Lerp(Goal, Hold, Red);
            Room = bJump || Stage == Drop ? To : Room + (To - Room) * FMath::Min(1.f, Dt * 4);
        }
        else
            Go2(Room, Goal);
        White = Wh > White || bSnap ? Wh : FMath::Max(Wh, White - Dt * 6);
        Ceil.A = White * (Flash.bHard ? .45f : 1.f);
        Bars.A = FMath::Max(White, Stage == Groove || Stage == Drop ? .45f * Clap : 0.f);
        const bool bSides = Stage == Drop;
        for (int32 I = 0; I < 2; ++I)
        {
            const float T = bSides && Since > 1.4f ? Front[I] : 1.f;
            Front[I] = Edge * Fr * T;
            Low[I] = Edge * Lo * (bSides && Since > 1.4f ? 1.25f - T : 1.f);
        }
        Back = Edge; // Front lights faces, so it stays low outside a drop. Back is the rim of light round heads and
                     // hands
    }

    float FlashNow() const { return Flash.Env; } // the flash that is on now, 1 at its brightest

    float FlashEvery() const
    {
        return Stage == Build || Flash.bHard ? Flash.P : 0;
    } // beats from one flash to the next, 0 when nothing flashes

    bool Hard() const { return Flash.bHard; } // on and off like a strobe, not a pulse that fades

    /** What one lamp does. Call Step first. */
    FLampNow Lamp(int32 I) const
    {
        const FLampSpot& L = Spots[I];
        FLampNow O;
        O.Color = Glow;
        O.To = L.Aim;
        O.bSnap = bSnap;
        O.Speed = 20;
        const FLinearColor Ice(.86f, .94f, 1.f);
        const bool bOn = L.Rank < Open;
        const int32 N = L.Num + (L.Side > 0 ? 0 : L.Of / 2);
        switch (L.Kind)
        {
        case Key:
            O.Level = KeyLight;
            O.Color = FLinearColor(1.f, .80f, .60f);
            O.bSnap = false;
            return O;
        case Laser:
            O.Level = LaserLight;
            O.Color = Tone;
            return O;
        case Wash:
            O.Color = Rim;
            O.Level = L.Set == Rear ? Front[L.Side > 0] : L.Set == Far ? Back : Low[L.Side > 0];
            return O;
        case Strobe:
            O.Color = FLinearColor(1.f, .95f, .9f);
            O.Level = FMath::Max(White, L.At.X > 1300 && (Stage == Groove || Stage == Drop) ? .12f * Clap : 0.f);
            if (Flash.bHard)
            {
                const bool bRow = L.At.X > 1300;
                if (Stage == Build)
                    O.Level = (bRow ? Flash.K % FMath::Max(1, L.Of) == L.Num || Go < 4 : (Flash.K + L.Num) % 3 != 1)
                                  ? Flash.Env * FMath::Max(White, .35f)
                                  : 0.f;
                else if ((Flash.K + L.Set + L.Num) & 1)
                    O.Level *= .35f;
            }
            return O; // they answer each other instead of all going at once
        case Down:
            O.Speed = 20;
            O.Color = (L.Num + LookWas) & 1 ? Main : Glow;
            O.Zoom = Stage == Build ? .6f : 1.f;
            if (bPluck && Stage != Idle && Stage != Black &&
                !(Stage == Drop && Since < 1.4f)) // a pluck or stab has the columns to itself: the first note of
                                                  // the pattern outside left, the last one outside right
            {
                const int32 Of = FMath::Clamp(Play.Pluck.Steps, 1, 4);
                O.Color = Spark;
                O.Zoom = 1.1f;
                O.Level = L.Set == Rear ? 0.f
                                        : (Stage == Drop ? 1.f : .85f) * Loud *
                                              FBoothPulse::Turn(Play.Pluck, Calm,
                                                                FMath::Min(Of - 1, int32(L.Across * Of)), Of);
                return O;
            }
            switch (Stage)
            {
            case Groove:
                O.Level = Rich > .35f && (L.Num / 2 + LookWas) % 3 == 0 ? (.16f + .5f * Punch) * (1 - .35f * Line)
                          : Rich > .7f                                  ? .30f * Punch
                                                                        : 0.f;
                break;
            case Break:
                O.Level = L.Num < 2 ? .5f * Breath + .3f * Single : 0.f;
                break;
            case Build:
                O.Color = FMath::Lerp(Glow, Ice, .35f + .5f * Climb);
                O.Level = Flash.bHard                    ? ((Flash.K + L.Num) % 3 == 0 ? .8f * Flash.Env : 0.f)
                          : L.Num < 2 + int32(Climb * 9) ? (.05f + .75f * Climb + .12f) * Flash.Env
                                                         : 0.f;
                break;
            case Drop:
                O.Level = Flash.bHard
                              ? ((Flash.K + L.Num) & 1 ? .8f * Flash.Env : 0.f)
                              : ((Whole + L.Num / 2) & 1 ? 1.f : .3f) * Heat * (.2f + .8f * FMath::Exp(-Hit * 3));
                break;
            default:
                break;
            }
            return O;
        default:
            break;
        }
        // ---- moving heads
        O.Speed = Swing;
        const float T = Beat * PI / 4;
        switch (Stage)
        {
        case Idle:
            O.Level = L.Rank < .3f ? .22f + .08f * FMath::Sin(Idling + L.Num) : 0;
            O.Pan = 5 * FMath::Sin(Idling * .3f + L.Num);
            break;
        case Groove: {
            const int32 G = (L.Num / 2 + Whole / 2) & 1;
            const float Mine = Line > 0 ? Own(L) : 0.f;
            float Lv = Style == 0   ? (G ? .78f : .10f)
                       : Style == 1 ? .30f + .22f * FMath::Cos(Beat * PI / (BassIn > .5f ? 1 : 2))
                       : (Whole / 2 + L.Num / 2) % FMath::Max(2, L.Of / 2) < 2
                           ? .85f
                           : .14f; // neighbours take turns, or all swell together, or it goes round the room
            O.Level = bOn ? Lv * (.55f + .55f * Punch) * (.55f + .6f * Rich) *
                                (bSeen && Line <= 0 ? FMath::Lerp(.6f, 1.f, FMath::SmoothStep(.08f, .4f, Play.Busy))
                                                    : 1.f)
                          : 0.f;
            if (Line > 0)
                O.Level = FMath::Lerp(O.Level,
                                      bOn || L.Set == Arc
                                          ? FMath::Max3(.06f + .05f * Rich + .06f * Note,
                                                        (.80f + .16f * Rich) * Mine, FMath::Exp(-SinceBass * 1.6f))
                                          : 0.f,
                                      Line);
            O.To = Point(L, Pose, Turn);
            O.Pan = Sweep * (1 - .6f * Line) * FMath::Sin(T / 4 + L.Num * .5f) * L.Side;
            O.Tilt = Sweep * (1 - .6f * Line) * .7f * FMath::Sin(T / 4 + L.At.Y * .004f);
            O.Color = Rich > .5f && Line < .5f && L.Num % 4 == (LookWas & 3) ? Main : Glow;
            if (Line > .5f)
            {
                O.Color = FMath::Lerp(Main, Glow, FMath::Min(1.f, 2 * Mine + FMath::Exp(-SinceBass)));
                O.Zoom = 1 + .4f * FMath::Exp(-SinceBass * 1.2f);
            }
            break;
        }
        case Break:
            O.Level = bOn ? Breath + .3f * Single : L.Rank < .3f ? .35f * Single : 0.f;
            if (Line > 0 && (bOn || L.Set == Arc))
                O.Level = FMath::Lerp(O.Level, FMath::Max(.04f, .66f * Own(L)), Line);
            O.Zoom = .7f;
            O.Pan = 3 * FMath::Sin(T / 8) * L.Side;
            break;
        case Build:
            O.Color = FMath::Lerp(Glow, Ice, FMath::Min(1.f, Climb * 1.1f));
            O.Speed = 12;
            if (Flash.bHard)
            {
                const int32 K = Fine.K, Sets = FMath::CeilToInt(Bps1 / FMath::Max(.02f, Fine.P) / 4.9f);
                if (Sets > 1)
                    O.Level = (K + L.Num / 2) % FMath::Min(4, Sets) == 0 ? .55f + .45f * Up : 0.f;
                else
                    O.Level = K % 5 == 4 || ((K & 1 ? L.Num / 2 : L.Num) + K / 2) % 2 == 0 ? Flash.Env : 0.f;
                O.To = Point(L, K / 4 % 3 == 0 ? Star : K / 4 % 3 == 1 ? Flat : Cross, 1);
                O.Zoom = .8f;
                O.Speed = 9;
                if (K % 3 == 1 && Red < .5f)
                    O.Color = Main;
                break;
            }
            O.Zoom = .5f;
            if (Calm && Play.Roll.On())
            {
                const float V = FBoothPulse::Turn(Play.Roll, true, L.Set == Ladder ? L.Num % 4 : L.Num / 2 % 4, 4,
                                                  FMath::Clamp(1.7f * Fine.P, .35f, 1.5f));
                O.Level = (.02f + .06f * Up) + (.36f + .34f * Up) * V;
                O.To = Point(L, Straight, 1);
                O.Zoom = .7f;
                break;
            } // calm: every hit one group further, up the ladders and in from the outer pairs, brighter and
              // brighter
            if (Flash.P <= 0)
            {
                O.Level = bOn ? .14f + .14f * Climb : 0.f;
                const FVector A = Point(L, Straight, 1);
                O.To = A + (Point(L, Flat, 1) - A) * Climb;
                O.Speed = Swing;
                break;
            } // only a voice: a few beams that hold and lift slowly
            O.Level =
                bOn ? (.05f + .45f * Climb) * (.25f + .75f * Flash.Env) + .5f * Flash.Env * (.4f + .6f * Climb)
                    : 0.f;
            {
                const FVector A = Point(L, Straight, 1),
                              B = L.Set == Arc ? FVector(L.At.X - 450, -L.At.Y * .9, 330) : Point(L, Flat, 1);
                O.To = A + (B - A) * FMath::Clamp(Climbed * 1.15f, 0.f, 1.f);
            }
            break; // one step up with every pulse
        case Drop: {
            const FLinearColor Rest2 = L.Num / 2 & 1 ? Main : Glow, Clean(1.f, .97f, .93f);
            O.To = Point(L, Pose, Turn);
            O.Speed = Swing;
            O.Zoom = 1.15f;
            if (Since < 1.4f && !Flash.bHard)
            {
                O.Level = FMath::Max(Room, White);
                O.Color = FMath::Lerp(Glow, Ice, White);
                O.Zoom = 1.4f;
                break;
            }
            if (Flash.bHard)
            {
                const bool bHit = (Flash.K + N) & 1 && Flash.Env > 0;
                O.Level = bHit ? .95f * Flash.Env : .20f * Line;
                O.Color = Line > .5f ? (bHit ? Clean : Rest2) : Flash.K % 4 < 2 ? Ice : Glow;
                break;
            } // the beams answer the strobe
            const float Env = FMath::Exp(-Hit * 1.6f), Mine = Line > 0 ? Own(L) : 0.f;
            const int32 R = FMath::Max(2, L.Of), Pos = (Whole * 2 + (In > .5f)) % R, D0 = FMath::Abs(N % R - Pos),
                        D = FMath::Min(D0, R - D0);
            O.Level = Style == 0 ? ((L.Num + (bQuick ? FMath::FloorToInt(Beat * 2) : Whole)) & 1 ? .35f + .65f * Env
                                                                                                 : .22f)
                      : Style == 1 ? .30f + .70f * Env
                      : Style == 2 ? (D == 0   ? 1.f
                                      : D == 1 ? .5f
                                               : .10f)
                                   : .55f + .45f * Env;
            if (Line > 0)
                O.Level = FMath::Lerp(O.Level, FMath::Max(.16f + .16f * High + .08f * Note, 1.05f * Mine), Line);
            else
                O.Level = FMath::Max(O.Level, .34f * High);
            O.Level *= Since > 64 && L.Rank > .55f + .5f * Heat ? 0.f : .45f + .55f * Heat;
            const int32 C = (L.Num / 2 + Whole / (Heat > .8f ? 1 : 2)) % 3;
            O.Color = Line > .5f    ? FMath::Lerp(Rest2, Clean, FMath::Min(1.f, 2 * Mine))
                      : C == 0      ? Glow
                      : C == 1      ? Main
                      : Heat > .75f ? Ice
                                    : Glow;
            const float Sweep1 = Sweep * (1 - .8f * Line);
            O.Pan = Sweep1 * FMath::Sin(T * 2 + L.Num * .8f) * L.Side;
            O.Tilt = Sweep1 * .8f * FMath::Sin(T + L.Num * .5f);
            break; // lamps that carry a line stand still between two poses, else the eye follows the movement and
                   // not the notes. At rest every second pair has the second colour and the others that of the air,
                   // their note is bright and white
        }
        default:
            break;
        }
        if (O.Level < .02f)
            O.Speed = 20; // heads move while they are dark, so you see them arrive and not travel
        return O;
    }

private:
    /** How bright the note is that belongs to this lamp. The lamps take the notes of the bassline in turn, so a
     * line that repeats draws the same picture every time: walking across the room, or from the outer pairs to the
     * inner ones. Every 32 beats it may change over. */
    float Own(const FLampSpot& L) const
    {
        const bool bAcross = (LookWas + int32(Seed >> 7)) & 1;
        const int32 Pairs = L.Set == Rear || L.Set == Far ? FMath::Min(L.Num, L.Of - 1 - L.Num)
                            : L.Set == Ladder             ? L.Num % 4
                                                          : L.Num / 2;
        return Ear * FBoothPulse::Turn(Play.Bass, Calm,
                                       bAcross ? FMath::Min(Takes - 1, int32(L.Across * Takes)) : Pairs % Takes,
                                       Takes);
    }

    struct FFlash
    {
        int32 K = 0;
        float E = 0, P = 1, Env = 0;
        bool bHard = false;

        void Set(float To, float Every, float End)
        {
            const float Left = FMath::Max(0.f, To - End);
            P = Every;
            K = FMath::CeilToInt(Left / P - .0005f);
            E = FMath::Max(0.f, K * P - Left);
        }

        void Up(float Gone, float Every)
        {
            P = Every;
            K = FMath::FloorToInt(Gone / P + .0005f);
            E = FMath::Max(0.f, Gone - K * P);
        }

        void Take(const FSongLane& L, const FSongHit& H)
        {
            P = FMath::Clamp(H.Ago + H.Next, .02f, 1.f);
            E = H.Ago;
            K = L.Past[0].Step;
            for (const FSongNote& N : L.Past)
                if (FMath::Abs(N.Ago - H.Ago) < .01f)
                {
                    K = N.Step;
                    break;
                }
        }
    }; // Set counts down to a moment, Up counts on from one, Take follows the notes of a lane. E: beats since this
       // flash began

    FSongPattern Play;
    float Line = 0, Note = 0, Ear = 0, Loud = 1, Clap = 0, Up = 0, Edge = 0, Red = 0, High = 0, Bps1 = 2;
    int32 Nth = 0, Takes = 1;
    bool bPluck =
        false; // Line: how much the bassline leads, 0 to 1. Note: the note that is on now, for big light. Edge: how
               // bright the washes are. Red: 1 in a red room. Up: how far a build has climbed in its last beats
    FFlash Flash, Fine;
    uint32 Seed = 0;
    bool Calm = false, bSeen = false, bQuick = false, bOwn = false, bDropWas = false;
    int32 Whole = 0, PartWas = -1, LookFrom = 0, LookWas = -1, Style = 0;
    uint8 Pose = 0;
    float Beat = 0, In = 0, Hit = 0, Since = 1000, KickIn = 0, BassIn = 0, BassWas = 0, SinceLook = 0,
          SinceBass = 1000, SecondsWas = 0, GoWas = 1000, ToWas = 1000, Held = 0, Away = 0, OwnSize = .7f,
          Kicks = 0, Rate = 3.5f, Idling = 0, Open = .3f, Rich = 0, Climb = 0, Climbed = 0, Breath = 0, Single = 0,
          Turn = 1, Sweep = 0, Swing = 4, Taken = 1000;

    int32 PairAfter(
        int32 Drops) const // the colours after that many drops. Red most of the time, like the real nights
    {
        static const uint8 Bag[] = {0, 0, 1, 0, 2, 1, 3, 0, 4, 5, 0, 1, 2, 3, 4, 6};
        int32 K = Bag[Mix(Seed, 11) & 15];
        for (int32 D = 1; D <= FMath::Min(Drops, 12); ++D)
            if (Mix(Seed, 40 + D) % 100 < 60)
            {
                int32 N = Bag[Mix(Seed, 70 + D) & 15];
                if (N == K)
                    N = K == 0 ? 1 : K == 1 ? 3 : 0;
                K = N;
            }
        return K;
    }

    int32 SceneOf(int32 K, int32 Which) const // which way to play a drop goes with the colours it is in
    {
        static const uint8 Of[7][3] = {{0, 4, 1}, {5, 0, 4}, {4, 1, 5}, {2, 5, 4}, {3, 5, 3}, {4, 2, 5}, {3, 4, 5}};
        return Of[FMath::Clamp(K, 0, 6)][(Mix(Seed, 5) % 3 + Which) % 3];
    }

    FVector Point(const FLampSpot& L, int32 To, float Way) const // where a pose sends this lamp
    {
        constexpr double Floor = -48;
        const double X = L.At.X, Y = L.At.Y, Z = L.At.Z,
                     Mid = L.Of > 1 ? double(L.Num / 2) / FMath::Max(1, (L.Of - 1) / 2) * 2 - 1 : 0;
        switch (L.Set)
        {
        case Rear:
            switch (To)
            {
            case Cross:
                return FVector(520, -Y * 1.1, 0);
            case Straight:
                return FVector(900, Y * 1.15, 40);
            case Wide:
                return FVector(520, Y * 2.4, 90);
            case Star:
                return FVector(470, 0, 90);
            case Lean:
                return FVector(520, Y + 480 * Way, 0);
            case Flat:
                return FVector(1400, Y * .7, 330);
            case Booth:
                return FVector(260, Y * .45, Floor);
            default:
                return L.Aim;
            }
        case Ladder:
            switch (To)
            {
            case Cross:
                return FVector(X + 260 * Mid, 0, Z + 40);
            case Straight:
                return FVector(X, -Y, Z);
            case Wide:
                return FVector(X + 420 * Mid, -Y * .4, 330);
            case Star:
                return FVector(430, 0, 190);
            case Lean:
                return FVector(X + 380 * Way, -Y, Z);
            case Flat:
                return FVector(X - 200, -Y, 380);
            case Booth:
                return FVector(60, Y * .3, 220);
            default:
                return L.Aim;
            }
        case Far:
            switch (To)
            {
            case Cross:
                return FVector(420, -Y, 60);
            case Straight:
                return FVector(X - 160, Y, Floor);
            case Wide:
                return FVector(300, Y * 2.2, 140);
            case Star:
                return FVector(430, 0, 120);
            case Lean:
                return FVector(560, Y + 420 * Way, 0);
            case Flat:
                return FVector(100, -Y * .6, 380);
            case Booth:
                return FVector(0, Y * .35, 230);
            default:
                return L.Aim;
            }
        default:
            switch (To)
            {
            case Cross:
                return FVector(X - 220, -Y * .8, Floor);
            case Straight:
                return FVector(X + 1, Y, Floor);
            case Wide:
                return FVector(X + 120, FMath::Clamp(Y * 2.1, -1000.0, 1000.0), Floor);
            case Star:
                return FVector(410, 0, 100);
            case Lean:
                return FVector(X - 80, Y + 400 * Way, Floor);
            case Flat:
                return FVector(X - 520, -Y * 1.2, 330);
            case Booth:
                return FVector(30, Y * .4, 185);
            default:
                return L.Aim;
            }
        }
    }
};
