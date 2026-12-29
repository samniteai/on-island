// The plane over the garden: where it is, when one comes, and how it sounds. No engine objects in here, so
// wip/motley_show/bench.cpp can run this very file for a thousand hours and listen to it. It is a landing plane on
// the real approach: a straight line, always the same speed. The path itself comes from
// blender/out/motley/layout_plane.json by way of the level script, nothing about it is typed in here.
#pragma once
#include "CoreMinimal.h"
#include "Booth8D.h"

struct FPlaneWay
{
    FVector Start = FVector(0, 0, 0), End = FVector(0, 0, 0), Way = FVector(1, 0, 0);
    double Speed = 0, Whole = 0; // cm, cm a second, seconds from the first point to the last

    bool Set(const FVector& A, const FVector& B, double V)
    {
        Start = A;
        End = B;
        Speed = V;
        const double Long = (B - A).Size();
        Whole = V > 1 ? Long / V : 0;
        if (Long > 1)
            Way = (B - A) * (1 / Long);
        return Whole > 1;
    }

    FVector At(double Gone) const { return Start + Way * (Speed * Gone); }

    /** Seconds after the start when it is nearest to you. */
    double Closest(const FVector& Eye) const { return ((Eye - Start) | Way) / Speed; }

    /** Seconds after the start when it stands this many degrees to your right: the moment it comes out over the
     * neon wall. */
    double Passes(const FVector& Eye, double Yaw) const
    {
        const double A = Yaw * 3.14159265358979 / 180;
        const FVector N(-FMath::Sin(A), FMath::Cos(A), 0);
        const double Side = Way | N;
        return FMath::Abs(Side) > 1e-6 ? ((Eye - Start) | N) / (Side * Speed) : Closest(Eye);
    }
};

/** Which places in a song a plane comes at. Worked out from the song's own number, so the same song always has them
 * at the same places. */
struct FPlanePlan
{
    struct FMark
    {
        double At = 0;
        bool bDrop = false;
    };

    struct FDropAt
    {
        double At = 0;
        float Size = 0;
    }; // seconds in the song, when the DJ first sees it

    static constexpr double Apart = 60;
    double Least = 120, Most = 300, FirstLeast = 40,
           FirstMost = 70; // never two within Apart. Otherwise from Least to Most. The first one after you arrive:
                           // FirstLeast to FirstMost
    TArray<FMark> Marks;
    uint32 Seed = 0;

    static float Dice(uint32 A, uint32 B)
    {
        uint32 H = A * 2654435761u ^ (B + 0x9e3779b9u + (A << 6) + (A >> 2));
        H ^= H >> 15;
        H *= 2246822519u;
        H ^= H >> 13;
        H *= 3266489917u;
        H ^= H >> 16;
        return float(H & 0xffffff) / 16777216.f;
    }

    void Make(uint32 InSeed, double Long, const TArray<FDropAt>& Drops, float Chance, float BigFrom)
    {
        Seed = InSeed;
        Marks.Reset();
        TArray<double> Yes;
        for (int32 I = 0; I < Drops.Num(); ++I)
            if (Drops[I].Size >= BigFrom && Dice(Seed, 700 + I) < Chance)
                Yes.Add(Drops[I].At);
        double T = -Most * Dice(Seed, 1);
        int32 D = 0; // as if one had come a while before the song began
        for (int32 N = 0; N < 200; ++N)
        {
            while (D < Yes.Num() && Yes[D] < T + Apart)
                ++D;
            double Next = T + Least + (Most - Least) * Dice(Seed, 2 + N);
            const bool bNear = D < Yes.Num() && Yes[D] < Next + Apart;
            FMark M;
            if (bNear && Yes[D] <= T + Most)
            {
                M.At = Yes[D++];
                M.bDrop = true;
            }
            else
                M.At = bNear ? FMath::Max(T + Least, FMath::Min(Next, Yes[D] - Apart)) : Next;
            T = M.At;
            if (T > Long)
                break;
            if (T > 0)
                Marks.Add(M);
        }
    }
};

/** Decides when the next plane sets off. Lead: how long it flies before you see it. */
struct FPlaneClock
{
    double Clock = 0, Last = 0, Wait = 0;
    int32 Seen = 0;
    bool bHad = false; // Clock: seconds since you arrived. Last: when the last one came into view. Wait: the first
                       // one comes no sooner than this, because one has already met you on the way in

