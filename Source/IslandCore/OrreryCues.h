// The rig is three lamps over the floor (R, L, M in blender/orrery/map.json). Each is a large and a small planted
// ring on one axis with a glowing lower edge, and the small one slides through the large one. Over the DJ hang two
// round trusses with moving heads, one inside the other, that tilt or hang flat. Three parts. FOrreryHoist: one
// motor, always the smoothest way to a standstill at the right moment. FOrreryRig: which height every ring has in
// which part of a song. FOrreryCues: how bright the rings, the beams and the room are. Rules. The rig is in place
// on beat 0 whenever the song knows its drop. Nothing jumps, also not after a skip in the song. Not more than 5
// flashes a second, and those only in white: whatever wears the room's colour, mostly red, rises and falls at most
// once in 4 beats. Calm lights: no fast flashes, at most one soft change every two beats, and one single fast rise
// on the drop itself. The rig moves the same in both.
#pragma once
#ifndef BOOTH_BENCH
#include "BoothLights.h"
#endif
#include "BoothPulse.h"

/** What both halves want to know about this moment. To, Since: beats, 1000 if there is no drop. Clock: seconds.
 * Punch: the kick, 0 to 1. */
struct FOrreryAsk
{
    FBoothLights::EStage Stage = FBoothLights::Idle;
    float Beat = 0, To = 1000, Since = 1000, Size = .65f, Bps = 2.1f, Clock = 0, Punch = 0;
    int32 Look = 0, Drop = 0;
    bool bCalm = false;
    FSongPattern Play;
    float Bass = 1;
}; // Play: the notes the song reading found, each lane may be off. Bass: how much of the lows the mixer lets
   // through

/** One motor. Heights in cm from where the level script hung the piece, up is plus. Every picture it plans the rest
 * of the way again from where it is and how fast it goes, so a new goal, another tempo or a jump in the song only
 * bends the way. */
struct FOrreryHoist
{
    float Z = 0, V = 0, A = 0, Goal = 0, W = 0, Left = 0, Fast = 30, Soft = 15, Lo = -1000,
          Hi = 1000; // where, cm a second, cm a second squared. Goal in Left seconds, W: how fast it still goes
                     // there. Fast, Soft: the most speed and the most push. Lo, Hi: how far it may go

    void On(float G, float T, float S, float& Zs, float& Vs,
            float& As) const // S 0 to 1: how far along a way of T seconds to G
    {
        const float D = G - Z, Vt = V * T, Wt = W * T, Att = A * T * T, C3 = 10 * D - 6 * Vt - 4 * Wt - 1.5f * Att,
                    C4 = -15 * D + 8 * Vt + 7 * Wt + 1.5f * Att, C5 = 6 * D - 3 * (Vt + Wt) - .5f * Att;
        Zs = Z + S * (Vt + S * (.5f * Att + S * (C3 + S * (C4 + S * C5))));
        Vs = (Vt + S * (Att + S * (3 * C3 + S * (4 * C4 + S * 5 * C5)))) / T;
        As = (Att + S * (6 * C3 + S * (12 * C4 + S * 20 * C5))) / (T * T);
    }

    /** How far a way goes over what this motor may do: 1 or less is fine. Leaving the space between Lo and Hi
     * counts too. */
    float Strain(float G, float T) const
    {
        const float Mv = FMath::Max(Fast * 1.01f, FMath::Abs(V)), Ma = FMath::Max(Soft * 1.01f, FMath::Abs(A));
        float Zs, Vs, As, Most = 0;
        for (int32 K = 1; K < 20; ++K)
        {
            On(G, T, K / 20.f, Zs, Vs, As);
            Most = FMath::Max3(Most, FMath::Abs(Vs) / Mv, FMath::Abs(As) / Ma);
            const float Out = FMath::Max(Lo - Zs, Zs - Hi);
            if (Out > .005f * Fast)
                Most = FMath::Max(Most, 1 + 10 * Out / Fast);
        }
        return Most;
    }

    /** Seconds it needs from a standstill. */
    float Need(float G) const
    {
        const float D = FMath::Abs(G - Z);
        return FMath::Max(1.875f * D / Fast, FMath::Sqrt(5.78f * D / Soft));
    }

    /** The shortest time it can do from how it moves now. If nothing is soft enough (a skip in the song at full
     * speed, close to the end of its way) the softest there is. */
    float Soonest(float G) const
    {
        float T = FMath::Max3(Need(G), 1.5f * FMath::Abs(V) / Soft, .3f), Best = T, Least = 1e9f;
        for (int32 K = 0; K < 40; ++K, T *= 1.06f)
        {
            const float X = Strain(G, T);
            if (X <= 1)
                return T;
            if (X < Least)
            {
                Least = X;
                Best = T;
            }
        }
        return Best;
    }

    /** Be at G in In seconds. If that can't be done softly it comes as soon as it can. If it is moving already it
     * may come earlier: with time to spare it would swing far out of its way first. */
    void To(float G, float In, float Through = 0) // Through: don't stop there, pass it at this speed
    {
        const bool bNew = FMath::Abs(G - Goal) >= .001f || (Left <= 0 && Through != 0 && In > 2 && In < 4.5f);
        const float Due = In;
        if (bNew)
            W = In > 1.5f ? Through : 0.f;
        else if (Left > 1.5f && W != 0)
            W = Through;
        if (!bNew)
        {
            if (Left < .25f || In > Left + .25f)
                return; // as good as there, or more time than it needs
            if (In >= Left || Strain(G, In) <= 1.1f)
            {
                Left = In;
                return;
            } // the clock of the song, a hair off ours
            if (In < Left - .25f)
                Left = FMath::Min(Left, Soonest(G));
            return; // late: hurry as far as it can
        }
        Goal = G;
        const float Quick = Soonest(G), D = G - Z;
        if (FMath::Abs(V) * In * .2f + FMath::Abs(A) * In * In * .0173f > .03f * Fast)
            In = FMath::Min(In, FMath::Max(1.3f * Quick, V * D > 0 ? 2.4f * D / V : 0.f));
        Left = In > Quick && Strain(G, In) <= 1 ? In : Quick;
        if (W != 0 && Left < Due - .3f)
        {
            W = 0;
            Left = FMath::Max(Left, FMath::Min(Due, Soonest(G)));
        } // too early to go through: wait there, and take a short run-up at the end
    }

