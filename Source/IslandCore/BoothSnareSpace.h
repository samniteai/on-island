#pragma once
#include "BoothAcoustics.h"
#include "BoothRoom.h"

// A wet-only snare return. Keep the recent hits in the room while the
// pad runs, then bring up just their reflections when it lets go.
struct FBoothSnareSpace
{
    void Init(int32 Hz, const FBoothAcoustics& Venue)
    {
        // Retain the last stroke across a full beat, even on the open terraces.
        // The venue still sets the length of the audible release below.
        const float ReturnTime = Venue.bLoft ? Venue.Decay : FMath::Max(1.55f, Venue.Decay);
        Room.Init(Hz, ReturnTime, .35f * Venue.SkyScale, Venue.bLoft);
        Drain = 3 * Hz;
        Length = FMath::RoundToInt(Hz * (.32f + .22f * Venue.Decay));
        // Add reflections under the attack too. Keep the short Garden
        // return quieter than the enclosed clubs, including on release.
        MaxGain = 1.20f * (.40f + .15f * Venue.Wet);
        Early = .18f * Venue.Wet;
        Smooth = 1.f - FMath::Exp(-1.f / (.012f * Hz));
        Gain = 0.f;
        Remaining = 0;
        Age = Length;
    }

    bool Active() const { return Remaining > 0; }

    FORCEINLINE void Run(float Send, bool bPlaying, float Open, float& Left, float& Right)
    {
        if (Send != 0.f)
            Remaining = Drain;
        if (Remaining > 0)
            --Remaining;
        if (bPlaying)
            Age = 0;
        else if (Age < Length)
            ++Age;
        const float Goal = bPlaying ? Early : MaxGain * (1.f - FMath::SmoothStep(.24f, 1.f, float(Age) / Length));
        Gain += (Goal - Gain) * Smooth;
        if (Gain < 1.e-6f && Goal == 0.f)
            Gain = 0.f;
        // Flush the delay lines even after the audible envelope ends.
        Room.Run(Send * Open, Send * Open, Left, Right);
        Left *= Gain * Open;
        Right *= Gain * Open;
    }

private:
    FBoothRoom Room;
    int32 Drain = 0, Remaining = 0, Length = 1, Age = 1;
    float Gain = 0.f, Early = 0.f, MaxGain = 0.f, Smooth = 0.f;
};
