#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "BoothArc.h"
#include "BoothAccents.h"

namespace BoothPattern
{
    inline constexpr int Ticks = 48, Tones = 32, Bands = 40,
                         Bar = Ticks * 4; // a beat is cut in 48 ticks (10 ms at 125 bpm). 32 tones, 6 to the octave
                                          // from 40 Hz, then wide bands

    enum
    {
        WLow = 32,
        WMid,
        WUp,
        WNone,
        Body,
        Snap,
        Air,
        All
    }; // 35-120 Hz, 120-400, 400-1500; 1-2.6 kHz, 2.6-6 kHz, 7 kHz up

    typedef std::vector<float> FLine;

    /** Beat counts from the song's first beat, 0. Keep: 1 the note is in the version of at most 5 a second, 2 in
     * the one of at most 2 a second. Back and Next: the nearest such note at or before this one, and the first
     * after it. */
    struct FNote
    {
        double Beat = 0;
        float Strong = 0, Long = 0;
        int Step = 0, Part = 0, Back[2] = {-1, -1}, Next[2] = {-1, -1};
        uint8_t Keep = 0;
    };
    struct FLane;

    struct FPart
    {
        double From = 0, To = 0, Since = 0;
        int Steps = 0, Bars = 0;
        float Sure = 0, Loud = 0;
        inline float Rate(const FLane& L, double Beat) const;
    }; // a stretch in which one pattern repeats

    struct FLane
    {
        std::vector<FNote> Notes;
        std::vector<FPart> Parts;
    };

    inline float FPart::Rate(const FLane& L, double Beat) const // hits a beat, over the five around this moment
    {
        const int N = int(L.Notes.size());
        int A = int(std::upper_bound(L.Notes.begin(), L.Notes.end(), Beat,
                                     [](double B, const FNote& X) { return B < X.Beat; }) -
                    L.Notes.begin()) -
                1,
            Z = A;
        if (A < 0)
            A = Z = 0;
        for (int K = 0; K < 2; ++K)
        {
            if (A > 0 && L.Notes[A - 1].Beat >= From)
                --A;
            if (Z + 1 < N && L.Notes[Z + 1].Beat < To)
                ++Z;
        }
        return Z > A ? float((Z - A) / std::max(.05, L.Notes[Z].Beat - L.Notes[A].Beat)) : 0.f;
    }

    struct FPattern
    {
        FLane Kick, Bass, Pluck, Snare, Roll;
        double Off = 0;
        FBoothAccentTrack Accents;
    };

    /** Many second-order filters side by side, twice over. The compiler makes one instruction do four of them. */
    template <int N> struct FBank
    {
        float B0[2][N] = {}, B1[2][N] = {}, B2[2][N] = {}, A1[2][N] = {}, A2[2][N] = {}, Z1[2][N] = {},
              Z2[2][N] = {}, Y[N] = {}, Sum[N] = {};
        double Late[N] = {};

        void Set(int K, int Stage, int Kind, double F, double Q,
                 double Rate) // Kind: 0 low pass, 1 high pass, 2 band pass
        {
            F = std::min(F, Rate * .47);
            const double W = 2 * 3.14159265358979323846 * F / Rate, Co = std::cos(W), Al = std::sin(W) / (2 * Q),
                         A0 = 1 + Al, S = Kind == 0 ? 1 - Co : 1 + Co;
            B0[Stage][K] = float((Kind == 2 ? Al : S / 2) / A0);
            B1[Stage][K] = float(Kind == 2 ? 0 : (Kind == 0 ? S : -S) / A0);
            B2[Stage][K] = float(Kind == 2 ? -Al / A0 : S / 2 / A0);
            A1[Stage][K] = float(-2 * Co / A0);
            A2[Stage][K] = float((1 - Al) / A0);
            if (Kind == 2)
                Late[K] += Q / (3.14159265358979323846 * F);
            else if (Kind == 0)
                Late[K] += .22 / F; // seconds a sound comes out later than it went in
        }

        void Run(float X)
        {
            for (int K = 0; K < N; ++K)
            {
                const float O = B0[0][K] * X + Z1[0][K];
                Z1[0][K] = B1[0][K] * X - A1[0][K] * O + Z2[0][K];
                Z2[0][K] = B2[0][K] * X - A2[0][K] * O;
                const float P = B0[1][K] * O + Z1[1][K];
                Z1[1][K] = B1[1][K] * O - A1[1][K] * P + Z2[1][K];
                Z2[1][K] = B2[1][K] * O - A2[1][K] * P;
                Y[K] = P;
                Sum[K] += P * P;
            }
        }
    };

    inline float Log2(float X)
    {
        int32_t I;
        std::memcpy(&I, &X, 4);
        const float E = float((I >> 23) - 127);
        I = (I & 0x7fffff) | 0x3f800000;
        float M;
        std::memcpy(&M, &I, 4);
        return E + (-1.7417939f + (2.8212026f + (-1.4699568f + (.44717955f - .056570851f * M) * M) * M) * M);
    }

    inline float Db(float E)
    {
        return 3.0103f * Log2(E + 1e-10f);
    }

    inline float Pct(FLine X, double P)
    {
        if (X.empty())
            return 0;
        const size_t I = std::min(X.size() - 1, size_t(P / 100 * double(X.size() - 1) + .5));
        std::nth_element(X.begin(), X.begin() + long(I), X.end());
        return X[I];
    }

    /** Where a sound really begins, finer than a tick: the tick with the steepest rise near T, moved by how much of
     * it, and of the one before, is already full. Line: plain energy. */
    inline float Onset(const FLine& Line, int T, int Wide)
    {
        const int N = int(Line.size());
        int Best = T;
        float Most = 0;
        const auto E = [&](int I) {
            return Line[size_t(std::clamp(I, 0, N - 1))];
        };
        for (int I = T - Wide; I <= T + Wide; ++I)
        {
            const float J = (Db(std::max(E(I), E(I + 1))) - Db(.5f * (E(I - 1) + E(I - 2)) + 1e-9f)) *
                            (1 - .05f * float(std::abs(I - T)));
            if (J > Most)
            {
                Most = J;
                Best = I;
            }
        }
        if (Most < 1.5f)
            return float(T);
        const float Bg = std::min(E(Best - 2), E(Best - 3)), Full = std::max(E(Best), E(Best + 1));
        if (Full <= Bg)
            return float(T);
        const auto Share = [&](int I) {
            return std::clamp((E(I) - Bg) / (Full - Bg), 0.f, 1.f);
        };
        return float(Best + 1) - Share(Best) - .5f * Share(Best - 1);
    }

    inline float Ramp(float X, float A, float B)
    {
        return std::clamp((X - A) / (B - A), 0.f, 1.f);
    }

    /** The song on its own beats: energy per tick and band. */
    struct FEar
    {
        int Beats = 0, N = 0;
        std::vector<float> E;
        std::vector<double> At;
        double Bps = 2;
        bool bFine = true; // At: seconds of every beat, and one more

        float* Row(int T) { return &E[size_t(T) * Bands]; }

        const float* Row(int T) const { return &E[size_t(T) * Bands]; }

        double Sec(double Tick) const
        {
            const double B = Tick / Ticks;
            const int I = std::clamp(int(std::floor(B)), 0, Beats - 1);
            return At[I] + (B - I) * (At[I + 1] - At[I]);
        }
    };

    inline FEar Listen(const int16_t* Pcm, int64_t Frames, int Channels, int Rate, const std::vector<double>& Beats,
                       bool (*Cancelled)() = nullptr)
    {
        FEar R;
        R.Beats = int(Beats.size());
        R.N = R.Beats * Ticks;
        R.At = Beats;
        R.At.push_back(2 * Beats.back() - Beats[Beats.size() - 2]);
        R.Bps = (R.Beats - 1) / std::max(1., Beats.back() - Beats[0]);
        R.E.assign(size_t(R.N) * Bands, 0.f);
        const int Step = std::max(1, int(std::lround(Rate / 22050.)));
        const double Hi = double(Rate) / Step, Lo = Hi / 4;
        static constexpr int Hop = 32;
        const int64_t Most = Frames / Step, Rows = Most / (Hop * 4);
        if (Rows < 8)
            return R;
        FBank<4> A;
        A.Set(0, 0, 0, 1900, .5412, Hi);
        A.Set(0, 1, 0, 1900, 1.3066, Hi);
        A.Set(1, 0, 1, 1000, .7, Hi);
        A.Set(1, 1, 0, 2600, .7, Hi);
        A.Set(2, 0, 1, 2600, .7, Hi);
        A.Set(2, 1, 0, 6000, .7, Hi);
        A.Set(3, 0, 1, 7000, .5412, Hi);
        A.Set(3, 1, 1, 7000, 1.3066, Hi);
        FBank<36> B;
        for (int K = 0; K < Tones; ++K)
        {
            const double F = 40 * std::pow(2., K / 6.);
            B.Set(K, 0, 2, F, 4, Lo);
            B.Set(K, 1, 2, F, 4, Lo);
        }
        B.Set(WLow, 0, 1, 35, .7, Lo);
        B.Set(WLow, 1, 0, 120, .7, Lo);
        B.Set(WMid, 0, 1, 120, .7, Lo);
        B.Set(WMid, 1, 0, 400, .7, Lo);
        B.Set(WUp, 0, 1, 400, .7, Lo);
        B.Set(WUp, 1, 0, 1500, .7, Lo);
        std::vector<float> G(size_t(Rows) * Bands, 0.f);
        const float Unit = 1.f / 32768 / Channels / Step;
        const int16_t* P = Pcm;
        for (int64_t Q = 0; Q < Rows; ++Q)
        {
            if (Cancelled && (Q & 255) == 0 && Cancelled())
                return {};
            for (int J = 0; J < Hop; ++J)
            {
                for (int S = 0; S < 4; ++S)
                {
                    int V = 0;
                    for (int I = 0; I < Step * Channels; ++I)
                        V += P[I];
                    P += Step * Channels;
                    A.Run(float(V) * Unit + 1e-12f);
                }
                B.Run(A.Y[0]);
            }
            float* O = &G[size_t(Q) * Bands];
            for (int K = 0; K < 36; ++K)
            {
                O[K] = B.Sum[K] / Hop;
                B.Sum[K] = 0;
            }
            for (int K = 1; K < 4; ++K)
            {
                O[Body + K - 1] = A.Sum[K] / (Hop * 4);
                A.Sum[K] = 0;
            }
        }
        const double PerRow = Hop * 4 / Hi;
        std::vector<double> Edge(R.N + 1);
        for (int T = 0; T <= R.N; ++T)
            Edge[T] = R.Sec(T) / PerRow;
        for (int K = 0; K < Bands; ++K) // every band read a little later, by as much as its filter is late, so all
                                        // of them agree about when
        {
            const double Late =
                (K < 36 ? B.Late[K] + A.Late[0] : A.Late[K - Body + 1 < 4 ? K - Body + 1 : 0]) / PerRow;
            if (K == WNone || K == All)
                continue;
            for (int T = 0; T < R.N; ++T)
            {
                const double F = std::clamp(Edge[T] + Late, 0., double(Rows)),
                             U = std::clamp(Edge[T + 1] + Late, 0., double(Rows));
                if (U <= F)
                    continue;
                double S = 0;
                for (int64_t I = int64_t(F); I < Rows && double(I) < U; ++I)
                    S += (std::min(U, double(I + 1)) - std::max(F, double(I))) * G[size_t(I) * Bands + K];
                R.E[size_t(T) * Bands + K] = float(S / (U - F));
            }
        }
        return R;
    }

    /** The same from rekordbox's own waveform (3 bytes a column: low, mid, high), for a song whose sound is not
     * loaded. Enough for kicks, snares and a rough bassline. */
    inline FEar Listen(const uint8_t* Wave, int64_t Columns, double PerSecond, const std::vector<double>& Beats)
    {
        FEar R;
        R.Beats = int(Beats.size());
        R.N = R.Beats * Ticks;
        R.At = Beats;
        R.At.push_back(2 * Beats.back() - Beats[Beats.size() - 2]);
        R.Bps = (R.Beats - 1) / std::max(1., Beats.back() - Beats[0]);
        R.E.assign(size_t(R.N) * Bands, 0.f);
        R.bFine = false;
        (void)Wave;
        (void)Columns;
        (void)PerSecond;
        return R;
    }

    /** One bar and where it lies. Phase: which of four bars, counted from the song's own 32 beat grid, so the same
     * line has the same place everywhere in the song. Edge: how likely something new starts here, 0 to 3. */
    struct FBar
    {
        int Beat, Phase, Edge;
    };

    inline std::vector<FBar> BarsOf(const std::vector<uint8_t>& Number, const BoothArc::FArc& Arc)
    {
        std::vector<FBar> R;
        const int N = int(Number.size());
        for (int I = 0; I + 3 < N;)
        {
            if (Number[I] != 1)
            {
                ++I;
                continue;
            }
            const int D = I - Arc.Grid, Block = (D >= 0 ? D / 4 : -((3 - D) / 4));
            int Edge = ((Block % 8) + 8) % 8 == 0 ? 3 : Block % 4 == 0 ? 2 : Block % 2 == 0 ? 1 : 0;
            for (const auto& Dr : Arc.Drops)
                if (std::abs(Dr.Beat - I) < 2 || std::abs(Dr.Break - I) < 2)
                    Edge = 3;
            if (std::abs(Arc.BassIn - I) < 2 || std::abs(Arc.MixOut - I) < 2)
                Edge = 3;
            R.push_back({I, ((Block % 4) + 4) % 4, Edge});
            I += 4;
        }
        return R;
    }

    /** Finds what repeats in one line of onsets. New: how much something starts at each tick, about 1 for a normal
     * note. Loud: how loud the lane is, dB below its own loud level (0 or less), long after the start of a note
     * too. */
    struct FTaste
    {
        float Least = .34f, Same = .6f, Quiet = -60;
        int Snap = 2, Reach = 9;
    }; // Least: how clear a note must be, Same: in how many of the repeats, Quiet: patterns softer than this (dB)
       // don't count, Snap: ticks from a kick that count as on it, Reach: how many ticks in the note is at its
       // loudest

    struct FStep
    {
        float Tick = 0, New = 0, Loud = 0, Long = .25f, Share = 0;
    };