    /** True: start one now. In: exactly how many seconds from now it should come into view. SongAt: seconds in the
     * song. Speed: how fast the song runs, 0 when it stands. */
    bool Step(double Dt, const FPlanePlan& P, double SongAt, double Speed, double Lead, double& In)
    {
        Clock += Dt;
        const double From = bHad ? P.Least : FMath::Max(P.FirstLeast, Wait),
                     To = bHad ? P.Most : From + P.FirstMost - P.FirstLeast, Now = Clock + Lead - Last;
        const uint32 Dice =
            P.Seed + uint32(Seen) * 7919u; // Now: the gap there would be if one set off this instant
        double Due = !bHad        ? From + (To - From) * FPlanePlan::Dice(Dice, 11)
                     : Speed > .2 ? To
                                  : From + (To - From) * FPlanePlan::Dice(Dice, 12);
        if (Speed > .2)
            for (const FPlanePlan::FMark& M : P.Marks)
            {
                const double T = (M.At - SongAt) / Speed, Gap = Clock + T - Last;
                if (T < Lead - FMath::Max(.5, 2 * Dt))
                    continue; // too late for this one, it can't fly faster
                if (T <= Lead)
                {
                    if (Gap >= (M.bDrop ? (bHad ? FPlanePlan::Apart : From) : From) && Gap <= FMath::Max(To, Now))
                        return Go(T, In);
                    continue;
                }
                if (!M.bDrop)
                    continue;
                if (Gap > Now && Gap <= To)
                    Due = FMath::Max(Due, Gap + .01);
                else if (Gap > To && Gap < Due + FPlanePlan::Apart)
                    Due = FMath::Max(From, Gap - FPlanePlan::Apart);
                break; // leave the sky free for the one on the drop
            }
        return Now >= Due && Go(Lead, In);
    }

    bool Go(double T, double& In)
    {
        In = T;
        Last = Clock + T;
        bHad = true;
        ++Seen;
        return true;
    }
};

/** The one plane that is in the air, from its first second to its last. Nothing in the game moves it once it flies:
 * a skip, a pause, a cancelled drop, it just flies on. */
struct FPlaneFlight
{
    struct FAsk
    {
        double Dt = 0, SongAt = 0, Speed = 0, FlyIn = 0;
        bool bArrived = true, bFlyIn = false, bNone = false, bStill = false, bWait = false;
    }; // SongAt, Speed: see FPlaneClock. bFlyIn: the camera is on its way in, FlyIn: for how many seconds. bNone,
       // bStill: only for tests. bWait: the room holds its breath, nobody looks up now

    FPlaneClock When;
    double
        Gone = -1,
        In = 0, Lead = 0, End = 0,
        MeetAt =
            -1; // Gone: seconds since it set off, under 0: none. In: how long until you see it, when it starts.
                // MeetAt: how far along its path it is when the flight in begins, under 0: that flight has no plane
    bool bStarts = false, bNear = false, bMet = false,
         bIn = false; // bStarts: true for the one picture in which it sets off. bNear: the same for the moment
                      // people look up, 3 s before it comes into view, or after the held breath

    void Step(const FAsk& Q, const FPlanePlan& P)
    {
        bStarts = false;
        if (Gone >= 0 && !Q.bStill)
            Gone += Q.Dt;
        if (Gone > End)
            Gone = -1;
        if (!Q.bArrived)
        {
            if (Q.bFlyIn && !bMet && MeetAt >= 0 && Gone < 0 && !Q.bNone)
            {
                bMet = true;
                Start(Lead - MeetAt - Q.FlyIn - Q.Dt);
            }
        } // counted from the flight in itself, so it doesn't matter how long the start screen or the loading took.
          // The camera moves after the show, in the same picture: that is the + Dt
        else
        {
            if (!bIn)
            {
                bIn = true;
                if (bMet)
                    When.Wait = FPlanePlan::Apart + (Gone >= 0 ? FMath::Max(0., Lead - Gone + Q.Dt) : 0.);
            } // you skipped the flight in and it is still coming: the next one waits for that one too
            double T = 0;
            if (When.Step(Q.Dt, P, Q.SongAt, Q.Speed, Lead, T) && Gone < 0 && !Q.bNone)
                Start(T);
        }
        bNear = Gone >= Lead - 3 && Gone < Lead + 1 && !bTold && !Q.bWait;
        if (bNear)
            bTold = true;
    }

    void Start(double InS)
    {
        In = InS;
        Gone = Lead - In;
        bStarts = true;
        bTold = false;
    }

    /** For tests: one that comes into view in this many seconds. */
    void Ask(double InS)
    {
        Start(FMath::Clamp(InS, Lead - End + 3.1, Lead));
        When.Last = When.Clock + In;
        When.bHad = true;
    }

private:
    bool bTold = false;
};

