// The arc of a song: is there a kick, is there a bassline, where are the breaks, the build-ups and the drops. Plain
// C++ without Unreal, so tools/arc can test the very same code.

#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace BoothArc
{
    struct FDrop
    {
        int Break = 0, Build = 0, Beat = 0, End = 0;
        float Size = 0;
    }; // all in beats, counted from the song's first

    struct FArc
    {
        std::vector<uint8_t> Kick, Bass;
        std::vector<float> Energy;
        std::vector<FDrop> Drops;
        int BassIn = -1, MixOut = -1, Grid = 0;
    };

    typedef std::vector<double> FRow;

    inline constexpr int In = 28, Mid = 16;
    extern inline const float A[Mid][In], B[Mid], C[2][Mid], D[2]; // the small net, below

    inline double Db(double E)
    {
        return 10 * std::log10(std::max(E, 1e-10));
    }

    inline double Pct(FRow X, double P)
    {
        if (X.empty())
            return 0;
        std::sort(X.begin(), X.end());
        const double At = P / 100 * (X.size() - 1);
        const size_t I = size_t(At);
        return I + 1 < X.size() ? X[I] + (X[I + 1] - X[I]) * (At - I) : X.back();
    }

    /** Energy per beat, 4 bands, 16 slices: low 35-120 Hz (kick and bass), low mid 140-350, mid 400 up, high about
     * 2500 up. */
    struct FSlices
    {
        int N = 0;
        std::vector<float> E;

        float& At(int Beat, int Band, int Slice) { return E[(Beat * 4 + Band) * 16 + Slice]; }

        float At(int Beat, int Band, int Slice) const { return E[(Beat * 4 + Band) * 16 + Slice]; }

        double Mean(int Beat, int Band, int From, int To) const
        {
            double S = 0;
            for (int K = From; K < To; ++K)
                S += At(Beat, Band, K);
            return S / (To - From);
        }

        double Most(int Beat, int Band, int From, int To) const
        {
            double S = 0;
            for (int K = From; K < To; ++K)
                S = std::max(S, double(At(Beat, Band, K)));
            return S;
        }
    };

    struct FFilter // one second-order filter
    {
        double B0, B1, B2, A1, A2, Z1 = 0, Z2 = 0;

        FFilter(bool bLow, double F, double Q, double Rate)
        {
            const double W = 2 * 3.14159265358979323846 * F / Rate, Co = std::cos(W), Al = std::sin(W) / (2 * Q),
                         A0 = 1 + Al, S = bLow ? 1 - Co : 1 + Co;
            B0 = B2 = S / 2 / A0;
            B1 = (bLow ? S : -S) / A0;
            A1 = -2 * Co / A0;
            A2 = (1 - Al) / A0;
        }

        double Run(double X)
        {
            const double Y = B0 * X + Z1;
            Z1 = B1 * X - A1 * Y + Z2;
            Z2 = B2 * X - A2 * Y;
            return Y;
        }
    };

    inline std::vector<int64_t> Edges(const std::vector<double>& Beats, double Rate, int64_t Most)
    {
        std::vector<int64_t> R;
        const int N = int(Beats.size());
        R.reserve(N * 16 + 1);
        for (int I = 0; I < N; ++I)
        {
            const double Len = I + 1 < N ? Beats[I + 1] - Beats[I] : Beats[I] - Beats[I - 1];
            for (int K = 0; K < 16; ++K)
                R.push_back(int64_t((Beats[I] + Len * K / 16) * Rate));
        }
        R.push_back(2 * R.back() - R[R.size() - 2]);
        for (int64_t& X : R)
            X = std::clamp<int64_t>(X, 0, Most);
        return R;
    }

    /** From the audio itself. */
    inline FSlices Slices(const int16_t* Pcm, int64_t Frames, int Channels, int Rate,
                          const std::vector<double>& Beats)
    {
        const int Step = std::max(1, int(std::lround(Rate / 5512.5)));
        const double R = double(Rate) / Step, Q = .7071;
        const int64_t Most = Frames / Step;
        FSlices S;
        S.N = int(Beats.size());
        S.E.assign(size_t(S.N) * 64, 0.f);
        const std::vector<int64_t> Edge = Edges(Beats, R, Most);
        FFilter L1(false, 35, Q, R), L2(true, 120, .54119610, R), L3(true, 120, 1.30656296, R),
            M1(false, 140, Q, R), M2(false, 140, Q, R), M3(true, 350, Q, R), H1(false, 400, Q, R);
        size_t K = 0;
        double Sum[4] = {};
        int64_t Count = 0;
        const float Unit = 1.f / 32768 / Channels;
        const auto Close = [&] {
            if (Count)
                for (int Q2 = 0; Q2 < 4; ++Q2)
                    S.At(int(K / 16), Q2, int(K % 16)) = float(Sum[Q2] / Count);
            Sum[0] = Sum[1] = Sum[2] = Sum[3] = 0;
            Count = 0;
        };
        for (int64_t I = 0; I < Most && K + 1 < Edge.size(); ++I)
        {
            while (K + 1 < Edge.size() && I >= Edge[K + 1])
            {
                Close();
                ++K;
            }
            if (K + 1 >= Edge.size())
                break;
            const int16_t* P = Pcm + I * Step * Channels;
            float Add = 0, Sq = 0;
            for (int J = 0; J < Step; ++J, P += Channels)
            {
                int V = 0;
                for (int Ch = 0; Ch < Channels; ++Ch)
                    V += P[Ch];
                const float X = V * Unit;
                Add += X;
                Sq += X * X;
            }
            const double X = Add / Step, Lo = L3.Run(L2.Run(L1.Run(X))), Lm = M3.Run(M2.Run(M1.Run(X))),
                         Mi = H1.Run(X);
            if (I < Edge[0])
                continue;
            Sum[0] += Lo * Lo;
            Sum[1] += Lm * Lm;
            Sum[2] += Mi * Mi;
            Sum[3] += std::max(0.0, Sq / Step - X * X);
            ++Count;
        }
        if (K + 1 < Edge.size())
            Close();
        return S;
    }

    /** From rekordbox's own waveform (3 bytes a column: mid, high, low), for a song whose audio is not loaded. */
    inline FSlices Slices(const uint8_t* Wave, int64_t Columns, double PerSecond, const std::vector<double>& Beats)
    {
        FSlices S;
        S.N = int(Beats.size());
        S.E.assign(size_t(S.N) * 64, 0.f);
        const std::vector<int64_t> Edge = Edges(Beats, PerSecond, Columns);
        static const int From[4] = {0, 0, 1, 2}; // the three bytes are low, mid, high; the drawing is squeezed, so
                                                 // squared once more it behaves like the audio
        for (size_t K = 0; K + 1 < Edge.size(); ++K)
        {
            const int64_t F = Edge[K], T = std::max(Edge[K + 1], std::min(F + 1, Columns));
            for (int Q = 0; Q < 4; ++Q)
            {
                double Sum = 0;
                for (int64_t I = F; I < T; ++I)
                {
                    const double X = Wave[I * 3 + From[Q]] / 127.0;
                    Sum += X * X * X * X;
                }
                S.At(int(K / 16), Q, int(K % 16)) = float(Sum / std::max<int64_t>(1, T - F));
            }
        }
        return S;
    }

    /** Kick or no kick, bassline or no bassline, as log odds. rekordbox's low band holds both, so the net looks at
     * how the low end behaves between the kicks, and measures everything against the song's own loud level. */
    inline void Odds(const FSlices& S, FRow& Kick, FRow& Bass)
    {
        const int N = S.N;
        std::vector<FRow> X(In, FRow(N));
        FRow On(N), Off(N), Last(N), Whole(N), T(N);
        for (int I = 0; I < N; ++I)
        {
            On[I] = S.Most(I, 0, 0, 4);
            Off[I] = S.Mean(I, 0, 7, 15);
            Last[I] = S.Mean(I, 0, 13, 16);
            Whole[I] = S.Mean(I, 0, 0, 16);
        }
        const double Loud = Db(Pct(Whole, 90));
        for (int I = 0; I < N; ++I)
            T[I] = S.Mean(I, 2, 0, 16);
        if (Loud - Db(Pct(T, 90)) < -15)
        {
            Kick.assign(N, -9);
            Bass.assign(N, -9);
            return;
        } // vocals on their own: no low end at all, and everything below compares a song with itself
        for (int I = 0; I < N; ++I)
        {
            X[0][I] = Db(On[I]) - Loud;
            for (int K = 1; K < 7; ++K)
                X[K][I] = Db(S.Mean(I, 0, 2 + 2 * K, 4 + 2 * K)) - Loud;
            X[7][I] = Db(std::min(S.Mean(I, 0, 7, 11), S.Mean(I, 0, 11, 15))) - Loud;
            const double Prev = Db(Last[std::max(0, I - 1)]);
            X[8][I] = Prev - Loud;
            X[9][I] = std::clamp(Db(On[I]) - Prev, -10.0, 40.0);
            Off[I] = Db(Off[I]) - Loud;
        }
        for (int Q = 1; Q < 4; ++Q)
        {
            for (int I = 0; I < N; ++I)
                T[I] = S.Most(I, Q, 0, 16);
            const double A9 = Db(Pct(T, 90));
            for (int I = 0; I < N; ++I)
                T[I] = S.Mean(I, Q, 0, 16);
            const double B9 = Db(Pct(T, 90));
            for (int I = 0; I < N; ++I)
            {
                X[8 + 2 * Q][I] = Db(S.Most(I, Q, 0, 4)) - A9;
                X[9 + 2 * Q][I] = Db(S.Mean(I, Q, 7, 15)) - B9;
            }
        }
        const auto Near = [N](const FRow& V, int I, int K, double& Mean, double& Most, double& Least) {
            Mean = 0;
            Most = -1e9;
            Least = 1e9;
            for (int J = I - K; J <= I + K; ++J)
            {
                const double Y = V[std::clamp(J, 0, N - 1)];
                Mean += Y / (2 * K + 1);
                Most = std::max(Most, Y);
                Least = std::min(Least, Y);
            }
        };
        const double Song[4] = {Pct(Off, 10), Pct(Off, 50), Pct(Off, 90), Pct(X[9], 50)};
        double Skip;
        Kick.assign(N, 0);
        Bass.assign(N, 0);
        for (int I = 0; I < N; ++I)
        {
            Near(Off, I, 2, X[16][I], X[17][I], X[18][I]);
            Near(X[0], I, 2, X[19][I], Skip, X[20][I]);
            double Five[5];
            for (int J = 0; J < 5; ++J)
                Five[J] = X[9][std::clamp(I + J - 2, 0, N - 1)];
            std::sort(Five, Five + 5);
            X[21][I] = Five[2];
            double Unused;
            Near(Off, I, 8, Unused, X[22][I], X[23][I]);
            for (int K = 0; K < 4; ++K)
                X[24 + K][I] = Song[K];
            double Y[2] = {D[0], D[1]};
            for (int M = 0; M < Mid; ++M)
            {
                double Sum = B[M];
                for (int K = 0; K < In; ++K)
                    Sum += A[M][K] * std::clamp(X[K][I], -45.0, 45.0) / 15;
                Sum = std::tanh(Sum);
                Y[0] += C[0][M] * Sum;
                Y[1] += C[1][M] * Sum;
            }
            Kick[I] = Y[0];
            Bass[I] = Y[1];
        }
    }

    struct FRun
    {
        int S, E;
        bool V;
    };

    inline std::vector<FRun> Runs(const std::vector<uint8_t>& M)
    {
        std::vector<FRun> O;
        int S = 0;
        const int N = int(M.size());
        for (int I = 1; I <= N; ++I)
            if (I == N || M[I] != M[S])
            {
                O.push_back({S, I, M[S] != 0});
                S = I;
            }
        return O;
    }

    /** Where the blocks of 32 beats begin: the bar where most changes happen, with rekordbox's phrase borders as
     * extra votes. */
    inline int Grid(int BeatNumber, const FRow& K, const FRow& B2, const FRow& Loud,
                    const std::vector<int>& Borders)
    {
        const int N = int(K.size()), First = (5 - BeatNumber) % 4;
        std::vector<double> Cs[3];
        const FRow* Src[3] = {&K, &B2, &Loud};
        double V[8] = {};
        for (int Q = 0; Q < 3; ++Q)
        {
            Cs[Q].assign(N + 1, 0);
            for (int I = 0; I < N; ++I)
                Cs[Q][I + 1] = Cs[Q][I] + (Q < 2 ? std::clamp((*Src[Q])[I], -3.0, 3.0)
                                                 : std::clamp((*Src[Q])[I], -30.0, 0.0) / 5);
        }
        for (int I = First; I < N; I += 4)
        {
            const int F = std::max(0, I - 8), T = std::min(N, I + 8);
            if (I - F >= 4 && T - I >= 4)
                for (int Q = 0; Q < 3; ++Q)
                    V[(I - First) / 4 % 8] +=
                        std::abs((Cs[Q][T] - Cs[Q][I]) / (T - I) - (Cs[Q][I] - Cs[Q][F]) / (I - F));
        }
        for (int P : Borders)
        {
            const int Off = ((P - First) % 32 + 32) % 32, Bar = (Off + 1) / 4;
            if (std::abs(Off - 4 * Bar) <= 1)
                V[Bar % 8] += 2;
        }
        int Best = 0;
        double Most = -1;
        for (int O = 0; O < 8; ++O)
        {
            const double S = V[O] + .6 * V[(O + 4) % 8] + .3 * (V[(O + 2) % 8] + V[(O + 6) % 8]);
            if (S > Most)
            {
                Most = S;
                Best = O;
            }
        }
        return First + 4 * Best;
    }

    /** The likeliest story (Viterbi): changing costs something, least on a border of 32 beats, most in the middle
     * of a bar. */
    inline void States(const FRow& K, const FRow& B2, int G, const std::vector<int>& Borders,
                       std::vector<uint8_t>& Kick, std::vector<uint8_t>& Bass)
    {
        const int N = int(K.size());
        std::vector<uint8_t> Edge(N, 0);
        for (int P : Borders)
            if (P >= 0 && P < N)
                Edge[P] = 1;
        std::vector<uint8_t> Back(size_t(N) * 4, 0);
        double Sc[4], New[4];
        const auto Fits = [&](int I, int S) {
            const double X = std::clamp(K[I], -3.0, 3.0) / 2, Y = std::clamp(B2[I], -3.0, 3.0) / 2;
            return (S & 1 ? X : -X) + (S & 2 ? Y : -Y);
        };
        static const double Flip[4] = {0, 1, 1, 1.4}; // both at once is one event more than two
        for (int S = 0; S < 4; ++S)
            Sc[S] = Fits(0, S);
        for (int I = 1; I < N; ++I)
        {
            const int Off = ((I - G) % 32 + 32) % 32;
            const double Cost = std::max(1.0, (Off == 0       ? 3.0
                                               : Off == 16    ? 4.0
                                               : Off % 8 == 0 ? 5.0
                                               : Off % 4 == 0 ? 7.5
                                                              : 12.0) -
                                                  (Edge[I] ? 2 : 0));
            for (int S = 0; S < 4; ++S)
            {
                int Best = 0;
                double Most = -1e18;
                for (int F = 0; F < 4; ++F)
                {
                    const double X = Sc[F] - Flip[F ^ S] * Cost;
                    if (X > Most)
                    {
                        Most = X;
                        Best = F;
                    }
                }
                New[S] = Most + Fits(I, S);
                Back[size_t(I) * 4 + S] = uint8_t(Best);
            }
            std::copy(New, New + 4, Sc);
        }
        Kick.assign(N, 0);
        Bass.assign(N, 0);
        int S = int(std::max_element(Sc, Sc + 4) - Sc);
        for (int I = N - 1; I >= 0; --I)
        {
            Kick[I] = S & 1;
            Bass[I] = S >> 1;
            S = Back[size_t(I) * 4 + S];
        }
    }

    /** Groove = kick and bassline together. Less than 9 beats without it is a fill, not a break, and less than 12
     * beats of it is a tease, not a drop. A break has no kick for 12 beats or no bass for 16; the groove coming
     * back is the drop. */
    inline void Marks(FArc& R)
    {
        const int N = int(R.Kick.size());
        std::vector<uint8_t> Gr(N);
        for (int I = 0; I < N; ++I)
            Gr[I] = R.Kick[I] && R.Bass[I];
        for (const FRun& Q : Runs(Gr))
            if (!Q.V && Q.E - Q.S < 9 && Q.S > 0 && Q.E < N)
                std::fill(Gr.begin() + Q.S, Gr.begin() + Q.E, uint8_t(1));
        for (const FRun& Q : Runs(Gr))
            if (Q.V && Q.E - Q.S < 12)
                std::fill(Gr.begin() + Q.S, Gr.begin() + Q.E, uint8_t(0));
        const std::vector<FRun> All = Runs(Gr);
        for (size_t J = 0; J < All.size(); ++J)
        {
            const int S = All[J].S;
            if (!All[J].V)
                continue;
            if (R.BassIn < 0)
                R.BassIn = S;
            if (S == 0)
                continue;
            int Br = All[J - 1].S;
            if (Br == 0) // nothing came before: only a drop if the kick had stopped, or never played, for a good
                         // while just before
            {
                int Z = S;
                for (int X = S; X > std::max(-1, S - 6); --X)
                    if (!R.Kick[std::max(0, X - 1)])
                    {
                        Z = X;
                        break;
                    }
                int Q = 0;
                while (Q < Z && !R.Kick[Z - 1 - Q])
                    ++Q;
                if (Q < 12 || (Q >= Z && S < 32))
                    continue;
                Br = Z - Q;
            }
            else
            {
                int NoKick = 0, NoBass = 0;
                for (int X = Br; X < S; ++X)
                {
                    NoKick += !R.Kick[X];
                    NoBass += !R.Bass[X];
                }
                if (NoKick < 12 && (NoBass < 16 || All[J].E - S < 16))
                    continue;
            }
            FDrop Dr;
            Dr.Break = Br;
            Dr.Beat = S;
            for (int X = std::max(Br + 1, S - 4); X <= S; ++X)
                if (R.Kick[X] && !R.Kick[X - 1])
                    Dr.Beat = X; // the kick coming back is the drop, even if the first bass note waits a beat
            R.Drops.push_back(Dr);
        }
        int First = -1;
        for (const FRun& Q : Runs(R.Bass))
            if (Q.V && Q.E - Q.S >= 8)
            {
                if (First < 0)
                    First = Q.S;
                R.MixOut = Q.E;
            }
        if (R.BassIn < 0)
            R.BassIn = First;
    }

    /** Some songs bring the kick back early with the lows filtered out, and sweep them in over 8 to 32 beats. The
     * drop is where the low end is all there, on a stronger border than where the kick came back (or on another
     * border of 32). */
    inline void Land(FArc& R, const FSlices& S)
    {
        const int N = S.N;
        FRow Sum(N + 1);
        for (int I = 0; I < N; ++I)
            Sum[I + 1] = Sum[I] + S.Mean(I, 0, 0, 16);
        const auto Bar = [&](int X) {
            return Db((Sum[X + 4] - Sum[X]) / 4);
        };
        const auto Rank = [&](int X) {
            const int Off = ((X - R.Grid) % 32 + 32) % 32;
            return Off == 0 ? 4 : Off == 16 ? 3 : Off % 8 == 0 ? 2 : Off % 4 == 0 ? 1 : 0;
        };
        for (size_t J = 0; J < R.Drops.size(); ++J)
        {
            FDrop& Dr = R.Drops[J];
            const int At = Dr.Beat, Z = J + 1 < R.Drops.size() ? R.Drops[J + 1].Break : N;
            FRow Far;
            for (int X = At + 32; X < std::min(At + 96, Z) - 3; X += 4)
                Far.push_back(Bar(X));
            if (Far.empty())
                for (int X = At; X < Z - 3; X += 4)
                    Far.push_back(Bar(X));
            if (Far.empty())
                continue;
            const double Full = Pct(Far, 50);
            for (double& X : Far)
                X = std::abs(X - Full);
            const double Least = Full - std::min(4.0, std::max(1.5, 2 * Pct(Far, 50)));
            if (Bar(At) >= Least)
                continue;
            FRow Thin;
            for (int X = At + 4; X < std::min(At + 36, Z - 11); X += 4)
                if (Thin.push_back(Bar(X - 4)), Rank(X) > std::min(3, Rank(At)) &&
                                                    std::min({Bar(X), Bar(X + 4), Bar(X + 8)}) >= Least &&
                                                    Pct(Thin, 50) <= Full - 2)
                {
                    Dr.Beat = X;
                    break;
                }
        }
    }

    /** How full the song is, where each build-up starts climbing, how big each drop is and how long it lasts. */
    inline void Shape(FArc& R, const FSlices& S)
    {
        const int N = S.N;
        std::vector<FRow> V(4, FRow(N));
        FRow Loud(N), E(N), O(N);
        static const double Part[4] = {.4, .1, .2, .3};
        for (int Q = 0; Q < 4; ++Q)
        {
            for (int I = 0; I < N; ++I)
            {
                const double X = S.Mean(I, Q, 0, 16);
                Loud[I] += X;
                V[Q][I] = Db(X);
            }
            const double Top = Pct(V[Q], 95);
            for (int I = 0; I < N; ++I)
            {
                V[Q][I] = std::clamp(1 + (V[Q][I] - Top) / 24, 0.0, 1.2);
                E[I] += V[Q][I] * Part[Q];
            }
        }
        std::vector<int> Cuts = {0, N};
        const auto Cut = [&](int X) {
            if (X > 0 && X < N)
                Cuts.push_back(X);
        };
        for (const FDrop& Dr : R.Drops)
        {
            Cut(Dr.Break);
            Cut(Dr.Beat);
        }
        Cut(R.BassIn);
        Cut(R.MixOut);
        std::sort(Cuts.begin(), Cuts.end());
        Cuts.erase(std::unique(Cuts.begin(), Cuts.end()), Cuts.end());
        for (size_t J = 0; J + 1 < Cuts.size(); ++J)
            for (int I = Cuts[J]; I < Cuts[J + 1]; ++I)
            {
                const int F = std::max(Cuts[J], I - 4), T = std::min(Cuts[J + 1], I + 5);
                double Sum = 0;
                for (int X = F; X < T; ++X)
                    Sum += E[X];
                O[I] = Sum / (T - F);
            } // smooth over 8 beats, never across a border: a drop must not light the room before it comes
        const double Top = std::max(.05, Pct(O, 98));
        R.Energy.resize(N);
        for (int I = 0; I < N; ++I)
            R.Energy[I] = float(O[I] = std::clamp(O[I] / Top, 0.0, 1.0));
        const auto Mean = [](const FRow& X, int F, int T) {
            double Sum = 0;
            for (int I = F; I < T; ++I)
                Sum += X[I];
            return Sum / std::max(1, T - F);
        };
        for (size_t J = 0; J < R.Drops.size(); ++J)
        {
            FDrop& Dr = R.Drops[J];
            const int A0 = Dr.Break, At = Dr.Beat, Len = At - A0;
            Dr.End = std::min({N, At + 64, J + 1 < R.Drops.size() ? R.Drops[J + 1].Break : N});
            if (R.MixOut > At + 8)
                Dr.End = std::min(Dr.End, R.MixOut);
            const double Full = Mean(O, At, std::min(Dr.End, At + 16));
            for (int X = At + 16; X < Dr.End - 7; X += 8)
                if (Mean(O, X, X + 8) < .78 * Full)
                {
                    Dr.End = X;
                    break;
                }
            // the build-up: the bend that fits best between "level" and "rising" in the highs and mids, 8 to 32
            // beats before the drop
            Dr.Build = A0;
            if (Len > 8)
            {
                const int S0 = std::max(A0, At - 64);
                FRow Y;
                for (int I = S0; I < At; ++I)
                    Y.push_back(.6 * V[3][I] + .4 * V[2][I]);
                int M = int(Y.size());
                const int Peak = int(std::max_element(Y.begin(), Y.end()) - Y.begin());
                M = std::max(std::min(M, 8), std::min(M, std::max(Peak + 1, M - 4)));
                const double Ym = Mean(Y, 0, M);
                double Best = -1;
                int Beats = std::min(
                    16, std::max(8, Len / 2 / 4 * 4)); // the last beats often fall silent: they don't count
                for (int Q : {32, 28, 24, 20, 16, 12, 8})
                    if (Q <= Len)
                    {
                        const auto X = [&](int I) {
                            return double(std::max(0, S0 + I - (At - Q)));
                        };
                        double Xm = 0, Vx = 0, Xy = 0, Err = 0;
                        for (int I = 0; I < M; ++I)
                            Xm += X(I) / M;
                        for (int I = 0; I < M; ++I)
                        {
                            Vx += (X(I) - Xm) * (X(I) - Xm);
                            Xy += (X(I) - Xm) * (Y[I] - Ym);
                        }
                        if (Vx <= 0)
                            continue;
                        const double Slope = Xy / Vx;
                        for (int I = 0; I < M; ++I)
                        {
                            const double Miss = Y[I] - Ym - Slope * (X(I) - Xm);
                            Err += Miss * Miss;
                        }
                        if (Slope * Q > .08 && (Best < 0 || Err < Best * .97))
                        {
                            Best = Err;
                            Beats = Q;
                        }
                    }
                Dr.Build = At - Beats;
            }
            const int F = std::max(A0, At - 32);
            double NoKick = 0, NoBass = 0;
            for (int I = F; I < At; ++I)
            {
                NoKick += !R.Kick[I];
                NoBass += !R.Bass[I];
            }
            NoKick /= At - F;
            NoBass /= At - F;
            const double Long = std::clamp(std::log2(std::max(8, Len) / 8.0) / 3, 0.0, 1.0),
                         Jump = std::clamp((Db(Mean(Loud, At, std::min(N, At + 16))) -
                                            Db(Mean(Loud, std::max(A0, At - 16), At))) /
                                               10,
                                           0.0, 1.0);
            Dr.Size = float((.35 + .65 * Long) * (.25 + .25 * NoKick + .25 * NoBass + .25 * Jump));
        }
    }

    /** BeatNumber: 1 to 4, of the first beat. Borders: the beats where rekordbox puts a phrase border; may be
     * empty. */
    inline FArc Find(const FSlices& S, int BeatNumber, const std::vector<int>& Borders)
    {
        FArc R;
        if (S.N < 16)
            return R;
        FRow K, B2, Loud(S.N);
        Odds(S, K, B2);
        for (int I = 0; I < S.N; ++I)
            Loud[I] = Db(S.Mean(I, 0, 0, 16) + S.Mean(I, 1, 0, 16) + S.Mean(I, 2, 0, 16) + S.Mean(I, 3, 0, 16));
        const double Top = Pct(Loud, 90);
        for (double& X : Loud)
            X -= Top;
        R.Grid = Grid(BeatNumber, K, B2, Loud, Borders);
        States(K, B2, R.Grid, Borders, R.Kick, R.Bass);
        Marks(R);
        Land(R, S);
        Shape(R, S);
        return R;
    }

    // clang-format off
	// NET BEGIN
	inline const float A[Mid][In] = {
		{ -0.3908f, 0.6531f, 0.2981f, 0.2467f, -0.2548f, 0.1776f, -0.0707f, 0.2620f, -0.1156f, 0.0194f, 0.4326f, -0.1134f, 0.0453f, -0.4743f, 0.3126f, 0.0897f, -0.6677f, -0.8026f, 0.3322f, -0.7383f, 0.4549f, 1.1700f, -0.9083f, 0.2513f, 0.0536f, -0.0721f, 0.8597f, -0.5110f },
		{ -0.1784f, -0.2249f, -0.3130f, 0.2282f, -0.0956f, 0.0382f, -0.0058f, -0.2750f, 0.1571f, -0.0414f, 0.5242f, 0.0441f, -0.1369f, -0.3825f, 0.0650f, 0.1509f, -0.6212f, -0.3819f, 0.4478f, -0.3790f, -0.0703f, 0.4398f, 0.2751f, -0.0868f, -0.1088f, 0.1059f, 0.6354f, -0.5103f },
		{ -0.2888f, -0.2187f, -0.6207f, -0.3574f, 0.6437f, -0.0297f, -0.0867f, 0.0455f, 0.0364f, -0.2963f, 0.0719f, -0.1978f, 0.0139f, 0.8822f, -0.0046f, 0.2779f, -0.3382f, 0.1504f, 0.0510f, -0.4113f, 0.2295f, -0.2352f, 0.1627f, -0.5715f, -0.1182f, 0.1700f, 0.1509f, -0.5994f },
		{ -0.8857f, -0.1434f, 0.2516f, -0.1683f, -0.5892f, -0.1813f, -0.0239f, 0.4161f, -0.1695f, -0.2312f, -0.1227f, -0.3846f, -0.1699f, -0.1714f, -0.1479f, -0.3007f, 0.1504f, -0.1928f, 0.1662f, -1.1571f, 0.3279f, -0.6243f, 0.2677f, 0.2264f, -0.2114f, -0.0266f, -1.1834f, 0.5203f },
		{ -0.7838f, -0.1178f, -0.0383f, 0.2832f, -0.5927f, 0.0987f, -0.3104f, 0.6702f, -0.5845f, -0.3359f, -0.7082f, 0.0759f, -0.1177f, 0.2596f, -0.1965f, -0.2052f, -0.3239f, 0.0133f, 0.1484f, -0.6377f, -0.1951f, -0.3385f, 0.2499f, 0.1386f, -0.0832f, -0.2262f, -0.2664f, 0.1093f },
		{ 0.2935f, 0.0894f, 0.1011f, -0.1907f, 0.1766f, 0.1296f, 0.2846f, 0.3699f, -0.0013f, -0.1938f, -0.3845f, -0.0645f, -0.0755f, 0.2765f, 0.0411f, 0.0646f, 0.5095f, 0.0807f, -0.4225f, 0.2953f, 0.0736f, -0.5298f, -0.0855f, -0.0359f, -0.0523f, -0.1578f, -0.6481f, 0.4072f },
		{ 0.0501f, -0.0098f, -0.0287f, -0.0360f, 0.3378f, 0.0253f, -0.2438f, -0.3744f, -0.3268f, 0.1362f, 0.7415f, -0.3492f, 0.0578f, -0.5232f, 0.2844f, -0.3094f, 0.8168f, 0.5603f, -0.2311f, 0.5518f, -0.1976f, 0.6692f, 0.2757f, 0.2017f, 0.0137f, 0.3966f, 0.2468f, -0.1475f },
		{ 0.0442f, -0.1127f, -0.3363f, -0.2153f, -0.2312f, -0.0923f, -0.3675f, -0.3413f, -0.3258f, 0.3054f, -0.3868f, -0.0856f, -0.1319f, -0.2050f, -0.2329f, -0.2247f, -0.1974f, -0.2290f, -0.2251f, 0.1882f, -0.0749f, 0.1010f, -0.0115f, -0.3586f, -0.2308f, -0.0328f, -0.1052f, 0.2007f },
		{ 0.3871f, 0.2021f, -0.0336f, 0.0178f, 0.1848f, -0.1625f, 0.0891f, -0.0309f, 0.4094f, 0.5154f, 0.9869f, -0.0688f, 0.1464f, -0.6276f, 0.0599f, 0.3519f, 0.1709f, -0.1442f, -0.0027f, 0.5770f, 0.3647f, 0.1972f, -0.2409f, 0.1218f, 0.2402f, 0.0678f, 0.0227f, 0.2652f },
		{ -0.4405f, 0.0189f, 0.0359f, 0.3487f, -0.1249f, 0.0027f, -0.1187f, -0.0326f, -0.5693f, -0.2450f, -0.9705f, -0.1433f, -0.1876f, -0.2439f, -0.5348f, -1.1083f, -0.4728f, -0.2942f, -0.0188f, -0.8132f, -0.8749f, 0.2753f, -0.7154f, 0.0482f, 0.2452f, 0.2646f, 0.3867f, -0.1791f },
		{ -0.0979f, 0.3019f, 0.2071f, 0.2184f, -0.0363f, 0.1518f, -0.0601f, -0.1041f, 0.0348f, -0.0104f, -0.2547f, -0.2882f, 0.2734f, -0.0885f, -0.3162f, -0.7607f, -0.6949f, -0.3579f, 0.5509f, -0.9742f, 0.0587f, 0.3091f, -0.3342f, 0.0205f, -0.1035f, -0.6536f, -0.2038f, 0.1713f },
		{ -0.0663f, -0.0306f, 0.2483f, 0.2363f, 0.3200f, 0.1470f, 0.3289f, 0.3739f, 0.1706f, -0.1797f, 0.7435f, 0.2625f, 0.2470f, 0.2744f, 0.1178f, 0.2493f, 0.3763f, 0.2874f, 0.3657f, -0.1326f, 0.0233f, -0.2774f, -0.1711f, 0.0888f, 0.4052f, 0.3235f, 0.0342f, -0.1330f },
		{ -0.0942f, 0.6095f, -0.1242f, 0.1588f, -0.1806f, 0.2453f, 0.6260f, 0.7237f, 0.2407f, -0.2724f, -0.0547f, -0.0702f, 0.4245f, 0.3366f, -0.5478f, -0.6001f, 0.2935f, -0.3080f, 0.1443f, -0.4085f, 0.1671f, -0.8806f, -0.9766f, 0.2255f, -0.5029f, -0.4734f, -1.2105f, 0.2969f },
		{ 1.1348f, 0.3922f, 0.1091f, -0.0905f, -0.0223f, -0.2196f, 0.2497f, -0.0542f, 0.6222f, 0.2688f, 0.6133f, 0.2216f, 0.6863f, -0.0617f, 0.1860f, 0.5416f, 0.0583f, -0.4084f, -0.0529f, 1.1579f, 0.4062f, 0.5135f, -0.1643f, -0.0639f, 0.0158f, 0.1466f, 0.2014f, 0.1352f },
		{ 0.1615f, -0.1907f, -0.1967f, 0.0825f, 0.3503f, -0.1642f, 0.0093f, 0.1915f, 0.3157f, -0.1104f, -0.6082f, 0.5154f, -0.2770f, 0.1441f, -0.3535f, 0.0019f, 0.4754f, 0.7505f, -0.5627f, 0.5672f, 0.0105f, -0.5336f, 0.1799f, -0.1303f, -0.0998f, -0.1932f, -0.5799f, 0.5008f },
		{ 0.1249f, -0.2877f, -0.2361f, -0.1507f, -0.1544f, -0.3366f, -0.2414f, -0.3529f, -0.2761f, 0.2275f, -0.6892f, -0.1779f, -0.0690f, -0.2408f, -0.3886f, -0.2603f, -0.1673f, -0.2715f, -0.1469f, -0.0078f, -0.1893f, 0.0080f, -0.1338f, -0.1138f, -0.4053f, -0.0676f, -0.2083f, 0.2448f } };
	inline const float B[Mid] = { -0.9880f, -1.1187f, -0.7283f, -0.8046f, -0.3933f, 0.8073f, 0.4572f, 0.4030f, 0.5833f, -0.3046f, -1.2009f, -0.3338f, 0.4520f, 0.5587f, 0.8612f, 0.1863f };
	inline const float C[2][Mid] = {
		{ -0.3070f, -0.3449f, -0.5278f, -1.1201f, -0.9206f, 0.2167f, 0.8129f, 0.6785f, 0.7790f, -0.3446f, -0.7824f, -0.6492f, -0.7031f, 1.0513f, 0.3987f, 0.4158f },
		{ -1.1352f, -0.8735f, -0.8377f, 0.8602f, -0.0676f, 0.8606f, 0.4049f, 0.3255f, 0.3799f, -0.8909f, -0.9967f, -0.1932f, 1.2415f, -0.1712f, 0.9290f, 0.0379f } };
	inline const float D[2] = { 0.0982f, 0.0935f };
	// NET END
    // clang-format on
}
