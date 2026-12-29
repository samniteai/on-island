// The idea: the new song's first bassline lands on the beat where the old one's leaves, and that beat starts a new
// part of the old song. Its kick and hats run in before that, without their lows.
#pragma once
#include "CoreMinimal.h"
#include "BoothSong.h"
#include "Algo/BinarySearch.h"

struct FBoothBlend
{
    enum EHow : uint8
    {
        Normal,
        Hop,
        Again,
        Late
    }; // on its own, you pressed Next, back to a song from its start, and too late for a proper one

    double SpotBeat = 0, InBeat = 0, StartBeat = 0,
           SwapBeat = 0; // the new song: where it starts and where its bassline takes over. The old song: the same
                         // two moments. All counted in each song's own beats
    double Spot = 0, Start = 0, Swap = 0; // the new song's start, and in the old song when that happens and when
                                          // the basses swap, in seconds
    float Before = 32, After = 32,
          Q = 1; // beats of the old song from the start to the swap, and from there until it is gone. Q: beats of
                 // the new song in one of the old (a half or 2 if one is written at half speed)
    bool bFar = false, bCut = false;
    EHow How = Normal; // too far apart in speed to run together, and: in at once, with everything

    // ---- time and beats of one song
    static double Per(const FBoothSong& S) { return 60.0 / FMath::Max(60.f, S.Bpm); }

    static double BeatAt(const FBoothSong& S, double T)
    {
        const int32 N = S.Beats.Num();
        if (N < 2)
            return T / Per(S);
        const int32 I = FMath::Clamp(int32(Algo::UpperBound(S.Beats, T)) - 1, 0, N - 2);
        return I + (T - S.Beats[I]) / FMath::Max(.05, S.Beats[I + 1] - S.Beats[I]);
    }

    static double TimeAt(const FBoothSong& S, double B)
    {
        const int32 N = S.Beats.Num();
        if (N < 2)
            return B * Per(S);
        const int32 I = FMath::Clamp(FMath::FloorToInt32(B), 0, N - 2);
        return S.Beats[I] + (B - I) * FMath::Max(.05, S.Beats[I + 1] - S.Beats[I]);
    }

    static double Pace(const FBoothSong& S, double B)
    {
        const double P = Per(S);
        return FMath::Clamp((TimeAt(S, B + 32) - TimeAt(S, B)) / 32, P * .95, P * 1.05);
    } // seconds a beat takes from here on: a song played by hand isn't always as fast as its average

    static bool One(const FBoothSong& S, int32 K)
    {
        const int32 N = S.BeatNumber.Num();
        if (!N)
            return K % 4 == 0;
        if (K >= 0 && K < N)
            return S.BeatNumber[K] == 1;
        const int32 E = K < 0 ? 0 : N - 1;
        return ((K - E + S.BeatNumber[E] - 1) % 4 + 4) % 4 == 0;
    }

    static double BarBy(const FBoothSong& S, double B)
    {
        const int32 M = FMath::RoundToInt32(B);
        for (int32 D = 0; D < 4; ++D)
        {
            if (One(S, M - D))
                return M - D;
            if (One(S, M + D))
                return M + D;
        }
        return M;
    } // the nearest bar line

    static double BarFrom(const FBoothSong& S, double B)
    {
        const int32 M = FMath::CeilToInt32(B);
        for (int32 D = 0; D < 4; ++D)
            if (One(S, M + D))
                return M + D;
        return M;
    } // the next one

    static bool Grid(const FBoothSong& S)
    {
        return S.Bpm >= 60 && S.Beats.Num() > 64;
    } // somebody counted its beats. Without them there is nothing to wait for and nothing to match

    static bool Steady(const FBoothSong& S, double B)
    {
        for (int32 K = 0; K < 56; K += 8)
            if (FMath::Abs((TimeAt(S, B + K + 16) - TimeAt(S, B + K)) / 16 / Per(S) - 1) > .04)
                return false;
        return Grid(S);
    } // for the next 72 beats it is as fast as its label says. If not, there is no matching it: the beats would run
      // apart

    static double First(const FBoothSong& S) { return S.Beats.Num() ? FMath::Max(0.0, BarFrom(S, 0)) : 0; }