    inline FLane Fold(const FEar& S, const std::vector<FBar>& Bs, const FLine& New, const FLine& Loud,
                      const FLine& Sharp, const FTaste& Taste, const FLine& Hits)
    {
        static constexpr int Cells = 48, Per = Bar / Cells, Most = 40;
        const int M = int(Bs.size());
        FLane R;
        if (M < 2)
            return R;
        const auto At = [&](const FLine& L, int T) {
            return T >= 0 && T < S.N ? L[T] : 0.f;
        };
        std::vector<float> V(size_t(M) * Cells, 0.f);
        for (int B = 0; B < M; ++B)
            for (int C = 0; C < Cells; ++C)
            {
                float X = 0;
                for (int T = 0; T < Per; ++T)
                    X = std::max(X, At(New, Bs[B].Beat * Ticks + C * Per + T - Per / 2));
                V[size_t(B) * Cells + C] = Ramp(X, .16f, .52f);
            }
        std::vector<float> W(V.size());
        for (int B = 0; B < M; ++B)
            for (int C = 0; C < Cells; ++C)
            {
                const auto Q = [&](int D) {
                    const int I = B * Cells + C + D;
                    return I >= 0 && I < M * Cells ? V[size_t(I)] : 0.f;
                };
                W[size_t(B) * Cells + C] = std::max({Q(0), .6f * Q(-1), .6f * Q(1)});
            } // blurred a little, so a note that comes a hair early is still the same note
        // the cheapest way to cut the song into stretches that repeat themselves every 1, 2 or 4 bars. A new
        // stretch costs something, a longer pattern costs something, and every note that isn't where the pattern
        // has it costs what it weighs
        FLine Apart;
        for (int B = 0; B + 4 < M; ++B)
        {
            float X = 0, Any = 0;
            for (int C = 0; C < Cells; ++C)
            {
                const float A = W[size_t(B) * Cells + C], Z = W[size_t(B + 4) * Cells + C];
                X += (A - Z) * (A - Z) / 2;
                Any += A * A;
            }
            if (Any > .5f)
                Apart.push_back(X);
        }
        const float Noise = std::clamp(Pct(Apart, 40), .15f, 4.f),
                    PerBar = .35f + 1.3f * Noise; // how much one bar differs from the one four bars on, just so:
                                                  // what a pattern must win by to be worth having
        std::vector<float> Best(M + 1, 1e18f);
        std::vector<int> From(M + 1, 0), Len(M + 1, 1);
        Best[0] = 0;
        static const float Border[4] = {3.4f, 2.8f, 2.2f, 1.6f};
        for (int I = 0; I < M; ++I)
            for (int P = 1; P <= 4; P *= 2)
            {
                float Sum[4][Cells] = {}, Sq = 0, Fit[4] = {};
                int Count[4] = {};
                for (int J = I; J < M && J < I + Most; ++J)
                {
                    if (J > I && Bs[J].Beat != Bs[J - 1].Beat + 4)
                        break;
                    const int Q = Bs[J].Phase % P;
                    const float* X = &W[size_t(J) * Cells];
                    float F = 0;
                    for (int C = 0; C < Cells; ++C)
                    {
                        Sq += X[C] * X[C];
                        Sum[Q][C] += X[C];
                        F += Sum[Q][C] * Sum[Q][C];
                    }
                    Fit[Q] = F / float(++Count[Q]);
                    if (J + 1 - I < P)
                        continue;
                    const float Cost = Best[I] + Sq - Fit[0] - Fit[1] - Fit[2] - Fit[3] +
                                       (.6f + .4f * Noise) * Border[Bs[I].Edge] + PerBar * float(P);
                    if (Cost < Best[J + 1])
                    {
                        Best[J + 1] = Cost;
                        From[J + 1] = I;
                        Len[J + 1] = P;
                    }
                }
            }

        struct FCut
        {
            int A, B, P;
        };

        std::vector<FCut> Cuts;
        for (int J = M; J > 0; J = From[J])
            Cuts.push_back({From[J], J, Len[J]});
        std::reverse(Cuts.begin(), Cuts.end());
        std::vector<FStep> Old;
        int OldP = 0;
        double OldEnd = -1;
        for (const FCut& C : Cuts)
        {
            const int P = C.P, Reps = (C.B - C.A) / P;
            if (Reps < 2 || C.B - C.A < 3)
            {
                Old.clear();
                continue;
            }
            std::vector<FStep> Steps;
            FLine Med(size_t(P) * Bar, 0.f), X;
            std::vector<int> Of[4];
            for (int B = C.A; B < C.B; ++B)
                Of[Bs[B].Phase % P].push_back(Bs[B].Beat * Ticks);
            const auto Peak = [&](int T, int W2) {
                float Y = 0;
                for (int D = -W2; D <= W2; ++D)
                    Y = std::max(Y, At(New, T + D));
                return Y;
            };
            for (int Q = 0; Q < P; ++Q)
                for (int T = 0; T < Bar; ++T)
                {
                    X.clear();
                    for (int F : Of[Q])
                        X.push_back(Peak(F + T, 1));
                    std::sort(X.begin(), X.end());
                    Med[size_t(Q) * Bar + T] = X.empty() ? 0 : X[size_t(float(X.size()) * .45f)];
                }
            const int Z = P * Bar;
            const auto Me = [&](int T) {
                return Med[size_t((T % Z + Z) % Z)];
            };
            for (int T = 0; T < Z; ++T)
            {
                if (Me(T) < Taste.Least)
                    continue;
                bool bTop = true;
                for (int D = 1; D <= 7 && bTop; ++D)
                    bTop = Me(T) > Me(T - D) && Me(T) >= Me(T + D);
                if (!bTop)
                    continue;
                int Flat = 0;
                while (Flat < 7 && Me(T + Flat + 1) >= Me(T) * .999f)
                    ++Flat;
                const int Mid = T + Flat / 2;
                FStep N;
                int Good = 0;
                FLine Offs, News, Louds, Longs;
                const std::vector<int>& F = Of[Mid / Bar % P];
                for (int B : F)
                {
                    const int A = B + Mid % Bar;
                    int Top = 0;
                    float Y = 0;
                    for (int D = -4; D <= 4; ++D)
                        if (At(New, A + D) > Y)
                        {
                            Y = At(New, A + D);
                            Top = D;
                        }
                    if (Y < .5f * Me(T))
                        continue;
                    ++Good;
                    if (Sharp.empty())
                    {
                        float Sum = 0, Mass = 0;
                        for (int D = -3; D <= 3; ++D)
                        {
                            const float V2 = At(New, A + Top + D);
                            Sum += V2 * float(D);
                            Mass += V2;
                        }
                        Offs.push_back(float(Top) + (Mass > 0 ? Sum / Mass : 0.f));
                    }
                    else
                        Offs.push_back(Onset(Sharp, A + Top, 4) - float(A));
                    News.push_back(Y);
                    float Ld = -60;
                    for (int D = 1; D < Taste.Reach; ++D)
                        Ld = std::max(Ld, At(Loud, A + D));
                    Louds.push_back(Ld);
                    int E = 6;
                    while (E < Bar && At(Loud, A + E) > Ld - 9)
                        ++E;
                    Longs.push_back(float(E) / Ticks);
                }
                N.Share = float(Good) / float(std::max<size_t>(1, F.size()));
                if (N.Share < Taste.Same)
                    continue;
                N.Tick = float(Mid) + Pct(Offs, 50);
                N.New = Pct(News, 50);
                N.Loud = Pct(Louds, 50);
                N.Long = Pct(Longs, 50);
                Steps.push_back(N);
            }
            {
                float Peak2 = -60;
                for (const FStep& A : Steps)
                    Peak2 = std::max(Peak2, A.Loud);
                if (Peak2 < Taste.Quiet)
                    Steps.clear();
            }
            std::sort(Steps.begin(), Steps.end(), [](const FStep& A, const FStep& B) { return A.Tick < B.Tick; });
            if (Steps.empty())
            {
                Old.clear();
                continue;
            }
            for (size_t I = 0; I < Steps.size(); ++I)
            {
                FStep& A = Steps[I];
                for (float H : Hits)
                    if (const float Z2 = float(Bar) * std::floor((A.Tick - H) / float(Bar) + .5f);
                        std::abs(A.Tick - H - Z2) <= float(Taste.Snap))
                    {
                        A.Tick = H + Z2;
                        break;
                    }
            }
            for (size_t I = 0; I < Steps.size(); ++I)
            {
                const float To =
                    (I + 1 < Steps.size() ? Steps[I + 1].Tick : Steps[0].Tick + float(Z)) - Steps[I].Tick;
                Steps[I].Long = std::min(Steps[I].Long, To / Ticks);
            }
            // the same notes as just before, only cut in two by the song's grid? then it is still the same pattern
            bool bSame = OldP == P && Old.size() == Steps.size() && OldEnd == Bs[C.A].Beat;
            for (size_t I = 0; bSame && I < Steps.size(); ++I)
                bSame = std::abs(Old[I].Tick - Steps[I].Tick) < 5;
            FPart Pt;
            Pt.Bars = P;
            Pt.Steps = int(Steps.size());
            Pt.From = Bs[C.A].Beat;
            Pt.To = Bs[C.B - 1].Beat + 4;
            Pt.Since = bSame ? R.Parts.back().Since : Pt.From;
            float Sure = 0;
            int Want = 0;
            const int Me2 = int(R.Parts.size());
            const size_t First = R.Notes.size();
            for (int B = C.A; B < C.B; ++B)
            {
                float Hit = 0, Tot = 0;
                const float* Y = &V[size_t(B) * Cells];
                for (int K = 0; K < Cells; ++K)
                    Tot += Y[K];
                for (int I = 0; I < int(Steps.size()); ++I)
                {
                    const FStep& N = Steps[I];
                    int Q = int(std::floor((N.Tick + 6) / Bar));
                    if (((Q % P) + P) % P != Bs[B].Phase % P)
                        continue;
                    const float In = N.Tick - float(Q * Bar);
                    const int A = Bs[B].Beat * Ticks + int(std::lround(In));
                    const float Y2 = Peak(A, 4);
                    float Ld = -60;
                    for (int D = 1; D < Taste.Reach; ++D)
                        Ld = std::max(Ld, At(Loud, A + D));
                    ++Want;
                    const bool bHere = Y2 > .4f * N.New || (Y2 > .15f * N.New && Ld > N.Loud - 5);
                    if (!bHere)
                        continue;
                    Hit += Y2;
                    FNote O;
                    O.Beat = Bs[B].Beat + double(In) / Ticks;
                    O.Strong = std::clamp(1 + (.7f * N.Loud + .3f * std::clamp(Ld, N.Loud - 12, N.Loud + 4)) / 24,
                                          .12f, 1.f);
                    O.Long = std::max(.08f, N.Long);
                    O.Step = I;
                    O.Part = Me2;
                    R.Notes.push_back(O);
                }
                Sure += Tot > .01f ? std::min(1.f, Hit / Tot) : 0;
            }
            const int Got = int(R.Notes.size() - First);
            if (Got < 3 || Got * 2 < Want)
            {
                R.Notes.resize(First);
                Old.clear();
                continue;
            }
            Pt.Sure = std::min(1.f, float(Got) / float(std::max(1, Want)) * (.4f + .6f * Sure / float(C.B - C.A)));
            for (const FStep& N : Steps)
                Pt.Loud = std::max(Pt.Loud, 1 + N.Loud / 24);
            Pt.Loud = std::clamp(Pt.Loud, 0.f, 1.f);
            double Early = Pt.From;
            for (size_t I = First; I < R.Notes.size(); ++I)
                Early = std::min(Early, R.Notes[I].Beat);
            if (!bSame)
                Pt.Since = Early;
            Pt.From = Early;
            if (R.Parts.size())
                R.Parts.back().To = std::min(R.Parts.back().To, Early);
            R.Parts.push_back(Pt);
            Old = Steps;
            OldP = P;
            OldEnd = Pt.To;
        }
        std::sort(R.Notes.begin(), R.Notes.end(), [](const FNote& A, const FNote& B) { return A.Beat < B.Beat; });
        return R;
    }

    /** Chooses the notes for big light: at least Gap seconds apart, the strong ones and the ones on the beat first,
     * the same ones in every repeat. */
    inline void Thin(FLane& L, const FEar& S, bool bRoll)
    {
        static const double Gap[2] = {.2, .5};
        const int N = int(L.Notes.size());
        for (FNote& A : L.Notes)
            A.Keep = 0;
        for (int Which = 0; Which < 2; ++Which)
        {
            for (int P = 0; P < int(L.Parts.size()); ++P)
            {
                const FPart& Pt = L.Parts[P];
                if (bRoll)
                    continue;
                const int Z = std::max(1, Pt.Bars * 4);

                struct FCand
                {
                    double Beat, Worth;
                    int Step;
                };

                std::vector<FCand> C(Pt.Steps, {-1, 0, 0});
                double Bps = 0;
                const int F = std::clamp(int(Pt.From), 0, S.Beats - 1), T = std::clamp(int(Pt.To), F + 1, S.Beats);
                for (int B = F; B < T; ++B)
                    Bps = std::max(Bps, 1 / std::max(.05, S.At[B + 1] - S.At[B]));
                for (const FNote& A : L.Notes)
                    if (A.Part == P && A.Step < Pt.Steps && C[A.Step].Beat < 0)
                    {
                        const double Q = std::fmod(A.Beat - Pt.From + 1024 * Z, Z),
                                     Off = std::abs(Q - std::round(Q)), Half = std::abs(2 * Q - std::round(2 * Q));
                        C[A.Step] = {Q,
                                     A.Strong + std::min(.5f, A.Long) * .3 +
                                         (Off < .06    ? .3
                                          : Half < .12 ? .1
                                                       : 0) +
                                         (Off < .06 && int(std::round(Q)) % 4 == 0 ? .15 : 0) +
                                         (Off < .06 && int(std::round(Q)) % 2 == 0 ? .06 : 0),
                                     A.Step};
                    }
                std::sort(C.begin(), C.end(), [](const FCand& A, const FCand& B) { return A.Worth > B.Worth; });
                std::vector<double> In;
                std::vector<uint8_t> Ok(Pt.Steps, 0);
                for (const FCand& A : C)
                {
                    if (A.Beat < 0)
                        continue;
                    bool bFree = true;
                    for (double B : In)
                    {
                        const double D = std::abs(A.Beat - B);
                        if (std::min(D, Z - D) < Gap[Which] * Bps - 1e-6)
                            bFree = false;
                    }
                    if (bFree)
                    {
                        In.push_back(A.Beat);
                        Ok[A.Step] = 1;
                    }
                }
                for (FNote& A : L.Notes)
                    if (A.Part == P && A.Step < Pt.Steps && Ok[A.Step])
                        A.Keep |= uint8_t(1 << Which);
            }
            double Last = -1e9;
            for (FNote& A : L.Notes)
            {
                const double T = S.Sec(A.Beat * Ticks);
                if (bRoll)
                {
                    if (T - Last >= Gap[Which] - 1e-4)
                        A.Keep |= uint8_t(1 << Which);
                }
                else if ((A.Keep >> Which & 1) && T - Last < Gap[Which] - .004)
                    A.Keep &= uint8_t(~(1 << Which));
                if (A.Keep >> Which & 1)
                    Last = T;
            } // where one pattern meets the next, two kept notes may still sit too close
            int K = -1;
            for (int I = 0; I < N; ++I)
            {
                if (L.Notes[I].Keep >> Which & 1)
                    K = I;
                L.Notes[I].Back[Which] = K;
            }
            K = -1;
            for (int I = N - 1; I >= 0; --I)
            {
                L.Notes[I].Next[Which] = K;
                if (L.Notes[I].Keep >> Which & 1)
                    K = I;
            }
        }
    }

