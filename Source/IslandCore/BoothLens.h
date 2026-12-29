// Signed radial distortion in centred UVs. Both lookup tables and the
// projected controls use the same physical radius at any aspect ratio.
#pragma once

namespace BoothLens
{
    constexpr float Classic = .032f;
    constexpr float PreviousWide = .105f;
    constexpr float Curvature = -.125f;
    constexpr float CentreExpansion = 1.25f;
    constexpr int MapSize = 128;
    bool ToggleWide();
    constexpr float EdgeFalloff = .175f;
    constexpr float DayRed = 1.72f, DayGreen = 1.67f, DayBlue = 1.60f;

    inline float Delta(float U, float V, float HeightOverWidth, float Strength, bool bInverse)
    {
        const float H2 = HeightOverWidth * HeightOverWidth;
        const float R2 = 4.f * (U * U + V * V * H2) / (1.f + H2);
        // Classic pins the corners. The inverse view instead covers the
        // nearest edge, leaving half a texel for clamped LUT interpolation.
        // A single scale on both axes preserves circles at the centre.
        constexpr float Edge = 1.f - 1.f / MapSize;
        const float Pivot = Strength < 0.f ? Edge * Edge * (H2 < 1.f ? H2 : 1.f) / (1.f + H2) : 1.f;
        const float Cover = 1.f + Strength * (1.f - Pivot);
        if (!bInverse)
            return Strength * (Pivot - R2) / Cover;

        // Invert the same map for sampling. The radial derivative is
        // positive for both presets and throughout the transition.
        float S = Cover / (1.f + Strength * (1.f - R2));
        for (int I = 0; I < 3; ++I)
        {
            const float D = Strength * R2 * S * S;
            S -= (S * (1.f + Strength - D) - Cover) / (1.f + Strength - 3.f * D);
        }
        return S - 1.f;
    }

    // Match the old view's visible horizontal angle at every stage. The
    // camera supplies the extra edge samples independently of the bend.
    inline float CameraScale(float H, float Strength, float Reference)
    {
        const float OldRay = 1.f + Delta(.5f, 0.f, H, Reference, true);
        const float NewRay = 1.f + Delta(.5f, 0.f, H, Strength, true);
        return (1.f + Reference) * OldRay / NewRay;
    }
}
