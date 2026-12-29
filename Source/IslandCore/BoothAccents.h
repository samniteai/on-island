// Individual, measured attacks for the glass and narrow shafts. The desk's
// conservative repeating phrases still own broad light, darks and strobes.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

struct FBoothAccents
{
    struct FLamp
    {
        float Bass = 0, Snare = 0;
    };

    FLamp Bank[8] = {};

    // Bass answers in mirrored pairs, outside on 1 and inside on 3. A
    // pickup between beats has its own pair. Timing always comes from the
    // measured attack itself, even when the hit is early or swung.
    static int Pair(float BarBeat)
    {
        const int Eighth = int(std::floor(BarBeat * 2.f + .5f)) & 7;
        static constexpr int Order[] = {0, 2, 1, 3, 3, 1, 2, 0};
        return Order[Eighth];
    }

    static float Ease(float X)
    {
        X = std::clamp(X, 0.f, 1.f);
        return X * X * (3.f - 2.f * X);
    }

    void Light(bool Low, int Index, float Age, float Level, bool Calm)
    {
        // Reduced flashing gets a quiet swell on the way in and a long
        // release. No frame-to-frame state to leak across pauses or seeks.
        const float Fall = Calm ? .62f : Low ? .28f : .15f;
        if (Level <= 0 || Age >= Fall || Age < (Calm ? -.18f : 0.f))
            return;
        const float Tail = Age < 0 ? Ease(1.f + Age / .18f) : 1.f - Ease(Age / Fall);
        const float Power = Level * Tail * (Calm ? .23f : 1.f);
        if (Low)
        {
            for (int I : {Index & 3, 7 - (Index & 3)})
                Bank[I].Bass = std::max(Bank[I].Bass, Power);
        }
        else
        {
            // Successive snare attacks run across the fixtures. One dim
            // neighbour on either side keeps small rigs from skipping one.
            const int I = Index & 7;
            Bank[I].Snare = std::max(Bank[I].Snare, Power);
            for (int N : {I - 1, I + 1})
                if (N >= 0 && N < 8)
                    Bank[N].Snare = std::max(Bank[N].Snare, Power * .23f);
        }
    }
};

// Stored in seconds on the record. A deck bend, handoff or skip only changes
// the read position. No new work, storage or locks in OnGenerateAudio.
struct FBoothAccentTrack
{
    struct FHit
    {
        double Seconds;
        float Strong;
        int Bank;
    };

    std::vector<FHit> Bass, Snare;

    void Add(bool Low, double Time, float Strong, float BarBeat)
    {
        auto& Hits = Low ? Bass : Snare;
        const int Pair = FBoothAccents::Pair(BarBeat);
        if (!Hits.empty() && Time - Hits.back().Seconds < (Low ? .105 : .047))
        {
            // Multiple detections on a single leading edge. Keep the
            // strongest, with the same place in the snare chase.
            if (Strong > Hits.back().Strong)
                Hits.back() = {Time, Strong, Low ? Pair : Hits.back().Bank};
            return;
        }
        const int Step = int(Hits.size()) % 14;
        Hits.push_back({Time, Strong, Low ? Pair : Step < 8 ? Step : 14 - Step});
    }

    void Read(FBoothAccents& Out, double Time, float Speed, float Low, float Top, bool Calm) const
    {
        if (Speed < .05f)
            return;
        const auto Apply = [&](const std::vector<FHit>& Hits, bool IsLow, float Gain) {
            if (Gain <= .02f || Hits.empty())
                return;
            const double End = Calm ? Time + .18 * Speed : Time;
            auto It = std::upper_bound(Hits.begin(), Hits.end(), End,
                                       [](double At, const FHit& H) { return At < H.Seconds; });
            while (It != Hits.begin())
            {
                const FHit& H = *--It;
                const float Age = float((Time - H.Seconds) / Speed);
                if (Age >= (Calm ? .62f : .28f))
                    break;
                Out.Light(IsLow, H.Bank, Age, H.Strong * Gain, Calm);
            }
        };
        Apply(Bass, true, Low);
        Apply(Snare, false, Top);
    }
};
