// All translations are camera-only centimetres. The character capsule owns collision.
#pragma once
#include <cmath>

struct FBoothGait
{
    // Closed form critically damped spring over a time interval at a constant target.
    struct FSpring
    {
        float Value = 0, Rate = 0;

        void Follow(float Target, float Omega, float Dt)
        {
            const float D = Value - Target, A = Rate + Omega * D, E = std::exp(-Omega * Dt);
            Value = Target + (D + A * Dt) * E;
            Rate = (Rate - Omega * A * Dt) * E;
            if (std::abs(Value - Target) < .00001f && std::abs(Rate) < .0001f)
            {
                Value = Target;
                Rate = 0;
            }
        }
    };

    float Up = 0, Side = 0, Pitch = 0, Roll = 0;
    float DriftX = 0, DriftY = 0, Steps = 0;
    FSpring Z, Weight, Lateral, SpeedX, SpeedY, Comfort;
    float LastHeight = 0;
    bool Started = false, Descending = false;

    static float Unit(float X) { return X <= 0 ? 0 : (X < 1 ? X : 1); }

    // CMC can step down in one frame or fall for several frames. Soften the actual
    // support height in either case. Permit just half a cm of give on a 30 cm descent.
    void Support(float Height, float Dt, bool bFull)
    {
        if (Height != LastHeight)
            Descending = Height < LastHeight;
        LastHeight = Height;
        if (!Descending || !bFull)
        {
            Z.Follow(Height, 22.f, Dt);
            return;
        }
        const float D = Z.Value - Height, V = Z.Rate;
        const float Angle = 13.2f * Dt, E = std::exp(-17.6f * Dt);
        const float C = std::cos(Angle), S = std::sin(Angle) / 13.2f;
        Z.Value = Height + E * (D * C + (V + 17.6f * D) * S);
        Z.Rate = E * (V * C - (17.6f * V + 484.f * D) * S);
        if (std::abs(Z.Value - Height) < .0001f && std::abs(Z.Rate) < .001f)
        {
            Z.Value = Height;
            Z.Rate = 0;
        }
    }

    void Step(float Dx, float Dy, float Height, float RightX, float RightY, bool bGround, bool bPlayer, bool bFull,
              float Dt)
    {
        if (Started && bPlayer && !(Dt > 0.f))
            return;
        const float Travel = std::sqrt(Dx * Dx + Dy * Dy);
        if (!Started || !bPlayer || Dt > .2f || std::abs(Height - Z.Value) > 60.f || Travel > 300.f * Dt + 1.f)
        {
            *this = FBoothGait{};
            LastHeight = Z.Value = Height;
            Started = bPlayer;
            Comfort.Value = bFull ? 1.f : 0.f;
            return;
        }
        Support(Height, Dt, bFull);
        const float Speed = bGround ? Travel / Dt : 0.f;
        const float Walk = Unit((Speed - 2.f) / 158.f), Brisk = Unit((Speed - 160.f) / 70.f);
        const bool Walking = Speed > 2.f;
        const float Across = Walking ? Unit(std::abs(Dx * RightX + Dy * RightY) / Travel) : 0.f;
        Lateral.Follow(Across, 20.f, Dt);
        const float Cross = Lateral.Value;
        // Shorter, lower steps while shuffling along the mixer. One rise per
        // footfall, one lateral cycle per pair. No progress against a wall.
        const float StepCm = (46.f + 32.f * Walk + 14.f * Brisk) * (1.f - .10f * Cross);
        if (Walking)
            Steps = std::fmod(Steps + Travel / StepCm, 2.f);
        Weight.Follow(bFull ? Walk + .1f * Brisk : 0.f, 22.f, Dt);
        const float Phase = Steps * 3.14159265f, Shift = std::sin(Phase);
        const float Rise = -std::cos(2.f * Phase), G = Weight.Value;
        Up = G * (1.f - .40f * Cross) * (2.f * Rise - .13f * std::cos(4.f * Phase) - .19f);
        Side = 1.48f * G * Shift * (1.f - .45f * Cross);

        // Brief load transfer at starts, stops and turns. Keep this in world space
        // so a quick look around never accelerates the camera by itself.
        Comfort.Follow(bFull ? 1.f : 0.f, 22.f, Dt);
        const float Gain = Walking ? 1.f / (230.f * Dt) : 0.f;
        SpeedX.Follow(Dx * Gain, 20.f, Dt);
        SpeedY.Follow(Dy * Gain, 20.f, Dt);
        DriftX = -.12f * SpeedX.Rate * Comfort.Value;
        DriftY = -.12f * SpeedY.Rate * Comfort.Value;
        const float Load = std::sqrt(DriftX * DriftX + DriftY * DriftY);
        if (Load > 1.15f)
        {
            DriftX *= 1.15f / Load;
            DriftY *= 1.15f / Load;
        }
        // A little gaze compensation during the rise. Never alter control rotation.
        Pitch = -.061f * Up - .074f * (DriftX * RightY - DriftY * RightX);
        Roll = .108f * Side + .085f * (DriftX * RightX + DriftY * RightY);
    }

    // Right-stick angular rate. Keep the central range delicate for the decks.
    // Full deflection with the project's legacy controller scales is 170°/s yaw.
    static float StickGain(float Radius, float Dt)
    {
        if (Radius <= .16f || Dt <= 0.f)
            return 0.f;
        const float V = Unit((Radius - .16f) / .84f);
        return V * (.28f + .72f * V) * (Dt < .05f ? Dt : .05f) / Radius;
    }
};
