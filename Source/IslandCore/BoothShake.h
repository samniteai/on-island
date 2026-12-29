// A small dip on each kick, a lean on the bass notes and eight bars of stronger
// beats at each drop. All three motions pass through the same camera limit.
#pragma once
#ifndef BOOTH_BENCH
#include "CoreMinimal.h"
#endif

struct FBoothShake
{
    static constexpr float
        KickDeg = .1425f,
        BassDeg = .100f, Limit = .30f, CmPerDeg = .8f, Hz = 5.6f, Dies = 12.f, Follow = 17.f,
        Forget = 1.1f; // Hz, Dies: one kick is one dip and a small way back, gone in a fifth of a second. Follow:
                       // how quickly the lean follows a note. Forget: seconds until a long note is no longer felt
    static constexpr float DropBeats = 32.f, DropDeg = .235f;
    float PreviousBeat = -1e6f;
    float Tilt = 0, Down = 0; // the result: degrees your view tips down, and cm your eyes go down
    float Hit = 0, Swing = 0, Lean = 0, LeanGo = 0, Rest = 0, Low = 0, Was = 1000, Since = 1;
    bool bNew = false;

    static float Ease(float A, float B, float X)
    {
        const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f);
        return T * T * (3 - 2 * T);
    }

    // A song with no energy analysis uses the phrase estimate.
    template <class T> static float Much(const T& M)
    {
        const float Full = M.Energy > 0 ? M.Energy : .4f + .3f * M.Hype;
        return Ease(.35f, .70f, Full);
    }

    // Read the same clock for track drops, bass returns and automatic swaps.
    // It keeps counting past short phrases and starts at zero on every new drop.
    // Sample a single dip and rebound directly so a seek never queues old hits.
    static float DropPulse(float BeatsSinceDrop, float Bps)
    {
        if (!(BeatsSinceDrop >= 0 && BeatsSinceDrop < DropBeats))
            return 0;
        const float HitNumber = FMath::FloorToFloat(BeatsSinceDrop);
        const float T = (BeatsSinceDrop - HitNumber) / FMath::Clamp(Bps, .5f, 4.5f);
        if (T >= .208f)
            return 0;
        const float Dip = Ease(0, .034f, T) - 1.28f * Ease(.052f, .127f, T) + .28f * Ease(.127f, .208f, T);
        return DropDeg * (1 - HitNumber / DropBeats) * Dip;
    }

    /** M: the song now. Bps: beats a second. Heard: how much of the bass the mixer lets through. Power: BassShake.
     */
    template <class T> void Step(const T& M, float Bps, float Heard, float Power, float Dt)
    {
        // Discard spring momentum on a stop, mute or discontinuous jump.
        if (!M.bPlaying || Heard <= 0 || Power <= 0)
        {
            *this = FBoothShake{};
            return;
        }
        if (FMath::Abs(M.Beat - PreviousBeat - Bps * Dt) > .5f)
            *this = FBoothShake{};
        PreviousBeat = M.Beat;
        Dt = FMath::Min(Dt, .05f);
        Low = FMath::Max(M.Low, Low - Dt * .9f);
        Since += Dt;
        const float Big = Heard * Much(M);
        const bool bLane = M.Play.Kick.On();
        const float C = FMath::Cos(2 * PI * Hz * Dt), S = FMath::Sin(2 * PI * Hz * Dt),
                    Off = FMath::Exp(-Dies * Dt), X = Hit;
        Hit = (X * C + Swing * S) * Off;
        Swing = (Swing * C - X * S) * Off; // a weight on a spring: the same at 30, 60 and 120 pictures a second
        const float Ago = bLane ? M.Play.Kick.All.Ago : FMath::Frac(M.Beat), Late = Ago / FMath::Max(.5f, Bps);
        if (Ago + .15f < Was)
            bNew = true;
        if (bNew && Late >= (bLane ? 0 : .03f)) // a new kick. Without a found pattern: on every beat, if you hear a
                                                // kick there. That shows two pictures later
        {
            bNew = false;
            const float Hard = Late > .12f || Since < .09f
                                   ? 0.f
                                   : Big * (bLane ? M.Play.Kick.All.Strong : Ease(.22f, .55f, Low)),
                        In = bLane ? Late : 0.f, Left = Hard * FMath::Exp(-Dies * In);
            Hit += Left * FMath::Sin(2 * PI * Hz * In);
            Swing += Left * FMath::Cos(2 * PI * Hz * In);
            if (Hard > 0)
                Since = 0;
        }
        Was = Ago;
        const auto& B = M.Play.Bass;
        const float To = B.On() && B.All.Ago < B.Long
                             ? B.All.Strong * Big *
                                   (.5f + .5f * FMath::Exp(-5.5f * B.All.Ago / FMath::Max(.5f, Bps)))
                             : 0.f,
                    D = Lean - To, G = LeanGo + Follow * D, Soft = FMath::Exp(-Follow * Dt);
        Lean = To + (D + G * Dt) * Soft;
        LeanGo = (LeanGo - Follow * G * Dt) * Soft;
        Rest += (Lean - Rest) * (1 - FMath::Exp(-Dt / Forget));
        const float Groove = KickDeg * Hit + BassDeg * (Lean - Rest);
        const float V = Power * (Groove + Big * DropPulse(M.BeatsSinceDrop, Bps)), K = V / Limit;
        Tilt = V / FMath::Pow(1 + K * K * K * K, .25f);
        Down = Tilt * CmPerDeg;
    }
};