    // ---- the parts of the old song
    struct FPart
    {
        double A, Z;
        ESongPart Kind;
    };

    static bool Soft(ESongPart K) { return K == ESongPart::Breakdown || K == ESongPart::Build; }

    static TArray<FPart> Parts(const FBoothSong& S, double End)
    {
        TArray<FPart> R;
        for (const FSongPhrase& P : S.Phrases)
        {
            const double A = BarBy(S, BeatAt(S, P.Start));
            if (A >= End)
                break;
            if (R.Num() && A - R.Last().A < 1)
            {
                R.Last().Kind = P.Part;
                continue;
            }
            if (R.Num())
                R.Last().Z = A;
            R.Add({A, End, P.Part});
        }
        if (!R.Num())
            R.Add({First(S), End, ESongPart::Groove});
        return R;
    }

    static int32 PartOf(const TArray<FPart>& P, double B)
    {
        int32 I = 0;
        while (I + 1 < P.Num() && P[I + 1].A <= B + .5)
            ++I;
        return I;
    }

    /** The first beat from B on where a part begins, or 16, 32, 48... beats after it did. */
    static double Line(const TArray<FPart>& P, double B)
    {
        const int32 I = PartOf(P, B);
        const double L = P[I].A + 16 * FMath::Max(0.0, FMath::CeilToDouble((B - .5 - P[I].A) / 16));
        return I + 1 < P.Num() ? FMath::Min(L, P[I + 1].A) : L;
    }

    /** Where the music really stops. Many files end in a fade or in nothing. */
    static double EndOf(const FBoothSong& S)
    {
        const double Last = BeatAt(S, S.Seconds);
        const int32 Bars = FMath::FloorToInt32(Last / 4);
        if (Bars < 8 || S.Wave.Num() < 3)
            return Last;
        TArray<float> Loud;
        float All = 0, L, M, H;
        for (int32 K = 0; K < Bars; ++K)
        {
            const int32 A = TimeAt(S, K * 4) * S.WavePerSecond,
                        Z = FMath::Max(A + 1, int32(TimeAt(S, K * 4 + 4) * S.WavePerSecond));
            float Sum = 0;
            for (int32 I = A; I < Z; ++I)
            {
                S.Column(I, L, M, H);
                Sum += L + M + H;
            }
            Loud.Add(Sum / (Z - A));
            All += Loud.Last() / Bars;
        }
        int32 K = Bars;
        while (K > 8 && Loud[K - 1] < All * .4f)
            --K;
        return K == Bars ? Last : K * 4.0;
    }

    /** The best beat for the old song to give up its bass: where its bassline leaves for good, else where its last
     * part begins. Always on a line of 16 beats, never before its last drop has had its say. */
    static double Leave(const FBoothSong& S, const TArray<FPart>& P, double End)
    {
        double Drop = -1e9;
        for (const FPart& X : P)
            if (X.Kind == ESongPart::Drop)
                Drop = X.A;
        const double Most = End - 16, Out = S.MixOut > 0 && S.MixOut < S.Seconds - .5 ? BeatAt(S, S.MixOut) : 1e9;
        double At = 1e9;
        if (Out <= Most + 4 && Out >= Drop + 16)
        {
            At = Line(P, Out - 4);
            if (At > Out + 12.5 || At > Most + 8)
                At = BarBy(S, Out);
        } // up to three bars without any bass before the new one brings it back: that is how a DJ would tease it
        if (At > 1e8)
        {
            const FPart& Z = P.Last();
            if (Z.Kind == ESongPart::Outro && Z.A >= Drop + 32 && Z.A <= Most)
                At = Z.A;
            else
            {
                At = Line(P, End - 40);
                if (At > Most)
                    At = BarBy(S, End - 32);
            }
        }
        const FPart& In = P[PartOf(P, At)];
        if (Soft(In.Kind) && At > In.A + 1)
            At = In.A; // not in the middle of a break: where it begins
        if (At < Drop + 16 && Drop < End - 24 && At > Drop - 1)
            At = Line(P, Drop + 16);
        int32 I = PartOf(P, At - 1);
        if (Soft(P[I].Kind))
        {
            while (I > 0 && Soft(P[I - 1].Kind))
                --I;
            if (P[I].A > 96 && At - P[I].A < 160)
                At = P[I].A;
        } // nothing but a break before the end: the new song takes over where that break begins, not after it
        return FMath::Max(At, 0.0);
    }