/** How loud it may be. 1 = the level that stays Under dB below the music's loud parts at its nearest point. In a
 * break it follows the music that is left, Quiet dB below it, but never under half: a plane doesn't vanish because
 * the song does. */
struct FPlaneLevel
{
    float Slow = 0, Top = 0, Power = 1;

    float Step(float Loud, float Dt, float Under, float Quiet)
    {
        Slow += (Loud - Slow) * FMath::Min(1.f, Dt / 1.5f);
        Top = FMath::Max(Slow, Top * FMath::Exp(-Dt * .004f));
        const float Rel = Top > .001f ? Slow / Top : 1.f, More = FMath::Pow(10.f, (Under - Quiet) / 20);
        const float Goal =
            FMath::Lerp(1.f, FMath::Clamp(Rel * More * .85f, .5f, More), 1 - FMath::SmoothStep(.70f, .90f, Rel));
        Power += (Goal - Power) * FMath::Min(1.f, Dt * .7f);
        return Power;
    }
};

struct FPlaneSound
{
    static constexpr double Air = 34300;
    static constexpr float
        Jet = .21f,
        Tips = .20f; // cm a second. Jet: at its nearest point 11 dB under the loud part of a song, measured the way
                     // ears hear it (LUFS), on five real songs through the game's own music chain. Tips: its peaks
                     // are rounded off here, because the music already fills the roof of the last limiter, and
                     // every peak on top pushes the music down for a moment
    float Fade = 0, Rise = .25f;
    bool bHush = false; // it never starts or stops at once: Rise is how many seconds that takes

    void Init(float InRate, float InRise = .25f)
    {
        Rate = InRate;
        Rise = InRise;
        Fade = 0;
        bHush = false;
        bNew = true;
        FMemory::Memzero(Ring, sizeof(Ring));
        FMemory::Memzero(Lp, sizeof(Lp));
        Echo = Slow = 0;
    }

    /** One block. Gone: seconds since it set off, for the first sample. Gain: 1 is as loud as the smoke jet. Floor:
     * height of the ground under the crowd. Num counts both sides. */
    void Run(float* Out, int32 Num, const FPlaneWay& W, double Gone, const FBooth8D::FHead& Head, float Gain,
             float Floor, bool bAround)
    {
        const int32 Frames = Num / 2;
        const double T = Gone + double(Frames) / Rate;
        const FVector Ear(Head.At.X, Head.At.Y, Head.At.Z);
        double Te = T;
        for (int32 N = 0; N < 4; ++N)
            Te = T - (Ear - W.At(Te)).Size() / Air;
        const FVector From = W.At(Te), To = Ear - From;
        const double Far = FMath::Max(100., To.Size()), Along = (Ear - W.Start) | W.Way,
                     Near = FMath::Max(100., (Ear - W.Start - W.Way * Along).Size());
        const float C = float((To | W.Way) / Far), Dop = float(1 / (1 - W.Speed / Air * C)), By = float(Near / Far);
        const float S = FMath::SmoothStep(-1.f, .2f, C),
                    G = FMath::Pow(By, .75f) * (.35f + .65f * S) * FMath::Clamp(float(T) / 2, 0.f, 1.f) *
                        FMath::Clamp(float(W.Whole + 2 - T) / 3, 0.f, 1.f),
                    K = -2 * PI /
                        Rate; // it fades in over two seconds, and out over the last three, long behind the trees
        const float Bright = 1 - FMath::Exp(K * FMath::Min(11000.f, 9000 * FMath::Pow(By, .45f)) * Dop),
                    Body = 1 - FMath::Exp(K * 2500 * Dop), Deep = 1 - FMath::Exp(K * 700 * Dop),
                    Sub = 1 - FMath::Exp(K * 150), Up = float((From.Z - Ear.Z) / Far);
        const float Step = float(Frames) / (Rate * FMath::Max(.01f, Rise));
        Fade += FMath::Clamp((bHush ? 0.f : 1.f) - Fade, -Step, Step);
        if (Fade >= 1)
            Rise = .25f;
        const float Goal[Many] = {G * Gain * Jet * Fade,
                                  1.5f * (.75f + .5f * FMath::Max(0.f, -C)),
                                  .022f * (.12f + .88f * FMath::Max(0.f, C)),
                                  Dop,
                                  Bright,
                                  Body,
                                  Deep,
                                  FMath::Clamp(2 * (float(Ear.Z) - Floor) * FMath::Max(0.f, Up) / float(Air) * Rate,
                                               1.f, float(Size - 4))};
        for (int32 N = 0; N < Many; ++N)
        {
            if (bNew)
                V[N] = N ? Goal[N] : 0;
            Go[N] = (Goal[N] - V[N]) / FMath::Max(1, Frames);
        }
        bNew = false;
        const FVector3f Way = Head.To(FVector3f(float(From.X), float(From.Y), float(From.Z)));
        Spot.Aim(Way, 1, Frames, Rate);
        const float Pan = Way.Y * .8f, PanL = FMath::Sqrt((1 - Pan) * .5f), PanR = FMath::Sqrt((1 + Pan) * .5f);
        static const float Tone[3] = {1850, 2630, 3480}, How[3] = {1, .6f, .4f};
        for (int32 I = 0; I < Frames; ++I)
        {
            for (int32 N = 0; N < Many; ++N)
                V[N] += Go[N];
            const float A = Noise(), B = Noise();
            Lp[0] += (A - Lp[0]) * V[4];
            Lp[1] += (Lp[0] - Lp[1]) * V[4];
            Lp[2] += (Lp[1] - Lp[2]) * V[5];
            Lp[3] += (B - Lp[3]) * V[6];
            Lp[4] += (Lp[3] - Lp[4]) * Sub;
            Slow += (B - Slow) * .0004f;
            float Whine = 0;
            for (int32 N = 0; N < 3; ++N)
            {
                Phase[N] += Tone[N] * V[3] * (1 + .5f * Slow) / Rate;
                Phase[N] -= FMath::FloorToFloat(Phase[N]);
                Whine += How[N] * FMath::Sin(2 * PI * Phase[N]);
            }
            const float X = (Lp[1] - Lp[2] + V[1] * (Lp[3] - Lp[4]) + V[2] * Whine) * V[0];
            Echo += (X - Echo) * .28f;
            Ring[At & (Size - 1)] = Echo;
            const int32 J = int32(V[7]);
            const float F = V[7] - J,
                        Back = FMath::Lerp(Ring[(At - J) & (Size - 1)], Ring[(At - J - 1) & (Size - 1)], F);
            ++At;
            const float Y = X + .45f * Back;
            float L = 0, R = 0;
            Spot.Add(Y, L, R);
            Out[I * 2] = Tips * FMath::Tanh((bAround ? L : Y * PanL * 1.4f) / Tips);
            Out[I * 2 + 1] = Tips * FMath::Tanh((bAround ? R : Y * PanR * 1.4f) / Tips);
        }
    }

