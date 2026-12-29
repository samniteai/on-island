// The two low laser fans in ROOM SIX. The glass and each fan read the
// same phase. Four looks vary the spread, colour span and curvature.
#pragma once
#ifndef BOOTH_BENCH
#include "BoothLights.h"
#endif

struct FLoftFan
{
    float Level = 0, Shift = 0, Height = 205, Spread = 0, Bend = 0;
    float Ink = 0, Span = 0, Wave = 0;
    int32 Style = 0;

    static FLinearColor Spectrum(float T)
    {
        // Take the blue, cyan, gold, vermilion and pink from the ceiling.
        // Add teal, green and violet between them instead of its black intervals.
        static const FLinearColor Band[] = {{.088f, .042f, 1.f}, {.001f, .18f, .89f}, {.005f, .68f, 1.f},
                                            {.004f, 1.f, .62f},  {.23f, 1.f, .023f},  {1.f, .87f, .19f},
                                            {1.f, .22f, .009f},  {1.f, .014f, .018f}, {1.f, .007f, .30f},
                                            {.74f, .012f, .83f}, {.38f, .01f, 1.f}};
        constexpr int32 N = sizeof(Band) / sizeof(Band[0]);
        const float Slot = (T - FMath::FloorToFloat(T)) * N;
        const int32 Index = FMath::FloorToInt(Slot);
        return FMath::Lerp(Band[Index % N], Band[(Index + 1) % N], Slot - Index);
    }

    static FLoftFan Read(bool bRight, FBoothLights::EStage Stage, float T, int32 Look, float Phase, float Rise,
                         bool bCalm)
    {
        using L = FBoothLights;
        FLoftFan F;
        if (Stage == L::Black || Stage == L::Idle)
            return F;
        const bool bDrop = Stage == L::Drop, bBuild = Stage == L::Build, bBreak = Stage == L::Break;
        const float Side = bRight ? 1.f : -1.f;
        F.Style = bCalm ? 0 : (Look + FMath::FloorToInt(T / 16.f)) & 3;
        // Both banks breathe through 24 beats of a groove, then give the
        // overheads space. Keep the last build beat for the existing blackout.
        const float Bar = T - 32.f * FMath::FloorToFloat(T / 32.f);
        const float Gate = FMath::SmoothStep(0.f, 1.5f, Bar) * (1.f - FMath::SmoothStep(23.f, 25.f, Bar));
        F.Wave = T * PI / (bCalm ? 16.f : bDrop ? 4.f : 8.f);
        const float Sway = FMath::Sin(F.Wave), Counter = FMath::Cos(F.Wave);
        const float Swell = .5f + .5f * Sway * Side;
        F.Level = bBreak   ? .095f
                  : bBuild ? .16f + .46f * Rise
                  : bDrop  ? .83f + .17f * Swell
                           : (.34f + .24f * Swell) * Gate;
        if (bCalm)
            F.Level = bBreak ? .04f : bBuild ? .15f : bDrop ? .32f : .23f * Gate;

        F.Shift = (F.Style == 1 ? 193.f * Counter : (bCalm ? 84.f : 166.f) * Side * Counter);
        F.Height = (bCalm ? 210.f : 195.f) + (bCalm ? 6.f : 17.f) * Sway * (F.Style == 2 ? Side : 1.f);
        F.Spread = (bBuild ? 4.3f - 2.8f * Rise : bDrop ? 4.9f : 3.9f) + (bCalm ? .23f : .64f) * Sway;
        F.Bend = bCalm ? 0.f : Side * (bDrop ? 1.35f : .8f);
        F.Ink = -Phase + .13f * Side + (bCalm ? 0.f : .17f * (Look & 3));
        F.Span = Side * (bBreak         ? .02f
                         : bBuild       ? .36f * (1.f - Rise)
                         : bCalm        ? .23f
                         : F.Style == 1 ? .14f
                         : bDrop        ? .91f
                                        : .53f);
        return F;
    }

    float Pitch(float U) const
    {
        if (Style == 0)
            return 0;
        if (Style == 1)
            return Bend * U * FMath::Sin(Wave);
        if (Style == 2)
            return Bend * FMath::Sin(U * PI + Wave);
        return Bend * (2.f * U * U - 1.f) * FMath::Cos(Wave);
    }

    FLinearColor Tint(float U) const
    {
        return Spectrum(Ink + .5f * Span * (Style == 3 ? FMath::Abs(U) * 2.f - 1.f : U));
    }
};
