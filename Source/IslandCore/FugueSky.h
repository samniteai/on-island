// One continuous pass underneath the roof. Both the lighting rig and lens
// sample this clock so the far sky moves behind the original roof steel.
#pragma once
#include "CoreMinimal.h"

struct FFugueSky
{
    static constexpr float End = 6.6f;

    static float PathTime(float T)
    {
        // Tangents are in seconds of the authored path per second of flight.
        // Carry speed through the look up and surge out into the crowd.
        if (T < .70f || T >= 9.1f)
            return T;
        if (T < 2.30f)
            return FMath::CubicInterp(.70f, 1.60f, 2.07f, .48f * 1.60f, (T - .70f) / 1.60f);
        if (T < 5.15f)
            return FMath::CubicInterp(2.07f, .48f * 2.85f, 3.19f, .53f * 2.85f, (T - 2.30f) / 2.85f);
        if (T < 6.75f)
            return FMath::CubicInterp(3.19f, .53f * 1.60f, 5.94f, 1.85f * 1.60f, (T - 5.15f) / 1.60f);
        return FMath::CubicInterp(5.94f, 1.85f * 2.35f, 9.1f, 2.35f, (T - 6.75f) / 2.35f);
    }

    static FVector Drift(float T)
    {
        // Round the central truss. Parallax carries the bars past the sky.
        const float U = FMath::Clamp((T - .45f) / 6.12f, 0.f, 1.f);
        const float S = FMath::Sin(PI * U);
        return FVector(0., -52. * FMath::Sin(2.f * PI * U) * S * S, 54. * S * S);
    }

    static void Fly(float T, const FVector& Eye, FRotator& Face, float& Fov)
    {
        const float Rise = FMath::SmoothStep(.87f, 2.40f, T) * (1.f - FMath::SmoothStep(5.03f, 6.51f, T));
        if (Rise <= 0)
            return;
        const float Track = FMath::SmoothStep(1.8f, 5.5f, T);
        // Ease the pitch back down as the camera crosses below the rig.
        // Keep a forward heading on the exit, even after passing the window.
        const FVector Sight(FMath::Max(1570., Eye.X), Eye.Y, Eye.Z);
        const FRotator Look = (FVector(1342., 175. - 95. * Track, 905.) - Sight).Rotation();
        const float Widen = FMath::SmoothStep(3.25f, 4.19f, T);
        const float Dive = FMath::SmoothStep(4.22f, 5.06f, T);
        const float Pull = FMath::SmoothStep(5.08f, 6.20f, T) * (1.f - FMath::SmoothStep(6.20f, 7.25f, T));
        Face.Pitch = FMath::Lerp(Face.Pitch, Look.Pitch - 3.3 * Widen, Rise);
        Face.Yaw += Rise * FMath::FindDeltaAngleDegrees(Face.Yaw, Look.Yaw);
        Fov = FMath::Lerp(Fov, 55.f - 5.f * Track + 17.f * Widen - 11.f * Dive, Rise) + 7.f * Pull;
    }

    float Day, Spin;
    FVector Moon, Sun, Axis;

    FFugueSky(float T, const FVector& Eye)
    {
        const float Dawn = FMath::SmoothStep(3.03f, 3.62f, T);
        const float Dusk = FMath::SmoothStep(4.14f, 4.68f, T);
        Day = Dawn * (1.f - Dusk);
        Spin = .19f * T + .92f * (Dawn + Dusk);
        Axis = FVector(1342, 130, 905) - Eye;
        const float MoonY = 207.f - 85.f * FMath::SmoothStep(1.95f, 3.11f, T) -
                            225.f * FMath::SmoothStep(3.08f, 3.68f, T) +
                            316.f * FMath::SmoothStep(3.82f, 4.55f, T) - 174.f * FMath::SmoothStep(4.45f, 5.58f, T);
        const float SunY = 271.f - 243.f * FMath::SmoothStep(3.18f, 4.58f, T);
        Moon = (FVector(1342., MoonY, 905.) - Eye).GetSafeNormal();
        Sun = (FVector(1342., SunY, 905.) - Eye).GetSafeNormal();
    }
};
