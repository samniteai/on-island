#pragma once

#include <cmath>
#include <cstdint>

#include "BoothSnareSample.h"

// Silent snare slot and synthesized kick. Each voice keeps its own
// playback speed independent of the lead deck's beat grid.
struct FBoothSnare
{
    void Init(int SampleRate)
    {
        const int Hz = SampleRate > 0 ? SampleRate : 48000;
        BaseStep = float(SourceRate) / Hz;
        SnareStep = float(BoothSnareSample::Rate) / Hz;
        PitchSlide = 1.f - std::exp(-1.f / (.004f * Hz));
        SweepSlide = 1.f - std::exp(-1.f / (.012f * Hz));
        WirePole = 1.f - std::exp(-6.2831853f * 3400.f / Hz);
        BodyPole = 1.f - std::exp(-6.2831853f * 54.f / Hz);
        Body = Wire = 0.f;
        Manual = false;
        FadeStep = 1.f / (.004f * Hz);
        Count = Key = 0;
        GuardFrames = (Hz * 15 + 999) / 1000;
        Guard = 0;
        NextKick = false;
        Goal = BaseStep;
        Current = FHit{};
        Tail = FHit{};
        Clocked = false;
        Render();
        Smooth(Hz);
    }

    // Audio thread, once per block. Keys 1..4 are 1/8, 1/4, 1/2 and 1 beat.
    // The controller remembers the selected key while muted and sends 0.
    void Set(int InKey, float Semitones, bool bKick = false, bool bOutdoor = false, bool bLoft = false)
    {
        Key = InKey >= 1 && InKey <= 4 ? InKey : 0;
        NextKick = bKick; // Changing instrument leaves the sounding voice alone.
        if (!Key)
            Clocked = false;
        const float Pitch = Semitones < -Range ? -Range : Semitones > Range ? Range : Semitones;
        Goal = (NextKick ? BaseStep : SnareStep) * std::exp2(float(Pitch) / 12.f);
        if (NextKick)
            return;
        // Correct this recording once per block, before the common soft knee.
        // On rapid rolls more of the sound comes from the first 60 ms.
        const float Shape = Balance(Pitch, bOutdoor, bLoft);
        const float Base = Pitch / (Pitch < 0 ? 52.f : 96.f);
        const float RollShape = Shape * (Key == 1 ? (bOutdoor || bLoft ? .78f : .60f) : Key == 2 ? .93f : 1.f);
        TapGain = 1.76f * std::exp2(Base + Shape / 6.0206f);
        SnareGain = 1.76f * std::exp2(Base + RollShape / 6.0206f) * (Key == 1 ? .94f : 1.f);
    }

    // Manual strokes are immediate. A coincident grid line still counts
    // as a single strike and subsequent repeats stay on the deck clock.
    void Tap()
    {
        if (!NextKick)
            Manual = true;
    }

    void CancelTap()
    {
        Manual = false;
        Current.OneShot = false;
    }

    // Under the same lock as the deck's pad state. The current stroke exits
    // via Next's short fade. The room can decay without another grid hit.
    void Stop()
    {
        Key = 0;
        Clocked = false;
        CancelTap();
    }

    bool Ringing() const { return Current.OneShot && Current.Live(); }

    bool Active() const { return Key || Manual || Guard || Current.Live() || Tail.Live(); }

    unsigned int Hits() const { return Count; }