    void Step(float Dt)
    {
        if (Left <= Dt)
        {
            Z = Goal + W * (Left > 0 ? Dt - Left : 0.f);
            V = W;
            A = Left = 0;
            if (W != 0)
            {
                Left = FMath::Max(1.f, 2 * FMath::Abs(W) / Soft);
                Goal = Z + W * Left * .5f;
                W = 0;
            }
            return;
        } // passed its mark and nobody says where to go next: roll out softly
        float Z1, V1, A1;
        On(Goal, Left, Dt / Left, Z1, V1, A1);
        Z = Z1;
        V = V1;
        A = A1;
        Left -= Dt;
    }
};

struct FOrreryRig
{
    enum
    {
        Rings = 6,
        Banks = 8
    }; // 0 to 5: R large, R small, L large, L small, M large, M small, in cm. 6 and 7: the outer and the inner
       // truss over the DJ, in degrees of tilt, plus is the crowd's side up

    enum EPose
    {
        Rest,
        Break,
        Burst,
        Play,
        Poses
    }; // a groove. The end of a break. Beat 0 of a drop: every small ring is level with its large one, one disc,
       // and goes through it. The highest point, about beat 24

    enum EOrder
    {
        Together,
        FromMiddle,
        FromBooth,
        LeftToRight,
        Mixed
    }; // who starts first

    struct FPiece
    {
        float U = 0, V = 0;
        int32 Bank = 0;
        float High[Poses] = {}, Down = 1000, Up = 1000, Rank = 0, Far = 0, Unit = 1;
        FOrreryHoist H;
        float Next = 0, Wait = -1, Take = 0, Share = 1;
        int32 Pose = -1;
        float Wave = 0, WaveV = 0, WaveTo = 0, Off = 0, Speed = 0, Stir = 0, Lit = 0;
    }; // U, V: where in the room, -1 to 1, right and away from the booth. High: the four poses. Off: where it is
       // now, cm from home, trusses degrees. Stir: 0 to 1, how much its plants are stirred. Lit: its glow

    int32 Order = FromBooth;
    float Fast = 30, Soft = 15; // the most, cm a second and cm a second squared
    float Degree = .25f; // for the trusses: this many degrees where a ring goes 1 cm
    float ClimbBeats[Banks] = {16, 32, 16, 32, 16,
                               32, 32, 32}; // so long before the drop each of them sets off. Too short for the way:
                                            // it leaves earlier by itself
    float DownBeats = 48, DownSpread = 4; // into the break. A short break: only as deep as there is time for
    float PlayBeats = 24, LateBeats = 28, RestBeats = 20, TiltBeats = 20, RestTilt = 28,
          Spread = 4; // up to the highest point. When the rings go home and how long they take, the same for the
                      // trusses: they lie down while the red beams cross
    float SmallDrop = .5f; // a small drop (size under .55) only goes this far above
    float WaveHigh = 15, WaveBeats = 64; // a groove breathes: cm each way, beats for one
    float WaveAlong = .7f, WaveSmall = .5f; // how many waves fit between near and far, and how much later the small
                                            // ring is than its large one: .5 is the other way round
    // ================
    TArray<FPiece> Pieces;
    int32 Force = -1;
    bool bHeld = false; // Force: a pose to hold, for photographs. bHeld: the DJ keeps the bass out, nobody knows
                        // when the drop comes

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

    void Add(float U, float V, int32 Bank, float Down, float Up, const float* High)
    {
        FPiece P;
        P.U = FMath::Clamp(U, -1.f, 1.f);
        P.V = FMath::Clamp(V, -1.f, 1.f);
        P.Bank = FMath::Clamp(Bank, 0, Banks - 1);
        P.Down = FMath::Max(0.f, Down);
        P.Up = FMath::Max(0.f, Up);
        for (int32 K = 0; K < Poses; ++K)
            P.High[K] = FMath::Clamp(High[K], -P.Down, P.Up);
        Pieces.Add(P);
    }

    void Sort() // once, when all pieces are in and the numbers above are set
    {
        for (int32 I = 0; I < Pieces.Num(); ++I)
        {
            FPiece& P = Pieces[I];
            P.Far = FMath::Min(1.f, FMath::Sqrt(P.U * P.U + P.V * P.V) / 1.2f);
            P.Rank = P.Bank >= Rings        ? 0.f
                     : Order == FromMiddle  ? P.Far
                     : Order == FromBooth   ? .5f + .5f * P.V
                     : Order == LeftToRight ? .5f + .5f * P.U
                     : Order == Mixed       ? Rnd(FMath::FloorToInt(P.U * 50), FMath::FloorToInt(P.V * 50) + 100)
                                            : 0.f;
            P.Unit = P.Bank < Rings ? 1.f : Degree;
            P.H.Fast = Fast * P.Unit;
            P.H.Soft = Soft * P.Unit;
            P.H.Lo = -P.Down;
            P.H.Hi = P.Up;
        }
        bFresh = true;
    }

    /** Where a piece belongs in a pose. How: 1 all the way, 0 stays in the groove's place. */
    float High(int32 Pose, const FPiece& P, float How) const
    {
        return FMath::Lerp(P.High[Rest], P.High[Pose], How);
    }