    /** Where the new song's first bassline comes in, or a good guess if nobody found one. Far enough in that there
     * is an intro to blend with, or -1. */
    static double Arrive(const FBoothSong& S, double F)
    {
        if (S.BassIn > 0 && S.BassIn < S.Seconds * .75)
            return FMath::Max(F, BarBy(S, BeatAt(S, S.BassIn)));
        for (const FSongPhrase& P : S.Phrases)
        {
            const double A = BarBy(S, BeatAt(S, P.Start));
            if (P.Part == ESongPart::Drop && P.Start < S.Seconds * .75 && A > F + 1 && A < F + 260)
                return A;
        }
        return -1;
    }

    /** You set the start yourself: S0 is that beat, and this is where its bass comes in after it, or its drop. -1
     * if there is neither. */
    static double Yours(const FBoothSong& N, double Own, double In, double& S0)
    {
        S0 = FMath::Max(0.0, BeatAt(N, Own));
        if (In >= S0 - 1)
            return In;
        for (const FSongPhrase& X : N.Phrases)
        {
            const double A = BarBy(N, BeatAt(N, X.Start));
            if (X.Part == ESongPart::Drop && A >= S0 - 1)
                return A;
        }
        return -1;
    }

    /** The old song may not drop once more while it is on its way out. */
    void Clear(const TArray<FPart>& P)
    {
        for (const FPart& X : P)
            if (X.Kind == ESongPart::Drop && X.A > SwapBeat + .5 && X.A < SwapBeat + After)
                After = FMath::Max(4.0, X.A - SwapBeat);
    }

    // Count from the track's first actual downbeat. A pickup can make that beat 1, 2 or 3
    // in the file. An off-grid detector label must never move a later launch by a bar.
    static double Boundary(double Origin, double From, int32 Size)
    {
        return Origin + Size * FMath::Max(0., FMath::CeilToDouble((From - Origin) / Size));
    }

    static bool IsDrop(const TArray<FPart>& P, double Beat)
    {
        for (const FPart& X : P)
            if (X.Kind == ESongPart::Drop && FMath::Abs(X.A - Beat) < .25)
                return true;
        return false;
    }