    /** Hits like a machine: for every beat, does the same wide sound (a kick, even with its lows filtered out, or a
     * snare, not a melody) come 2, 3, 4, 6 or 8 times, evenly? Gives that number, or 0. */
    inline std::vector<uint8_t> Trains(const FEar& S, const std::vector<float>& D, float Off)
    {
        static constexpr int A = 7, Num = 27;
        const int N = S.N;
        std::vector<float> J(size_t(N) * Num, 0.f);
        FLine U(N, 0.f);
        const auto Src = [](int K) {
            return K < 25 ? A + K : K == 25 ? int(Body) : int(Snap);
        }; // 90 Hz to 1.4 kHz, and the two wide bands above
        for (int T = 3; T < N - 2; ++T)
        {
            float Sum = 0;
            for (int K = 0; K < Num; ++K)
            {
                const int B = Src(K);
                const float* X = &D[size_t(T) * Bands];
                Sum += J[size_t(T) * Num + K] = std::clamp(
                    std::max(X[B], X[B + Bands]) - .5f * (X[B - 2 * Bands] + X[B - 3 * Bands]), 0.f, 18.f);
            }
            U[T] = Sum / Num;
        }
        std::vector<uint8_t> R(S.Beats, 0);
        for (int B = 0; B + 1 < S.Beats; ++B)
            for (int Rate : {8, 6, 4, 3, 2})
            {
                const float Gap = float(Ticks) / float(Rate);
                int At[9];
                float Least = 99, Mean = 0, Middle = 0;
                for (int K = 0; K < Rate; ++K)
                {
                    const int T = int(std::lround(float(B * Ticks) + Off + float(K) * Gap));
                    int Top = T;
                    for (int Q = -2; Q <= 2; ++Q)
                        if (T + Q > 0 && T + Q < N && U[size_t(T + Q)] > U[size_t(std::clamp(Top, 0, N - 1))])
                            Top = T + Q;
                    At[K] = std::clamp(Top, 0, N - 1);
                    const float V = U[size_t(At[K])];
                    Least = std::min(Least, V);
                    Mean += V / float(Rate);
                    const int M = std::clamp(int(std::lround(float(T) + Gap / 2)), 0, N - 1);
                    Middle += U[size_t(M)] / float(Rate);
                }
                if (Least < (Rate > 5 ? 1.6f : 2.5f) || Least < .45f * Mean ||
                    Middle > (Rate > 5 ? .6f : .5f) * Mean)
                    continue;
                float Avg[Num] = {}, Most = 0, Same = 0, AA = 0;
                for (int I = 0; I < Num; ++I)
                {
                    for (int K = 0; K < Rate; ++K)
                        Avg[I] += J[size_t(At[K]) * Num + I] / float(Rate);
                    Most = std::max(Most, Avg[I]);
                    AA += Avg[I] * Avg[I];
                }
                int Wide = 0;
                for (float V : Avg)
                    Wide += V > .35f * Most;
                for (int K = 0; K < Rate; ++K)
                {
                    float XY = 0, XX = 0;
                    for (int I = 0; I < Num; ++I)
                    {
                        const float V = J[size_t(At[K]) * Num + I];
                        XY += V * Avg[I];
                        XX += V * V;
                    }
                    Same += XY / std::sqrt(std::max(1e-6f, XX * AA)) / float(Rate);
                }
                float Lo2 = 99, Hi2 = -99;
                for (int K = 0; K < Rate; ++K)
                {
                    float V = -99;
                    for (int Q = 0; Q < 3; ++Q)
                    {
                        const float* X = &D[size_t(std::min(N - 1, At[K] + Q)) * Bands];
                        V = std::max({V, X[WMid], X[WUp], X[Body]});
                    }
                    Lo2 = std::min(Lo2, V);
                    Hi2 = std::max(Hi2, V);
                }
                if (Wide >= 9 && Same > (Rate > 5 ? .7f : .85f) &&
                    Hi2 - Lo2 < (Rate > 6   ? 9.f
                                 : Rate > 2 ? 5.f
                                            : 3.f))
                {
                    R[B] = uint8_t(Rate);
                    break;
                } // a machine hits equally hard every time, a groove doesn't
            }
        for (int B = 1; B + 1 < S.Beats; ++B)
            if (R[B - 1] && R[B - 1] == R[B + 1])
                R[B] = R[B - 1]; // one odd beat between two alike
        return R;
    }

    /** Kicks or snares hammering before a drop, or before the kick comes back: at least two hits a beat, up to at
     * most 8 beats before it. Burst: how many dB a snare jumps out of whatever else is going on. */
    inline void Rolls(FPattern& P, const FEar& S, const BoothArc::FArc& Arc, const std::vector<int>& Kicks,
                      const FLine& LoudKick, const FLine& Burst, const FLine& LoudSnare,
                      const std::vector<uint8_t>& Train, float Off, const FLine& Level3)
    {
        float Often4[9] = {};
        {
            int M = 0;
            for (int B = 0; B + 3 < S.Beats; ++B)
                if (Arc.Kick[B] && Arc.Bass[B])
                {
                    ++M;
                    const int Q4 = std::min({Train[B], Train[B + 1], Train[B + 2], Train[B + 3]});
                    for (int Q = 1; Q <= Q4; ++Q)
                        Often4[Q] += 1;
                }
            for (float& X : Often4)
                X /= float(std::max(8, M));
        }
        FLane& R = P.Roll;
        std::vector<int> Snares;
        for (int T = 6; T < S.N - 6; ++T)
            if (Burst[T] > 4)
            {
                bool bTop = true;
                for (int Q = 1; Q <= 3; ++Q)
                    bTop = bTop && Burst[T] > Burst[T - Q] && Burst[T] >= Burst[T + Q];
                if (bTop)
                    Snares.push_back(T);
            }

        struct FLand
        {
            int Beat, From;
        };

        std::vector<FLand> Lands;
        for (const BoothArc::FDrop& D : Arc.Drops)
            Lands.push_back({D.Beat, D.Break});
        for (const FPart& K : P.Kick.Parts)
        {
            const int B = int(std::lround(K.From));
            bool bNew = B > 4;
            for (const FLand& L : Lands)
                bNew = bNew && std::abs(L.Beat - B) > 8;
            for (int T : Kicks)
                if (T > (B - 3) * Ticks && T < B * Ticks - 6)
                    bNew = false;
            if (bNew)
                Lands.push_back({B, B - 16});
        }
        std::sort(Lands.begin(), Lands.end(), [](const FLand& A, const FLand& B) { return A.Beat < B.Beat; });
        for (const FLand& D : Lands)
        {
            const auto Usual = [&](const std::vector<int>& H) {
                int C = 0, M = 0;
                for (int B = 0; B < S.Beats; ++B)
                    M += Arc.Kick[B] && Arc.Bass[B];
                for (int T : H)
                {
                    const int B = std::min(S.Beats - 1, T / Ticks);
                    C += Arc.Kick[B] && Arc.Bass[B];
                }
                return M > 16 ? float(C) / float(M) : 1.f;
            };
            // an even hammering first: the last stretch of beats that all have one
            std::vector<int> Even;
            {
                int E = D.Beat, Hole = 0, From = -1;
                while (E > std::max(0, D.Beat - 9) && !Train[E - 1])
                    --E;
                for (int B = E - 1; B >= std::max(D.From, D.Beat - 64); --B)
                {
                    if (Train[B] >= 2 && Often4[Train[B]] < .25f)
                    {
                        From = B;
                        Hole = 0;
                    }
                    else if (++Hole > 1)
                        break;
                }
                if (From >= 0 && E - From >= 2 && (E - From >= 4 || std::min(Train[From], Train[E - 1]) >= 4))
                    for (int B = From; B < E; ++B)
                    {
                        const int Q = Train[B] ? Train[B] : B > From ? Train[B - 1] : 2;
                        for (int K = 0; K < Q; ++K)
                            Even.push_back(int(std::lround(float(B * Ticks) + Off + float(K * Ticks) / float(Q))));
                    }
                if (From >= 0 && E - From >= 8 &&
                    *std::max_element(Train.begin() + std::max(From, E - 8), Train.begin() + E) <= 2)
                {
                    float F = 0, L = 0;
                    const size_t K = Even.size() / 4;
                    for (size_t I = 0; I < K; ++I)
                    {
                        F += Level3[size_t(std::min(S.N - 1, Even[I] + 1))] / float(K);
                        L += Level3[size_t(std::min(S.N - 1, Even[Even.size() - 1 - I] + 1))] / float(K);
                    }
                    if (L - F < 3)
                        Even.clear();
                }
            } // two a beat that neither climbs nor gets faster is just the groove with its lows gone
            std::vector<int> Best;
            const std::vector<int>* Both[2] = {&Kicks, &Snares};
            bool bSnare = false;
            const int Z = D.Beat * Ticks, Left = std::max({0, D.From * Ticks - 8, Z - 64 * Ticks});
            for (const std::vector<int>* H : Both)
            {
                std::vector<int> X;
                for (int T : *H)
                    if (T < Z - 5 && T >= Left - 8 * Ticks)
                        X.push_back(T);
                if (X.size() < 6 || Z - X.back() > 9 * Ticks)
                    continue;
                const float Often = Usual(*H);
                for (const float Least :
                     {1.9f, 2.8f, 3.7f}) // hits a beat. Slow long ones first, then only the dense end
                {
                    std::vector<int> Run = {X.back()};
                    const int Widest = int(Ticks * 1.15f / Least);
                    size_t Since = 0; // Since: hits after the last hole. One missed hit is no end, two in a row are
                    for (int I = int(X.size()) - 2; I >= 0 && X[I] >= Left; --I)
                    {
                        const int Gap = Run.back() - X[I], Few = int(std::min<size_t>(3, Run.size() - Since));
                        if (Run[Run.size() - size_t(Few)] - X[I] > Few * Widest + 3 || Gap > Ticks * 5 / 8)
                        {
                            if (Run.size() - Since < 4 ||
                                std::abs(Gap - 2 * (Run[Run.size() - 2] - Run.back())) > 3)
                                break;
                            Since = Run.size();
                        }
                        Run.push_back(X[I]);
                    }
                    std::reverse(Run.begin(), Run.end());
                    const float Len = float(Run.back() - Run[0]) / Ticks,
                                PerBeat = float(Run.size() - 1) / std::max(.1f, Len);
                    int Prior = 0;
                    for (int T : X)
                        Prior += T < Run[0] - 4 && T >= Run[0] - 8 * Ticks;
                    float Clear = 0;
                    if (H == &Snares)
                    {
                        for (int T : Run)
                            Clear += Burst[T] / float(Run.size());
                        if (Clear < 7)
                            continue;
                    }
                    if (Run.size() < 6 || Len < 1.2f || PerBeat < (Len < 6 ? 2.6f : 1.8f) ||
                        PerBeat < 1.5f * float(Prior) / 8 || PerBeat < 1.25f * Often || (H == &Snares && Len > 12))
                        continue;
                    if (Run.size() > Best.size())
                    {
                        Best = Run;
                        bSnare = H == &Snares;
                    }
                }
            }
            const bool bEven = Even.size() >= 6 && Even.size() * 7 > Best.size() * 8;
            if (bEven)
                Best = Even;
            if (Best.size() < 8 || Best.back() < Z - 5 * Ticks)
                continue; // it has to lead up to something: a roll that stops long before the drop is part of the
                          // groove
            const FLine& Ld = bEven ? Level3 : bSnare ? LoudSnare : LoudKick;
            if (Best.back() - Best[0] >= 4 * Ticks)
            {
                const size_t K = std::max<size_t>(2, Best.size() / 4), Z2 = Best.size() - 1;
                float F = 0, U = 0;
                for (size_t I = 0; I < K; ++I)
                {
                    F += Ld[std::min(S.N - 1, Best[I] + 1)] / float(K);
                    U += Ld[std::min(S.N - 1, Best[Z2 - I] + 1)] / float(K);
                }
                if (U - F < 2 && float(Best[K] - Best[0]) < 1.4f * float(Best[Z2] - Best[Z2 - K]))
                    continue;
            } // a long roll gets louder or faster. One that does neither is part of the groove
            const int Me = int(R.Parts.size());
            FPart Q;
            Q.From = Q.Since = double(Best[0]) / Ticks;
            Q.To = std::min(double(Z), Best.back() + double(Best.back() - Best[Best.size() - 2])) / Ticks;
            Q.Bars = 1;
            Q.Steps = int(Best.size());
            Q.Sure = Q.Loud = 1;
            const auto Level = [&](int T) {
                return std::max(Ld[T], std::max(Ld[T + 1], Ld[T + 2]));
            };
            float Top = -60;
            for (int T : Best)
                Top = std::max(Top, Level(T));
            for (size_t I = 0; I < Best.size(); ++I)
            {
                FNote N;
                N.Beat = double(Best[I]) / Ticks;
                N.Step = int(I);
                N.Part = Me;
                N.Strong = std::clamp(1 + (Level(Best[I]) - Top) / 24, .25f, 1.f);
                N.Long = float((I + 1 < Best.size() ? Best[I + 1] : int(Q.To * Ticks)) - Best[I]) / Ticks * .5f;
                R.Notes.push_back(N);
            }
            R.Parts.push_back(Q);
        }
    }

    /** A pluck that always comes with the bassline is the bassline's own upper end: then there is nothing to show.
     * Kept: patterns with enough notes of their own. */
    inline void Own(FPattern& P)
    {
        FLane& L = P.Pluck;
        std::vector<int> Alone(L.Parts.size(), 0), All3(L.Parts.size(), 0);
        size_t K = 0;
        const std::vector<FNote>& B = P.Bass.Notes;
        for (const FNote& N : L.Notes)
        {
            while (K < B.size() && B[K].Beat < N.Beat - .09)
                ++K;
            ++All3[N.Part];
            Alone[N.Part] += K >= B.size() || B[K].Beat > N.Beat + .09;
        }
        std::vector<int> To(L.Parts.size(), -1);
        FLane O;
        for (size_t I = 0; I < L.Parts.size(); ++I)
            if (Alone[I] * 2 >= All3[I])
            {
                To[I] = int(O.Parts.size());
                O.Parts.push_back(L.Parts[I]);
            }
        for (FNote N : L.Notes)
            if (To[N.Part] >= 0)
            {
                N.Part = To[N.Part];
                O.Notes.push_back(N);
            }
        L = O;
    }

    /** Throws out notes and whole patterns, and numbers what is left again. Part: the new number of each pattern or
     * -1, Step: per note its new number or -1. */
    inline void Sift(FLane& L, const std::vector<uint8_t>& Ok, const std::vector<int>& Step)
    {
        FLane O;
        std::vector<int> To(L.Parts.size(), -1);
        for (size_t I = 0; I < L.Parts.size(); ++I)
            if (Ok[I])
            {
                To[I] = int(O.Parts.size());
                O.Parts.push_back(L.Parts[I]);
            }
        for (size_t I = 0; I < L.Notes.size(); ++I)
            if (FNote N = L.Notes[I]; To[N.Part] >= 0 && Step[I] >= 0)
            {
                N.Part = To[N.Part];
                N.Step = Step[I];
                O.Notes.push_back(N);
            }
        L = O;
    }

    /** What the bass net reads: every beat cut in 12, 21 tones from 40 to 400 Hz with the song's average kick taken
     * off, three times over. Four: the bars 4 and 8 before and after laid on top of this one, One: the three bars
     * on each side, Own: this bar alone. A line that repeats stays, everything else fades. Only bars from the same
     * kind of place are laid on top of each other. */
    struct FNetIn
    {
        static constexpr int Tone = 21, Side = 10, PerBeat = 12, Cell = Ticks / PerBeat;
        int N = 0;
        std::vector<float> Four, One, Own, Cover, Rest;
    };

