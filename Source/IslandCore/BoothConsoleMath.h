// Pure UE-free 3D DJ console spatial math, asset-blind coordinate frame derivation,
// ray-plane UV intersection, F.Wheel-anchored 2-zone jog hit-testing, and dynamic bbox camera framing.
// Compiles cleanly in both Unreal Engine 5.9 and standalone C++17 unit tests with zero UE dependencies.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace BoothConsoleMath
{
    static constexpr double Pi = 3.14159265358979323846;

    struct FVec3
    {
        double X = 0.0;
        double Y = 0.0;
        double Z = 0.0;

        constexpr FVec3() = default;
        constexpr FVec3(double InX, double InY, double InZ) : X(InX), Y(InY), Z(InZ) {}

        FVec3 operator+(const FVec3& R) const { return {X + R.X, Y + R.Y, Z + R.Z}; }
        FVec3 operator-(const FVec3& R) const { return {X - R.X, Y - R.Y, Z - R.Z}; }
        FVec3 operator-() const { return {-X, -Y, -Z}; }
        FVec3 operator*(double S) const { return {X * S, Y * S, Z * S}; }
        FVec3 operator/(double S) const { return {X / S, Y / S, Z / S}; }

        double Dot(const FVec3& R) const { return X * R.X + Y * R.Y + Z * R.Z; }
        FVec3 Cross(const FVec3& R) const
        {
            return {Y * R.Z - Z * R.Y, Z * R.X - X * R.Z, X * R.Y - Y * R.X};
        }
        double LenSq() const { return X * X + Y * Y + Z * Z; }
        double Len() const { return std::sqrt(LenSq()); }
        FVec3 Normalized(const FVec3& Fallback = {0.0, 0.0, 1.0}) const
        {
            const double L = Len();
            return L > 1e-9 ? (*this / L) : Fallback;
        }
    };

    struct FBox3
    {
        FVec3 Min{0.0, 0.0, 0.0};
        FVec3 Max{0.0, 0.0, 0.0};
        bool bValid = false;

        void Reset()
        {
            Min = Max = {0.0, 0.0, 0.0};
            bValid = false;
        }

        void Expand(const FVec3& P)
        {
            if (!bValid)
            {
                Min = Max = P;
                bValid = true;
                return;
            }
            Min.X = std::min(Min.X, P.X);
            Min.Y = std::min(Min.Y, P.Y);
            Min.Z = std::min(Min.Z, P.Z);
            Max.X = std::max(Max.X, P.X);
            Max.Y = std::max(Max.Y, P.Y);
            Max.Z = std::max(Max.Z, P.Z);
        }

        void Expand(const FBox3& Other)
        {
            if (!Other.bValid)
                return;
            Expand(Other.Min);
            Expand(Other.Max);
        }

        FVec3 Center() const { return (Min + Max) * 0.5; }
        FVec3 Size() const { return Max - Min; }
        FVec3 Extent() const { return (Max - Min) * 0.5; }

        void GetCorners(FVec3 Out[8]) const
        {
            Out[0] = {Min.X, Min.Y, Min.Z};
            Out[1] = {Max.X, Min.Y, Min.Z};
            Out[2] = {Min.X, Max.Y, Min.Z};
            Out[3] = {Max.X, Max.Y, Min.Z};
            Out[4] = {Min.X, Min.Y, Max.Z};
            Out[5] = {Max.X, Min.Y, Max.Z};
            Out[6] = {Min.X, Max.Y, Max.Z};
            Out[7] = {Max.X, Max.Y, Max.Z};
        }
    };

    enum class EHardwareUnit : int32_t
    {
        LeftCdj = 0, // P2 (Deck 1)
        CenterMixer = 1, // BostromMixer
        RightCdj = 2, // P3 (Deck 2)
        RmxFx = 3, // BostromFX (RMX-1000)
        OuterLeftCdj = 4, // P1 (optional)
        OuterRightCdj = 5, // P4 (optional)
        Count = 6
    };

    enum class EConsoleFocus : int32_t
    {
        FullConsole = 0,
        LeftCdj = 1,
        CenterMixer = 2,
        RightCdj = 3,
        RmxFx = 4,
        Count = 5
    };

    inline const char* ConsoleFocusLabel(EConsoleFocus Focus)
    {
        switch (Focus)
        {
        case EConsoleFocus::LeftCdj:
            return "Left CDJ";
        case EConsoleFocus::CenterMixer:
            return "Center Mixer";
        case EConsoleFocus::RightCdj:
            return "Right CDJ";
        case EConsoleFocus::RmxFx:
            return "RMX-1000";
        case EConsoleFocus::FullConsole:
        default:
            return "Full Console";
        }
    }

    /** Runtime-overridable surface calibration so any flipped/offset asset mesh can be fixed without recompiling. */
    struct FAxisAdjust
    {
        bool bSwapUV = false;
        bool bFlipU = false;
        bool bFlipV = false;
        double PlaneOffsetCm = 0.0;
        double MarginU = 0.0;
        double MarginV = 0.0;
    };

    /** Canonical booth coordinate frame derived from world-space hardware layout (P2 -> P3), never local mesh axes.
        - Right: Left CDJ (P2) -> Right CDJ (P3) (U: 0 -> 1)
        - Front: Back/Crowd edge -> Front/DJ edge = Cross(Up, Right) in UE left-handed coordinates (V: 0 -> 1)
        - Up:    World up (+Z) */
    struct FBoothFrame
    {
        FVec3 Right{0.0, 1.0, 0.0};
        FVec3 Front{-1.0, 0.0, 0.0};
        FVec3 Up{0.0, 0.0, 1.0};
        bool bDerivedFromDecks = false;
    };

    inline FBoothFrame BuildBoothFrame(bool bHasP2, const FVec3& P2Center, bool bHasP3, const FVec3& P3Center,
                                       bool bHasMixer, const FVec3& MixerCenter)
    {
        FBoothFrame Frame;
        Frame.Up = {0.0, 0.0, 1.0};

        FVec3 RawRight{0.0, 0.0, 0.0};
        if (bHasP2 && bHasP3)
        {
            RawRight = P3Center - P2Center;
            Frame.bDerivedFromDecks = true;
        }
        else if (bHasP2 && bHasMixer)
        {
            RawRight = MixerCenter - P2Center;
        }
        else if (bHasP3 && bHasMixer)
        {
            RawRight = P3Center - MixerCenter;
        }

        // Project onto horizontal plane perpendicular to Up
        RawRight = RawRight - Frame.Up * RawRight.Dot(Frame.Up);
        if (RawRight.LenSq() > 1e-6)
            Frame.Right = RawRight.Normalized({0.0, 1.0, 0.0});
        else
            Frame.Right = {0.0, 1.0, 0.0};

        // In UE left-handed coordinates (X forward, Y right, Z up):
        // Cross(Up=(0,0,1), Right=(0,1,0)) = (-1,0,0), pointing from crowd/back edge toward the DJ/front edge.
        Frame.Front = Frame.Up.Cross(Frame.Right).Normalized({-1.0, 0.0, 0.0});
        return Frame;
    }

    enum class EControlZoneKind : int32_t
    {
        Button = 0,
        Knob = 1,
        VFader = 2,
        HFader = 3,
        JogScratch = 4,
        JogNudge = 5
    };

    enum class EControlZoneAction : int32_t
    {
        None = 0,
        Play,
        Cue,
        Sync,
        KeyLock,
        TempoRange,
        TempoFader,
        BendMinus,
        BendPlus,
        HotCue,
        LoopIn,
        LoopOut,
        LoopToggle,
        LoopHalve,
        LoopDouble,
        LoopRoll,
        BeatjumpMinus,
        BeatjumpPlus,
        Slip,
        Quantize,
        InstantDouble,
        LoadTrack,
        JogScratch,
        JogNudge,
        // Per-channel mixer controls (Deck = 0 or 1)
        Trim,
        High,
        Mid,
        Low,
        KillHigh,
        KillMid,
        KillLow,
        ColorKnob,
        ColorRes,
        ColorMode,
        ChannelFader,
        Pfl,
        // Center mixer / headphone cue / crossfader / RMX controls (ALWAYS Deck = -1)
        MasterKnob,
        CueMix,
        CueGain,
        SplitCue,
        Crossfader,
        CrossCurve,
        BeatFxToggle,
        BeatFxType,
        BeatFxTarget,
        BeatFxDiv,
        BeatFxDepth
    };

    struct FControlZone
    {
        EControlZoneKind Kind = EControlZoneKind::Button;
        EControlZoneAction Action = EControlZoneAction::None;
        int32_t Deck = -1; // 0 = Deck 1, 1 = Deck 2, -1 = shared/center/cue/RMX control (never changes ActiveDeck)
        int32_t Arg = 0;
        int32_t Priority = 0;
        double U0 = 0.0;
        double V0 = 0.0;
        double U1 = 0.0;
        double V1 = 0.0;

        bool Contains(double U, double V) const { return U >= U0 && U <= U1 && V >= V0 && V <= V1; }
        double Area() const { return std::max(0.0, U1 - U0) * std::max(0.0, V1 - V0); }
    };

    /** 2-zone jog wheel geometry anchored directly to F.Wheel's actual runtime component center & radius. */
    struct FJogAnchor
    {
        bool bValid = false;
        FVec3 WorldCenter;
        double WorldRadiusCm = 0.0;
        double CenterU = 0.5;
        double CenterV = 0.58;
        double RadiusU = 0.34;
        double RadiusV = 0.24;
        double InnerPlatterRatio = 0.72; // < 0.72 * R = scratch (inner platter), [0.72, 1.0] * R = nudge (outer rim)
    };

    struct FUnitSurface
    {
        EHardwareUnit Unit = EHardwareUnit::LeftCdj;
        int32_t DefaultDeck = -1; // 0 for P2, 1 for P3, -1 for Mixer / RMX
        bool bValid = false;

        // World-space top-face basis: Point(rawU, rawV) = Origin + AxisU * (rawU * SizeU) + AxisV * (rawV * SizeV)
        FVec3 Origin; // top-back-left corner (rawU = 0, rawV = 0)
        FVec3 AxisU{0.0, 1.0, 0.0}; // left -> right
        FVec3 AxisV{-1.0, 0.0, 0.0}; // back -> front
        FVec3 Normal{0.0, 0.0, 1.0}; // outward top-face normal (+Z aligned)
        double SizeU = 0.0;
        double SizeV = 0.0;
        FBox3 WorldBounds;

        FAxisAdjust Adjust;
        FJogAnchor Jog;
        std::vector<FControlZone> Zones;
    };

    struct FZoneHit
    {
        bool bHit = false;
        EHardwareUnit Unit = EHardwareUnit::LeftCdj;
        EControlZoneKind Kind = EControlZoneKind::Button;
        EControlZoneAction Action = EControlZoneAction::None;
        int32_t Deck = -1;
        int32_t Arg = 0;
        int32_t Priority = 0;
        double LocalU = 0.0; // normalized [0, 1] within zone (or radial ratio for Jog)
        double LocalV = 0.0;
        double JogRadialRatio = 0.0; // 0 = center, 1 = outer rim edge
    };

    /** Guarded deck selection (fixes PR #2 comment #12 by construction): Deck < 0 never mutates ActiveDeck. */
    inline void ApplyDeckSelection(int32_t& ActiveDeck, int32_t ControlDeck)
    {
        if (ControlDeck >= 0)
            ActiveDeck = ControlDeck;
    }

    /** Convert raw top-face (RawU, RawV) into adjusted surface (OutU, OutV) honoring Margin/Swap/Flip. */
    inline void ApplyAxisAdjust(const FAxisAdjust& Adjust, double RawU, double RawV, double& OutU, double& OutV)
    {
        const double MU = std::max(0.0, std::min(0.45, Adjust.MarginU));
        const double MV = std::max(0.0, std::min(0.45, Adjust.MarginV));
        double U = (RawU - MU) / (1.0 - 2.0 * MU);
        double V = (RawV - MV) / (1.0 - 2.0 * MV);
        if (Adjust.bSwapUV)
            std::swap(U, V);
        if (Adjust.bFlipU)
            U = 1.0 - U;
        if (Adjust.bFlipV)
            V = 1.0 - V;
        OutU = U;
        OutV = V;
    }

    /** Populate canonical interactive zones for each hardware unit.
        All center-mixer, headphone-cue, crossfader-curve, and RMX controls strictly encode Deck = -1. */
    inline void PopulateDefaultZones(FUnitSurface& Surface)
    {
        Surface.Zones.clear();
        if (Surface.Unit == EHardwareUnit::LeftCdj || Surface.Unit == EHardwareUnit::RightCdj)
        {
            const int32_t D = Surface.Unit == EHardwareUnit::LeftCdj ? 0 : 1;
            Surface.DefaultDeck = D;

            // Top row utilities (below screen)
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::LoadTrack, D, 0, 10, 0.04, 0.24, 0.22, 0.31});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::Quantize, D, 0, 10, 0.24, 0.24, 0.42, 0.31});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::Slip, D, 0, 10, 0.44, 0.24, 0.60, 0.31});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::KeyLock, D, 0, 10, 0.62, 0.24, 0.79, 0.31});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::InstantDouble, D, 0, 10, 0.81, 0.24, 0.96, 0.31});

            // Loop & Beatjump strip (left/upper above jog)
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::LoopIn, D, 0, 10, 0.04, 0.33, 0.17, 0.40});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::LoopOut, D, 0, 10, 0.18, 0.33, 0.31, 0.40});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::LoopToggle, D, 0, 10, 0.32, 0.33, 0.48, 0.40});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::LoopHalve, D, 0, 10, 0.04, 0.41, 0.17, 0.48});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::LoopDouble, D, 0, 10, 0.18, 0.41, 0.31, 0.48});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::LoopRoll, D, 0, 10, 0.32, 0.41, 0.48, 0.48});

            // Tempo section (right edge of CDJ)
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::Sync, D, 0, 12, 0.80, 0.33, 0.96, 0.40});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::TempoRange, D, 0, 12, 0.80, 0.41, 0.96, 0.48});
            Surface.Zones.push_back({EControlZoneKind::VFader, EControlZoneAction::TempoFader, D, 0, 12, 0.82, 0.50, 0.96, 0.84});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::BendMinus, D, 0, 12, 0.80, 0.86, 0.88, 0.94});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::BendPlus, D, 0, 12, 0.89, 0.86, 0.97, 0.94});

            // Transport: CUE and PLAY (front-left)
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::Cue, D, 0, 15, 0.04, 0.68, 0.22, 0.79});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::Play, D, 0, 15, 0.04, 0.81, 0.22, 0.94});

            // 8 Hot Cue pads along bottom strip
            for (int32_t Slot = 0; Slot < 8; ++Slot)
            {
                const int32_t Row = Slot / 4;
                const int32_t Col = Slot % 4;
                const double X0 = 0.24 + Col * 0.135;
                const double Y0 = 0.82 + Row * 0.075;
                Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::HotCue, D, Slot, 14, X0, Y0,
                                         X0 + 0.125, Y0 + 0.068});
            }
        }
        else if (Surface.Unit == EHardwareUnit::CenterMixer)
        {
            Surface.DefaultDeck = -1;
            // Per-channel strips (Ch 1 = Deck 0 on left, Ch 2 = Deck 1 on right)
            for (int32_t D = 0; D < 2; ++D)
            {
                const double X0 = D == 0 ? 0.06 : 0.72;
                const double X1 = D == 0 ? 0.28 : 0.94;
                const double KX0 = D == 0 ? 0.28 : 0.64;
                const double KX1 = D == 0 ? 0.36 : 0.72;
                Surface.Zones.push_back({EControlZoneKind::Knob, EControlZoneAction::Trim, D, 0, 10, X0, 0.06, X1, 0.16});
                Surface.Zones.push_back({EControlZoneKind::Knob, EControlZoneAction::High, D, 0, 10, X0, 0.18, X1, 0.28});
                Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::KillHigh, D, 0, 12, KX0, 0.19, KX1, 0.27});
                Surface.Zones.push_back({EControlZoneKind::Knob, EControlZoneAction::Mid, D, 0, 10, X0, 0.30, X1, 0.40});
                Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::KillMid, D, 0, 12, KX0, 0.31, KX1, 0.39});
                Surface.Zones.push_back({EControlZoneKind::Knob, EControlZoneAction::Low, D, 0, 10, X0, 0.42, X1, 0.52});
                Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::KillLow, D, 0, 12, KX0, 0.43, KX1, 0.51});
                Surface.Zones.push_back({EControlZoneKind::Knob, EControlZoneAction::ColorKnob, D, 0, 10, X0, 0.54, X1, 0.64});
                Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::Pfl, D, 0, 12, X0, 0.65, X1, 0.71});
                Surface.Zones.push_back({EControlZoneKind::VFader, EControlZoneAction::ChannelFader, D, 0, 12, X0, 0.72, X1, 0.88});
            }

            // Center Master, Headphone Cue, Crossfader & Curve: STRICTLY Deck = -1
            Surface.Zones.push_back({EControlZoneKind::Knob, EControlZoneAction::MasterKnob, -1, 0, 12, 0.38, 0.06, 0.62, 0.18});
            Surface.Zones.push_back({EControlZoneKind::Knob, EControlZoneAction::CueMix, -1, 0, 12, 0.38, 0.22, 0.50, 0.34});
            Surface.Zones.push_back({EControlZoneKind::Knob, EControlZoneAction::CueGain, -1, 0, 12, 0.50, 0.22, 0.62, 0.34});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::SplitCue, -1, 0, 12, 0.38, 0.36, 0.62, 0.44});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::BeatFxType, -1, 0, 12, 0.38, 0.48, 0.62, 0.56});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::BeatFxTarget, -1, 0, 12, 0.38, 0.57, 0.50, 0.64});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::BeatFxDiv, -1, 0, 12, 0.50, 0.57, 0.62, 0.64});
            Surface.Zones.push_back({EControlZoneKind::Knob, EControlZoneAction::BeatFxDepth, -1, 0, 12, 0.38, 0.66, 0.50, 0.78});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::BeatFxToggle, -1, 0, 12, 0.50, 0.66, 0.62, 0.78});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::CrossCurve, -1, 0, 14, 0.38, 0.80, 0.62, 0.86});
            Surface.Zones.push_back({EControlZoneKind::HFader, EControlZoneAction::Crossfader, -1, 0, 15, 0.24, 0.88, 0.76, 0.98});
        }
        else if (Surface.Unit == EHardwareUnit::RmxFx)
        {
            Surface.DefaultDeck = -1;
            // RMX-1000 FX controls: STRICTLY Deck = -1
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::BeatFxType, -1, 0, 10, 0.06, 0.12, 0.48, 0.36});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::BeatFxTarget, -1, 0, 10, 0.52, 0.12, 0.74, 0.36});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::BeatFxDiv, -1, 0, 10, 0.76, 0.12, 0.94, 0.36});
            Surface.Zones.push_back({EControlZoneKind::Knob, EControlZoneAction::BeatFxDepth, -1, 0, 12, 0.10, 0.44, 0.48, 0.88});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::BeatFxToggle, -1, 0, 12, 0.54, 0.44, 0.92, 0.88});
        }
    }

    /** Derive an asset-blind FUnitSurface from a mesh's 8 world-space bounding-box corners and 3 unit world axes.
        Immune to 90/180/270 deg local rotations, Y-up/Z-up exports, non-uniform scale, and negative-scale mirroring:
        U is always oriented along canonical BoothFrame.Right (P2 -> P3), V along BoothFrame.Front (back -> front). */
    inline FUnitSurface BuildUnitSurfaceFromCorners(EHardwareUnit UnitId, const FVec3 Corners[8],
                                                    const FVec3 LocalAxesWorld[3], const FBoothFrame& Frame,
                                                    const FAxisAdjust& Adjust = {})
    {
        FUnitSurface S;
        S.Unit = UnitId;
        S.Adjust = Adjust;
        S.DefaultDeck = (UnitId == EHardwareUnit::LeftCdj)    ? 0
                        : (UnitId == EHardwareUnit::RightCdj) ? 1
                                                              : -1;

        // Pick whichever component world axis best aligns with world Up (+Z) so tilted stands keep their exact plane normal,
        // while flat rotated/mirrored meshes snap cleanly to Frame.Up.
        FVec3 UnitUp = Frame.Up;
        double BestUpDot = -1.0;
        for (int32_t I = 0; I < 3; ++I)
        {
            const FVec3 Axis = LocalAxesWorld[I].Normalized({0.0, 0.0, 0.0});
            const double AbsDot = std::abs(Axis.Dot(Frame.Up));
            if (AbsDot > BestUpDot)
            {
                BestUpDot = AbsDot;
                UnitUp = (Axis.Dot(Frame.Up) >= 0.0) ? Axis : -Axis;
            }
        }
        if (UnitUp.Dot(Frame.Up) > 0.999)
            UnitUp = Frame.Up;

        FVec3 UnitRight = Frame.Right - UnitUp * Frame.Right.Dot(UnitUp);
        UnitRight = UnitRight.Normalized(Frame.Right);
        FVec3 UnitFront = UnitUp.Cross(UnitRight).Normalized(Frame.Front);

        double MinU = std::numeric_limits<double>::infinity();
        double MaxU = -std::numeric_limits<double>::infinity();
        double MinV = std::numeric_limits<double>::infinity();
        double MaxV = -std::numeric_limits<double>::infinity();
        double MaxZ = -std::numeric_limits<double>::infinity();

        S.WorldBounds.Reset();
        for (int32_t I = 0; I < 8; ++I)
        {
            const FVec3& C = Corners[I];
            S.WorldBounds.Expand(C);
            const double PU = C.Dot(UnitRight);
            const double PV = C.Dot(UnitFront);
            const double PZ = C.Dot(UnitUp);
            MinU = std::min(MinU, PU);
            MaxU = std::max(MaxU, PU);
            MinV = std::min(MinV, PV);
            MaxV = std::max(MaxV, PV);
            MaxZ = std::max(MaxZ, PZ);
        }

        S.AxisU = UnitRight;
        S.AxisV = UnitFront;
        S.Normal = UnitUp;
        S.SizeU = MaxU - MinU;
        S.SizeV = MaxV - MinV;
        S.Origin = UnitRight * MinU + UnitFront * MinV + UnitUp * MaxZ;
        S.bValid = (S.SizeU > 1e-3 && S.SizeV > 1e-3);

        PopulateDefaultZones(S);
        return S;
    }

    /** Anchor the 2-zone jog wheel directly to F.Wheel's actual world-space bounding corners.
        Corners must be ordered in standard (IX, IY, IZ) bit order (as emitted by FBox3::GetCorners).
        Uses the two in-plane box edge lengths so the wheel radius is exact and invariant to wheel yaw/spin! */
    inline void AttachJogWheelAnchor(FUnitSurface& CdjSurface, const FVec3 WheelCorners[8],
                                     double InnerPlatterRatio = 0.72)
    {
        if (!CdjSurface.bValid || CdjSurface.SizeU <= 1e-3 || CdjSurface.SizeV <= 1e-3)
            return;

        FVec3 Sum{0.0, 0.0, 0.0};
        for (int32_t I = 0; I < 8; ++I)
            Sum = Sum + WheelCorners[I];
        const FVec3 WheelCenter = Sum * (1.0 / 8.0);

        // Extract the 3 local-box world edges from corner 0: (1-0)=X, (2-0)=Y, (4-0)=Z.
        // Pick the two edges most perpendicular to CdjSurface.Normal (the wheel's planar diameter axes).
        const FVec3 Edges[3] = {
            WheelCorners[1] - WheelCorners[0],
            WheelCorners[2] - WheelCorners[0],
            WheelCorners[4] - WheelCorners[0],
        };
        int32_t UpEdge = 2;
        double BestNormalAlign = -1.0;
        for (int32_t I = 0; I < 3; ++I)
        {
            const double Align = std::abs(Edges[I].Normalized({0.0, 0.0, 0.0}).Dot(CdjSurface.Normal));
            if (Align > BestNormalAlign)
            {
                BestNormalAlign = Align;
                UpEdge = I;
            }
        }
        double PlanarDiamSum = 0.0;
        int32_t PlanarCount = 0;
        for (int32_t I = 0; I < 3; ++I)
        {
            if (I == UpEdge)
                continue;
            const FVec3 Projected = Edges[I] - CdjSurface.Normal * Edges[I].Dot(CdjSurface.Normal);
            PlanarDiamSum += Projected.Len();
            ++PlanarCount;
        }
        const double RadiusCm = (PlanarCount > 0) ? (0.5 * (PlanarDiamSum / static_cast<double>(PlanarCount))) : 0.0;
        if (RadiusCm <= 1e-3)
            return;

        const FVec3 Rel = WheelCenter - CdjSurface.Origin;
        const double RawCenterU = Rel.Dot(CdjSurface.AxisU) / CdjSurface.SizeU;
        const double RawCenterV = Rel.Dot(CdjSurface.AxisV) / CdjSurface.SizeV;
        double AdjCenterU = 0.0, AdjCenterV = 0.0;
        ApplyAxisAdjust(CdjSurface.Adjust, RawCenterU, RawCenterV, AdjCenterU, AdjCenterV);

        const double MU = std::max(0.0, std::min(0.45, CdjSurface.Adjust.MarginU));
        const double MV = std::max(0.0, std::min(0.45, CdjSurface.Adjust.MarginV));
        double RadU = (RadiusCm / CdjSurface.SizeU) / (1.0 - 2.0 * MU);
        double RadV = (RadiusCm / CdjSurface.SizeV) / (1.0 - 2.0 * MV);
        if (CdjSurface.Adjust.bSwapUV)
            std::swap(RadU, RadV);

        CdjSurface.Jog.bValid = true;
        CdjSurface.Jog.WorldCenter = WheelCenter;
        CdjSurface.Jog.WorldRadiusCm = RadiusCm;
        CdjSurface.Jog.CenterU = AdjCenterU;
        CdjSurface.Jog.CenterV = AdjCenterV;
        CdjSurface.Jog.RadiusU = RadU;
        CdjSurface.Jog.RadiusV = RadV;
        CdjSurface.Jog.InnerPlatterRatio = std::max(0.1, std::min(0.95, InnerPlatterRatio));
    }

    /** Intersect a 3D ray with a hardware unit's world-space top face.
        Rejects parallel rays, back-facing rays (coming from underneath), behind-origin hits, and out-of-bounds UVs. */
    inline bool IntersectTopFace(const FUnitSurface& Unit, const FVec3& RayOrigin, const FVec3& RayDir,
                                 double& OutU, double& OutV, FVec3& OutWorldHit, double& OutT)
    {
        if (!Unit.bValid || Unit.SizeU <= 1e-3 || Unit.SizeV <= 1e-3)
            return false;

        const double Denom = RayDir.Dot(Unit.Normal);
        // Must strike the front (top) face from above: RayDir points opposite Normal.
        if (Denom >= -1e-6)
            return false;

        const FVec3 PlaneOrigin = Unit.Origin + Unit.Normal * Unit.Adjust.PlaneOffsetCm;
        const double T = (PlaneOrigin - RayOrigin).Dot(Unit.Normal) / Denom;
        if (T <= 1e-4)
            return false;

        const FVec3 Hit = RayOrigin + RayDir * T;
        const FVec3 Delta = Hit - PlaneOrigin;
        const double RawU = Delta.Dot(Unit.AxisU) / Unit.SizeU;
        const double RawV = Delta.Dot(Unit.AxisV) / Unit.SizeV;

        double U = 0.0, V = 0.0;
        ApplyAxisAdjust(Unit.Adjust, RawU, RawV, U, V);
        if (U < 0.0 || U > 1.0 || V < 0.0 || V > 1.0)
            return false;

        OutU = U;
        OutV = V;
        OutWorldHit = Hit;
        OutT = T;
        return true;
    }

    /** Priority-sorted hit test on a hardware unit's top face (u, v), including F.Wheel-anchored 2-zone jog wheel. */
    inline bool HitTestZone(const FUnitSurface& Unit, double U, double V, FZoneHit& OutHit)
    {
        OutHit = {};
        if (!Unit.bValid || U < 0.0 || U > 1.0 || V < 0.0 || V > 1.0)
            return false;

        bool bFound = false;
        int32_t BestPriority = std::numeric_limits<int32_t>::min();
        double BestArea = std::numeric_limits<double>::infinity();

        // 1. Check F.Wheel-anchored 2-zone jog wheel (inner platter = scratch, outer rim = pitch nudge)
        if (Unit.Jog.bValid && Unit.Jog.RadiusU > 1e-5 && Unit.Jog.RadiusV > 1e-5)
        {
            const double DU = (U - Unit.Jog.CenterU) / Unit.Jog.RadiusU;
            const double DV = (V - Unit.Jog.CenterV) / Unit.Jog.RadiusV;
            const double R = std::sqrt(DU * DU + DV * DV);
            if (R <= 1.0)
            {
                const bool bInner = R < Unit.Jog.InnerPlatterRatio;
                const int32_t JogPriority = 20;
                const double JogArea = Pi * Unit.Jog.RadiusU * Unit.Jog.RadiusV;
                bFound = true;
                BestPriority = JogPriority;
                BestArea = JogArea;
                OutHit.bHit = true;
                OutHit.Unit = Unit.Unit;
                OutHit.Kind = bInner ? EControlZoneKind::JogScratch : EControlZoneKind::JogNudge;
                OutHit.Action = bInner ? EControlZoneAction::JogScratch : EControlZoneAction::JogNudge;
                OutHit.Deck = Unit.DefaultDeck;
                OutHit.Arg = 0;
                OutHit.Priority = JogPriority;
                OutHit.LocalU = 0.5 + 0.5 * DU;
                OutHit.LocalV = 0.5 + 0.5 * DV;
                OutHit.JogRadialRatio = R;
            }
        }

        // 2. Check rectangular zones with priority sorting (higher Priority wins; tie-break by smaller area)
        for (const FControlZone& Z : Unit.Zones)
        {
            if (!Z.Contains(U, V))
                continue;
            const double Area = Z.Area();
            if (!bFound || Z.Priority > BestPriority || (Z.Priority == BestPriority && Area < BestArea))
            {
                bFound = true;
                BestPriority = Z.Priority;
                BestArea = Area;
                OutHit.bHit = true;
                OutHit.Unit = Unit.Unit;
                OutHit.Kind = Z.Kind;
                OutHit.Action = Z.Action;
                OutHit.Deck = Z.Deck;
                OutHit.Arg = Z.Arg;
                OutHit.Priority = Z.Priority;
                OutHit.LocalU = (Z.U1 > Z.U0) ? ((U - Z.U0) / (Z.U1 - Z.U0)) : 0.5;
                OutHit.LocalV = (Z.V1 > Z.V0) ? ((V - Z.V0) / (Z.V1 - Z.V0)) : 0.5;
                OutHit.JogRadialRatio = 0.0;
            }
        }

        return bFound;
    }

    struct FCameraPreset
    {
        FVec3 Location;
        FVec3 Target;
        double FovDeg = 76.0;
        bool bValid = false;
    };

    /** Dynamically compute camera location & look target from any captured world-space hardware FBox3.
        Zero hardcoded coordinates: scales cleanly to any club size, booth height, or world orientation. */
    inline FCameraPreset ComputeCameraPreset(const FBox3& TargetBox, const FBoothFrame& Frame, EConsoleFocus Focus,
                                             double FovDeg, double AspectRatio, double PanNormU = 0.0,
                                             double PanNormV = 0.0)
    {
        FCameraPreset Out;
        Out.FovDeg = (Focus == EConsoleFocus::FullConsole) ? FovDeg : std::min(FovDeg, 58.0);
        if (!TargetBox.bValid)
            return Out;

        FVec3 Corners[8];
        TargetBox.GetCorners(Corners);
        double MinU = std::numeric_limits<double>::infinity();
        double MaxU = -std::numeric_limits<double>::infinity();
        double MinV = std::numeric_limits<double>::infinity();
        double MaxV = -std::numeric_limits<double>::infinity();
        double MaxZ = -std::numeric_limits<double>::infinity();
        for (int32_t I = 0; I < 8; ++I)
        {
            const double PU = Corners[I].Dot(Frame.Right);
            const double PV = Corners[I].Dot(Frame.Front);
            const double PZ = Corners[I].Dot(Frame.Up);
            MinU = std::min(MinU, PU);
            MaxU = std::max(MaxU, PU);
            MinV = std::min(MinV, PV);
            MaxV = std::max(MaxV, PV);
            MaxZ = std::max(MaxZ, PZ);
        }

        const double WidthCm = std::max(15.0, MaxU - MinU);
        const double DepthCm = std::max(15.0, MaxV - MinV);
        const double HalfW = 0.5 * WidthCm;
        const double HalfD = 0.5 * DepthCm;

        const double ClampPanU = std::max(-0.35, std::min(0.35, PanNormU));
        const double ClampPanV = std::max(-0.35, std::min(0.35, PanNormV));
        const double MidU = 0.5 * (MinU + MaxU) + ClampPanU * WidthCm;
        const double MidV = 0.5 * (MinV + MaxV) + ClampPanV * DepthCm;
        Out.Target = Frame.Right * MidU + Frame.Front * MidV + Frame.Up * MaxZ;

        const double SafeAspect = std::max(0.5, std::min(3.5, AspectRatio > 0.0 ? AspectRatio : (16.0 / 9.0)));
        const double HalfHFovRad = (Out.FovDeg * 0.5) * (Pi / 180.0);
        const double TanH = std::max(0.15, std::tan(HalfHFovRad));
        const double TanV = std::max(0.15, TanH / SafeAspect);

        const double PitchDeg = (Focus == EConsoleFocus::FullConsole) ? 50.0 : 58.0;
        const double PitchRad = PitchDeg * (Pi / 180.0);
        const double Padding = (Focus == EConsoleFocus::FullConsole) ? 1.15 : 1.32;

        // UE Camera FOV is horizontal; derive distance so both full width (HalfW) and foreshortened depth fit comfortably.
        const double DistForWidth = (HalfW * Padding) / TanH;
        const double DistForDepth = (HalfD * std::sin(PitchRad) * Padding) / TanV + HalfD * std::cos(PitchRad);
        const double Dist = std::max(38.0, std::max(DistForWidth, DistForDepth));

        Out.Location =
            Out.Target + Frame.Front * (Dist * std::cos(PitchRad)) + Frame.Up * (Dist * std::sin(PitchRad));
        Out.bValid = true;
        return Out;
    }
}