    // Add before the same room, master mute and limiters as the music. Beat
    // includes its fractional part. Use the deck's actual sample position.
    // Return the isolated snare for the extra booth reflections, including
    // its short crossfade over the very first kick after a voice change.
    inline float Add(float& Left, float& Right, double Beat)
    {
        if (Guard > 0)
            --Guard;
        if (Manual)
        {
            Manual = false;
            if (!NextKick && Guard == 0)
            {
                Tail = Current;
                Current = {0.f, 1.f, TapGain, Goal, false, true};
                Guard = GuardFrames;
                ++Count;
            }
        }
        if (Key && std::isfinite(Beat))
        {
            constexpr double Divisions[] = {0., 8., 4., 2., 1.};
            const double PerBeat = Divisions[Key];
            const double Now = Beat * PerBeat;
            const double Edge = std::floor(Now);
            // Reacquire on a seek or lead change without playing missed hits.
            // Switching divisions compares both frames on the NEW grid.
            const bool Rebase = !Clocked || Beat < LastBeat || Beat - LastBeat > .02;
            const bool Fire = Rebase ? Now - Edge < .008 * PerBeat : LastBeat * PerBeat < Edge;
            // A lead swap may cross the same edge twice a few frames apart.
            if (Fire && Guard == 0)
            {
                Tail = Current;
                const float Level = Key == 1 ? .78f : Key == 2 ? .91f : 1.f;
                const bool Down = PerBeat <= 1. || Edge == std::floor(Beat) * PerBeat;
                Current = {0.f, 1.f, Level * (Down ? 1.f : .94f) * (NextKick ? 1.f : SnareGain), Goal, NextKick};
                Guard = GuardFrames;
                ++Count;
            }
            LastBeat = Beat;
            Clocked = true;
        }
        if (!Current.Live() && !Tail.Live())
            return 0.f;
        // Tuning belongs to the selected voice. A voice switch must not
        // retune the previous instrument's decay before the next grid line.
        if ((Key || Current.OneShot) && Current.Kick == NextKick)
            Current.Step += (Goal - Current.Step) * (Current.Kick ? PitchSlide : SweepSlide);
        const float Front = Next(Current, Key == 0 && !Current.OneShot), Back = Next(Tail, true);
        const float Raw = (Current.Kick ? 0.f : Front) + (Tail.Kick ? 0.f : Back);
        const float Kick = (Current.Kick ? Front : 0.f) + (Tail.Kick ? Back : 0.f);
        // Shape the supplied snare before the common PA and reflection send.
        // Separate the wire attack from the low drum body. Round only tall
        // peaks, so the shared master has less work on simultaneous kicks.
        Body += (Raw - Body) * BodyPole;
        Wire += (Raw - Wire) * WirePole;
        const float Stroke = Raw - .58f * Body + .27f * (Raw - Wire);
        const float Excess = std::abs(Stroke) - .92f;
        const float Soft = Excess > 0.f ? std::copysign(.92f + Excess / (1.f + 1.65f * Excess), Stroke) : Stroke;
        const float Snare = Soft; // Fixed 0 dB pad trim.
        if ((Current.Kick || !Current.Live()) && (Tail.Kick || !Tail.Live()))
            Body = Wire = 0.f;
        Left += Kick + Snare;
        Right += Kick + Snare;
        return Snare;
    }

private:
    // Measured at the booth rail through the speaker delays, venue return,
    // drum bus and master. Interpolate between semitones for pitch holds.
    static float Balance(float Pitch, bool bOutdoor, bool bLoft)
    {
        if (Pitch < 0)
            return (Pitch < -1.f ? -1.f : Pitch) * (bLoft ? .56f : .36f);
        // dB relative to the original tuning curve. Index 0 retains unity.
        static constexpr float Club[Range + 1] = {0.f,   .46f,  1.34f, 1.66f, 1.50f, 1.34f, 1.64f, 2.15f, 2.37f,
                                                  2.50f, 2.95f, 4.02f, 4.16f, 3.72f, 3.55f, 4.41f, 4.95f};
        static constexpr float Yard[Range + 1] = {0.f,   .61f,  1.55f, 2.37f, 2.86f, 3.05f, 3.12f, 2.85f, 2.48f,
                                                  2.40f, 2.74f, 3.36f, 4.00f, 4.93f, 5.79f, 6.60f, 7.00f};
        static constexpr float Terrace[Range + 1] = {0.f,   .77f,  1.68f, 2.20f, 2.26f, 1.73f, 1.04f, 1.01f, 1.47f,
                                                     2.15f, 2.81f, 3.43f, 4.00f, 3.76f, 3.18f, 3.53f, 4.80f};
        const float* Curve = bLoft ? Terrace : bOutdoor ? Yard : Club;
        const int I = Pitch < Range ? int(Pitch) : Range - 1;
        return Curve[I] + (Curve[I + 1] - Curve[I]) * (Pitch - I);
    }
    static constexpr int Range = 16; // semitones either way

    static constexpr int SourceRate = 32000, Length = SourceRate * 3 / 10;

    struct FHit
    {
        float At = 0, Fade = 0, Gain = 0, Step = 1;
        bool Kick = false, OneShot = false;

        bool Live() const { return Fade > 0 && At < (Kick ? Length : BoothSnareSample::Length); }
    };

    FHit Current, Tail;
    float SweepSlide = 1.f, TapGain = 1.f;
    float Wire = 0.f, Body = 0.f, WirePole = 1.f, BodyPole = 1.f;
    bool Manual = false;
    std::int16_t KickWave[Length + 3] = {};
    std::int16_t HighWave[BoothSnareSample::Length + 3] = {};
    float BaseStep = 1, SnareStep = 1, SnareGain = 1, Goal = 1, FadeStep = 1, PitchSlide = 1;
    int Key = 0, Guard = 0, GuardFrames = 0;
    unsigned int Count = 0;
    bool Clocked = false, NextKick = false;
    double LastBeat = 0;