    void Step(const FOrreryAsk& In, float Dt)
    {
        using L = FBoothLights;
        if (Dt <= 0)
            return;
        const float Ran = In.Beat - Q.Beat, ToWas = Q.To;
        const bool bWasBuild = Q.Stage == L::Build || Q.Stage == L::Black;
        Q = In;
        Dt = FMath::Min(Dt, .25f);
        const float Bps = FMath::Max(.5f, Q.Bps);
        const bool bIdle = Q.Stage == L::Idle, bDrop = Q.Stage == L::Drop,
                   bBuild = Q.Stage == L::Build || Q.Stage == L::Black, bComing = !bIdle && Q.To < 100 && Force < 0;
        bHeld = bBuild && (bHeld || (bWasBuild && Ran > 0 && Ran < 1 && Q.To > ToWas + 1));
        const bool bSkip = !bHeld && (FMath::Abs(Ran) > 6 ||
                                      Q.To > ToWas + 6); // held: the countdown went up although the song ran on, so
                                                         // the DJ holds the bass back. Stay up there and wait
        const float Secs = Q.To / Bps;
        const int32 All = Force >= 0                      ? FMath::Min(Force, int32(Play))
                          : bDrop && Q.Since < LateBeats  ? Play
                          : Q.Stage == L::Break || bBuild ? Break
                                                          : Rest;
        bool bAny = false;
        for (FPiece& P : Pieces)
        {
            const int32 Want =
                P.Bank >= Rings && All == Play && Force < 0 && Q.Since >= TiltBeats ? int32(Rest) : All;
            // ---- the countdown: leave in time to be level on beat 0, and once on the way stay on it. It doesn't
            // stop there: it goes through as fast as the way up afterwards begins
            const float Full = Q.Size < .55f && P.Bank < Rings ? SmallDrop : 1.f, Top = P.High[Burst],
                        Lead = ClimbBeats[P.Bank],
                        On = bHeld ? 0.f
                                   : FMath::Clamp(1.5f * Bps / PlayBeats * (High(Play, P, Full) - Top),
                                                  -.6f * P.H.Fast, .6f * P.H.Fast);
            if (bComing && !bFresh &&
                (bHeld || (P.Pose == Burst && bBuild && !bSkip) ||
                 Secs <= FMath::Max(Lead / Bps, 1.08f * (FMath::Abs(P.H.V) > .05f * P.H.Fast ? P.H.Soonest(Top)
                                                                                             : P.H.Need(Top)))))
            {
                P.Pose = Burst;
                P.Wait = -1;
                P.H.To(Top, Secs, On);
                bAny = true;
                continue;
            }
            // ---- everything else
            const float Spare = bComing ? Q.To - Lead : 1000.f;
            if (!bFresh && (Want == P.Pose || (Want != Burst && Spare < 4 && !bDrop)))
                continue; // no time left to go anywhere else before the climb: stay
            const float Part = Want == Break  ? FMath::Clamp(Spare / DownBeats, 0.f, 1.f)
                               : Want == Play ? Full
                                              : 1.f,
                        Take = Want == Break  ? DownBeats * FMath::Max(.3f, Part)
                               : Want == Play ? PlayBeats
                               : Want == Rest ? (P.Bank < Rings ? RestBeats : RestTilt)
                                              : 16.f,
                        Late = Want == Break  ? DownSpread * Part
                               : Want == Rest ? Spread
                                              : 0.f;
            P.Pose = Want;
            P.Share = Part;
            P.Next = High(Want, P, Part);
            P.Take = Take / Bps;
            P.Wait = P.Rank * Late / Bps;
            if (bFresh)
            {
                P.H.Z = P.H.Goal = P.Next;
                P.H.V = P.H.A = P.H.Left = P.H.W = 0;
                P.Wait = -1;
            }
        }
        // ---- a groove breathes. That has died down long before a drop
        const float Speed = Bps / FMath::Max(1.f, WaveBeats);
        Turn = bFresh ? Speed : Turn + (Speed - Turn) * FMath::Min(1.f, Dt * .8f);
        if (bIdle)
            Phase += Turn * Dt * .5f;
        else
        {
            float Slip = FMath::Frac(Q.Beat / WaveBeats) - FMath::Frac(Phase);
            Slip -= FMath::RoundToFloat(Slip);
            Pull += (FMath::Clamp(Slip * 2, -.25f, .25f) * Turn - Pull) * FMath::Min(1.f, Dt * 1.5f);
            Phase += (Turn + Pull) * Dt;
        }
        Phase = FMath::Frac(Phase); // drifts back onto the beat after a skip
        const bool bBreathe = Force < 0 && !bAny && (bIdle || Q.Stage == L::Groove) && !(bComing && Q.To < 40);
        for (FPiece& P : Pieces)
        {
            if (P.Wait >= 0)
            {
                P.Wait -= Dt;
                if (P.Wait < 0)
                    P.H.To(P.Next, P.Take);
            }
            P.H.Step(Dt);
            const float Room = bBreathe && P.Bank < Rings
                                   ? FMath::Max(
                                         0.f, FMath::Min(WaveHigh, FMath::Min(P.H.Goal + P.Down, P.Up - P.H.Goal)))
                                   : 0.f,
                        K = 1.f;
            if (bFresh)
                P.Wave = P.WaveTo = Room;
            P.WaveTo += (Room - P.WaveTo) * FMath::Min(1.f, Dt);
            P.WaveV += (K * K * (P.WaveTo - P.Wave) - 2 * K * P.WaveV) * Dt;
            P.Wave += P.WaveV * Dt;
            const float Was = P.Off;
            P.Off =
                P.H.Z + P.Wave * FMath::Sin(2 * PI * (Phase - .5f * P.V * WaveAlong - WaveSmall * (P.Bank % 2)));
            P.Speed = bFresh ? 0.f : (P.Off - Was) / Dt;
            P.Stir += (FMath::Min(1.f, FMath::Abs(P.Speed) / P.H.Fast) - P.Stir) * FMath::Min(1.f, Dt * .9f);
        }
        bFresh = false;
    }

    /** How far a hanging plant leans, in degrees, two directions. Long: cm from where it hangs to its tip. Stir: of
     * the piece it hangs on. Every plant swings in its own time, as slow as its length asks for. */
    static void Sway(int32 Id, float Long, float Clock, float Stir, float Most, float& X, float& Y)
    {
        const float F = FMath::Sqrt(981 / FMath::Max(40.f, Long)), P = 6.28f * Rnd(Id, 1),
                    Gust = .65f + .35f * FMath::Sin(Clock * .23f + P * 2), Much = Most * (Gust + 1.2f * Stir);
        X = Much * (.7f * FMath::Sin(Clock * F + P) + .3f * FMath::Sin(Clock * F * .37f + P * 3));
        Y = Much * .7f * FMath::Sin(Clock * F * .93f + P * 5);
    }

private:
    FOrreryAsk Q;
    float Phase = 0, Turn = .03f, Pull = 0;
    bool bFresh = true;
};

struct FOrreryCues
{
    struct FGlow
    {
        float Lv = 0, White = 0, Spark = 0;
    }; // White: 0 the room's colour, 1 the white of the beams. Spark: light of a note on top, in Ember, 0 when the
       // song has no notes to follow

    static FLinearColor Ember()
    {
        return FLinearColor(1, .62f, .38f);
    } // red = green + blue: added to a red lamp it makes it glow hotter without a red flash (red minus the other
      // two stays as it is)

    static void Mix(const FGlow& G, const FLinearColor& Air, const FLinearColor& Beam, FLinearColor& C, float& Lv)
    {
        C = FMath::Lerp(Air, Beam, G.White);
        Lv = G.Lv;
        if (G.Spark > .001f)
        {
            Lv = G.Lv + G.Spark;
            C = (C * G.Lv + Ember() * G.Spark) * (1 / Lv);
        }
    }

    struct FAim
    {
        float Out = 0, Round = 0, Speed = 4;
        bool bUp = false, bWith = false;
    }; // a head on a round truss, degrees away from straight down: out from the middle (minus: in), and along the
       // circle. bUp: away from straight up. bWith: leans with its truss

    struct FPair
    {
        FLinearColor Air, Beam;
    };