    /** What we aren't sure of stays off: a light that pulses wrong is worse than one that doesn't. The bassline:
     * only where its pattern really comes back and isn't just the kick's own lows. Snares: only the ones on 2 and
     * 4, which are right nearly always; what lies between them is as often a hat or a voice. */
    inline void Doubt(FPattern& P, const FLine& Begin)
    {
        {
            FLane& L = P.Bass;
            std::vector<uint8_t> Ok(L.Parts.size(), 0);
            std::vector<int> Step(L.Notes.size(), -1);
            for (size_t I = 0; I < L.Parts.size(); ++I)
            {
                FPart& A = L.Parts[I];
                std::vector<float> Sum(size_t(A.Steps), 0.f);
                std::vector<int> Num(size_t(A.Steps), 0), New(size_t(A.Steps), -1);
                const auto Has = [&](const FNote& N) {
                    const int C = int(std::floor(N.Beat * FNetIn::PerBeat));
                    float V = 0;
                    for (int Q = C - 1; Q <= C + 1; ++Q)
                        if (Q >= 0 && Q < int(Begin.size()))
                            V = std::max(V, Begin[Q]);
                    return V;
                };
                for (size_t Q = 0; Q < L.Notes.size(); ++Q)
                    if (const FNote& N = L.Notes[Q]; N.Part == int(I) && N.Step < A.Steps)
                    {
                        Sum[N.Step] += Has(N);
                        ++Num[N.Step];
                    }
                int K = 0, All3 = 0;
                float Mean = 0;
                for (int Q = 0; Q < A.Steps; ++Q)
                    if (Num[Q] && Sum[Q] / float(Num[Q]) >= .62f)
                    {
                        New[Q] = K++;
                        Mean += Sum[Q];
                        All3 += Num[Q];
                    }
                if (!All3)
                    continue;
                A.Sure = Mean / float(All3);
                A.Steps = K;
                Ok[I] = A.Sure >= .87f;
                for (size_t Q = 0; Q < L.Notes.size(); ++Q)
                    if (L.Notes[Q].Part == int(I) && L.Notes[Q].Step < int(New.size()))
                        Step[Q] = New[L.Notes[Q].Step];
            }
            Sift(L, Ok, Step);
        }
        FLane& L = P.Snare;
        std::vector<int> Step(L.Notes.size(), -1);
        std::vector<uint8_t> Ok(L.Parts.size(), 0);
        std::vector<std::vector<int>> New(L.Parts.size());
        for (size_t I = 0; I < L.Parts.size(); ++I)
            New[I].assign(size_t(L.Parts[I].Bars * 2), 0);
        const auto Place = [&](const FNote& N) {
            const double Q = N.Beat - P.Off - P.Snare.Parts[N.Part].From, B = std::round(Q);
            const int K = ((int(B) % (P.Snare.Parts[N.Part].Bars * 4)) + P.Snare.Parts[N.Part].Bars * 4) %
                          (P.Snare.Parts[N.Part].Bars * 4);
            return std::abs(Q - B) < .1 ? K : -1;
        }; // which beat of the pattern
        int Odd = 0, Even = 0;
        for (const FNote& N : L.Notes)
            if (const int K = Place(N); K >= 0)
                ++(K % 2 ? Odd : Even);
        const int Back =
            Even > Odd * 3 / 2
                ? 0
                : 1; // when they nearly all come on 1 and 3, the song's bars are counted from the wrong beat
        for (size_t I = 0; I < L.Notes.size(); ++I)
        {
            const int K = Place(L.Notes[I]);
            if (K >= 0 && K % 2 == Back)
                New[L.Notes[I].Part][Step[I] = K / 2] = 1;
        }
        for (size_t I = 0; I < L.Parts.size(); ++I)
            Ok[I] = std::count(New[I].begin(), New[I].end(), 1) * 4 >= int(New[I].size()) * 3;
        for (size_t I = 0; I < L.Notes.size(); ++I)
            if (Step[I] >= 0)
                Step[I] %= 2;
        Sift(L, Ok, Step);
        for (size_t I = 0; I < L.Parts.size(); ++I)
        {
            FPart& A = L.Parts[I];
            A.Bars = 1;
            A.Steps = 2;
            if (I && A.From - L.Parts[I - 1].To < 1)
                A.Since = L.Parts[I - 1].Since;
        } // on 2 and 4 in every bar is one pattern, wherever the cuts were
    }

    inline FNetIn NetIn(const FEar& S, const std::vector<float>& Hide, const FLine& NewKick, const FLine& Rough,
                        const std::vector<FBar>& Bs, const BoothArc::FArc& Arc)
    {
        static constexpr int T = FNetIn::Tone, Wide = T + 4, Per = FNetIn::PerBeat, In = FNetIn::Cell,
                             Row = Per * 4;
        static const int Src[4] = {WLow, WUp, Body, Snap};
        FNetIn R;
        R.N = S.Beats * Per;
        const int M = int(Bs.size());
        const size_t N = size_t(R.N);
        R.Four.assign(N * T, 0.f);
        R.One = R.Own = R.Cover = R.Four;
        R.Rest.assign(N * FNetIn::Side, 0.f);
        std::vector<float> E(N * Wide, 0.f), H(N * Wide, 0.f), K(N, 0.f), G(N, 0.f);
        for (size_t C = 0; C < N; ++C)
            for (int Q = 0; Q < In; ++Q)
            {
                const size_t A = (C * In + size_t(Q)) * Bands;
                for (int B = 0; B < Wide; ++B)
                {
                    const size_t O = A + size_t(B < T ? B : Src[B - T]);
                    E[C * Wide + size_t(B)] += S.E[O] / In;
                    H[C * Wide + size_t(B)] += Hide[O] / In;
                }
                K[C] = std::max(K[C], NewKick[C * In + size_t(Q)]);
                G[C] = std::max(G[C], std::min(1.5f, Rough[C * In + size_t(Q)]));
            }
        std::vector<int> Kind(M, 0);
        for (int B = 0; B < M; ++B)
        {
            int Ki = 0, Ba = 0;
            for (int Q = 0; Q < 4; ++Q)
            {
                Ki += Arc.Kick[Bs[B].Beat + Q];
                Ba += Arc.Bass[Bs[B].Beat + Q];
            }
            int Part = 0;
            for (const auto& D : Arc.Drops)
                Part += (Bs[B].Beat + 1 >= D.Break) + (Bs[B].Beat + 1 >= D.Beat);
            Kind[B] = Part * 4 + (Ki > 1) * 2 + (Ba > 1);
        }
        float Top[Wide];
        for (int B = 0; B < Wide; ++B)
            Top[B] = -99;
        {
            FLine X;
            for (size_t C = 0; C < N; C += 3)
                if (Arc.Bass[C / Per])
                {
                    float V = 0;
                    for (int B = 1; B < T; ++B)
                        V = std::max(V, E[C * Wide + size_t(B)] - 1.3f * H[C * Wide + size_t(B)]);
                    X.push_back(Db(V));
                }
            if (X.size() < 40)
            {
                X.clear();
                for (size_t C = 0; C < N; C += 3)
                {
                    float V = 0;
                    for (int B = 1; B < T; ++B)
                        V = std::max(V, E[C * Wide + size_t(B)]);
                    X.push_back(Db(V));
                }
            }
            const float V = Pct(X, 88);
            for (int B = 0; B < T; ++B)
                Top[B] = V;
            for (int B = T; B < Wide; ++B)
            {
                X.clear();
                for (size_t C = 0; C < N; C += 3)
                    X.push_back(Db(E[C * Wide + size_t(B)]));
                Top[B] = Pct(X, 93);
            }
        }
        const auto Level = [](float V, float Of) {
            return (std::clamp(Db(V) - Of, -24.f, 6.f) + 24) / 24;
        };
        std::vector<float> Sum(size_t(Row) * Wide), Kick(size_t(Row) * Wide), Beat2(Row), Rough2(Row);
        for (int B = 0; B < M; ++B)
            for (int Which = 0; Which < 3; ++Which)
            {
                static const int Far[3] = {2, 3, 0}, Hop[3] = {4, 1, 1};
                std::fill(Sum.begin(), Sum.end(), 0.f);
                std::fill(Kick.begin(), Kick.end(), 0.f);
                std::fill(Beat2.begin(), Beat2.end(), 0.f);
                std::fill(Rough2.begin(), Rough2.end(), 0.f);
                int Num = 0;
                for (int Q = -Far[Which]; Q <= Far[Which]; ++Q)
                {
                    const int A = B + Q * Hop[Which];
                    if (A < 0 || A >= M || Kind[A] != Kind[B] || Bs[A].Beat != Bs[B].Beat + 4 * Q * Hop[Which])
                        continue;
                    ++Num;
                    const float *X = &E[size_t(Bs[A].Beat * Per) * Wide], *Y = &H[size_t(Bs[A].Beat * Per) * Wide];
                    for (size_t I = 0; I < Sum.size(); ++I)
                    {
                        Sum[I] += X[I];
                        Kick[I] += Y[I];
                    }
                    for (int I = 0; I < Row; ++I)
                    {
                        Beat2[size_t(I)] += K[size_t(Bs[A].Beat * Per + I)];
                        Rough2[size_t(I)] += G[size_t(Bs[A].Beat * Per + I)];
                    }
                }
                std::vector<float>& O = Which == 0 ? R.Four : Which == 1 ? R.One : R.Own;
                const float U = 1.f / float(Num);
                for (int I = 0; I < Row; ++I)
                {
                    const size_t C = size_t(Bs[B].Beat * Per + I);
                    const float *X = &Sum[size_t(I) * Wide], *Y = &Kick[size_t(I) * Wide];
                    for (int Q = 0; Q < T; ++Q)
                    {
                        O[C * T + size_t(Q)] = Level(std::max(0.f, X[Q] - 1.3f * Y[Q]) * U, Top[Q]);
                        if (!Which)
                            R.Cover[C * T + size_t(Q)] = std::clamp(Y[Q] / std::max(1e-9f, X[Q]), 0.f, 1.f);
                    }
                    if (Which)
                        continue;
                    float* Z = &R.Rest[C * FNetIn::Side];
                    Z[0] = Level(X[T] * U, Top[T]);
                    for (int Q = 1; Q < 4; ++Q)
                        Z[Q] = Level(std::max(0.f, X[T + Q] - 1.3f * Y[T + Q]) * U, Top[T + Q]);
                    Z[4] = Beat2[size_t(I)] * U;
                    Z[5] = Arc.Bass[C / Per];
                    Z[6] = Arc.Kick[C / Per];
                    Z[7] = float(Num) / 5;
                    Z[8] = Rough2[size_t(I)] * U;
                    Z[9] = G[C];
                }
            }
        return R;
    }