    /** Nothing more to hear: every sound that left it has gone by. */
    static bool Over(const FPlaneWay& W, double Gone) { return Gone < 0 || Gone > W.Whole + 2; }

private:
    static constexpr int32 Many = 8, Size = 1024;
    float Ring[Size] = {}, V[Many] = {}, Go[Many] = {}, Lp[5] = {}, Phase[3] = {}, Echo = 0, Slow = 0, Rate = 48000;
    uint32 At = 0, Seed = 0x2F6E2B1;
    bool bNew = true;
    FBoothSpot Spot;

    float Noise()
    {
        Seed ^= Seed << 13;
        Seed ^= Seed >> 17;
        Seed ^= Seed << 5;
        return int32(Seed) / 2147483648.f;
    }
};

/** What the audio thread does with it. It keeps its own time and follows the game's gently, so a picture that takes
 * too long is not heard. */
struct FPlaneEar
{
    FPlaneSound Sound;
    double T = -1, Was = -1, Still = 0;
    float Rate = 48000;
    int32 Seen = 0;

    /** Is: the game's seconds since the plane set off, under 0: none. Which: counts the planes. False: nothing to
     * hear, Out stays as it was. */
    bool Run(float* Out, int32 Num, const FPlaneWay& W, double Is, int32 Which, float Rise,
             const FBooth8D::FHead& Head, float Gain, float Floor, bool bAround)
    {
        const double Long = double(Num / 2) / Rate;
        Still = Is == Was ? Still + Long : 0;
        Was = Is;
        if (Is < 0 || Num < 2)
        {
            T = -1;
            return false;
        }
        if (Which != Seen || T < 0)
        {
            Seen = Which;
            T = Is;
            Sound.Init(Rate, Rise);
        }
        else if (FMath::Abs(Is - T) > 6)
            T = Is;
        else
            T += FMath::Clamp(
                (Is - T) * .02, -.5 * Long,
                .5 * Long); // never faster than half a second a second, so the plane doesn't seem to fly backwards
        Sound.bHush = Still > 3;
        if (Sound.bHush && Sound.Fade <= 0)
            return false; // the game stands still, so the plane does too, and it comes back as softly
        const bool bHear = !FPlaneSound::Over(W, T);
        if (bHear)
            Sound.Run(Out, Num, W, T, Head, Gain, Floor, bAround);
        T += Long;
        return bHear;
    }
};