    // Air may be any colour. Beam has to stay a kind of white: it is the one that flashes. Red and ice, red and
    // warm white, violet and cyan, amber and warm white (colors in map.json)
    static const FPair& Pair(int32 K)
    {
        static const FPair P[] = {{FLinearColor(1, .042f, .013f), FLinearColor(.72f, .90f, 1)},
                                  {FLinearColor(1, .042f, .013f), FLinearColor(1, .90f, .76f)},
                                  {FLinearColor(.407f, .056f, .737f), FLinearColor(.291f, .991f, .930f)},
                                  {FLinearColor(1, .195f, .021f), FLinearColor(1, .90f, .76f)}};
        return P[K & 3];
    }

    static float Dark(float Size)
    {
        return Size < .55f ? .5f : Size < .95f ? 2.f : 6.f;
    } // beats without light before a drop: a small one, a normal one, the biggest of the song

    FOrreryRig Rig;
    float Room = .2f, White = 0, Blind = 0, Green = 0, Key = .4f, Tube = .5f, Bars = .3f, Plants = .4f;
    int32 Colours = 0;
    bool bBlack = false;

    // Room: the floods, the room's colour on the crowd. White: a white hit in the air. Blind: the strobe panels in
    // white. Green: white light from the front on the plants in the last bars before a drop, 0 to 1. They turn from
    // black shapes to green, the signature of the night. Tube: the tubes in the hedge. Bars: the light bars on the
    // round trusses. Plants: the little light the plants keep.

    /** After a drop the picture changes every 8 beats, one idea at a time and mostly red. Fan: red beams spread out
     * in a red room. Fall: white beams straight down. Run: no beams, the light runs round the rings and along the
     * terraces. Cross: red beams swing through each other while the trusses lie down. From beat 32 on: 4 beats
     * Fall, 4 Run, 8 Cross, again and again, so white never holds longer than 4. */
    enum EAct
    {
        AFan,
        AFall,
        ARun,
        ACross
    };

    static EAct ActAt(float S, float& At, float& Long)
    {
        if (S < 32)
        {
            const int32 K = FMath::Clamp(int32(S / 8), 0, 3);
            At = S - K * 8;
            Long = 8;
            return EAct(K);
        }
        const float X = In(S - 32, 16);
        if (X < 8)
        {
            At = In(X, 4);
            Long = 4;
            return X < 4 ? AFall : ARun;
        }
        At = X - 8;
        Long = 8;
        return ACross;
    }

    static float Ease(float X) { return FMath::SmoothStep(0.f, 1.f, X); }

    static float Swell(float X) { return .5f - .5f * FMath::Cos(X * 2 * PI); } // 0 at whole numbers, 1 half way

    static float Hump(float X, float Up, float On, float Down)
    {
        return Ease(X / Up) * (1 - Ease((X - On) / Down));
    }

    static float In(float X, float Every) { return FMath::Fmod(FMath::Max(0.f, X), Every); }

    // All three cages and both tilted trusses share this phase, in beats.
    // A phrase marker can end exactly at 32. Carry the last movement into
    // a groove so that the white landing is still visible at that boundary.
    float SwingBeat = 1000.f;
    bool bCircleFlash = false;

    bool Circles() const { return SwingBeat >= 0.f && SwingBeat < 40.f; }

    void Phase(const FOrreryAsk& Next, float Ran)
    {
        const bool bStart = Next.Stage == FBoothLights::Drop;
        const bool bRunning = Circles() && Ran >= -.01f && Ran < 1.5f;
        if (bStart)
        {
            const bool bMark = Next.Since >= 0.f && Next.Since < 900.f;
            // The source frame grid follows tempo bends and changes between
            // beat markers. Only use the nominal BPM age to acquire or seek.
            if (!bRunning || Q.Stage != FBoothLights::Drop ||
                (bMark && (Next.Since + .12f < Q.Since || FMath::Abs(Next.Since - SwingBeat - Ran) > 1.5f)))
                SwingBeat = bMark ? Next.Since : Q.Stage != FBoothLights::Drop ? 0.f : 1000.f;
            else
                SwingBeat += FMath::Max(0.f, Ran);
        }
        else if (Next.Stage == FBoothLights::Groove && bRunning)
            SwingBeat += FMath::Max(0.f, Ran);
        else
            SwingBeat = 1000.f;
        bCircleFlash = false;
    }

    // Four eight-beat arcs. Every full beat reverses the swing. Project a
    // common lateral vector onto each lamp's radial/tangential basis so
    // opposite sides of a circle swing together instead of merely expanding.
    FGlow Sweep(float Turn, int Bank, FAim& To) const
    {
        const bool bDJ = Bank == 3;
        const float T = FMath::Min(SwingBeat, 32.f), A = 2 * PI * Turn;
        const float End = 1.f - Ease((T - 31.f));
        const float Sway = FMath::Cos(PI * T * (Q.bCalm ? .5f : 1.f));
        const float Open = Swell(T / 8.f);
        const float Sign = Bank == 0 ? -1.f : 1.f;
        const float Throw = Sign * Sway * (Q.bCalm ? 12.f : 22.f) * (1.f - .25f * Open);
        const float Twist = FMath::Sin(T * .25f * PI + A) * Open * (bDJ ? 10.f : 6.f);
        To = FAim();
        To.Out = End * ((bDJ ? 34.f : 5.f) + (bDJ ? 13.f : 9.f) * Open + Throw * FMath::Sin(A));
        To.Round = End * (Twist + Throw * FMath::Cos(A));
        To.Speed = Q.bCalm ? 12.f : 25.f;
        const float Land = Ease((T - 30.f) / 2.f);
        const float Wash = Q.bCalm ? .48f : .67f;
        const float Colour = FMath::Min(1.f, .12f + .48f * Swell(T / 16.f) + .48f * Land);
        const float GlowLv = Wash * (bSmall ? .83f : 1.f) * (bDJ ? .82f : 1.f) * (1.f - .15f * Open);
        // No alternation in brightness with the one-beat motion.
        // Four two-beat accents share the existing room and deck hit.
        if (bCircleFlash)
            return {bSmall ? .87f : 1.26f, 1.f};
        if (SwingBeat < 32.f)
            return {GlowLv, Colour};
        if (!Q.bCalm)
            return {bDJ ? .26f : .33f, .42f};
        const float Blend = Ease((SwingBeat - 32.f) / 8.f);
        return {FMath::Lerp(GlowLv, bDJ ? .31f : .73f, Blend), FMath::Lerp(Colour, 1.f, Blend)};
    }

