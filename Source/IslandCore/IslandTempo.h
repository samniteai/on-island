// Offline estimate for a decoded file with no usable beat grid. No shared
// state or audio callbacks. A pulse phase is not a claim about the downbeat.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace IslandTempo
{
    struct FEstimate
    {
        double Bpm = 0, Offset = 0, Confidence = 0;
    };

    // Signed 16-bit interleaved stereo, 44.1 kHz. Offset is in seconds.
    // Work is bounded to two minutes even for long sets. Return zero BPM
    // rather than guessing if we find too few regularly spaced attacks.
    inline FEstimate Estimate(const std::int16_t* Stereo, std::int64_t Frames)
    {
        constexpr int Hop = 210, Hz = 44100 / Hop, Minute = Hz * 60;
        if (!Stereo || Frames < 4 * 44100)
            return {};
        const int Count = int(std::min<std::int64_t>(Frames / Hop, 120 * Hz));
        std::vector<float> Flux(Count), Sub(Count), Raw(Count);
        float SmoothL = 0, SmoothR = 0, BassL = 0, BassR = 0, Low = 0, Wide = 0;
        float Strongest = 0;
        for (int I = 0; I < Count; ++I)
        {
            // Accumulate stereo power before mixing. Even a click with
            // opposite polarity in the two channels must stay audible.
            const auto* P = Stereo + 2 * I * Hop;
            float Full = 0, Bass = 0;
            for (int J = 0; J < Hop; J += 14)
            {
                int SumL = 0, SumR = 0;
                for (int K = 0; K < 14; ++K)
                {
                    const int L = *P++, R = *P++;
                    Full += float(L) * L + float(R) * R;
                    SumL += L;
                    SumR += R;
                }
                // 3150 Hz after averaging. Two low passes favour kicks over hats.
                SmoothL += .31f * (SumL - SmoothL);
                SmoothR += .31f * (SumR - SmoothR);
                BassL += .31f * (SmoothL - BassL);
                BassR += .31f * (SmoothR - BassR);
                Bass += BassL * BassL + BassR * BassR;
            }
            const float A = std::sqrt(Bass / 14.f), B = std::sqrt(Full);
            Sub[I] = A;
            Raw[I] = B;
            Flux[I] = std::max(0.f, A - Low) + .28f * std::max(0.f, B - Wide);
            Low = std::max(A, .91f * Low);
            Wide = std::max(B, .91f * Wide);
        }
        // Kicks often start with a short click before the low end arrives.
        // Compare the next 30–90 ms of bass against the preceding 67 ms,
        // retaining a faster broadband edge for percussion and short clicks.
        for (int I = 0; I < Count; ++I)
        {
            float Before = 0, After = 0, Pre = 0, Post = 0;
            for (int J = 0; J < 14; ++J)
            {
                if (I > J)
                    Before += Sub[I - J - 1];
                if (I + J + 6 < Count)
                    After += Sub[I + J + 6];
            }
            for (int J = 0; J < 3; ++J)
            {
                if (I > J)
                    Pre += Raw[I - J - 1];
                if (I + J < Count)
                    Post += Raw[I + J];
            }
            Flux[I] += .20f * std::max(0.f, After - Before) + .36f * std::max(0.f, Post - Pre);
            Strongest = std::max(Strongest, Flux[I]);
        }
        if (Strongest <= 0)
            return {};

        struct FHit
        {
            int Tick;
            double Weight;
        };

        std::vector<FHit> Hits;
        double Total = 0;
        for (int I = 0; I < Count; ++I)
        {
            if (Flux[I] < Strongest * .025f)
                continue;
            const auto Peak =
                std::max_element(Flux.begin() + std::max(0, I - 7), Flux.begin() + std::min(Count, I + 8));
            if (Peak != Flux.begin() + I)
                continue;
            int Start = I;
            while (Start > 0 && Start > I - 4 && Flux[Start - 1] > .18f * Flux[I] && Raw[Start - 1] > .12f * Raw[I])
                --Start;
            Hits.push_back({Start, Flux[I]});
            Total += Flux[I];
            I += 7;
        }
        if (Hits.size() < 6)
            return {};

        // Short-lag autocorrelation seeds candidate tempi. Count the next
        // four beats to tolerate missing kicks and alternating accents.
        constexpr int First = 80, Last = 170, Span = 4 * Minute / First + 8;
        double Pairs[Span] = {};
        for (std::size_t I = 0; I < Hits.size(); ++I)
            for (std::size_t J = I + 1; J < Hits.size(); ++J)
            {
                const int Gap = Hits[J].Tick - Hits[I].Tick;
                if (Gap >= Span)
                    break;
                Pairs[Gap] += Hits[I].Weight * Hits[J].Weight;
            }

        struct FCandidate
        {
            double Bpm = 0, Score = 0;
        };

        std::vector<FCandidate> Seeds;
        for (int K = First * 4; K <= Last * 4; ++K)
        {
            const double Bpm = K * .25, Period = Minute / Bpm;
            double Value = 0;
            for (int N = 1; N <= 4; ++N)
            {
                const double Centre = N * Period;
                for (int J = int(Centre) - 3; J <= int(Centre) + 4; ++J)
                    Value += Pairs[J] * (4. - std::abs(Centre - J));
            }
            if (Bpm < 90 || Bpm > 155)
                Value *= .82;
            Seeds.push_back({Bpm, Value});
        }
        std::sort(Seeds.begin(), Seeds.end(), [](const auto& A, const auto& B) { return A.Score > B.Score; });
        if (Seeds[0].Score <= 0)
            return {};

        // Fold the whole excerpt at each candidate rate. A narrow peak
        // means that one clock accounts for attacks far apart in the file.
        constexpr int Bins = 96;
        double Best = 0, Rate = 0, Phase = 0, Share = 0;
        auto Try = [&](double Bpm, double Merit) {
            double Energy[Bins] = {};
            for (const FHit& Hit : Hits)
                Energy[int((Hit.Tick + .5) * Bpm / Minute * Bins + .5) % Bins] += Hit.Weight;
            for (int I = 0; I < Bins; ++I)
            {
                double Mass = Energy[I];
                for (int J = 1; J < 5; ++J)
                    Mass += (1. - .2 * J) * (Energy[(I + J) % Bins] + Energy[(I + Bins - J) % Bins]);
                if (Mass * Merit > Best)
                {
                    Best = Mass * Merit;
                    Rate = Bpm;
                    Phase = double(I) / Bins;
                    Share = Mass / Total;
                }
            }
        };
        std::vector<double> Used;
        for (const FCandidate& Seed : Seeds)
        {
            if (Used.size() >= 4 || Seed.Score < Seeds[0].Score * .32)
                break;
            if (std::any_of(Used.begin(), Used.end(), [&](double B) { return std::abs(B - Seed.Bpm) < 2.; }))
                continue;
            Used.push_back(Seed.Bpm);
            const double Merit = .4 + .6 * Seed.Score / Seeds[0].Score;
            for (int I = -20; I <= 20; ++I)
                Try(Seed.Bpm + I * .05, Merit);
        }
        if (Rate <= 0)
            return {};
        const double Coarse = Rate;
        Best = 0;
        for (int I = -15; I <= 15; ++I)
            Try(Coarse + I * .004, 1.);
        if (Share < .19)
            return {};

        // Regress attack time on nearest beat number. Reject off-beats.
        double Period = 60. / Rate, Offset = Phase * Period;
        for (int Pass = 0; Pass < 2; ++Pass)
        {
            double X = 0, Y = 0, XX = 0, XY = 0, W = 0;
            int Matches = 0;
            for (const FHit& Hit : Hits)
            {
                const double T = (Hit.Tick + .5) / Hz;
                const double N = std::round((T - Offset) / Period);
                if (std::abs(T - Offset - N * Period) > .022)
                    continue;
                const double A = Hit.Weight;
                X += A * N;
                Y += A * T;
                XX += A * N * N;
                XY += A * N * T;
                W += A;
                ++Matches;
            }
            const double D = W * XX - X * X;
            if (Matches < 6 || D <= 0)
                return {};
            if (!Pass)
            {
                Period = (W * XY - X * Y) / D;
                if (!(Period >= 60. / (Last + 1) && Period <= 60. / (First - 1)))
                    return {};
                const double Bpm = 60. / Period;
                if (std::abs(Bpm - std::round(Bpm)) < .018)
                    Period = 60. / std::round(Bpm);
            }
            Offset = (Y - Period * X) / W;
        }
        Offset -= std::floor(Offset / Period) * Period;
        if (Period - Offset < .003)
            Offset = 0;
        return {60. / Period, Offset, std::min(1., Share)};
    }
}
