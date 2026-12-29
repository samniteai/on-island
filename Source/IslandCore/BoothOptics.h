#pragma once

// Lens response for the existing moving heads and garden bulbs. No ambient
// term. The cue owns timing, direction, colour and the final switch-off.
namespace BoothOptics
{
    // The same scene-linear grade applies in the flight and at the decks.
    // Preserve zero at blackout and middle grey under neutral illumination.
    struct FGrade
    {
        float ShadowGamma, MidSaturation, HighlightSaturation, HighlightContrast;
        float ContactRadiusCm;
        static constexpr float ShadowEnd = .16f;
        static constexpr float HighlightStart = .30f;
        static constexpr float HighlightEnd = 1.f;
    };

    struct FProfile
    {
        float Core, Bloom, Width, Shoulder, Fringe, Warmth;
        FGrade Grade;

        // Soft knee above the dimmest lamps. A higher setting adds at most
        // Core to the HDR input, so a direct view never multiplies a peak.
        constexpr float Emit(float Power, bool Dark, bool Calm) const
        {
            if (Dark || Power <= 0.f)
                return 0.f;
            if (Calm)
                return .82f * Power;
            const float Response = Power / (Power + 1.5f);
            return Power + Core * Response * Response;
        }
    };

    //                              Core Bloom Width Shoulder Fringe Warmth   Shadow MidSat HiSat HiContrast Radius
    inline constexpr FProfile IslandCore{
        1.25f, .81f, 3.36f, .065f, .035f, -.015f, {1.041f, .972f, .965f, .927f, 28.f}};
    inline constexpr FProfile Fugue{1.12f, .83f, 3.02f, .047f, .028f, .055f, {1.015f, 1.00f, .970f, .865f, 31.f}};
    inline constexpr FProfile Wyrd{1.68f, .84f, 3.58f, .063f, .032f, -.035f, {1.055f, 1.00f, .985f, .948f, 27.f}};
    inline constexpr FProfile Motley{1.90f, .78f, 2.62f, .048f, .020f, .085f, {1.016f, .927f, .875f, .907f, 30.f}};
    inline constexpr FProfile Orrery{1.36f, .85f, 3.18f, .059f, .028f, .018f, {1.087f, .979f, .954f, .960f, 25.f}};
    inline constexpr FProfile Loft{1.08f, .78f, 2.51f, .043f, .020f, -.045f, {1.096f, .975f, .970f, .947f, 24.f}};
    inline constexpr FProfile Hillside{
        1.72f, .83f, 3.39f, .061f, .034f, .045f, {1.008f, .977f, .926f, .929f, 32.f}};
}