    void Step(const FOrreryAsk& Now, float Dt)
    {
        using L = FBoothLights;
        const L::EStage Was = Q.Stage;
        const float Ran = Now.Beat - Q.Beat;
        Phase(Now, Ran);
        Rig.Step(Now, Dt);
        Q = Now;
        Lasts = Q.Stage != Was || FMath::Abs(Ran) > 6 ? 0.f : Lasts + FMath::Max(0.f, Ran);
        if (Q.Stage != Was)
        {
            bOut = Was == L::Drop;
            if (Q.Stage == L::Drop)
                Landed = Q.Clock;
        }
        Act = ActAt(FMath::Clamp(Q.Since, 0.f, 999.f), ActIn, ActLong);
        if (Q.Stage == L::Idle)
            Q.Beat = Q.Clock * .5f;
        bLand = Q.bCalm && Q.Stage == L::Drop && Q.Clock - Landed < .3f;
        bIdle = Q.Stage == L::Idle;
        bBreak = Q.Stage == L::Break;
        bDrop = Q.Stage == L::Drop;
        bSmall = Q.Size < .55f;
        const bool bLead = Q.Stage == L::Build || Q.Stage == L::Black;
        Hush = Dark(Q.Size);
        Low = bLead ? (Rig.bHeld ? FMath::Min(Low, FMath::Max(Q.To, Hush + .01f)) : Q.To)
                    : 1000.f; // while the DJ holds the bass back the build only goes on
        bBlack = Q.Stage == L::Black || (Q.Stage == L::Build && !Rig.bHeld && Q.To <= Hush);
        bBuild = bLead && !bBlack;
        const float S = Q.Since, B = Q.Beat, Bps = FMath::Max(1.f, Q.Bps);
        static const int32 Night[] = {0, 0, 1, 0, 2, 0, 1, 0};
        Colours = bIdle             ? 0
                  : bBreak || bLead ? Colours
                  : bDrop           ? (Q.Drop % 3 == 0 && Q.Drop ? 2 : Q.Drop % 2)
                          : Night[(Q.Look / 2) & 7]; // one colour at a time, red nearly all night. Every third drop
                                                     // is violet with cyan beams
        // ---- white: short hits that get closer and closer in a build, never more than 5 a second. One on the
        // drop, then one each time the white beams come. None in calm mode
        Blind = 0;
        if (!Q.bCalm && bBuild)
        {
            const float Every = Low > 24 ? 4.f : Low > 16 ? 2.f : Low > 8 || bSmall || 2 * Bps > 4.95f ? 1.f : .5f;
            if (Low <= (bSmall ? 8.f : 32.f))
                Blind = In(B, Every) < .085f * Bps
                            ? FMath::Lerp(.85f, .45f, FMath::Clamp((Low - 4) / 16, 0.f, 1.f)) * (bSmall ? .6f : 1.f)
                            : 0.f;
        }
        bRoll = bBuild && Q.Play.Roll.On();
        if (bRoll && !Q.bCalm)
        {
            const FSongHit& H = Q.Play.Roll.Five;
            Blind = H.Ago < .085f * Bps ? FMath::Lerp(.3f, .68f, Q.Play.RollGo) * (bSmall ? .7f : 1.f) : 0.f;
        } // the panels hit with the drummer, at most 5 a second, and never more than two thirds of what the drop
          // will have
        if (Blind <= 0)
            bClear = Room < .25f;
        else if (!bClear)
        {
            Blind = 0;
            bOut = true;
        } // no white hit into a room still red from a drop: the red would blink with every hit. It goes first,
          // quickly
        if (!Q.bCalm && bDrop)
            Blind = S < .25f * Bps ? (bSmall ? .7f : 1.f)
                    : !bSmall && Act == AFall && S < 64 && (S < 31 || S >= 40) && ActIn < .15f * Bps ? .6f
                                                                                                     : 0.f;
        bCircleFlash = !Q.bCalm && !bBlack && SwingBeat >= 32.f && SwingBeat < 40.f &&
                       In(SwingBeat - 32.f, 2.f) < FMath::Min(.6f, .145f * Bps);
        if (bCircleFlash)
            Blind = FMath::Max(Blind, bSmall ? .41f : .6f);
        White = bDrop || bCircleFlash ? Blind : .4f * Blind;
        Hot = Blind > .05f ? 1.3f : FMath::Max(0.f, Hot - Dt * 5);
        Green = bBuild   ? (bSmall ? .6f : 1.f) * FMath::Max(Green, Ease((16 - Low) / 8))
                : bBlack ? 0.f
                         : Green * (1 - FMath::Min(1.f, Dt * 3));
        bHeard |= Q.Play.Busy > 0;
        {
            const float Full = bHeard && Q.Play.Busy < .3f ? 0.f : 1.f;
            Life = Lasts <= 0 ? Full : Life + FMath::Clamp(Full - Life, -Dt * Bps * .25f, Dt * Bps);
        } // Life: 0 in a groove where only voices, pads or hats play: the floods and the beams of the cage hold
          // still there. Always 1 for a song without notes
        // ---- the floods. In a groove once in 4 beats, dark between, and white beams take the pair of beats
        // between. After a drop they are full from beat 0 and only breathe, or red would flash twice a second where
        // one act meets the next. Calm: they rise and stay. bLand: also in calm the drop comes on beat 0, one fast
        // rise of the room, the rings and the beams together, no white, and everything after it is slow again
        float Goal = .04f;
        if (bIdle)
            Goal = .2f;
        else if (bBlack)
            Goal = 0;
        else if (bDrop)
        {
            const float Top = (bSmall ? .7f : 1.f) * (S < 32   ? 1.f
                                                      : S < 64 ? .85f
                                                               : .65f),
                        Wave = Swell(S / (Q.bCalm ? 8 : 4));
            Goal = Top * (Q.bCalm        ? (Act == AFall    ? .42f
                                            : Act == ACross ? .56f
                                                            : .72f - .08f * Wave)
                          : Act == AFall ? .34f
                                         : (Act == ACross ? .72f : 1.f) - .09f * Wave);
        }
        else if (!bBreak && !bBuild)
            Goal = Q.bCalm ? .32f + .06f * FMath::Sin(B * PI / 16)
                           : FMath::Lerp(.20f, .62f, FMath::Lerp(.2f, Hump(In(B, 4), .9f, 1.f, 1.2f), Life));
        if (!Q.bCalm && bOut && !bDrop && !bBreak && !bLead && !bIdle && Lasts < 2 &&
            FMath::Abs(In(B + 1, 4) - 1) <= 1)
            Goal = .62f; // straight out of a drop, with a swell coming now or within a beat: stay up into it, or
                         // the red goes down and comes back within a second
        const float Up = Dt * (bLand     ? 60.f
                               : Q.bCalm ? (bDrop ? .5f : .3f)
                                         : 9.f),
                    Fall = Dt * (bBlack                        ? (Q.bCalm ? Bps : 100.f)
                                 : Q.bCalm || bBreak || bBuild ? (bOut && bBuild ? 1.5f : .3f)
                                                               : 5.f);
        Room += FMath::Clamp(Goal - Room, -Fall, Up);
        const auto Go = [&](float& Is, float Want, float Rise) {
            Is = bBlack && !Q.bCalm
                     ? 0.f
                     : Is + FMath::Clamp((bBlack ? 0.f : Want) - Is, -Dt * (bBlack ? Bps : .5f), Dt * Rise);
        };
        Go(Key, bDrop ? .5f : .4f, .8f);
        Go(Tube,
           bRoll              ? FMath::Lerp(.35f, .68f, Ease(Q.Play.RollGo))
           : bBreak || bBuild ? .35f
           : bDrop            ? .9f
                              : .6f,
           bDrop ? 3.f : .3f);
        Go(Bars,
           bDrop    ? (S < 16 ? 1.f : .6f)
           : bRoll  ? FMath::Lerp(.4f, .68f, Ease(Q.Play.RollGo))
           : bBuild ? .4f
                    : .3f,
           bDrop ? 3.f : .3f);
        Go(Plants, bBreak ? .35f : bBuild ? .3f : bDrop ? .5f : .4f, bDrop ? 3.f : .3f);
        RunMix += FMath::Clamp(
            (bDrop && (Act == ARun || (Act == AFall && ActLong - ActIn < (Q.bCalm ? 1.5f : .6f))) ? 1.f : 0.f) -
                RunMix,
            -Dt * Bps * (Q.bCalm ? .7f : 2.f),
            Dt * Bps *
                (Q.bCalm ? .7f
                         : 2.f)); // it takes hold while the room is still dim, or every lamp would come up twice
        Notes(Dt);
        for (FOrreryRig::FPiece& P : Rig.Pieces)
        {
            const float Most = Dt * (bLand ? 60.f : bBlack || bDrop ? 2 * Bps : .6f);
            P.Lit += FMath::Clamp(RingWant(P) - P.Lit, -Most, Most);
        } // rings never flash: from dark to full takes half a beat at least, only the one rise on a calm drop is
          // quicker
    }