    // clang-format off
	// NET BEGIN
	inline constexpr int NetF = 8, NetH = 16, NetO = 7, NetS = 38;
	inline constexpr float NetA[NetF][4][NetO][3] = { { { { -0.0110f, 0.0124f, -0.1779f }, { -0.2137f, 0.1611f, 0.0346f }, { -0.0216f, 0.3836f, 0.0823f }, { 0.2586f, 0.4658f, 0.2570f }, { 0.0512f, 0.3104f, 0.2163f }, { 0.2466f, 0.3272f, 0.1065f }, { 0.0137f, 0.0362f, 0.0255f } }, { { -0.0846f, -0.0984f, -0.1348f }, { -0.1521f, 0.2301f, 0.0942f }, { -0.1645f, 0.2370f, 0.0397f }, { 0.1114f, 0.5212f, 0.1094f }, { 0.0024f, 0.2321f, 0.0684f }, { 0.0965f, 0.3371f, 0.0187f }, { -0.0505f, -0.0427f, -0.2283f } }, { { 0.0464f, -0.1649f, -0.1653f }, { -0.2390f, 0.1864f, 0.0171f }, { -0.1025f, 0.1753f, 0.0954f }, { 0.2345f, 0.4505f, 0.2215f }, { 0.0750f, 0.1933f, 0.1602f }, { 0.0883f, 0.1187f, -0.0926f }, { 0.0654f, 0.0349f, -0.1505f } }, { { 0.1234f, 0.2021f, 0.1338f }, { 0.0356f, 0.0404f, 0.0916f }, { 0.2304f, -0.2442f, -0.2273f }, { 0.1215f, -0.3802f, -0.0656f }, { 0.3078f, -0.0562f, -0.1925f }, { 0.1369f, -0.0256f, -0.1216f }, { 0.1590f, -0.1365f, -0.3601f } } }, { { { -0.0118f, -0.0169f, -0.0281f }, { -0.0448f, 0.1451f, 0.0375f }, { 0.0555f, 0.2261f, 0.2870f }, { 0.0229f, -0.0379f, -0.0324f }, { -0.0274f, -0.0066f, -0.0967f }, { 0.0100f, 0.1358f, 0.1085f }, { -0.0258f, -0.0793f, 0.0198f } }, { { -0.0222f, -0.0655f, -0.0856f }, { 0.0628f, 0.2090f, 0.1199f }, { 0.1268f, 0.1503f, 0.3245f }, { 0.1555f, 0.0303f, 0.0251f }, { 0.0215f, 0.0445f, 0.0493f }, { 0.1319f, 0.0697f, 0.0084f }, { 0.0002f, -0.2067f, 0.0032f } }, { { -0.0176f, -0.0398f, -0.0234f }, { -0.1125f, 0.0590f, 0.0923f }, { -0.1021f, 0.1075f, 0.2329f }, { -0.0876f, 0.0300f, 0.0090f }, { -0.1560f, -0.0423f, 0.0173f }, { 0.1323f, 0.1211f, 0.0530f }, { -0.0571f, -0.0981f, 0.2115f } }, { { 0.2125f, 0.2860f, 0.2611f }, { -0.0540f, -0.0751f, -0.0790f }, { -0.1350f, -0.3747f, -0.7381f }, { -0.0688f, -0.3382f, -0.3452f }, { -0.0936f, -0.1435f, -0.2101f }, { -0.1902f, -0.1088f, -0.0921f }, { -0.0052f, -0.0097f, -0.1092f } } }, { { { 0.1019f, 0.2639f, 0.2518f }, { 0.0278f, 0.3423f, 0.0712f }, { -0.3533f, -0.0213f, -0.0191f }, { -0.0099f, 0.1126f, -0.1492f }, { -0.3895f, -0.5992f, -0.4113f }, { -0.1395f, -0.2472f, -0.1091f }, { 0.2612f, 0.2207f, 0.1686f } }, { { 0.1093f, 0.2508f, 0.1888f }, { -0.1046f, 0.1323f, -0.1028f }, { -0.2661f, -0.2734f, 0.0094f }, { 0.1012f, 0.1470f, 0.0212f }, { -0.1155f, -0.3064f, -0.3356f }, { -0.0570f, -0.1213f, -0.1063f }, { 0.4173f, 0.2537f, 0.1762f } }, { { 0.1366f, 0.1755f, 0.0830f }, { -0.0363f, 0.2071f, 0.0416f }, { -0.2610f, -0.0963f, 0.1067f }, { -0.0175f, 0.1612f, 0.0828f }, { -0.5535f, -0.7189f, -0.7120f }, { -0.2201f, -0.4006f, -0.1880f }, { 0.2035f, 0.2058f, 0.2004f } }, { { 0.2148f, -0.0009f, 0.1182f }, { 0.1895f, -0.0262f, 0.2605f }, { 0.1087f, 0.0417f, 0.1062f }, { 0.0911f, 0.0516f, -0.0553f }, { 0.0164f, -0.0245f, -0.1646f }, { 0.0119f, -0.1716f, -0.1696f }, { -0.0916f, 0.0359f, 0.2249f } } }, { { { 0.2949f, 0.0392f, -0.0566f }, { 0.2526f, -0.0787f, -0.0542f }, { 0.1307f, -0.0134f, -0.2164f }, { 0.0353f, 0.0688f, -0.0492f }, { -0.0693f, -0.1063f, -0.4260f }, { -0.1260f, 0.0087f, -0.2958f }, { -0.0616f, 0.0697f, 0.0066f } }, { { 0.1251f, -0.0697f, -0.1648f }, { 0.3295f, -0.1009f, -0.1111f }, { 0.1872f, 0.0144f, -0.1530f }, { -0.0620f, 0.1860f, 0.0374f }, { 0.1427f, 0.1203f, -0.0814f }, { -0.0336f, 0.0276f, -0.3030f }, { -0.0832f, -0.0850f, -0.1861f } }, { { 0.1349f, -0.0655f, 0.0090f }, { 0.2068f, 0.0505f, -0.1517f }, { 0.1562f, 0.0767f, -0.2410f }, { -0.0204f, -0.0098f, -0.2738f }, { -0.2388f, -0.1927f, -0.6414f }, { -0.2703f, -0.2323f, -0.3980f }, { -0.0930f, 0.0090f, 0.0715f } }, { { 0.2166f, 0.1270f, 0.1081f }, { 0.1322f, 0.2535f, 0.2021f }, { 0.1428f, 0.0960f, 0.0902f }, { 0.1247f, 0.1605f, 0.0027f }, { 0.0602f, 0.0376f, -0.1184f }, { -0.1278f, -0.2415f, -0.0380f }, { -0.0008f, -0.1268f, 0.0258f } } }, { { { 0.0894f, 0.0413f, 0.0490f }, { 0.2778f, 0.0199f, -0.0523f }, { 0.4170f, 0.1408f, -0.0333f }, { 0.2419f, 0.0331f, -0.0888f }, { -0.1306f, -0.2462f, -0.5610f }, { -0.0329f, -0.2128f, -0.2964f }, { 0.2352f, 0.2531f, 0.0965f } }, { { 0.0322f, -0.1762f, -0.0507f }, { 0.0850f, -0.0585f, -0.0833f }, { 0.3563f, 0.1450f, 0.1165f }, { 0.2299f, -0.0313f, -0.1107f }, { -0.0668f, -0.2955f, -0.3374f }, { -0.1019f, -0.1840f, -0.4247f }, { 0.0646f, 0.1643f, -0.0137f } }, { { 0.1082f, 0.0158f, 0.0351f }, { 0.1312f, 0.0415f, 0.0176f }, { 0.3265f, 0.1153f, 0.0008f }, { 0.2069f, -0.0657f, -0.1299f }, { -0.1183f, -0.3516f, -0.6616f }, { -0.1441f, -0.1708f, -0.1282f }, { 0.3482f, 0.3055f, 0.1490f } }, { { 0.3398f, 0.2922f, 0.1536f }, { 0.0334f, 0.1863f, 0.0824f }, { -0.2704f, -0.0348f, -0.1856f }, { -0.1764f, -0.0733f, -0.3001f }, { 0.2493f, 0.3921f, 0.2370f }, { 0.1622f, 0.0972f, 0.0665f }, { 0.1064f, 0.1405f, 0.3472f } } }, { { { 0.2314f, 0.0770f, -0.0011f }, { 0.1482f, 0.0647f, -0.1721f }, { -0.0469f, -0.1209f, -0.1908f }, { 0.1838f, -0.0261f, 0.0276f }, { 0.4671f, 0.2120f, -0.0657f }, { 0.3190f, 0.3105f, -0.0367f }, { 0.4999f, 0.2908f, 0.0537f } }, { { 0.2110f, 0.1938f, 0.1533f }, { 0.0719f, 0.1740f, -0.0128f }, { 0.0872f, 0.0337f, -0.1279f }, { 0.2588f, 0.1288f, 0.1436f }, { 0.3753f, 0.0846f, 0.0645f }, { 0.2414f, 0.1981f, -0.1285f }, { 0.3404f, 0.2189f, 0.0926f } }, { { 0.2752f, 0.0814f, 0.0383f }, { 0.2406f, 0.1036f, -0.1130f }, { -0.0166f, -0.0097f, -0.0739f }, { 0.3372f, 0.1780f, 0.0334f }, { 0.6172f, 0.2969f, 0.0786f }, { 0.5660f, 0.3755f, 0.1707f }, { 0.5005f, 0.4703f, 0.1396f } }, { { 0.0516f, -0.0574f, 0.1640f }, { 0.1535f, 0.1498f, 0.1763f }, { 0.1483f, 0.1213f, 0.2512f }, { -0.1146f, -0.2183f, 0.0546f }, { -0.4899f, -0.4306f, -0.1595f }, { -0.0576f, 0.0116f, 0.1010f }, { -0.0009f, 0.0278f, 0.2623f } } }, { { { -0.0442f, -0.0384f, 0.0760f }, { 0.0036f, -0.0042f, -0.0453f }, { -0.1232f, -0.0189f, -0.2278f }, { -0.4106f, -0.0579f, -0.0284f }, { 0.1240f, 0.4003f, 0.4014f }, { 0.0213f, -0.0501f, -0.0073f }, { -0.0764f, -0.2490f, -0.4213f } }, { { 0.0389f, 0.2493f, -0.0104f }, { 0.0879f, 0.0792f, 0.0316f }, { 0.0259f, -0.1820f, -0.2809f }, { -0.4504f, -0.0779f, -0.1228f }, { 0.2236f, 0.4115f, 0.4033f }, { 0.1338f, 0.0838f, 0.0196f }, { -0.1324f, -0.0607f, -0.1285f } }, { { -0.2093f, -0.0769f, -0.0467f }, { 0.0851f, -0.0611f, -0.1434f }, { -0.0493f, -0.1463f, -0.0763f }, { -0.3066f, -0.0480f, 0.0287f }, { 0.2158f, 0.3887f, 0.2544f }, { 0.0460f, -0.0932f, 0.0358f }, { -0.1669f, -0.0710f, -0.3481f } }, { { -0.5515f, -0.2507f, -0.4354f }, { -0.2580f, -0.2146f, -0.2686f }, { -0.0162f, 0.1054f, 0.2549f }, { -0.1102f, -0.1779f, 0.0634f }, { 0.1886f, 0.0965f, 0.1486f }, { 0.1577f, 0.2640f, 0.0949f }, { 0.0287f, -0.0331f, -0.0143f } } }, { { { 0.0613f, -0.0340f, 0.0271f }, { -0.0546f, -0.1773f, -0.0923f }, { 0.0994f, -0.0040f, -0.2977f }, { 0.2141f, 0.1290f, -0.0310f }, { -0.1192f, -0.1513f, -0.2624f }, { 0.1837f, -0.0014f, 0.1194f }, { 0.2060f, 0.1055f, 0.2748f } }, { { 0.0373f, -0.0499f, 0.1064f }, { 0.1863f, -0.0264f, -0.0266f }, { 0.1709f, 0.0345f, -0.1792f }, { 0.2312f, 0.1060f, -0.1118f }, { 0.1243f, -0.0006f, -0.2025f }, { 0.1410f, 0.0754f, 0.2788f }, { 0.1528f, 0.0948f, 0.2675f } }, { { 0.1491f, 0.0074f, 0.1551f }, { 0.0779f, -0.0093f, -0.2087f }, { 0.0872f, -0.0858f, -0.2319f }, { 0.2162f, 0.0077f, -0.1055f }, { -0.0552f, -0.2217f, -0.4020f }, { 0.2033f, -0.0276f, 0.2522f }, { 0.1038f, 0.1115f, 0.3792f } }, { { -0.0684f, 0.2162f, -0.3243f }, { -0.3641f, -0.1889f, -0.3311f }, { -0.0968f, -0.1348f, -0.0506f }, { -0.1379f, -0.0012f, 0.1238f }, { -0.4968f, -0.2302f, -0.0507f }, { -0.7332f, -0.2827f, -0.4625f }, { -0.4202f, 0.0054f, -0.0881f } } } };
	inline constexpr float NetB[NetF] = { -0.0086f, 0.2786f, 0.2901f, 0.2236f, 0.1516f, -0.1411f, 0.0922f, 0.1661f };
	inline constexpr float NetUp[NetF] = { 0.0431f, 0.3149f, 0.1431f, 0.1525f, 0.0704f, -0.4446f, -0.0258f, 0.2240f };
	inline constexpr float NetC[NetH][2 * NetF + NetS] = { { -0.0010f, -0.0829f, -0.2905f, -0.2031f, 0.1273f, 0.2699f, -0.4384f, -0.3952f, 0.1768f, 0.0518f, -0.2806f, -0.2194f, 0.1340f, 0.4372f, -0.5295f, -0.7671f, 0.3754f, 0.2169f, 0.5317f, 0.2152f, -0.0717f, -0.0401f, -0.0317f, -0.0281f, -0.1388f, 0.0497f, -0.0178f, 0.1144f, -0.3226f, -0.4663f, -0.1401f, 0.1676f, 0.1806f, 0.4223f, 0.0349f, -0.2860f, -0.1506f, -0.2418f, -0.0973f, -0.1033f, -0.1156f, -0.1923f, -0.4005f, -0.1494f, -0.5312f, -0.2757f, -0.3794f, -0.3627f, -0.4446f, -0.5663f, 0.1455f, 0.1519f, 0.0596f, 0.2168f }, { 0.0789f, 0.2912f, 0.1665f, 0.0749f, 0.1770f, 0.1865f, 0.0790f, 0.3289f, 0.2690f, 0.1717f, 0.2471f, 0.2825f, 0.2269f, 0.1620f, 0.2221f, 0.4708f, -0.0272f, 0.0581f, 0.1560f, 0.2512f, 0.1527f, 0.1719f, 0.0854f, 0.2413f, 0.0887f, 0.0645f, 0.1654f, 0.2366f, -0.0098f, 0.2207f, 0.1622f, 0.0048f, 0.0697f, 0.1664f, 0.0053f, 0.1076f, 0.0660f, -0.0037f, 0.1979f, 0.0638f, 0.1880f, 0.0400f, 0.2668f, 0.0778f, 0.2751f, 0.0305f, 0.0393f, 0.2196f, 0.1360f, 0.1293f, 0.0463f, 0.0232f, 0.0657f, 0.0231f }, { 0.1892f, 0.2479f, 0.1991f, 0.2195f, 0.2625f, 0.2328f, 0.0618f, 0.0715f, 0.0926f, 0.1730f, 0.2001f, 0.1549f, 0.1924f, 0.0919f, 0.2205f, 0.1426f, 0.0599f, 0.1815f, 0.1753f, 0.0533f, 0.1521f, 0.1457f, 0.0695f, 0.0850f, 0.1673f, 0.0410f, 0.1529f, 0.1889f, -0.0239f, 0.1787f, 0.0752f, 0.0612f, 0.1988f, 0.0106f, 0.1274f, 0.0900f, 0.0378f, -0.0712f, 0.0620f, -0.0011f, -0.0285f, 0.0582f, 0.1997f, 0.1101f, 0.1591f, 0.0861f, 0.0405f, 0.1027f, 0.1542f, 0.0873f, 0.0499f, 0.1524f, 0.1051f, 0.2179f }, { 0.1948f, 0.0462f, 0.3101f, 0.1075f, 0.1717f, -0.0306f, 0.1945f, 0.0456f, 0.0702f, 0.3796f, 0.2010f, 0.0546f, 0.4524f, -0.5190f, 0.0222f, 0.1276f, -0.0913f, -0.2139f, -0.1129f, -0.1391f, -0.0314f, 0.0444f, -0.0091f, -0.0121f, 0.0925f, 0.0500f, 0.0483f, 0.1304f, -0.3328f, -0.3808f, -0.3647f, -0.1661f, 0.6460f, -0.2764f, 0.2107f, 0.1742f, -0.0495f, -0.1580f, -0.0573f, 0.0522f, -0.2145f, 0.0850f, 0.0227f, 0.2383f, -0.2564f, -0.1042f, 0.9030f, 0.1314f, -0.3979f, 0.8286f, -0.2242f, -0.2626f, 0.4078f, 0.5045f }, { -0.2475f, 0.0136f, -0.0845f, -0.0444f, 0.0789f, 0.0985f, -0.3145f, -0.1226f, 0.1342f, -0.1641f, -0.2584f, -0.0814f, -0.2313f, 0.2352f, -0.3560f, -0.4882f, 0.2259f, 0.1800f, 0.4731f, 0.1733f, -0.1401f, -0.1172f, 0.1027f, 0.0238f, 0.0265f, -0.3613f, -0.0388f, 0.1269f, 0.3415f, 0.0951f, 0.1931f, 0.1839f, 0.1693f, 0.4446f, 0.0754f, -0.2496f, 0.1565f, 0.2534f, 0.0999f, 0.2879f, 0.2517f, -0.0931f, -0.0205f, -0.2651f, 0.0418f, -0.1851f, -0.5138f, 0.0026f, -0.2727f, -0.3408f, -0.3045f, -0.2255f, 0.1228f, 0.0957f }, { 0.1090f, -0.0149f, 0.1591f, 0.0011f, 0.1983f, 0.0147f, 0.3766f, 0.1342f, 0.1192f, 0.2926f, 0.1225f, 0.0565f, 0.4459f, -0.4294f, 0.0803f, 0.4436f, -0.1006f, -0.2102f, -0.2727f, -0.2146f, 0.0699f, 0.0284f, -0.0712f, 0.1293f, -0.0005f, 0.0833f, 0.1386f, 0.1644f, -0.4830f, -0.3090f, -0.1436f, -0.3984f, 0.3835f, -0.4155f, 0.1187f, 0.0286f, -0.1482f, -0.2561f, -0.1223f, 0.1684f, -0.1842f, 0.0052f, 0.2808f, 0.2718f, -0.2126f, 0.0239f, 1.0705f, -0.1880f, -0.1749f, 0.9853f, -0.1634f, -0.3642f, 0.6666f, 0.1215f }, { 0.2386f, 0.3077f, 0.1613f, 0.0808f, -0.0215f, -0.1008f, 0.0797f, 0.1633f, 0.0892f, 0.2253f, 0.4408f, 0.3385f, 0.4069f, -0.3693f, -0.3164f, 0.1614f, 0.1836f, 0.1336f, -0.1719f, 0.0872f, 0.1202f, 0.0721f, -0.0467f, 0.3109f, 0.2014f, 0.1261f, 0.4450f, 0.2839f, -0.4281f, 0.1896f, 0.7350f, 0.4295f, 0.9095f, -0.1013f, 0.1962f, 0.2206f, -0.5088f, -0.2734f, -0.0957f, -0.4133f, -0.3304f, -0.0708f, 0.4929f, 0.6776f, -0.1645f, -0.2507f, 0.4108f, 0.2155f, -0.0831f, 0.9400f, -0.5045f, -0.5533f, 0.5991f, 0.7310f }, { 0.2655f, 0.1683f, 0.1132f, 0.2649f, 0.1707f, 0.3000f, 0.0560f, 0.0232f, 0.1237f, 0.1279f, 0.2637f, 0.2384f, 0.1408f, 0.1106f, 0.1807f, 0.1111f, 0.1743f, -0.0715f, -0.0819f, 0.0793f, 0.2194f, 0.1247f, 0.1632f, 0.0185f, 0.1631f, 0.0999f, 0.1695f, 0.2088f, 0.0623f, 0.0522f, 0.0740f, -0.0630f, 0.0207f, 0.1234f, -0.0001f, 0.1907f, 0.0006f, -0.0923f, 0.0274f, -0.0731f, -0.0685f, 0.0032f, 0.0983f, 0.0981f, 0.2226f, 0.2083f, 0.0449f, 0.0527f, 0.0151f, 0.0176f, 0.0816f, 0.1019f, 0.0596f, 0.0111f }, { 0.1959f, 0.1369f, -0.0008f, 0.0292f, 0.1526f, 0.0044f, 0.3431f, 0.1416f, 0.0791f, 0.2145f, 0.0684f, 0.1485f, 0.2684f, -0.3149f, 0.4884f, 0.3372f, -0.1492f, -0.2033f, -0.3936f, -0.0348f, 0.0089f, 0.0539f, -0.0329f, -0.1750f, -0.0035f, 0.2170f, -0.1283f, -0.2288f, -0.2303f, -0.0664f, -0.4362f, -0.4274f, 0.2550f, -0.5326f, 0.0272f, -0.0050f, -0.2870f, -0.4199f, -0.0513f, -0.3916f, -0.4012f, -0.1267f, 0.0669f, -0.0447f, -0.0194f, 0.3216f, 0.9773f, -0.2858f, -0.2247f, 0.7289f, -0.0162f, 0.1231f, 0.2105f, -0.0051f }, { -0.3842f, -0.0893f, -0.1232f, -0.1821f, -0.0093f, 0.2081f, -0.3725f, -0.3249f, -0.2489f, -0.2992f, 0.1787f, -0.0058f, -0.1517f, 0.2997f, -0.2085f, -0.3240f, 0.1778f, -0.2018f, -0.0063f, 0.0015f, -0.0508f, 0.0756f, 0.0595f, -0.1242f, -0.0566f, -0.1747f, 0.0105f, 0.0904f, 0.0309f, -0.3506f, 0.1378f, -0.2933f, 0.0813f, 0.1807f, -0.0260f, 0.1336f, 0.1172f, 0.1287f, 0.2352f, -0.1488f, 0.0789f, 0.4066f, -0.4342f, -0.2336f, -0.1356f, -0.5157f, -0.4795f, -0.0457f, 0.1329f, -0.2627f, 0.4969f, 0.1653f, -0.2094f, 0.2972f }, { 0.2579f, 0.2257f, 0.1503f, 0.1690f, 0.1151f, 0.2504f, 0.0154f, 0.1749f, 0.2262f, 0.1614f, 0.3000f, 0.2865f, 0.0731f, 0.1125f, 0.1732f, 0.0903f, 0.1157f, 0.0955f, 0.1385f, 0.0082f, 0.0134f, 0.1834f, 0.1719f, 0.0024f, 0.0530f, 0.0056f, 0.0310f, 0.0670f, 0.1566f, 0.0513f, 0.1588f, 0.1642f, 0.1465f, -0.0586f, 0.1268f, 0.1660f, 0.1624f, -0.1334f, 0.1552f, 0.1577f, -0.1420f, 0.0821f, 0.2202f, 0.0333f, 0.1704f, 0.1770f, 0.1635f, 0.1712f, 0.2347f, 0.2341f, 0.0834f, 0.2169f, 0.0047f, 0.0677f }, { 0.2468f, 0.0095f, 0.2474f, 0.1400f, 0.1380f, -0.0581f, 0.2371f, 0.1682f, 0.1793f, 0.4442f, 0.1063f, -0.0284f, 0.2880f, -0.2892f, 0.3451f, 0.3500f, -0.1104f, 0.0054f, -0.2408f, -0.3145f, -0.1069f, -0.1299f, -0.0970f, -0.0776f, 0.1355f, -0.0240f, -0.0333f, 0.0105f, -0.3388f, 0.1508f, 0.0106f, -0.2027f, 0.1565f, -0.4593f, -0.0524f, -0.0171f, 0.1982f, -0.3222f, -0.3744f, 0.1136f, -0.1838f, -0.2604f, -0.0977f, 0.1333f, 0.1780f, 0.0963f, 1.1854f, -0.2875f, -0.1519f, 0.1792f, -0.4210f, -0.2258f, 0.2336f, 0.1127f }, { -0.0531f, -0.0629f, -0.2670f, -0.2970f, 0.1237f, 0.2900f, -0.4425f, -0.2789f, 0.2100f, -0.1607f, -0.3255f, -0.1201f, -0.1622f, 0.4508f, -0.5188f, -0.5966f, 0.1672f, 0.2279f, 0.5077f, -0.0013f, -0.0465f, -0.0230f, -0.0127f, 0.0177f, 0.0238f, 0.1266f, -0.1204f, 0.0263f, -0.4385f, -0.5061f, 0.0060f, 0.3054f, 0.2392f, 0.6201f, -0.1443f, -0.1261f, -0.1616f, -0.1918f, 0.0567f, -0.2612f, -0.3054f, 0.1904f, -0.4280f, 0.1225f, -0.4679f, -0.4456f, -0.1423f, -0.2801f, -0.5310f, 0.0743f, 0.0832f, 0.0503f, 0.4275f, 0.0304f }, { 0.3061f, 0.1455f, 0.2848f, 0.2140f, -0.0341f, -0.1123f, 0.0269f, 0.2237f, 0.1239f, 0.5264f, 0.2820f, 0.2119f, 0.3269f, -0.3819f, -0.0767f, 0.1832f, 0.0544f, 0.0883f, -0.1021f, -0.1970f, -0.1093f, 0.1460f, -0.0352f, 0.1572f, 0.2456f, -0.0273f, 0.2553f, 0.1098f, -0.5611f, 0.0816f, 0.4762f, 0.2898f, 0.9950f, -0.1839f, 0.2754f, -0.0469f, -0.2244f, -0.2283f, -0.0568f, -0.1380f, -0.3072f, -0.1590f, 0.1281f, 0.4510f, -0.1109f, -0.1957f, 0.6465f, 0.0801f, -0.5227f, 0.7325f, -0.3424f, -0.4715f, 0.3192f, 0.5504f }, { 0.1718f, -0.1717f, -0.0746f, 0.0756f, 0.0306f, 0.1318f, -0.2002f, 0.1191f, 0.1005f, 0.2213f, -0.0675f, -0.0200f, 0.3359f, -0.3195f, -0.3718f, 0.4230f, -0.1382f, -0.0317f, -0.0508f, -0.3124f, 0.1180f, -0.0623f, -0.1375f, -0.0318f, 0.0279f, 0.2347f, -0.0614f, 0.0670f, -0.5846f, -0.8261f, -0.7411f, -0.5079f, -0.1867f, -0.0646f, -0.3117f, -0.2900f, 0.1148f, -0.7643f, -0.3142f, 0.0737f, -0.8417f, -0.1019f, -0.4273f, 0.0117f, -0.2949f, -0.0601f, -0.0076f, -0.5189f, -0.1642f, 0.7783f, 0.4305f, 0.3214f, 0.2807f, -0.5754f }, { 0.0619f, -0.0774f, -0.0815f, -0.2706f, 0.0519f, 0.1801f, -0.2483f, -0.1190f, 0.2780f, -0.0664f, -0.2462f, -0.3247f, 0.1901f, 0.0291f, -0.3984f, -0.4473f, 0.0611f, 0.2011f, 0.3277f, 0.1744f, 0.0639f, -0.1017f, 0.0760f, -0.0992f, 0.0002f, 0.0517f, 0.2964f, 0.4925f, -0.3822f, -0.6429f, -0.8580f, -0.9706f, 0.2984f, 0.5608f, -0.2617f, -0.3378f, 0.2749f, -0.2081f, -0.3105f, 0.2977f, 0.0486f, -0.1564f, -0.4429f, -0.6566f, -0.2893f, -0.4004f, -0.5357f, -0.3204f, 0.2455f, -0.1692f, -0.1086f, 0.0212f, 0.3030f, 0.0662f } };
	inline constexpr float NetD[NetH] = { -0.2845f, 0.2562f, 0.1368f, -0.0316f, -0.2646f, 0.2389f, 0.1181f, 0.1486f, 0.3340f, 0.0250f, 0.1104f, 0.0837f, -0.2447f, -0.0162f, -0.2559f, -0.4338f };
	inline constexpr float NetE[2][NetH] = { { 0.7953f, -0.1020f, -0.2425f, -0.6659f, 0.8138f, -0.7815f, -0.2986f, -0.3646f, -0.8880f, 0.3703f, -0.2523f, -0.6180f, 0.7736f, -0.4106f, -0.8248f, 0.1861f }, { 0.9546f, -0.3035f, -0.1114f, -0.1122f, 0.6230f, -0.3436f, -0.5548f, -0.0383f, -0.3739f, -0.0998f, -0.2477f, 0.0760f, 0.7449f, -0.3252f, 0.6955f, 1.0335f } };
	inline constexpr float NetG[2] = { -0.2397f, -0.1702f };
	// NET END
    // clang-format on
    /** For every twelfth of a beat: how likely a bass note starts there, and how likely one is ringing (0 to 1). */
    inline void AskNet(const FNetIn& In, FLine& Start, FLine& Ring)
    {
        static constexpr int T = FNetIn::Tone, Wd = T + 2, Per = FNetIn::PerBeat;
        const int N = In.N;
        Start.assign(N, 0.f);
        Ring = Start;
        const std::vector<float>* Pic[4] = {&In.Four, &In.One, &In.Own, &In.Cover};
        std::vector<float> P[4];
        for (int K = 0; K < 4; ++K)
        {
            P[K].assign(size_t(N) * Wd, 0.f);
            for (int C = 0; C < N; ++C)
                std::copy_n(&(*Pic[K])[size_t(C) * T], T, &P[K][size_t(C) * Wd + 1]);
        } // an empty tone on each side
        for (int C = 3; C + 3 < N; ++C)
        {
            float X[2 * NetF + NetS], Y[T];
            for (int F = 0; F < NetF; ++F)
            {
                for (int B = 0; B < T; ++B)
                    Y[B] = NetB[F] + NetUp[F] * float(B) * .1f;
                for (int K = 0; K < 4; ++K)
                    for (int O = 0; O < NetO; ++O)
                    {
                        const float *Z = &P[K][size_t(C + O - 3) * Wd], *W = NetA[F][K][O];
                        const float W0 = W[0], W1 = W[1], W2 = W[2];
                        for (int B = 0; B < T; ++B)
                            Y[B] += W0 * Z[B] + W1 * Z[B + 1] + W2 * Z[B + 2];
                    }
                float Most = 0, Sum = 0;
                for (int B = 1; B < T - 1; ++B)
                {
                    const float V = std::max(0.f, Y[B]);
                    Most = std::max(Most, V);
                    Sum += V;
                }
                X[F] = Most;
                X[NetF + F] = Sum / (T - 2);
            }
            const auto Rest = [&](int D, int K) {
                return In.Rest[size_t(C + D) * FNetIn::Side + size_t(K)];
            };
            int I = 2 * NetF;
            for (int K = 0; K < 4; ++K)
                for (int D : {-2, 0, 1})
                    X[I++] = Rest(D, K);
            for (int D = -3; D < 2; ++D)
                X[I++] = Rest(D, 4);
            for (int K = 5; K < 8; ++K)
                X[I++] = Rest(0, K);
            for (int K = 8; K < 10; ++K)
                for (int D = -1; D < 2; ++D)
                    X[I++] = Rest(D, K);
            for (int K = 0; K < Per; ++K)
                X[I++] = C % Per == K;
            float O[2] = {NetG[0], NetG[1]};
            for (int H = 0; H < NetH; ++H)
            {
                float V = NetD[H];
                for (int K = 0; K < 2 * NetF + NetS; ++K)
                    V += NetC[H][K] * X[K];
                V = std::tanh(V);
                O[0] += NetE[0][H] * V;
                O[1] += NetE[1][H] * V;
            }
            Start[C] = 1 / (1 + std::exp(-O[0]));
            Ring[C] = 1 / (1 + std::exp(-O[1]));
        }
    }