    // Cubic interpolation preserves the wire sound at low pitches. A short
    // overlap keeps the previous stroke continuous when a new strike starts.
    inline float Next(FHit& H, bool Release)
    {
        if (!H.Live())
            return 0;
        const int I = int(H.At);
        const float T = H.At - I;
        const auto Read = [I, T](const std::int16_t* Wave) {
            const float A = Wave[I], B = Wave[I + 1], C = Wave[I + 2], D = Wave[I + 3];
            const float M = .5f * (C - A), N = .5f * (D - B);
            return (((2 * (B - C) + M + N) * T + 3 * (C - B) - 2 * M - N) * T + M) * T + B;
        };
        float Y = Read(H.Kick ? KickWave : BoothSnareSample::Wave);
        const float High = H.Kick ? 0.f : 8.41f * (H.Step / SnareStep - 2.f);
        if (High > 0.f)
            Y += (Read(HighWave) - Y) * (High < 1.f ? High : 1.f);
        // Retain the existing kick trim.
        // Lower notes stretch the decay to twice its length. Ease just
        // that extra energy down after the transient, even through bends.
        float TailGain = 1.f;
        if (!H.Kick && H.Step < SnareStep)
        {
            const float Progress = (H.At - .024f * BoothSnareSample::Rate) / (.034f * BoothSnareSample::Rate);
            const float Taper = Progress < 0.f ? 0.f : Progress > 1.f ? 1.f : Progress;
            const float Slow = H.Step / SnareStep;
            TailGain -= (.72f * (1.f - Slow) + (Slow < .5f ? 1.2f * (.5f - Slow) : 0.f)) * Taper;
        }
        const float Value = Y * H.Fade * H.Gain * ((H.Kick ? .63f : TailGain) / 32768.f);
        H.At += H.Step;
        if (Release)
            H.Fade -= H.Kick ? FadeStep : .5f * FadeStep;
        return Value;
    }

    // A band-limited copy for high pitches, so they do not alias.
    void Smooth(int Hz)
    {
        constexpr int Side = 40;
        constexpr double Pi = 3.141592653589793;
        const double Cut = .5 * Hz / std::exp2(Range / 12.) / BoothSnareSample::Rate * .93;
        const auto* Wave = BoothSnareSample::Wave;
        float Tap[Side + 1];
        double Sum = 0.;
        for (int K = 0; K <= Side; ++K)
        {
            const double Hann = .5 + .5 * std::cos(Pi * K / (Side + 1));
            Tap[K] = float((K ? std::sin(2. * Pi * Cut * K) / (Pi * K) : 2. * Cut) * Hann);
            Sum += K ? 2. * Tap[K] : Tap[K];
        }
        for (float& T : Tap)
            T = float(T / Sum);
        for (int I = 0; I < BoothSnareSample::Length + 3; ++I)
        {
            float Y = Tap[0] * Wave[I];
            for (int K = 1; K <= Side; ++K)
                Y += Tap[K] *
                     ((I >= K ? Wave[I - K] : 0) + (I + K < BoothSnareSample::Length + 3 ? Wave[I + K] : 0));
            HighWave[I] = Cut < .5 ? std::int16_t(std::lround(Y < -32767.f  ? -32767.f
                                                              : Y > 32767.f ? 32767.f
                                                                            : Y))
                                   : Wave[I];
        }
    }

    void Render()
    {
        constexpr double Tau = 6.283185307179586;
        std::uint32_t Seed = 0x09ad5ee1u;
        double Prev = 0, Drum = 0;
        for (int I = 0; I < Length; ++I)
        {
            const double T = double(I) / SourceRate;
            Seed ^= Seed << 13;
            Seed ^= Seed >> 17;
            Seed ^= Seed << 5;
            const double White = double(Seed) / 2147483648.0 - 1;
            const double Noise = (White + Prev) * .5;
            Prev = White;
            const double Stick = std::exp(-T / .0023);
            const double Attack = 1 - std::exp(-T / .00014);
            const double End = I < Length - 256 ? 1. : (Length - I) / 256.;
            // A hard beater and a falling drum note. Drive the front of
            // the wave to make the weight audible on small speakers.
            Drum += Tau * (53 + 68 * std::exp(-T / .014) + 368 * std::exp(-T / .0019)) / SourceRate;
            const double Thud = std::sin(Drum) + .14 * std::sin(2 * Drum) * std::exp(-T / .034);
            const double Beater = Stick * (.41 * Noise + .16 * std::sin(Tau * 2170 * T));
            const double Weight = std::tanh(1.74 * Thud * std::exp(-T / .060) + Beater);
            KickWave[I + 1] = std::int16_t(32767 * .57 * Attack * End * Weight);
        }
    }
};