    /** What the song plays, on top of the show above. Every lane that is off gives 0 here, and with all of them off
     * nothing in this file is any different. Heights never follow a note. */
    void Notes(float Dt)
    {
        const FSongPattern& P = Q.Play;
        const float Ear = FMath::SmoothStep(.1f, .4f, Q.Bass), Bps = FMath::Max(1.f, Q.Bps);
        const bool bPlays = !bIdle && !bBlack && !bBuild && !bBreak && P.Busy >= .3f; // a quiet part stays quiet
        if (bBlack || bBuild)
            Line = 0;
        const float Want = bPlays && P.Bass.On() && !(bDrop && Q.Since < 2) ? Ear : 0.f;
        Line += FMath::Clamp(Want - Line, -Dt * Bps,
                             Dt * Bps * .5f); // the first two beats of a drop belong to the white hits
        Dim =
            bDrop ? .1f
            : Line <= 0
                ? .25f
                : FMath::Min(
                      .25f, Dim + Dt * .1f); // how far the rings step back for the notes. After a drop only slowly:
                                             // a bassline that ends with it would make them dip and come back
        const bool bWhite = Blind > .05f;
        if ((bWhite && !bWasWhite) || (bLand && !bWasLand))
            Spend();
        bWasWhite = bWhite;
        bWasLand = bLand;
        for (float& N : Note)
            N = FMath::Max(0.f, N - Dt * (Q.bCalm ? 1.2f : 4.5f));
        if (P.Bass.On() && Line > 0)
        {
            const FSongHit& H = Q.bCalm ? P.Bass.Two : P.Bass.Five;
            const float At = Q.Beat - H.Ago;
            if (H.Ago < 40 && FMath::Abs(At - LastNote) > .06f)
            {
                LastNote = At;
                Who = (Who + 1) % 3;
                bTake = H.Ago < .3f && Spend();
            } // R, L, M, R ... A note there is no room for under the flash limit is left out
            if (H.Ago < 40 && bTake)
                Note[Who] = FMath::Max(
                    Note[Who],
                    FBoothPulse::Size(H.Strong) *
                        (Q.bCalm ? FBoothPulse::Ease(H.Ago / .25f) *
                                       (1 - FBoothPulse::Ease(H.Ago / FMath::Max(.6f * Bps, P.Bass.Long)))
                                 : FMath::Exp(-H.Ago * FBoothPulse::Rings(P.Bass.Long, 2.4f))));
        }
        else
            bTake = false;
        Clap = FMath::Max(0.f, Clap - Dt * (Q.bCalm ? 1.f : 4.f));
        const bool bClaps =
            bPlays && P.Snare.On() &&
            !(bDrop && (Q.Since < 2 || ((Act == AFan || Act == ACross) && ActLong - ActIn < 1.6f))) &&
            !(Q.bCalm && Line > 0); // calm lights follow one thing at a time. No clap right before the white beams
                                    // come, their own hit follows
        if (bClaps)
        {
            const FSongHit& H = Q.bCalm ? P.Snare.Two : P.Snare.Five;
            const float At = Q.Beat - H.Ago;
            if (H.Ago < 40 && FMath::Abs(At - LastClap) > .06f)
            {
                LastClap = At;
                bClapTake = H.Ago < .3f && Spend();
            }
            if (bClapTake)
                Clap = FMath::Max(Clap, FBoothPulse::Size(H.Strong) *
                                            (Q.bCalm ? FBoothPulse::Ease(H.Ago / .25f) *
                                                           (1 - FBoothPulse::Ease(H.Ago / (.6f * Bps)))
                                                     : FMath::Exp(-H.Ago * 2.6f)));
        }
        if (bBlack)
        {
            Clap = 0;
            Note[0] = Note[1] = Note[2] = 0;
        }
        Chase += FMath::Clamp((bRoll || (bDrop && Act == ARun) ? 1.f : 0.f) - Chase, -Dt * 2, Dt * 1.5f);
        if (Chase > 0 && !(bRoll && Low < Hush + 1))
            Rolled += Dt * FMath::Min(
                               Q.bCalm ? .45f : .8f,
                               bDrop ? Bps / 6
                                     : P.RollRate * Bps /
                                           5); // one hit moves the light one tube on, as long as no tube comes
                                               // round more than .8 times a second: each round is brighter than the
                                               // last, so at .9 two of them began within one second. In the last
                                               // beat before the dark it stands still: the drop is the next rise
    }