    /** The bassline without the net, for songs where it is plain to hear: only patterns that really come back, and
     * not where it is just the kick's own lows. */
    inline void Plain(FLane& L, const std::vector<int>& Kicks, bool bLows)
    {
        std::vector<int> OnKick(L.Parts.size(), 0), Num(L.Parts.size(), 0), Step;
        std::vector<uint8_t> On;
        for (const FNote& N : L.Notes)
        {
            const int T = int(std::lround(N.Beat * Ticks));
            const auto K = std::lower_bound(Kicks.begin(), Kicks.end(), T - 5);
            ++Num[N.Part];
            const bool bOn = K != Kicks.end() && *K <= T + 5;
            OnKick[N.Part] += bOn;
            On.push_back(bOn);
            Step.push_back(N.Step);
        }
        std::vector<uint8_t> Ok;
        for (size_t I = 0; I < L.Parts.size(); ++I)
            Ok.push_back(bLows && L.Parts[I].Sure >= .79f && OnKick[I] * 10 < Num[I] * 8);
        // a bassline doesn't come with nearly every kick. Where it seems to, that is the bass being let up again
        // after each kick, and only the notes between the kicks are real
        for (size_t I = 0; I < L.Parts.size(); ++I)
        {
            const FPart& A = L.Parts[I];
            const auto F = std::lower_bound(Kicks.begin(), Kicks.end(), int(A.From * Ticks) - 5),
                       Z = std::lower_bound(F, Kicks.end(), int(A.To * Ticks) - 5);
            if (OnKick[I] * 100 < int(Z - F) * 75 || Z - F < 4)
                continue;
            std::vector<int> New(size_t(A.Steps), -1), Of(size_t(A.Steps), 0), Bad(size_t(A.Steps), 0);
            int K = 0;
            for (size_t Q = 0; Q < L.Notes.size(); ++Q)
                if (L.Notes[Q].Part == int(I) && L.Notes[Q].Step < A.Steps)
                {
                    ++Of[L.Notes[Q].Step];
                    Bad[L.Notes[Q].Step] += On[Q];
                }
            for (int Q = 0; Q < A.Steps; ++Q)
                if (Bad[Q] * 2 < Of[Q])
                    New[Q] = K++;
            for (size_t Q = 0; Q < L.Notes.size(); ++Q)
                if (L.Notes[Q].Part == int(I) && L.Notes[Q].Step < A.Steps)
                    Step[Q] = New[L.Notes[Q].Step];
            L.Parts[I].Steps = K;
            if (K < 1)
                Ok[I] = 0;
        }
        Sift(L, Ok, Step);
    }

    /** Keeps a plain pattern only when the net hears its notes between the kicks too, and hears clearly fewer notes
     * in all: what the plain way adds are the notes that come together with a kick, which the net misses. */
    inline void Agree(FLane& L, const FLane& Net, const FLine& Begin, const std::vector<int>& Kicks)
    {
        std::vector<uint8_t> Ok;
        std::vector<int> Step;
        for (const FNote& N : L.Notes)
            Step.push_back(N.Step);
        for (size_t I = 0; I < L.Parts.size(); ++I)
        {
            float Sum = 0;
            int Num = 0, All3 = 0, Other = 0;
            for (const FNote& N : L.Notes)
                if (N.Part == int(I))
                {
                    ++All3;
                    const int T = int(std::lround(N.Beat * Ticks));
                    const auto K = std::lower_bound(Kicks.begin(), Kicks.end(), T - 5);
                    if (K != Kicks.end() && *K <= T + 5)
                        continue;
                    const int C = int(std::floor(N.Beat * FNetIn::PerBeat));
                    float V = 0;
                    for (int Q = C - 1; Q <= C + 1; ++Q)
                        if (Q >= 0 && Q < int(Begin.size()))
                            V = std::max(V, Begin[Q]);
                    Sum += V;
                    ++Num;
                }
            for (const FNote& N : Net.Notes)
                Other += N.Beat >= L.Parts[I].From && N.Beat < L.Parts[I].To;
            Ok.push_back(Num > 3 && Sum >= .65f * float(Num) && float(All3) > 1.2f * float(Other));
        }
        Sift(L, Ok, Step);
    }

