#pragma once
#include <cmath>

// Player-side controls. Re-entering the pad is always quiet until a division
// or resume is pressed. The two voices remember their own tuning.
struct FBoothRoll
{
    bool bArmed = false, bPlaying = false, bKick = false;
    int Division = 4;
    static constexpr float Range = 16.f;
    float Tuning[2] = {};

    float Pitch() const { return Tuning[bKick ? 1 : 0]; }

    int Key() const { return bArmed && bPlaying ? Division : 0; }

    // Taps step exactly once. Holds are timed by Slate and independent
    // of the OS repeat settings. The recorded snare stays at unity trim.
    struct FHold
    {
        int Direction = 0;
        float Delay = 0;

        void Begin(int Way)
        {
            Direction = Way;
            Delay = .16f;
        }

        float Move(float Dt)
        {
            if (!Direction)
                return 0.f;
            if (Dt <= Delay)
            {
                Delay -= Dt;
                return 0.f;
            }
            Dt -= Delay;
            Delay = 0.f;
            return Direction * Dt;
        }
    };

    FHold PitchHand;
    static constexpr int Strike = 9;

    static float Bound(float X, float Min, float Max) { return X < Min ? Min : X > Max ? Max : X; }

    bool Hands() const { return PitchHand.Direction; }

    void StopHands() { PitchHand = {}; }

    void Release()
    {
        StopHands();
        bArmed = bPlaying = false;
    }

    void KeyUp(int Button)
    {
        if ((Button == 6 && PitchHand.Direction < 0) || (Button == 7 && PitchHand.Direction > 0))
            PitchHand = {};
    }

    bool Glide(float Dt)
    {
        if (!bArmed || !Hands())
            return false;
        Dt = Bound(Dt, 0.f, .1f);
        float& Tune = Tuning[bKick ? 1 : 0];
        const float Before = Tune;
        Tune = Bound(Tune + PitchHand.Move(Dt) * 12.f, -Range, Range);
        return Before != Tune;
    }

    // Locations in cm. Use the width of the decks, not one point on the mixer.
    // Ignore camera shake and allow looking down at the gear. A side-on
    // view or looking up at the roof should let go even while standing still.
    static bool InRange(double X, double Y, double Yaw, bool Holding, double Pitch = 0.)
    {
        if (Pitch > (Holding ? 40. : 32.) || X < (Holding ? -206. : -170.) || X > 72. ||
            std::abs(Y) > (Holding ? 248. : 206.))
            return false;
        const double ToX = X < 0. ? 36. - X : 36.;
        const double ToY = Y < -88. ? -88. - Y : Y > 88. ? 88. - Y : 0.;
        constexpr double Degrees = 57.29577951308232;
        const double Face = std::remainder(Yaw, 360.);
        const double Offset = std::remainder(Face - std::atan2(ToY, ToX) * Degrees, 360.);
        return std::abs(Face) < (Holding ? 88. : 80.) && std::abs(Offset) <= (Holding ? 72. : 62.);
    }

    // 0 is R, 8 is T. Ignore all automatic key repeats.
    void Press(int Button)
    {
        if (!Button)
        {
            if (bArmed)
                Release();
            else
                bArmed = true;
            return;
        }
        if (!bArmed)
            return;
        float& Tune = Tuning[bKick ? 1 : 0];
        if (Button >= 1 && Button <= 4)
        {
            Division = Button;
            bPlaying = true;
        }
        else if (Button == 5)
            bPlaying = !bPlaying;
        else if (Button == 6 || Button == 7)
        {
            PitchHand.Begin(Button == 6 ? -1 : 1);
            Tune = Bound(Tune + PitchHand.Direction, -Range, Range);
        }
        else if (Button == 8)
        {
            StopHands();
            bKick = !bKick;
        }
    }
};

// Interpolate between the real beat markers in source frames, inside the
// music callback. Recompute the span only at a boundary or on a new buffer.
// The synth holds its fractional phase across buffer boundaries.
struct FBoothRollClock
{
    const double* Times = nullptr;
    int Count = 0, Index = 0, Offset = 0;
    double Rate = 1., Begin = 0., End = 0., Slope = 0.;

    void Span(int I)
    {
        Index = I;
        Begin = Times[I] * Rate;
        const double Length = Times[I + 1] - Times[I];
        End = Begin + Rate * (Length < .05 ? .05 : Length);
        Slope = 1. / (End - Begin);
    }

    void Init(const double* Grid, int N, int FirstBeat, double Hz, double BPM, double Frame)
    {
        Rate = Hz;
        Times = Grid;
        Count = N;
        Offset = FirstBeat >= 1 && FirstBeat <= 4 ? FirstBeat - 1 : 0;
        if (N < 2)
        {
            Slope = (BPM < 60. ? 60. : BPM) / (60. * Hz);
            return;
        }
        int Lo = 0, Hi = N - 1;
        while (Hi - Lo > 1)
        {
            const int Mid = Lo + (Hi - Lo) / 2;
            if (Times[Mid] * Hz <= Frame)
                Lo = Mid;
            else
                Hi = Mid;
        }
        Span(Lo);
    }

    double At(double Frame)
    {
        if (Count >= 2 && Frame >= End && Index < Count - 2)
            Span(Index + 1);
        return Offset + Index + (Frame - Begin) * Slope;
    }
};