    /** One flash of the room's allowance: 5 a second, calm 2. In a drop the notes get 4, the show's own white hit
     * comes on top. Things that go off together (within .07 s) are one flash. False: no room for it. */
    bool Spend()
    {
        if (FMath::Abs(Q.Clock - Spent[Last]) < .07f)
            return true;
        const int32 Most = Q.bCalm ? 2 : bDrop ? 4 : 5, Next = (Last + 1) % 5;
        int32 N = 0;
        for (float T : Spent)
            N += Q.Clock - T < 1.03f && Q.Clock >= T;
        if (N >= Most)
            return false;
        Last = Next;
        Spent[Last] = Q.Clock;
        return true;
    }

    /** A real lamp: up at once, and a thread that glows on for a moment. In the dark before a drop it is simply
     * out. While notes or claps play there is no afterglow: the colour changes at once, so with a level that lags
     * behind every clap made a red lamp blink. */
    float Glow(float Is, float Want, float Dt) const
    {
        return bBlack && !Q.bCalm     ? 0.f
               : Line > 0 || Clap > 0 ? Want
                                      : Is + (Want - Is) * FMath::Min(1.f, Dt * (Want > Is ? 45.f : 16.f));
    }

    /** The glowing edge of one ring of the rig, always in the room's colour. */
    FGlow Ring(int32 I) const
    {
        if (I < 0 || I >= Rig.Pieces.Num())
            return FGlow();
        const FOrreryRig::FPiece& P = Rig.Pieces[I];
        if (Line <= 0 || P.Bank >= FOrreryRig::Rings)
            return FGlow{P.Lit, 0};
        return FGlow{P.Lit * (1 - Dim * Line), 0, .5f * Line * Note[P.Bank / 2]};
    }

    /** One of the light tubes in the hedge, 0 to 9 from the DJ's left. They never flash: a slow swell from the
     * middle outwards. */
    float TubeAt(int32 N) const
    {
        if (N < 0)
            return Tube;
        const float Far = FMath::Abs(N - 4.5f), Slow = .75f + .25f * Swell(Q.Beat / 16 - Far / 9);
        return Tube * (Chase > 0 ? FMath::Lerp(Slow,
                                               bSmall ? .88f + .12f * Swell(Rolled - Far / 5)
                                                      : .55f + .45f * Swell(Rolled - Far / 5),
                                               Chase)
                                 : Slow);
    } // Chase: in a roll the swell runs outwards with the hits, but each tube still only comes round once in 1.25
      // seconds, it is red. A small drop has no dark before it, so there the swell stays shallow

    /** Strobe panels and the round lamps on the terrace fronts: white hits, else the flood in the room's colour. */
    FGlow Flood(float Share, float Along = 0) const
    {
        return Blind > .05f ? FGlow{Blind, 1}
                            : FGlow{Share * Room * FMath::Lerp(1.f, Runner(Along), RunMix), FMath::Min(1.f, Hot),
                                    Share > .5f ? .4f * Clap : 0.f};
    } // the terrace lamps also take the claps. Along: 0 at the DJ, 1 at the far end, for the light that runs

    /** The light that runs: 1 where it is now, once round in 4 beats (calm 8), never quite dark. In its last round
     * whatever it has reached stays lit, so it ends with everything on and nothing comes up twice. */
    float Runner(float Along) const
    {
        if (!bDrop)
            return 1;
        const float Per = Q.bCalm ? 8 : 4, T = Q.Since / Per + .5f - Along,
                    Gone = Act == ARun     ? .5f - (ActLong - ActIn) / Per
                           : Act == ACross ? .5f + ActIn / Per
                                           : 0.f;
        float X = Swell(T);
        if (Gone > 0)
            X = FMath::FloorToFloat(T - .5f) > FMath::FloorToFloat(T - Gone - .5f) ? 1.f
                                                                                   : FMath::Max(X, Swell(T - Gone));
        return .18f + .82f * X * X;
    }

    /** The small lamps that sit on a ring. */
    FGlow Small(int32 I) const
    {
        return Blind > .05f ? FGlow{Blind, 1} : FGlow{.4f * Ring(I).Lv, FMath::Min(1.f, Hot)};
    }

    /** One head on the round trusses over the DJ. Turn: 0 to 1, where on the circle, 0 is behind the DJ. N: its
     * number. The whole bank shares four white accents after the swing. */
    FGlow Beam(int32 N, float Turn, FAim& To) const
    {
        if (Circles() && !bBlack)
            return Sweep(Turn, 3, To);
        const float S = Q.Since, B = Q.Beat;
        To = FAim();
        To.Speed = 2;
        if (bBlack)
        {
            To.Speed = 40;
            To.bWith = true;
            To.Out = 66;
            return FGlow();
        }
        if (bIdle)
            return {N % 4 ? 0.f : .2f, 1};
        if (bBreak || (bBuild && Low > 16))
        {
            To.bWith = true;
            To.Out = 66;
            To.Round = 14 * FMath::Sin(B * PI / 32);
            return {.22f * (bBuild ? Ease((Low - 16) / 8) : Ease((Lasts - 4) / 8)), .5f};
        } // rays like a sun behind the DJ, while the trusses stand up
        if (bBuild)
            return FGlow();
        if (bDrop)
        {
            const float Lv = Edge() * (bSmall ? .5f : .7f) * (S < 64 ? 1.f : .75f);
            const int32 Side = N % 2 ? 1 : -1;
            To.bWith = Act != AFall;
            To.Speed = 4;
            if (Act == AFan)
            {
                To.Out = 66;
                To.Round = 24 * FMath::Sin(S * PI / 16);
                return {Lv, 0};
            }
            if (Act == AFall)
            {
                To.Speed = 8;
                return {.5f * Lv, 1};
            }
            To.Out = 60;
            To.Round = 34 * Side * (Act == ARun ? 1.f : FMath::Cos(ActIn * PI / 8));
            return {Act == ARun ? 0.f : Lv, 0};
        }
        To.Out = 7 * FMath::Sin(B * PI / 16 + Turn * 4 * PI);
        return {Q.Look % 3 == 1 ? .25f * Ease((Lasts - 2) / 8) : 0.f, 1}; // a curtain that falls round the table
    }

