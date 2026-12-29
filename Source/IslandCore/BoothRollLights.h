#pragma once
#include <atomic>
#include <cmath>

// One timestamp per actual strike, in seconds on the output sample clock.
// 32 slots cover the Mac's output queue, wireless delay and the light decay.
// Positive timestamps carry snare, negative kick. No locks on the display side.
struct FBoothRollLights
{
    static constexpr unsigned Slots = 32;
    std::atomic<double> At[Slots] = {};
    std::atomic<double> End{1.0};
    unsigned Sent = 0;
    double Render = 1.0; // audio thread only, offset so zero means empty
    double Screen = 1.0; // game thread only

    void Strike(bool Kick, int Frame, int Rate)
    {
        const double Stamp = Render + double(Frame) / Rate;
        At[Sent++ % Slots].store(Kick ? -Stamp : Stamp, std::memory_order_relaxed);
    }

    void Finish(int Frames, int Rate)
    {
        Render += double(Frames) / Rate;
        End.store(Render, std::memory_order_release);
    }

    // Called with the same lock as the audio controls on stop or disarm.
    void Clear()
    {
        for (auto& Stamp : At)
            Stamp.store(0., std::memory_order_relaxed);
    }

    // Successive hits move along eight banks of small lamps. A soft tail
    // bridges frames on slower displays. Calm mode softens both edges.
    struct FFrame
    {
        float Bank[8] = {};
        float Peak = 0;
    };

    FFrame Read(double Dt, double Delay, bool Playing, bool Calm)
    {
        FFrame Out;
        const double AudioEnd = End.load(std::memory_order_acquire);
        Screen += Dt;
        const double Diff = AudioEnd - Screen;
        Screen += std::abs(Diff) > .09 ? Diff : Diff * (Dt > .125 ? 1. : Dt * 8.);
        if (!Playing)
            return Out;
        const double Time = Screen - Delay;
        for (unsigned I = 0; I < Slots; ++I)
        {
            const double Stamp = At[I].load(std::memory_order_relaxed);
            if (Stamp == 0.)
                continue;
            const double Age = Time - std::abs(Stamp);
            const bool Kick = Stamp < 0.;
            const double Length = Calm ? .38 : Kick ? .21 : .145;
            if (Age < 0. || Age >= Length)
                continue;
            const float Rise = Calm ? .105f : .012f;
            const float Phase = Age < Rise ? float(Age / Rise) : float((Length - Age) / (Length - Rise));
            const float Glow = Phase * Phase * (3.f - 2.f * Phase) * (Calm ? .36f : 1.f);
            float& Level = Out.Bank[I % 8];
            if (Glow > std::abs(Level))
                Level = Kick ? -Glow : Glow;
            if (Glow > Out.Peak)
                Out.Peak = Glow;
        }
        return Out;
    }
};