    /** Puts B's patterns where A has none. */
    inline void Fill(FLane& A, const FLane& B)
    {
        const std::vector<FPart> Had = A.Parts;
        std::vector<std::pair<FPart, int>> All3;
        for (size_t I = 0; I < Had.size(); ++I)
            All3.push_back({Had[I], int(I)});
        std::vector<FNote> Notes;
        for (size_t I = 0; I < B.Parts.size(); ++I)
        {
            double From = B.Parts[I].From;
            const double End = B.Parts[I].To;
            const auto Add = [&](double F, double T) {
                if (T - F < 4)
                    return;
                FPart Q = B.Parts[I];
                Q.From = F;
                Q.To = T;
                Q.Since = std::min(Q.Since, F);
                int Num = 0;
                const int Me = 1000 + int(All3.size());
                for (const FNote& N : B.Notes)
                    if (N.Part == int(I) && N.Beat >= F && N.Beat < T)
                    {
                        FNote O = N;
                        O.Part = Me;
                        Notes.push_back(O);
                        ++Num;
                    }
                if (Num)
                    All3.push_back({Q, Me});
            };
            for (const FPart& H : Had)
                if (H.To > From && H.From < End)
                {
                    Add(From, H.From);
                    From = std::max(From, H.To);
                }
            Add(From, End);
        }
        std::sort(All3.begin(), All3.end(),
                  [](const auto& X, const auto& Y) { return X.first.From < Y.first.From; });
        Notes.insert(Notes.end(), A.Notes.begin(), A.Notes.end());
        FLane O;
        for (size_t I = 0; I < All3.size(); ++I)
        {
            O.Parts.push_back(All3[I].first);
            for (FNote N : Notes)
                if (N.Part == All3[I].second)
                {
                    N.Part = int(I);
                    O.Notes.push_back(N);
                }
        }
        std::sort(O.Notes.begin(), O.Notes.end(), [](const FNote& X, const FNote& Y) { return X.Beat < Y.Beat; });
        A = O;
    }

    // The main score deliberately folds identical bars and rejects stray
    // notes. Pick individual attacks first, preserving syncopation, rests and
    // one-off fills. Share the existing filters and learned kick subtraction.
    inline FBoothAccentTrack Attacks(const FEar& S, const std::vector<uint8_t>& Number, const FLine& Hide,
                                     const FLine& Bass, const FLine& Snare)
    {
        FBoothAccentTrack Out;
        if (!S.bFine || S.N < 12 || int(Number.size()) < S.Beats)
            return Out;
        const auto Left = [&](int T, int Band) {
            if (T < 0 || T >= S.N)
                return 0.f;
            return std::max(0.f, S.Row(T)[Band] - 1.6f * Hide[size_t(T) * Bands + Band]);
        };
        // Three short windows give an attack, its preceding floor and a
        // check on the first part of the sustain. The absolute gates suppress
        // rises from digital silence and quiet tails between phrases.
        FLine Lows(S.N), Crack(S.N), LScore(S.N), SScore(S.N);
        for (int T = 0; T < S.N; ++T)
        {
            Lows[T] = Left(T, WLow);
            Crack[T] = Left(T, Body) + Left(T, Snap);
            const auto After = [&](int B) {
                return (Left(T, B) + Left(T + 1, B) + Left(T + 2, B)) / 3.f;
            };
            // Hold the first measured floor through the opening edge. Assuming
            // silence would make a file that starts mid-sound fire on frame 0.
            const auto Before = [&](int B) {
                return (Left(std::max(0, T - 4), B) + Left(std::max(0, T - 3), B) + Left(std::max(0, T - 2), B)) /
                       3.f;
            };
            const float Sub = Db(After(WLow)), Mid = Db(After(WMid));
            const float Jump = Sub - Db(Before(WLow));
            if (Sub > -40.f && Jump > 3.5f)
            {
                const float Note = Ramp(Bass[T], .16f, .65f);
                const float Ring = Db((Left(T + 3, WLow) + Left(T + 4, WLow)) * .5f);
                // The body of a low-tuned snare often reaches the sub band.
                // Require dominant lows or positive evidence from the bass net.
                const float BodyRatio = Ramp(Sub - Mid, -2.f, 3.f);
                LScore[T] = Ramp(Sub, -40.f, -20.f) * Ramp(Jump, 3.5f, 11.f) * Ramp(Ring - Sub, -13.f, -5.f) *
                            std::max(BodyRatio, Note);
            }
            // Snares and claps need a simultaneous body and crack, with some
            // energy under 1.5 kHz. A high hat or a low note alone cannot fire.
            const float Core = Db(After(Body)), Edge = Db(After(Snap));
            const float Rise = std::min(Core - Db(Before(Body)), Edge - Db(Before(Snap)));
            if (Core > -49.f && Edge > -49.f && Rise > 4.f)
            {
                const float Chest = Db(After(WUp) + After(WMid));
                const float Shape = Ramp(Chest - Edge, -10.f, -2.f) * Ramp(Core - Db(After(Air)), -11.f, -3.f);
                // Dull, slow rises are often crowd voices. A sharp rise still
                // reads at full strength even if the high end has been rolled off.
                const float Bright = std::max(Ramp(Db(After(Air)) - Edge, -24.f, -10.f), Ramp(Rise, 7.f, 12.f));
                const float Residue = Ramp(std::max(Core, Edge) - Sub, -20.f, -8.f);
                SScore[T] = Ramp(std::min(Core, Edge), -49.f, -28.f) * Ramp(Rise, 4.f, 12.f) * Shape * Residue *
                            (.77f + .23f * Snare[T]) * (.68f + .32f * Bright);
            }
        }
        for (int T = 0; T < S.N; ++T)
        {
            const auto Pick = [&](const FLine& Score, const FLine& Band, bool Low) {
                const float V = Score[T];
                if (V < (Low ? .22f : .28f))
                    return;
                for (int I = std::max(0, T - 2); I < std::min(S.N, T + 3); ++I)
                    if (Score[I] > V || (I < T && Score[I] == V))
                        return;
                // On a simultaneous snare, require a low body within 3 dB
                // of the mids. This keeps a real layered bass attack but rejects
                // the snare's low resonance even when the bass net votes for it.
                if (Low &&
                    std::max({SScore[std::max(0, T - 1)], SScore[T], SScore[std::min(T + 1, S.N - 1)]}) >= .28f)
                {
                    float LowBody = 0.f, MidBody = 0.f;
                    for (int J = T; J < T + 6; ++J)
                    {
                        LowBody += Left(J, WLow);
                        MidBody += Left(J, WMid);
                    }
                    if (LowBody < .5f * MidBody)
                        return;
                }
                const float Tick = std::clamp(Onset(Band, T, 3), 0.f, float(S.N - 1));
                const int B = int(Tick) / Ticks;
                Out.Add(Low, S.Sec(Tick), .27f + .73f * V, Number[B] - 1.f + (Tick - B * Ticks) / Ticks);
            };
            Pick(LScore, Lows, true);
            Pick(SScore, Crack, false);
        }
        return Out;
    }

    // Optional intermediate values for visualizing the analysis outside the game.
    struct FPeek
    {
        FLine Kick, Bass, Snare, Pluck, Tone;
        std::vector<int> Kicks;
        std::vector<uint8_t> Train;
        FNetIn In;
    };