    // The trigger and the bass handover are separate. Each is on the outgoing grid.
    // Only the new track's cue moves to align its bass. No silent one-beat head start.
    static FBoothBlend Make(const FBoothSong& O, const FBoothSong& N, double Now, float Tempo, double End,
                            EHow InHow, double Own = -1, bool bHurry = false, bool bLong = true)
    {
        FBoothBlend M;
        M.How = InHow;
        const double At = BeatAt(O, Now), Real = BeatAt(O, O.Seconds), Origin = First(O);
        const double F = First(N), Last = BeatAt(N, N.Seconds);
        const double Limit = FMath::Min(End, Real);
        // Let the room see the bass return before EOF tears down the outgoing deck.
        const double BlendLimit = FMath::Min(Limit, Real - 1.);
        const TArray<FPart> P = Parts(O, Limit);
        const bool Quick = InHow == Hop || InHow == Again;
        const double Obpm = O.Bpm * double(Tempo);
        M.bFar = N.Bpm <= 0 || Obpm <= 0;
        if (!M.bFar)
        {
            double R = Obpm / N.Bpm;
            while (R > 1.4)
                R /= 2;
            while (R < .7)
                R *= 2;
            M.bFar = FMath::Abs(R - 1) > .07;
            M.Q = N.Bpm * R / Obpm;
        }
        const double MinStart = At + .05;
        const double Next16 = Boundary(Origin, MinStart, 16);
        const double Next32 = Boundary(Origin, MinStart, 32);
        const double LeaveAt = Quick ? Next32 : Leave(O, P, Limit);
        double Go = bHurry ? Next16 : Next32;
        double Lead = bHurry ? 16. : 32.;
        const double Cue = Own >= 0 ? FMath::Max(0., BeatAt(N, Own)) : F;
        double Target = Arrive(N, F);
        if (Own >= 0 || InHow == Again)
            Target = -1;
        if (!Quick)
        {
            // Keep the last drop audible before an unattended outro. Prefer the closest
            // eight-bar boundary to the bass exit. Keep four bars for the outgoing tail.
            double Earliest = Next16;
            for (const FPart& X : P)
                if (X.Kind == ESongPart::Drop && X.A < LeaveAt)
                    Earliest = FMath::Max(Earliest, X.A + 32);
            double Best = 1e9;
            for (double B = Next16; B <= Limit - 4; B += 16)
            {
                if (B < Earliest || !One(O, FMath::RoundToInt32(B)))
                    continue;
                const double Cost = FMath::Abs(B - LeaveAt) + (B < Earliest + 16 ? 40 : 0) +
                                    (Boundary(Origin, B, 32) == B ? 0 : 10) + (B > Limit - 16 ? 12 : 0);
                if (Cost >= Best)
                    continue;
                Best = Cost;
                Lead = 0;
                for (double Span : {64., 32., 16.})
                {
                    if (B - Span < Earliest || (Span > 32 && (!bLong || Target - F < Span * M.Q - .1)))
                        continue;
                    if (Span > 16 && Target > F && Target - F < Span * M.Q - .1)
                        continue;
                    const FPart& X = P[PartOf(P, B - Span)];
                    if (Soft(X.Kind) && B - Span > X.A + .5)
                        continue;
                    Lead = Span;
                    break;
                }
                Go = B - Lead;
            }
            if (Best == 1e9)
            {
                M.How = Late;
                Lead = 0;
                Go = Real;
                for (double B = Next16; B <= Limit; B += 16)
                    if (One(O, FMath::RoundToInt32(B)))
                        Go = B;
            }
        }
        else if (!bHurry && Next16 < Next32 && IsDrop(P, Next32) && !M.bFar)
        {
            // A drop is exactly one half-phrase away from that earlier launch.
            Go = Next16;
            Lead = 16;
        }
        if (Quick && Go + 16 > BlendLimit && Next16 + 16 <= BlendLimit)
            Go = Next16;
        if (Quick && Go >= Limit && Next16 < Limit)
            Go = Next16;
        if (Quick && Go >= Real && Next16 < Real)
            Go = Next16;
        // If the file ends between lines, wait until the old deck actually stops.
        // Never launch on a partial bar to squeeze in another crossfade.
        while (Go < Real && !One(O, FMath::RoundToInt32(Go)))
            Go += 16;
        Go = FMath::Min(Go, Real);
        if (Quick && Lead > 16 && IsDrop(P, Go + 16) && !IsDrop(P, Go + 32))
            Lead = 16;
        if (Quick && Lead > 16 && Target > F && Target - F < Lead * M.Q - .1)
            Lead = 16;
        const double DesiredSwap = Go + Lead;
        if (Lead > 16 && (Go + Lead > BlendLimit || Last - Cue < Lead * M.Q + 1))
            Lead = 16;
        if (Go + Lead > BlendLimit || Last - Cue < 16 * M.Q + 1 || !One(O, FMath::RoundToInt32(Go + Lead)))
            Lead = 0;
        if (bLong && !M.bFar)
            M.bFar = !Steady(O, Go) || !Steady(N, Cue);
        if (M.bFar)
        {
            Lead = 0;
            if (Obpm > 0 && N.Bpm > 0)
                M.Q = N.Bpm / Obpm;
        }
        const double Q = M.Q;
        if (Own >= 0 && !M.bFar && Lead >= 16)
        {
            double Exact = Cue;
            const double Bass = Yours(N, Own, Arrive(N, F), Exact);
            if (Bass >= 0 && Bass < Cue + 2)
                Lead = 0;
            else if (Bass > Cue && FMath::Abs((Bass - Cue) / Q - 16) < .1)
                Lead = 16;
        }
        if (!Quick)
            Go = DesiredSwap - Lead;
        const bool MatchDrop = Quick && Own < 0 && InHow != Again && IsDrop(P, Go + Lead);
        if (MatchDrop)
        {
            // Prefer an actual early drop to a generic bass marker for a drop-to-drop mix.
            for (const FSongPhrase& X : N.Phrases)
                if (X.Part == ESongPart::Drop)
                {
                    const double D = BarBy(N, BeatAt(N, X.Start));
                    if (D >= F + Lead * Q && D < F + 192 && D < Last - 16)
                    {
                        Target = D;
                        break;
                    }
                }
        }
        double Spot = Cue;
        if (Target >= F + Lead * Q - .1 && Target < Last - 4 && One(N, FMath::RoundToInt32(Target - Lead * Q)))
        {
            // For a matched drop, count back from the drop itself. Otherwise avoid
            // starting the other record a stray bar into a phrase on a noisy label.
            const double StartIn = FMath::Max(F, Target - Lead * Q);
            const double Unit = M.bFar ? 16. : 16. * Q;
            Spot = MatchDrop ? StartIn : F + Unit * FMath::RoundToInt32((StartIn - F) / Unit);
            if (Spot + Lead * Q >= Last - 1 || !One(N, FMath::RoundToInt32(Spot)))
                Spot = F;
        }
        M.StartBeat = Go;
        M.SwapBeat = Go + Lead;
        M.Before = Lead;
        M.bCut = Lead == 0;
        M.SpotBeat = Spot;
        M.InBeat = Spot + Lead * Q;
        M.Spot = Own >= 0 ? Own : FMath::Clamp(TimeAt(N, Spot), 0., N.Seconds);
        M.Start = Go >= Real ? O.Seconds : TimeAt(O, Go);
        M.Swap = M.bCut ? M.Start : TimeAt(O, M.SwapBeat);
        M.After = M.bCut                                                   ? (M.bFar ? 1.f : 4.f)
                  : Quick || !bLong || Soft(P[PartOf(P, M.SwapBeat)].Kind) ? 16.f
                                                                           : 32.f;
        M.Clear(P);
        M.After = FMath::Max(1., FMath::Min3(double(M.After), Real - M.SwapBeat, (Last - M.InBeat) / Q - 4));
        return M;
    }