    /** One of the thin upright beams on the round truss over ring lamp M, the cage. They are the white that answers
     * the red floods. */
    FGlow Halo(int32 N, float Turn, FAim& To,
               int32 Lamp = 2) const // Lamp: 0 R, 1 L, 2 M, whose ring they shine down on
    {
        if (Circles() && !bBlack)
            return Sweep(Turn, Lamp, To);
        FGlow G = Curtain(N, Turn, To);
        if (Line <= 0 || bBreak || bBuild)
            return G;
        const float Hit =
            Note[FMath::Clamp(Lamp, 0, 2)]; // with a bassline to follow the three lamps take its notes in turn
        if (!bDrop)
        {
            G.Lv = FMath::Lerp(G.Lv, .10f + .75f * Hit, Line);
            G.White = 1;
        }
        else if (G.White > .5f)
            G.Lv *= FMath::Lerp(1.f, .38f + .62f * Hit, Line);
        else
        {
            G.Lv *= 1 - .2f * Line;
            G.Spark = .25f * Line * Hit * FMath::Min(1.f, G.Lv * 1.5f);
        }
        return G; // white beams dip between the notes, red ones only glow hotter on them
    }

    FGlow Curtain(int32 N, float Turn, FAim& To) const
    {
        const float S = Q.Since, B = Q.Beat, Shut = -21, Wide = 22;
        To = FAim();
        if (bBlack)
        {
            To.Speed = Q.bCalm ? 3 : 40;
            To.Out = Q.bCalm ? Shut : 0;
            return FGlow();
        }
        if (bIdle)
        {
            To.Speed = 1;
            return {N % 4 ? 0.f : .2f, 1};
        }
        if (bBreak)
        {
            const float X = Lasts - 8;
            To.Speed = 1.5f;
            if (X < 0)
                return {.35f * (1 - Ease((Lasts - 5) / 3)), 1};
            To.bUp = true;
            return Q.bCalm ? FGlow{.30f * Ease(X / 4) *
                                       (1 - .9f * Ease((Q.To - 44) / 12) * Hump(In(X - 48, 64), 8, 16, 8)),
                                   1}
                           : FGlow{N % 5 ? 0.f : .35f * Hump(In(X, 20), 4, 14, 4), 1};
        } // slow beams straight up, held. In a very long quiet part they leave for a while and come back, or a calm
          // room would show one picture for more than a minute
        if (bBuild)
        {
            const float X = Q.bCalm ? (32 - Low) / 28 : (16 - Low) / 8;
            To.Speed = 4;
            To.Out = FMath::Lerp(Wide, Shut, Ease(X));
            return Q.bCalm ? FGlow{.4f * (1 - Ease((Hush + 1 - Low))), 1}
                           : FGlow{Low > 16 ? 0.f : .35f * Ease(X * 5) * (1 - Ease((X - .9f) * 8)), 1};
        } // the cage closes on the middle
        if (bDrop)
        {
            const float Lv = Edge() * (bSmall ? .7f : 1.f) * (S < 64 ? 1.f : .75f), Side = N % 2 ? 1.f : -1.f;
            To.Speed = Q.bCalm ? 4.f : 12.f;
            if (Act == AFan)
            {
                To.Out = 30 * Ease(S / (Q.bCalm ? 2.f : 1.f)) + 5 * FMath::Sin(S * PI / 4 + Turn * 4 * PI);
                return {Lv, 0};
            } // they open like a flower on beat 0
            if (Act == AFall)
            {
                To.Out = S < 32 ? 0.f : .5f * Wide * FMath::Cos(S * PI / (Q.bCalm ? 4 : 2) - Turn * 2 * PI);
                return {.9f * Lv, 1};
            }
            if (Act == ARun)
                To.Speed = 3;
            To.Out = 28 * Side * (Act == ARun ? 1.f : FMath::Cos(ActIn * PI / 8));
            return {Act == ARun ? 0.f : Lv, 0}; // Run: dark, on their way to where the crossing starts
        }
        To.Speed = 6;
        if (Q.bCalm)
        {
            To.Out = .7f * Wide * FMath::Cos(B * PI / 4 - Turn * 2 * PI);
            return {.3f * Ease((Lasts - 1) / 4), 1};
        }
        return {.4f * FMath::Lerp(.5f, Hump(In(B - 2, 4), .15f, 1.8f, .3f), Life) * Ease((Lasts - 1) / 3),
                1}; // two beats on, two beats off, against the floods
    }

private:
    /** An act comes in and goes out softly: at once in full, over a beat and a half in calm. Only the first one
     * after a drop is there at once in both. */
    float Edge() const
    {
        const float Up = Q.Since < 8 ? (Q.bCalm ? .02f : .05f) : Q.bCalm ? 1.5f : .15f, Down = Q.bCalm ? 1.5f : .4f;
        return Ease(ActIn / Up) * (1 - Ease((ActIn - ActLong + Down) / Down));
    }

    float RingWant(const FOrreryRig::FPiece& P) const
    {
        const float S = Q.Since;
        if (bIdle)
            return .35f;
        if (bBlack)
            return Q.bCalm ? .15f : .08f;
        if (bBreak)
            return .22f + .08f * Swell(Q.Beat / 32 + .17f * P.Bank); // in the dark they stay just readable. In the
                                                                     // quiet part they are the brightest thing
        if (bBuild)
            return Q.bCalm ? FMath::Lerp(1.f, .25f, FMath::Clamp((Low - Hush) / 28, 0.f, 1.f))
                           : (Low > 16  ? .4f
                              : Low > 8 ? .6f
                              : bSmall  ? .8f
                                        : 1.f);
        if (bDrop)
            return (bSmall ? .85f : 1.f) * (Act == ARun ? (S < 32 ? 1.f : .75f) * Runner(P.Bank / 2 / 3.f)
                                            : S < 16
                                                ? 1.f
                                                : FMath::Lerp(.85f, .6f, FMath::Clamp((S - 16) / 48, 0.f, 1.f)));
        return .66f + .08f * Swell(Q.Beat / 16 + .17f * P.Bank);
    }

    FOrreryAsk Q;
    bool bIdle = true, bBreak = false, bBuild = false, bDrop = false, bSmall = false;
    float Hush = 0, Low = 1000, Lasts = 0, Hot = 0;
    bool bRoll = false, bOut = false;
    float Line = 0, Dim = .25f, Life = 1, Note[3] = {}, Clap = 0, Chase = 0, Rolled = 0, RunMix = 0, ActIn = 0,
          ActLong = 8, LastNote = -1000, LastClap = -1000, Spent[5] = {-10, -10, -10, -10, -10};
    int32 Who = 2, Last = 0;
    EAct Act = AFan;
    bool bTake = false, bClapTake = false, bWasWhite = false, bLand = false, bWasLand = false, bClear = true,
         bHeard = false;
    float Landed = -10; // bOut: this part came straight after a drop, so the red has to go before the white hits
                        // start. Hot: a lamp that was just white stays white until it has gone out. Low: beats to
                        // the drop. Lasts: beats since this part began or somebody skipped
};