    inline FPattern Find(FEar& S, const std::vector<uint8_t>& Number, const BoothArc::FArc& Arc,
                         FPeek* Peek = nullptr)
    {
        FPattern R;
        const int N = S.N;
        if (S.Beats < 32 || int(Arc.Kick.size()) != S.Beats)
            return R;
        const std::vector<FBar> Bs = BarsOf(Number, Arc);
        if (Bs.size() < 4)
            return R;
        std::vector<float> D(S.E.size());
        for (size_t I = 0; I < D.size(); ++I)
            D[I] = Db(S.E[I]);
        const auto L = [&](int T, int B) {
            return D[size_t(std::clamp(T, 0, N - 1)) * Bands + B];
        };
        const auto Jump = [&](int T, int B) {
            return std::max(L(T, B), L(T + 1, B)) - (L(T - 4, B) + L(T - 3, B) + L(T - 2, B)) / 3;
        };
        // ---- the kick: what does one sound like in this song? The middle one of all beats on which the net heard
        // a kick, 9 ticks of every tone. Whatever sounds like it is a kick, louder or softer
        static constexpr int Long = 9;
        std::vector<int> On, Kicks;
        int Shift = 0;
        FLine NewKick(N, 0.f), LoudKick(N, -60.f), Gain;

        struct FShape
        {
            float Mid[Long][Tones] = {}, Weigh[Long][Tones] = {}, Sum = 0;
            bool bOk = false;
        };

        std::vector<FShape> Shapes(2 + S.Beats / 64); // [0] of the whole song, the others of 128 beats each, 64
                                                      // apart: the same kick sounds different under a drop
        {
            std::vector<float> Sum(17, 0.f);
            for (int B = 1; B + 1 < S.Beats; ++B)
                if (Arc.Kick[B])
                    for (int Q = -8; Q <= 8; ++Q)
                    {
                        const int T = B * Ticks + Q;
                        Sum[Q + 8] += std::clamp(Jump(T, WMid), 0.f, 30.f) + std::clamp(Jump(T, WLow), 0.f, 30.f);
                    }
            Shift = int(std::max_element(Sum.begin(), Sum.end()) - Sum.begin()) - 8;
        }
        for (int B = 1; B + 1 < S.Beats; ++B)
            if (Arc.Kick[B])
            {
                int Top = 0;
                float Most = -99;
                for (int Q = -3; Q <= 3; ++Q)
                    if (const float J = Jump(B * Ticks + Shift + Q, WMid) - .3f * float(std::abs(Q)); J > Most)
                    {
                        Most = J;
                        Top = Q;
                    }
                if (Most > 3)
                    On.push_back(B * Ticks + Shift + Top);
            }
        if (On.size() >= 8)
        {
            for (int I = 0; I < int(Shapes.size()); ++I)
            {
                std::vector<int> Of;
                for (int T : On)
                    if (!I || std::abs(T - ((I - 1) * 64 + 32) * Ticks) < 64 * Ticks)
                        Of.push_back(T);
                if (int(Of.size()) < (I ? 24 : 8))
                    continue;
                FShape& A = Shapes[I];
                A.bOk = true;
                float Most = -99;
                FLine X;
                const size_t Step = 1 + Of.size() / (I ? 40 : 160);
                for (int Q = 0; Q < Long; ++Q)
                    for (int B = 2; B < Tones; ++B)
                    {
                        X.clear();
                        for (size_t K = 0; K < Of.size(); K += Step)
                            X.push_back(L(Of[K] + Q, B));
                        A.Mid[Q][B] = Pct(X, 50);
                        Most = std::max(Most, A.Mid[Q][B]);
                    }
                for (int Q = 0; Q < Long; ++Q)
                {
                    float M = -99;
                    for (int B = 2; B < Tones; ++B)
                        M = std::max(M, A.Mid[Q][B]);
                    for (int B = 2; B < Tones; ++B)
                        A.Sum += A.Weigh[Q][B] =
                            std::clamp((A.Mid[Q][B] - std::max(M, Most - 12) + 20) / 20, 0.f, 1.f);
                }
            }
            const auto Like1 = [&](const FShape& A, int T, float& G) {
                float Sum = 0, Off = 0;
                for (int Q = 0; Q < Long; ++Q)
                    for (int B = 2; B < Tones; ++B)
                        Sum += A.Weigh[Q][B] * (L(T + Q, B) - A.Mid[Q][B]);
                G = Sum / A.Sum;
                for (int Q = 0; Q < Long; ++Q)
                    for (int B = 2; B < Tones; ++B)
                    {
                        const float O = L(T + Q, B) - A.Mid[Q][B] - G;
                        Off += A.Weigh[Q][B] * (O < 0 ? -O : .8f * O);
                    }
                return Off / A.Sum;
            };
            const auto Like = [&](int T, float& G) {
                float Best = Like1(Shapes[0], T, G);
                const int I = 1 + std::clamp(T / Ticks / 64, 0, int(Shapes.size()) - 2);
                if (Shapes[I].bOk)
                {
                    float G2;
                    const float O = Like1(Shapes[I], T, G2);
                    if (O < Best)
                    {
                        Best = O;
                        G = std::min(G, G2);
                    }
                }
                return Best;
            };
            FLine X;
            float G;
            for (size_t I = 0; I < On.size(); I += 1 + On.size() / 200)
                X.push_back(Like(On[I], G));
            const float Near = std::clamp(Pct(X, 50), 1.1f, 2.6f);
            for (int T = 4; T < N - Long; ++T)
            {
                const float J = Jump(T, WMid);
                if (J < 2.5f || J < Jump(T - 1, WMid) || J < Jump(T + 1, WMid))
                    continue;
                float Best = 99, Bg = 0;
                int At = T;
                for (int Q = -2; Q <= 2; ++Q)
                    if (const float O = Like(T + Q, G); O < Best)
                    {
                        Best = O;
                        Bg = G;
                        At = T + Q;
                    }
                const int B = std::clamp((At - Shift + Ticks / 2) / Ticks, 0, S.Beats - 1);
                const bool bOn = std::abs(At - Shift - B * Ticks) < 4 && Arc.Kick[B];
                const float V =
                    Ramp(Best, (bOn ? 3.4f : 2.f) * Near + .6f, (bOn ? 2.2f : 1.4f) * Near + .3f) *
                    Ramp(Bg, -22,
                         -14); // where the net already heard one, a kick may sound a little less like itself
                if (V > NewKick[At])
                {
                    NewKick[At] = V;
                    for (int Q = 0; Q < 10 && At + Q < N; ++Q)
                        LoudKick[At + Q] = std::min(0.f, Bg);
                }
            }
            for (int T = 0; T < N; ++T)
                if (NewKick[T] > .4f && (Kicks.empty() || T - Kicks.back() > 6))
                {
                    Kicks.push_back(T);
                    Gain.push_back(LoudKick[T]);
                }
        }
        FLine Clean[4], Beats2;
        for (FLine& X : Clean)
            X.assign(N, 0.f);
        for (int T = 0; T < N; ++T)
            Clean[0][T] = S.Row(T)[WMid];
        {
            FLine X;
            for (int T : Kicks)
                if (const float O = Onset(Clean[0], T, 3), Q = O - float(Ticks) * std::floor(O / Ticks + .5f);
                    std::abs(Q) < 8)
                    X.push_back(Q);
            const float Off = X.size() > 7 ? Pct(X, 50) : 0.f;
            R.Off = Off / Ticks;
            if (X.size() > 7)
                for (int K = 0; K < 4; ++K)
                    Beats2.push_back(float(K * Ticks) + Off);
        } // Beats2: where in a bar this song's kicks really land
        // ---- everything but the kick: how loud a kick on its own is in each band, tick by tick, from the beats
        // where the least else is going on. That is taken off
        std::vector<float> Tail(size_t(Ticks) * Bands, 0.f), Hide(size_t(N) * Bands, 0.f);
        if (Kicks.size() >= 8)
        {
            std::vector<int> Use, Alone;
            for (size_t I = 0; I + 1 < Kicks.size(); ++I)
                if (Kicks[I + 1] - Kicks[I] >= Ticks - 4 && Gain[I] > -4)
                {
                    Use.push_back(Kicks[I]);
                    if (!Arc.Bass[std::min(S.Beats - 1, (Kicks[I] + 4) / Ticks)])
                        Alone.push_back(Kicks[I]);
                }
            const auto Few = [](std::vector<int>& X) {
                if (X.size() <= 120)
                    return;
                std::vector<int> F;
                for (size_t I = 0; I < 120; ++I)
                    F.push_back(X[I * X.size() / 120]);
                X = F;
            };
            Few(Use);
            Few(Alone);
            const bool bAlone = Alone.size() >= 24;
            if (Use.size() >= 8)
                for (int Q = 0; Q < Ticks; ++Q)
                    for (int B = 0; B < All; ++B)
                    {
                        FLine X;
                        for (int T : Use)
                            if (T + Q < N)
                                X.push_back(S.Row(T + Q)[B]);
                        float V = Pct(X, 22);
                        if (bAlone)
                        {
                            X.clear();
                            for (int T : Alone)
                                if (T + Q < N)
                                    X.push_back(S.Row(T + Q)[B]);
                            V = std::min(V, Pct(X, 40));
                        }
                        Tail[size_t(Q) * Bands + B] = V;
                    }
            for (size_t I = 0; I < Kicks.size(); ++I)
            {
                const int T = Kicks[I];
                const float G = std::pow(10.f, Gain[I] / 10);
                for (int Q = -2; Q < Ticks && T + Q < N; ++Q)
                    if (T + Q >= 0)
                        for (int B = 0; B < All; ++B)
                        {
                            float& H = Hide[size_t(T + Q) * Bands + B];
                            H = std::max(H,
                                         G * std::max(Tail[size_t(std::max(0, Q)) * Bands + B],
                                                      Tail[size_t(std::clamp(Q + 1, 0, Ticks - 1)) * Bands + B]));
                        }
            }
        }
        // ---- the bassline: tones from 45 to 400 Hz. While a kick covers a tone we keep the last thing we heard of
        // it, and what is new once the kick lets go is a note that came with the kick
        static constexpr int Lo = 1, Hi = 21;
        float BassTop;
        {
            FLine X;
            for (int T = 0; T < N; T += 5)
                if (Arc.Bass[T / Ticks] && S.Row(T)[WLow] > 0)
                {
                    float M = 0;
                    for (int B = Lo; B < Hi; ++B)
                    {
                        const float E = S.Row(T)[B], H = Hide[size_t(T) * Bands + B];
                        if (E > 2.5f * H)
                            M = std::max(M, E - H);
                    }
                    if (M > 0)
                        X.push_back(M);
                }
            BassTop = X.size() > 40 ? Db(Pct(X, 85)) : 99.f;
        }
        FLine NewBass(N, 0.f), LoudBass(N, -60.f), Strict(N, 0.f);
        bool bLows = false; // bLows: next to the kick there really is a bassline to hear
        if (BassTop < 90)
        {
            const float Floor = BassTop - 21;
            std::vector<float> Y(size_t(N) * Hi, 0.f);
            std::vector<int> Since(size_t(N) * Hi,
                                   -1); // Since: this tone was covered until here, from that tick on
            for (int B = Lo; B < Hi; ++B)
            {
                float Held = 0;
                int Start = -1;
                for (int T = 0; T < N; ++T)
                {
                    const int Z = std::min(T + 1, N - 1), Zz = std::min(T + 2, N - 1);
                    const float E = (S.Row(T)[B] + S.Row(Z)[B] + S.Row(Zz)[B]) / 3,
                                H = (Hide[size_t(T) * Bands + B] + Hide[size_t(Z) * Bands + B] +
                                     Hide[size_t(Zz) * Bands + B]) /
                                    3;
                    const bool bHidden = E < 3 * H && Db(1.6f * H) > Floor;
                    if (bHidden)
                    {
                        if (Start < 0)
                            Start = T;
                    }
                    else
                    {
                        if (Start >= 0 && T - Start > 1)
                            Since[size_t(T) * Hi + B] = Start;
                        Start = -1;
                        Held = std::max(0.f, Db(std::max(0.f, E - 1.6f * H)) - Floor);
                    }
                    Y[size_t(T) * Hi + B] = Held;
                }
            }
            for (int T = 0; T < N; ++T)
            {
                float M = 0;
                for (int B = Lo; B < Hi; ++B)
                    M = std::max(M, Y[size_t(T) * Hi + B]);
                LoudBass[T] = std::min(0.f, M - 21);
                if (M <= 0)
                    LoudBass[T] = -60;
            }
            const auto Of = [&](int T, int B) {
                return Y[size_t(std::clamp(T, 0, N - 1)) * Hi + B];
            };
            std::vector<int> Last(N, -999);
            for (int T : Kicks)
                for (int Q = 0; Q < 20 && T + Q < N; ++Q)
                    Last[T + Q] = T;
            FLine Swell(N, 0.f);
            for (int B = Lo; B < Hi; ++B)
            {
                const float W = B < 15 ? 1.f : 1.f - (B - 14) * .12f;
                for (int T = 5; T < N - 6; ++T)
                {
                    const int From = Since[size_t(T) * Hi + B];
                    if (From >= 0)
                    {
                        const float J = (Of(T + 1, B) + Of(T + 2, B) + Of(T + 3, B)) / 3 -
                                        (Of(From - 1, B) + Of(From - 2, B)) / 2;
                        if (J > 4)
                            NewBass[std::min(From + 2, T)] += W * std::min(J, 14.f) / 26;
                    }
                    bool bNear = false;
                    for (int Q = -5; Q <= 5 && !bNear; ++Q)
                        bNear = Since[size_t(std::clamp(T + Q, 0, N - 1)) * Hi + B] >= 0;
                    if (bNear)
                        continue;
                    const float To = (Of(T + 1, B) + Of(T + 2, B) + Of(T + 3, B) + Of(T + 4, B)) / 4,
                                Fr = (Of(T - 5, B) + Of(T - 4, B) + Of(T - 3, B) + Of(T - 2, B)) / 4, J = To - Fr;
                    if (Last[T] >= 0 && T - Last[T] > 3 && (J < 10 || Fr > 6))
                    {
                        float Was = Fr;
                        for (int Q = 3; Q < 12; ++Q)
                            Was = std::max(Was, (Of(Last[T] - Q, B) + Of(Last[T] - Q - 1, B)) / 2);
                        const float K = To - Was;
                        if (K > 3)
                            Swell[T] += W * std::min(K, 14.f) / 26;
                        continue;
                    }
                    if (J > 4)
                        NewBass[T] += W * std::min(J - 2, 14.f) / 26;
                }
            }
            // a bass note has lows.
            FLine Low(N, -99.f), X2;
            for (int T = 0; T < N; ++T)
                Low[T] = Db(std::max(0.f, S.Row(T)[WLow] - 1.6f * Hide[size_t(T) * Bands + WLow]));
            for (int T = 0; T < N; T += 5)
                if (Arc.Bass[T / Ticks] && Low[T] > -90)
                    X2.push_back(Low[T]);
            float KickLow = -99;
            {
                FLine X3;
                for (int T : Kicks)
                    X3.push_back(std::max({L(T, WLow), L(T + 2, WLow), L(T + 4, WLow), L(T + 6, WLow)}));
                if (X3.size())
                    KickLow = Pct(X3, 50);
            }
            bLows = X2.size() > 40 && Pct(X2, 85) > KickLow - 6;
            const float LowTop = std::max(KickLow - 6, X2.size() > 40 ? Pct(X2, 85) : 99.f);
            for (int T : Kicks)
            {
                float M = 0;
                for (int Q = 4; Q < 20 && T + Q < N; ++Q)
                    M = std::max(M, Swell[T + Q]);
                NewBass[T] = std::max(NewBass[T], NewBass[T] * .5f + M);
            }
            Strict = NewBass;
            for (int T = 0; T < N; ++T)
                if (Strict[T] > 0)
                {
                    float M = -99;
                    for (int Q = 0; Q < 18 && T + Q < N; ++Q)
                        M = std::max(M, Low[T + Q]);
                    Strict[T] *= Ramp(M - LowTop, -14, -9);
                }
        }
        // the net says which twelfth of a beat a note starts in, the rough line above says where in it
        FLine Begin, Ring;
        {
            const FNetIn In = NetIn(S, Hide, NewKick, NewBass, Bs, Arc);
            AskNet(In, Begin, Ring);
            if (Peek)
                Peek->In = In;
        }
        {
            FLine Rough = NewBass;
            for (int T = 0; T < N; ++T)
            {
                const float At = (float(T) - 1.5f) / FNetIn::Cell;
                const int C = int(std::floor(At));
                const auto P = [&](int I) {
                    return I >= 0 && I < int(Begin.size()) ? Begin[I] : 0.f;
                };
                const float V = P(C) + (P(C + 1) - P(C)) * (At - float(C));
                if (V < .05f)
                {
                    NewBass[T] = 0;
                    continue;
                }
                float M = .15f;
                for (int Q = -6; Q <= 6; ++Q)
                    M = std::max(M, Rough[std::clamp(T + Q, 0, N - 1)]);
                NewBass[T] = V * (.4f + .6f * Rough[T] / M);
            }
        }
        // ---- snares and claps: a burst of noise, wide from 700 Hz to 6 kHz. Plucks: a few tones between 250 Hz
        // and 1.4 kHz jump up, the others don't
        FLine Burst(N, 0.f), NewSnare(N, 0.f), LoudSnare(N, -60.f), NewPluck(N, 0.f), LoudPluck(N, -60.f);
        std::vector<float> C(size_t(N) * Bands, -99.f);
        for (int T = 0; T < N; ++T)
            for (int B = 16; B < All; ++B)
            {
                const float E = S.Row(T)[B], H = Hide[size_t(T) * Bands + B];
                C[size_t(T) * Bands + B] = Db(std::max(0.f, E - 1.6f * H));
            }
        if (Peek)
            Peek->Tone = C;
        const auto Cl = [&](int T, int B) {
            return C[size_t(std::clamp(T, 0, N - 1)) * Bands + B];
        };
        const auto Rise = [&](int T, int B) {
            return std::max({Cl(T, B), Cl(T + 1, B), Cl(T + 2, B)}) -
                   (Cl(T - 4, B) + Cl(T - 3, B) + Cl(T - 2, B)) / 3;
        };
        {
            FLine X, Z;
            for (int T = 0; T < N; T += 3)
            {
                X.push_back(Cl(T, Body));
                Z.push_back(Cl(T, Snap));
            }
            const float Bt = Pct(X, 97), St = Pct(Z, 97);
            for (int T = 4; T < N - 4; ++T)
            {
                LoudSnare[T] = std::min(0.f, Cl(T, Body) - Bt);
                Burst[T] = std::min(Rise(T, Snap), std::max(Rise(T, Body), Rise(T, WMid)));
                const float A = std::max({Cl(T, Body), Cl(T + 1, Body), Cl(T + 2, Body)}),
                            B = std::max({Cl(T, Snap), Cl(T + 1, Snap), Cl(T + 2, Snap)});
                if (A < Bt - 14 || B < St - 14)
                    continue;
                const float J = std::min(Rise(T, Body), Rise(T, Snap));
                if (J < 3)
                    continue;
                int Wide = 0;
                for (int K = 25; K < Tones; ++K)
                    Wide += Rise(T, K) > 4;
                NewSnare[T] =
                    Ramp(A, Bt - 14, Bt - 5) * Ramp(B, St - 14, St - 5) * Ramp(J, 2, 11) * Ramp(float(Wide), 1, 5);
            }
        }
        {
            FLine X;
            for (int T = 0; T < N; T += 3)
            {
                float M = -99;
                for (int B = 17; B < Tones; ++B)
                    M = std::max(M, Cl(T, B));
                X.push_back(M);
            }
            const float Pt = Pct(X, 93), Low = Pt - 24;
            for (int T = 5; T < N - 5; ++T)
            {
                static constexpr int Hw = Tones - 17;
                float J[Hw], M = -99, Top = -99;
                for (int B = 17; B < Tones; ++B)
                {
                    const float A = (Cl(T + 1, B) + Cl(T + 2, B) + Cl(T + 3, B)) / 3;
                    J[B - 17] = std::clamp(
                        std::max(A, Low) -
                            std::max((Cl(T - 5, B) + Cl(T - 4, B) + Cl(T - 3, B) + Cl(T - 2, B)) / 4, Low),
                        0.f, 24.f);
                    if (J[B - 17] > 5)
                        Top = std::max(Top, A);
                    M = std::max(M, Cl(T, B));
                }
                LoudPluck[T] = std::min(0.f, M - Pt);
                std::sort(J, J + Hw);
                NewPluck[T] = Ramp(Top, Pt - 16, Pt - 6) *
                              Ramp((J[Hw - 1] + J[Hw - 2] + J[Hw - 3] + J[Hw - 4]) / 4 - J[Hw / 4], 3, 12);
            }
        }
        R.Accents = Attacks(S, Number, Hide, NewBass, NewSnare);
        // ---- fold the bars of every stretch on top of each other and keep what comes back
        for (int T = 0; T < N; ++T)
        {
            const float *E = S.Row(T), *H = &Hide[size_t(T) * Bands];
            const auto Left = [&](int B) {
                return std::max(0.f, E[B] - 1.6f * H[B]);
            };
            Clean[1][T] = Left(WLow) + Left(WMid);
            Clean[2][T] = Left(Body) + Left(Snap);
            Clean[3][T] = Left(WUp) + Left(Body);
        }
        FTaste Tk;
        Tk.Least = .4f;
        if (Kicks.size() >= 8)
            R.Kick = Fold(S, Bs, NewKick, LoudKick, Clean[0], Tk, Beats2);
        FTaste Tb;
        Tb.Snap = 3;
        Tb.Reach = 22;
        Tb.Quiet = -9;
        R.Bass = Fold(S, Bs, NewBass, LoudBass, FLine(), Tb, Beats2);
        FTaste Ts;
        Ts.Snap = 3;
        R.Snare = Fold(S, Bs, NewSnare, LoudSnare, Clean[2], Ts, Beats2);
        FTaste Tp;
        Tp.Snap = 3;
        Tp.Least = .45f;
        Tp.Same = .7f;
        Tp.Quiet = -9;
        R.Pluck = Fold(S, Bs, NewPluck, LoudPluck, Clean[3], Tp, Beats2);
        Own(R);
        Doubt(R, Begin);
        {
            FLane Known = Fold(S, Bs, Strict, LoudBass, FLine(), Tb, Beats2);
            Plain(Known, Kicks, bLows);
            Agree(Known, R.Bass, Begin, Kicks);
            Fill(Known, R.Bass);
            R.Bass = Known;
        }
        R.Pluck = FLane(); // the plucks are off for now: it finds a third of them and invents more than it finds
        {
            FLine Level3(N);
            for (int T = 0; T < N; ++T)
                Level3[T] = std::max({L(T, WMid), L(T, WUp), L(T, Body)});
            const float Off = Beats2.empty() ? 0.f : Beats2[0];
            const std::vector<uint8_t> Train = Trains(S, D, Off);
            if (Peek)
                Peek->Train = Train;
            Rolls(R, S, Arc, Kicks, LoudKick, Burst, LoudSnare, Train, Off, Level3);
        }
        for (FLane* X : {&R.Kick, &R.Bass, &R.Snare, &R.Pluck})
            Thin(*X, S, false);
        Thin(R.Roll, S, true);
        if (Peek)
        {
            Peek->Kick = NewKick;
            Peek->Bass = NewBass;
            Peek->Snare = NewSnare;
            Peek->Pluck = NewPluck;
            Peek->Kicks = Kicks;
        }
        return R;
    }
}
