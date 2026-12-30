#pragma once
#include <algorithm>
#include <cmath>

// No engine dependencies. The standalone tests exercise the live policy.
namespace BoothMacGraphics
{
    struct FProfile
    {
        int PoolMB, TargetsMB;
        float Floor, Ceiling;
        int FrameCap;
    };

    inline FProfile Profile(int GiB, int Width, int Height)
    {
        // Primary 3D pixels before lens overscan. Never resize the HUD, menu
        // or output window. Larger displays don't imply more unified memory.
        const int Tier = GiB <= 8 ? 0 : GiB <= 16 ? 1 : GiB <= 24 ? 2 : 3;
        constexpr int Pool[] = {600, 800, 1000, 1000};
        constexpr int Targets[] = {240, 320, 384, 400};
        constexpr double Pixels[] = {2073600., 3317760., 4608000., 5600000.};
        const double Area = double(std::max(Width, 1)) * std::max(Height, 1);
        const float Ceiling = float(std::clamp(100. * std::sqrt(Pixels[Tier] / Area), 30., 85.));
        // At 3456 x 2234, 45% still means 1.56 million primary pixels.
        // Allow the GPU to dip toward 1.25 MP in a heavy scene, keeping the
        // old floor at smaller sizes and retaining the same quality ceiling.
        const float RetinaFloor = float(std::clamp(100. * std::sqrt(1250000. / Area), 40., 45.));
        return {Pool[Tier], Targets[Tier], std::min(RetinaFloor, .85f * Ceiling), Ceiling, 60};
    }

    // macOS pressure callbacks and thermal changes arrive independently. Take
    // higher severity immediately and wait for sustained recovery before easing.
    struct FHold
    {
        int Level = 0;
        double RecoverAt = 0;

        int Update(double Seconds, int Demand, double Delay)
        {
            if (Demand >= Level || Seconds >= RecoverAt)
            {
                Level = Demand;
                RecoverAt = Seconds + Delay;
            }
            return Level;
        }
    };

    inline void AdjustCaches(FProfile& Plan, int PoolMB, int TargetsMB, int Pressure)
    {
        // Respect smaller existing scalability budgets. Retire old targets
        // under pressure without resizing active surfaces or forcing a flush.
        if (PoolMB > 0)
            Plan.PoolMB = std::min(Plan.PoolMB, PoolMB);
        if (TargetsMB >= 0)
            Plan.TargetsMB = std::min(Plan.TargetsMB, TargetsMB);
        if (Pressure > 0)
        {
            Plan.PoolMB = std::min(Plan.PoolMB, Pressure == 1 ? 700 : 500);
            Plan.TargetsMB = std::min(Plan.TargetsMB, Pressure == 1 ? 192 : 128);
        }
    }

    // Macs with 8 GB of memory start in the low power setting.
    inline bool DefaultLowPower(int GiB, int Override)
    {
        return GiB > 0 && GiB <= 8 && Override <= 0;
    }

    // Only read and changed on the game thread. A fresh launch returns to the
    // default for this Mac. The setting never changes scene quality.
    inline bool LowPower = false;

    // The still title screen slows down two seconds after the last input.
    struct FTitleRate
    {
        bool Drawn = false;
        double ActiveUntil = 0.;
        void Input(double Now) { ActiveUntil = std::max(ActiveUntil, Now + 2.); }
        bool Idle(double Now) const { return Drawn && Now >= ActiveUntil; }
    };
    inline FTitleRate TitleRate;

    inline float FrameLimit(int Default, float Original, int Override, int Heat)
    {
        float Cap = Default > 0 ? std::min(60.f, float(Default)) : 60.f;
        if (Original > 0.f)
            Cap = std::min(Cap, Original);
        if (Override > 0)
            Cap = std::min(Cap, float(Override));
        return std::min(Cap, Heat >= 2 ? 30.f : Heat == 1 ? 45.f : 60.f);
    }

    inline float Presentation(float Original, int Override, int Heat, bool Hidden, bool Quiet)
    {
        return std::min(FrameLimit(60, Original, Override, Heat), Hidden ? 20.f : Quiet ? 30.f : 60.f);
    }
}