    static constexpr float LiftBeats = 12.f;

    bool HasLift() const { return !bCut && !bFar && Before >= LiftBeats; }

    float BassLift(float U) const
    {
        if (!HasLift() || U < -Before || U >= 0.f)
            return 0.f;
        return FMath::SmoothStep(-LiftBeats, -LiftBeats + 1.f, U);
    }

    struct FHands
    {
        float NewFade = 1, NewLow = 1, NewMid = 1, NewHigh = 1, OldFade = 1, OldLow = 1, OldMid = 1, OldHigh = 1;
    };

    /** U: beats of the old song since the swap, before it below 0. */
    FHands At(double U) const
    {
        FHands H;
        const float Rise = FMath::Clamp(Before * .5f, 1.f, 32.f),
                    Turn = FMath::SmoothStep(
                        -.75f, -.10f, float(U)); // the basses change hands between two kicks, in the last beat
                                                 // before the swap: the new bassline finds the lows empty
        H.NewFade =
            bCut ? FMath::SmoothStep(-.30f, -.06f, float(U)) : FMath::Clamp(float(U + Before) / Rise, 0.f, 1.f);
        H.NewLow = Turn;
        H.OldLow = 1 - Turn;
        H.NewMid = FMath::Lerp(.70f, 1.f, Turn);
        H.NewHigh = FMath::Lerp(.80f, 1.f, Turn); // it steps forward when its bass comes
        const float Gone = FMath::Clamp(float(U) / FMath::Max(1.f, After), 0.f, 1.f),
                    Dim = FMath::SmoothStep(-.5f, FMath::Min(4.f, After * .5f), float(U));
        H.OldFade = 1 - FMath::Clamp((Gone - .1f) / .9f, 0.f, 1.f);
        H.OldMid = FMath::Lerp(1.f, .70f, Dim);
        H.OldHigh = FMath::Lerp(1.f, .85f, Dim);
        return H;
    }
};
