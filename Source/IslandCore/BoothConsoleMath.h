// Pure UE-free 3D DJ console spatial math, asset-blind coordinate frame derivation,
// ray-plane UV intersection, F.Wheel-anchored 2-zone jog hit-testing, and dynamic bbox camera framing.
// Compiles cleanly in both Unreal Engine 5.9 and standalone C++17 unit tests with zero UE dependencies.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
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
        CdjScreen,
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
        BeatFxDepth,
        RmxSceneMode,
        RmxSceneDepth,
        RmxSceneSub,
        RmxIsoMode,
        RmxIsoLow,
        RmxIsoMid,
        RmxIsoHigh,
        RmxXPadVoice,
        RmxXPadPitch,
        RmxReleaseMode,
        RmxReleaseFx, // Hold-and-release RMX-1000 Release FX lever (Deck = -1)
        RmxXPad // Hold-and-drag RMX-1000 X-Pad (Deck = -1)
    };

    inline const char* HardwareUnitShortName(EHardwareUnit Unit)
    {
        switch (Unit)
        {
        case EHardwareUnit::LeftCdj:
            return "P2";
        case EHardwareUnit::CenterMixer:
            return "MIXER";
        case EHardwareUnit::RightCdj:
            return "P3";
        case EHardwareUnit::RmxFx:
            return "RMX";
        case EHardwareUnit::OuterLeftCdj:
            return "P1";
        case EHardwareUnit::OuterRightCdj:
            return "P4";
        default:
            return "UNIT";
        }
    }

    inline bool IsSharedControlAction(EControlZoneAction Action)
    {
        switch (Action)
        {
        case EControlZoneAction::MasterKnob:
        case EControlZoneAction::CueMix:
        case EControlZoneAction::CueGain:
        case EControlZoneAction::SplitCue:
        case EControlZoneAction::Crossfader:
        case EControlZoneAction::CrossCurve:
        case EControlZoneAction::BeatFxToggle:
        case EControlZoneAction::BeatFxType:
        case EControlZoneAction::BeatFxTarget:
        case EControlZoneAction::BeatFxDiv:
        case EControlZoneAction::BeatFxDepth:
        case EControlZoneAction::RmxSceneMode:
        case EControlZoneAction::RmxSceneDepth:
        case EControlZoneAction::RmxSceneSub:
        case EControlZoneAction::RmxIsoMode:
        case EControlZoneAction::RmxIsoLow:
        case EControlZoneAction::RmxIsoMid:
        case EControlZoneAction::RmxIsoHigh:
        case EControlZoneAction::RmxXPadVoice:
        case EControlZoneAction::RmxXPadPitch:
        case EControlZoneAction::RmxReleaseMode:
        case EControlZoneAction::RmxReleaseFx:
        case EControlZoneAction::RmxXPad:
            return true;
        default:
            return false;
        }
    }

    inline const char* ControlActionName(EControlZoneAction Action)
    {
        switch (Action)
        {
        case EControlZoneAction::Play: return "Play";
        case EControlZoneAction::Cue: return "Cue";
        case EControlZoneAction::Sync: return "Sync";
        case EControlZoneAction::KeyLock: return "KeyLock";
        case EControlZoneAction::TempoRange: return "TempoRange";
        case EControlZoneAction::TempoFader: return "TempoFader";
        case EControlZoneAction::BendMinus: return "BendMinus";
        case EControlZoneAction::BendPlus: return "BendPlus";
        case EControlZoneAction::HotCue: return "HotCue";
        case EControlZoneAction::LoopIn: return "LoopIn";
        case EControlZoneAction::LoopOut: return "LoopOut";
        case EControlZoneAction::LoopToggle: return "LoopToggle";
        case EControlZoneAction::LoopHalve: return "LoopHalve";
        case EControlZoneAction::LoopDouble: return "LoopDouble";
        case EControlZoneAction::LoopRoll: return "LoopRoll";
        case EControlZoneAction::BeatjumpMinus: return "BeatjumpMinus";
        case EControlZoneAction::BeatjumpPlus: return "BeatjumpPlus";
        case EControlZoneAction::Slip: return "Slip";
        case EControlZoneAction::Quantize: return "Quantize";
        case EControlZoneAction::InstantDouble: return "InstantDouble";
        case EControlZoneAction::LoadTrack: return "LoadTrack";
        case EControlZoneAction::CdjScreen: return "CdjScreen";
        case EControlZoneAction::JogScratch: return "JogScratch";
        case EControlZoneAction::JogNudge: return "JogNudge";
        case EControlZoneAction::Trim: return "Trim";
        case EControlZoneAction::High: return "High";
        case EControlZoneAction::Mid: return "Mid";
        case EControlZoneAction::Low: return "Low";
        case EControlZoneAction::KillHigh: return "KillHigh";
        case EControlZoneAction::KillMid: return "KillMid";
        case EControlZoneAction::KillLow: return "KillLow";
        case EControlZoneAction::ColorKnob: return "ColorKnob";
        case EControlZoneAction::ColorRes: return "ColorRes";
        case EControlZoneAction::ColorMode: return "ColorMode";
        case EControlZoneAction::ChannelFader: return "ChannelFader";
        case EControlZoneAction::Pfl: return "Pfl";
        case EControlZoneAction::MasterKnob: return "MasterKnob";
        case EControlZoneAction::CueMix: return "CueMix";
        case EControlZoneAction::CueGain: return "CueGain";
        case EControlZoneAction::SplitCue: return "SplitCue";
        case EControlZoneAction::Crossfader: return "Crossfader";
        case EControlZoneAction::CrossCurve: return "CrossCurve";
        case EControlZoneAction::BeatFxToggle: return "BeatFxToggle";
        case EControlZoneAction::BeatFxType: return "BeatFxType";
        case EControlZoneAction::BeatFxTarget: return "BeatFxTarget";
        case EControlZoneAction::BeatFxDiv: return "BeatFxDiv";
        case EControlZoneAction::BeatFxDepth: return "BeatFxDepth";
        case EControlZoneAction::RmxSceneMode: return "RmxSceneMode";
        case EControlZoneAction::RmxSceneDepth: return "RmxSceneDepth";
        case EControlZoneAction::RmxSceneSub: return "RmxSceneSub";
        case EControlZoneAction::RmxIsoMode: return "RmxIsoMode";
        case EControlZoneAction::RmxIsoLow: return "RmxIsoLow";
        case EControlZoneAction::RmxIsoMid: return "RmxIsoMid";
        case EControlZoneAction::RmxIsoHigh: return "RmxIsoHigh";
        case EControlZoneAction::RmxXPadVoice: return "RmxXPadVoice";
        case EControlZoneAction::RmxXPadPitch: return "RmxXPadPitch";
        case EControlZoneAction::RmxReleaseMode: return "RmxReleaseMode";
        case EControlZoneAction::RmxReleaseFx: return "RmxReleaseFx";
        case EControlZoneAction::RmxXPad: return "RmxXPad";
        default: return "None";
        }
    }

    inline EControlZoneAction ParseControlActionName(const std::string& Name)
    {
        for (int32_t I = 1; I <= static_cast<int32_t>(EControlZoneAction::RmxXPad); ++I)
        {
            const auto A = static_cast<EControlZoneAction>(I);
            if (Name == ControlActionName(A))
                return A;
        }
        return EControlZoneAction::None;
    }

    inline const char* ControlKindName(EControlZoneKind Kind)
    {
        switch (Kind)
        {
        case EControlZoneKind::Knob: return "Knob";
        case EControlZoneKind::VFader: return "VFader";
        case EControlZoneKind::HFader: return "HFader";
        case EControlZoneKind::JogScratch: return "JogScratch";
        case EControlZoneKind::JogNudge: return "JogNudge";
        case EControlZoneKind::Button:
        default: return "Button";
        }
    }

    inline EControlZoneKind ParseControlKindName(const std::string& Name)
    {
        if (Name == "Knob") return EControlZoneKind::Knob;
        if (Name == "VFader") return EControlZoneKind::VFader;
        if (Name == "HFader") return EControlZoneKind::HFader;
        if (Name == "JogScratch") return EControlZoneKind::JogScratch;
        if (Name == "JogNudge") return EControlZoneKind::JogNudge;
        return EControlZoneKind::Button;
    }

    inline const char* ControlActionShortcut(EControlZoneAction Action)
    {
        switch (Action)
        {
        case EControlZoneAction::Play: return "P / SPACE";
        case EControlZoneAction::Cue: return "C (hold)";
        case EControlZoneAction::Sync: return "Y";
        case EControlZoneAction::KeyLock: return "M";
        case EControlZoneAction::TempoRange: return "Click";
        case EControlZoneAction::TempoFader: return "Drag / Shift=Fine";
        case EControlZoneAction::BendMinus: return ", (hold)";
        case EControlZoneAction::BendPlus: return ". (hold)";
        case EControlZoneAction::HotCue: return "1-8 / R-Click=Clear";
        case EControlZoneAction::LoopIn: return "I";
        case EControlZoneAction::LoopOut: return "J";
        case EControlZoneAction::LoopToggle: return "L";
        case EControlZoneAction::LoopHalve: return "[";
        case EControlZoneAction::LoopDouble: return "]";
        case EControlZoneAction::LoopRoll: return "R (hold)";
        case EControlZoneAction::BeatjumpMinus: return "LEFT";
        case EControlZoneAction::BeatjumpPlus: return "RIGHT";
        case EControlZoneAction::Slip: return "G";
        case EControlZoneAction::Quantize: return "U";
        case EControlZoneAction::InstantDouble: return "D";
        case EControlZoneAction::LoadTrack: return "Click";
        case EControlZoneAction::CdjScreen: return "Touchscreen Click";
        case EControlZoneAction::JogScratch: return "Drag Platter";
        case EControlZoneAction::JogNudge: return "Drag Rim / Wheel";
        case EControlZoneAction::KillLow: return "Z";
        case EControlZoneAction::KillMid: return "X";
        case EControlZoneAction::KillHigh: return "V";
        case EControlZoneAction::ColorKnob: return "- / = / 0";
        case EControlZoneAction::Pfl: return "H";
        case EControlZoneAction::BeatFxToggle: return "B";
        case EControlZoneAction::RmxSceneMode: return "Click Mode";
        case EControlZoneAction::RmxSceneDepth: return "Scene Knob";
        case EControlZoneAction::RmxSceneSub: return "Sub Param";
        case EControlZoneAction::RmxIsoMode: return "Cut/Add/Trans/Roll";
        case EControlZoneAction::RmxXPadVoice: return "Kick/Snare/Clap/Hat";
        case EControlZoneAction::RmxXPadPitch: return "Pitch Glide";
        case EControlZoneAction::RmxReleaseMode: return "Brake/Echo/Backspin";
        case EControlZoneAction::RmxReleaseFx: return "Hold Lever";
        case EControlZoneAction::RmxXPad: return "Hold & Slide";
        default: return "Drag / DblClick=Reset";
        }
    }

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

    /** Exact inverse of ApplyAxisAdjust: maps adjusted surface (U, V) back to raw top-face (RawU, RawV). */
    inline void UnapplyAxisAdjust(const FAxisAdjust& Adjust, double U, double V, double& OutRawU, double& OutRawV)
    {
        if (Adjust.bFlipV)
            V = 1.0 - V;
        if (Adjust.bFlipU)
            U = 1.0 - U;
        if (Adjust.bSwapUV)
            std::swap(U, V);
        const double MU = std::max(0.0, std::min(0.45, Adjust.MarginU));
        const double MV = std::max(0.0, std::min(0.45, Adjust.MarginV));
        OutRawU = MU + U * (1.0 - 2.0 * MU);
        OutRawV = MV + V * (1.0 - 2.0 * MV);
    }

    /** Map adjusted surface coordinates (U, V) to a 3D world point on the unit's top face (including PlaneOffsetCm). */
    inline FVec3 SurfaceUvToWorld(const FUnitSurface& Unit, double U, double V)
    {
        double RawU = 0.0, RawV = 0.0;
        UnapplyAxisAdjust(Unit.Adjust, U, V, RawU, RawV);
        const FVec3 PlaneOrigin = Unit.Origin + Unit.Normal * Unit.Adjust.PlaneOffsetCm;
        return PlaneOrigin + Unit.AxisU * (RawU * Unit.SizeU) + Unit.AxisV * (RawV * Unit.SizeV);
    }

    /** Compute the 4 world-space corners (TL, TR, BR, BL) of a control zone for diegetic highlight / debug projection. */
    inline void ZoneToWorldCorners(const FUnitSurface& Unit, const FControlZone& Zone, FVec3 OutCorners[4])
    {
        OutCorners[0] = SurfaceUvToWorld(Unit, Zone.U0, Zone.V0);
        OutCorners[1] = SurfaceUvToWorld(Unit, Zone.U1, Zone.V0);
        OutCorners[2] = SurfaceUvToWorld(Unit, Zone.U1, Zone.V1);
        OutCorners[3] = SurfaceUvToWorld(Unit, Zone.U0, Zone.V1);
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

            // Interactive 1280x720 CDJ-3000 touchscreen (maps LocalU/LocalV 1:1 to GetCdjScreenRects())
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::CdjScreen, D, 0, 18, 0.04, 0.02, 0.96, 0.23});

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
            // Pioneer RMX-1000 layout (ALL Deck = -1):
            // Left: 3-Band Isolator FX (Mode + Low/Mid/High knobs)
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::RmxIsoMode, -1, 0, 12, 0.04, 0.08, 0.30, 0.24});
            Surface.Zones.push_back({EControlZoneKind::Knob, EControlZoneAction::RmxIsoLow, -1, 0, 12, 0.04, 0.28, 0.13, 0.56});
            Surface.Zones.push_back({EControlZoneKind::Knob, EControlZoneAction::RmxIsoMid, -1, 0, 12, 0.14, 0.28, 0.22, 0.56});
            Surface.Zones.push_back({EControlZoneKind::Knob, EControlZoneAction::RmxIsoHigh, -1, 0, 12, 0.23, 0.28, 0.31, 0.56});
            // Center: Scene FX (Mode + Large Central Rotary Knob + Sub-Param)
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::RmxSceneMode, -1, 0, 12, 0.34, 0.08, 0.66, 0.24});
            Surface.Zones.push_back({EControlZoneKind::Knob, EControlZoneAction::RmxSceneDepth, -1, 0, 14, 0.38, 0.28, 0.62, 0.60});
            Surface.Zones.push_back({EControlZoneKind::Knob, EControlZoneAction::RmxSceneSub, -1, 0, 12, 0.64, 0.30, 0.74, 0.56});
            // Right: Release FX Mode selector + Hold/Flick Release FX Lever
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::RmxReleaseMode, -1, 0, 12, 0.70, 0.08, 0.96, 0.24});
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::RmxReleaseFx, -1, 0, 15, 0.76, 0.28, 0.96, 0.60});
            // Bottom: X-Pad Voice + Pitch Glide Knob + Beat-Synced Touch/Drag X-Pad Bar
            Surface.Zones.push_back({EControlZoneKind::Button, EControlZoneAction::RmxXPadVoice, -1, 0, 12, 0.04, 0.64, 0.22, 0.92});
            Surface.Zones.push_back({EControlZoneKind::Knob, EControlZoneAction::RmxXPadPitch, -1, 0, 12, 0.24, 0.64, 0.36, 0.92});
            Surface.Zones.push_back({EControlZoneKind::HFader, EControlZoneAction::RmxXPad, -1, 0, 15, 0.38, 0.66, 0.96, 0.92});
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

    /** Runtime-overridable console layout table (CDJ-3000 / DJM-900NXS2 / RMX-1000) with ConsoleLayout.json support. */
    struct FConsoleUnitLayout
    {
        FAxisAdjust Adjust;
        double JogInnerRatio = 0.72;
        std::vector<FControlZone> Zones;
    };

    struct FConsoleLayoutConfig
    {
        FConsoleUnitLayout Units[static_cast<int32_t>(EHardwareUnit::Count)];

        static FConsoleLayoutConfig MakeDefault()
        {
            FConsoleLayoutConfig Cfg;
            for (int32_t I = 0; I < static_cast<int32_t>(EHardwareUnit::Count); ++I)
            {
                FUnitSurface Tmp;
                Tmp.Unit = static_cast<EHardwareUnit>(I);
                PopulateDefaultZones(Tmp);
                Cfg.Units[I].Adjust = {};
                Cfg.Units[I].JogInnerRatio = 0.72;
                Cfg.Units[I].Zones = std::move(Tmp.Zones);
            }
            return Cfg;
        }

        void ApplyToSurface(FUnitSurface& Surface) const
        {
            const int32_t Idx = static_cast<int32_t>(Surface.Unit);
            if (Idx < 0 || Idx >= static_cast<int32_t>(EHardwareUnit::Count))
                return;
            Surface.Zones = Units[Idx].Zones;
            Surface.Jog.InnerPlatterRatio = std::max(0.1, std::min(0.95, Units[Idx].JogInnerRatio));
        }

        std::string ToJson() const
        {
            std::string Out = "{\n  \"units\": {\n";
            char Buf[512];
            const int32_t Count = static_cast<int32_t>(EHardwareUnit::Count);
            for (int32_t I = 0; I < Count; ++I)
            {
                const auto UnitId = static_cast<EHardwareUnit>(I);
                const FConsoleUnitLayout& U = Units[I];
                std::snprintf(
                    Buf, sizeof(Buf),
                    "    \"%s\": {\n"
                    "      \"axis\": { \"swap_uv\": %s, \"flip_u\": %s, \"flip_v\": %s, \"plane_offset_cm\": %.4f, \"margin_u\": %.4f, \"margin_v\": %.4f },\n"
                    "      \"jog_inner_ratio\": %.4f,\n"
                    "      \"replace_zones\": true,\n"
                    "      \"zones\": [\n",
                    HardwareUnitShortName(UnitId), U.Adjust.bSwapUV ? "true" : "false",
                    U.Adjust.bFlipU ? "true" : "false", U.Adjust.bFlipV ? "true" : "false",
                    U.Adjust.PlaneOffsetCm, U.Adjust.MarginU, U.Adjust.MarginV, U.JogInnerRatio);
                Out += Buf;
                for (size_t Z = 0; Z < U.Zones.size(); ++Z)
                {
                    const FControlZone& C = U.Zones[Z];
                    std::snprintf(
                        Buf, sizeof(Buf),
                        "        { \"action\": \"%s\", \"kind\": \"%s\", \"deck\": %d, \"arg\": %d, \"priority\": %d, \"u0\": %.4f, \"v0\": %.4f, \"u1\": %.4f, \"v1\": %.4f }%s\n",
                        ControlActionName(C.Action), ControlKindName(C.Kind), C.Deck, C.Arg, C.Priority, C.U0, C.V0,
                        C.U1, C.V1, (Z + 1 < U.Zones.size()) ? "," : "");
                    Out += Buf;
                }
                Out += (I + 1 < Count) ? "      ]\n    },\n" : "      ]\n    }\n";
            }
            Out += "  }\n}\n";
            return Out;
        }

        /** Apply a full or partial ConsoleLayout.json override atomically.
            Malformed JSON returns false and leaves *this completely unchanged. */
        bool ApplyJsonOverride(const std::string& Json)
        {
            // Minimal, dependency-free balanced-delimiter JSON validator + extractor
            auto SkipWs = [&](size_t& P) {
                while (P < Json.size() && (Json[P] == ' ' || Json[P] == '\t' || Json[P] == '\n' || Json[P] == '\r'))
                    ++P;
            };
            auto SkipString = [&](size_t& P) -> bool {
                if (P >= Json.size() || Json[P] != '"')
                    return false;
                ++P;
                while (P < Json.size())
                {
                    if (Json[P] == '\\')
                    {
                        P += 2;
                        continue;
                    }
                    if (Json[P] == '"')
                    {
                        ++P;
                        return true;
                    }
                    ++P;
                }
                return false;
            };
            auto MatchBlock = [&](size_t Start, char OpenCh, char CloseCh, size_t& OutEnd) -> bool {
                if (Start >= Json.size() || Json[Start] != OpenCh)
                    return false;
                int32_t Depth = 0;
                size_t P = Start;
                while (P < Json.size())
                {
                    if (Json[P] == '"')
                    {
                        if (!SkipString(P))
                            return false;
                        continue;
                    }
                    if (Json[P] == OpenCh)
                        ++Depth;
                    else if (Json[P] == CloseCh)
                    {
                        --Depth;
                        if (Depth == 0)
                        {
                            OutEnd = P;
                            return true;
                        }
                    }
                    ++P;
                }
                return false;
            };

            size_t RootStart = 0;
            SkipWs(RootStart);
            size_t RootEnd = 0;
            if (!MatchBlock(RootStart, '{', '}', RootEnd))
                return false;
            size_t AfterRoot = RootEnd + 1;
            SkipWs(AfterRoot);
            if (AfterRoot != Json.size())
                return false;

            auto FindKeyInObject = [&](size_t ObjStart, size_t ObjEnd, const char* Key, size_t& ValStart) -> bool {
                size_t P = ObjStart + 1;
                while (P < ObjEnd)
                {
                    SkipWs(P);
                    if (P >= ObjEnd || Json[P] == '}')
                        return false;
                    if (Json[P] == ',')
                    {
                        ++P;
                        continue;
                    }
                    if (Json[P] != '"')
                        return false;
                    const size_t KStart = P + 1;
                    if (!SkipString(P))
                        return false;
                    const std::string FoundKey = Json.substr(KStart, (P - 1) - KStart);
                    SkipWs(P);
                    if (P >= ObjEnd || Json[P] != ':')
                        return false;
                    ++P;
                    SkipWs(P);
                    if (P >= ObjEnd)
                        return false;
                    const size_t VStart = P;
                    size_t VEnd = P;
                    if (Json[P] == '{')
                    {
                        if (!MatchBlock(P, '{', '}', VEnd))
                            return false;
                        P = VEnd + 1;
                    }
                    else if (Json[P] == '[')
                    {
                        if (!MatchBlock(P, '[', ']', VEnd))
                            return false;
                        P = VEnd + 1;
                    }
                    else if (Json[P] == '"')
                    {
                        if (!SkipString(P))
                            return false;
                    }
                    else
                    {
                        while (P < ObjEnd && Json[P] != ',' && Json[P] != '}' && Json[P] != ']')
                            ++P;
                    }
                    if (FoundKey == Key)
                    {
                        ValStart = VStart;
                        return true;
                    }
                }
                return false;
            };

            auto ReadScalar = [&](size_t ValStart, size_t Limit, std::string& Out) -> bool {
                if (ValStart >= Limit)
                    return false;
                if (Json[ValStart] == '"')
                {
                    size_t P = ValStart;
                    if (!SkipString(P) || P > Limit + 1)
                        return false;
                    Out = Json.substr(ValStart + 1, (P - 1) - (ValStart + 1));
                    return true;
                }
                size_t End = ValStart;
                while (End < Limit && Json[End] != ',' && Json[End] != '}' && Json[End] != ']' && Json[End] != '\n' &&
                       Json[End] != '\r')
                    ++End;
                Out = Json.substr(ValStart, End - ValStart);
                while (!Out.empty() && (Out.back() == ' ' || Out.back() == '\t'))
                    Out.pop_back();
                return !Out.empty();
            };

            auto ParseBool = [](const std::string& S, bool& Out) -> bool {
                if (S == "true" || S == "1") { Out = true; return true; }
                if (S == "false" || S == "0") { Out = false; return true; }
                return false;
            };
            auto ParseDouble = [](const std::string& S, double& Out) -> bool {
                char* EndPtr = nullptr;
                const double Val = std::strtod(S.c_str(), &EndPtr);
                if (!EndPtr || *EndPtr != '\0' || !std::isfinite(Val))
                    return false;
                Out = Val;
                return true;
            };
            auto ParseInt = [](const std::string& S, int32_t& Out) -> bool {
                char* EndPtr = nullptr;
                const long Val = std::strtol(S.c_str(), &EndPtr, 10);
                if (!EndPtr || *EndPtr != '\0')
                    return false;
                Out = static_cast<int32_t>(Val);
                return true;
            };

            size_t UnitsVal = 0;
            if (!FindKeyInObject(RootStart, RootEnd, "units", UnitsVal))
                return false;
            size_t UnitsEnd = 0;
            if (!MatchBlock(UnitsVal, '{', '}', UnitsEnd))
                return false;

            FConsoleLayoutConfig Next = *this;
            const int32_t UnitCount = static_cast<int32_t>(EHardwareUnit::Count);
            for (int32_t I = 0; I < UnitCount; ++I)
            {
                const auto UnitId = static_cast<EHardwareUnit>(I);
                size_t UnitObj = 0;
                if (!FindKeyInObject(UnitsVal, UnitsEnd, HardwareUnitShortName(UnitId), UnitObj))
                    continue;
                size_t UnitEnd = 0;
                if (!MatchBlock(UnitObj, '{', '}', UnitEnd))
                    return false;

                FConsoleUnitLayout& Dest = Next.Units[I];
                size_t AxisObj = 0;
                if (FindKeyInObject(UnitObj, UnitEnd, "axis", AxisObj))
                {
                    size_t AxisEnd = 0;
                    if (!MatchBlock(AxisObj, '{', '}', AxisEnd))
                        return false;
                    size_t VPos = 0;
                    std::string S;
                    if (FindKeyInObject(AxisObj, AxisEnd, "swap_uv", VPos) && ReadScalar(VPos, AxisEnd, S))
                        if (!ParseBool(S, Dest.Adjust.bSwapUV)) return false;
                    if (FindKeyInObject(AxisObj, AxisEnd, "flip_u", VPos) && ReadScalar(VPos, AxisEnd, S))
                        if (!ParseBool(S, Dest.Adjust.bFlipU)) return false;
                    if (FindKeyInObject(AxisObj, AxisEnd, "flip_v", VPos) && ReadScalar(VPos, AxisEnd, S))
                        if (!ParseBool(S, Dest.Adjust.bFlipV)) return false;
                    if (FindKeyInObject(AxisObj, AxisEnd, "plane_offset_cm", VPos) && ReadScalar(VPos, AxisEnd, S))
                        if (!ParseDouble(S, Dest.Adjust.PlaneOffsetCm)) return false;
                    if (FindKeyInObject(AxisObj, AxisEnd, "margin_u", VPos) && ReadScalar(VPos, AxisEnd, S))
                    {
                        if (!ParseDouble(S, Dest.Adjust.MarginU)) return false;
                        Dest.Adjust.MarginU = std::max(0.0, std::min(0.45, Dest.Adjust.MarginU));
                    }
                    if (FindKeyInObject(AxisObj, AxisEnd, "margin_v", VPos) && ReadScalar(VPos, AxisEnd, S))
                    {
                        if (!ParseDouble(S, Dest.Adjust.MarginV)) return false;
                        Dest.Adjust.MarginV = std::max(0.0, std::min(0.45, Dest.Adjust.MarginV));
                    }
                }

                size_t JogPos = 0;
                if (FindKeyInObject(UnitObj, UnitEnd, "jog_inner_ratio", JogPos))
                {
                    std::string S;
                    double R = 0.72;
                    if (!ReadScalar(JogPos, UnitEnd, S) || !ParseDouble(S, R))
                        return false;
                    Dest.JogInnerRatio = std::max(0.1, std::min(0.95, R));
                }

                bool bReplaceZones = false;
                size_t RepPos = 0;
                if (FindKeyInObject(UnitObj, UnitEnd, "replace_zones", RepPos))
                {
                    std::string S;
                    if (!ReadScalar(RepPos, UnitEnd, S) || !ParseBool(S, bReplaceZones))
                        return false;
                }

                size_t ZonesArr = 0;
                if (FindKeyInObject(UnitObj, UnitEnd, "zones", ZonesArr))
                {
                    size_t ZonesEnd = 0;
                    if (!MatchBlock(ZonesArr, '[', ']', ZonesEnd))
                        return false;
                    if (bReplaceZones)
                        Dest.Zones.clear();
                    size_t P = ZonesArr + 1;
                    while (P < ZonesEnd)
                    {
                        SkipWs(P);
                        if (P >= ZonesEnd || Json[P] == ']')
                            break;
                        if (Json[P] == ',')
                        {
                            ++P;
                            continue;
                        }
                        size_t ZEnd = 0;
                        if (!MatchBlock(P, '{', '}', ZEnd))
                            return false;

                        FControlZone Z;
                        size_t VP = 0;
                        std::string S;
                        if (!FindKeyInObject(P, ZEnd, "action", VP) || !ReadScalar(VP, ZEnd, S))
                            return false;
                        Z.Action = ParseControlActionName(S);
                        if (Z.Action == EControlZoneAction::None)
                            return false;
                        if (FindKeyInObject(P, ZEnd, "kind", VP) && ReadScalar(VP, ZEnd, S))
                            Z.Kind = ParseControlKindName(S);
                        if (FindKeyInObject(P, ZEnd, "deck", VP) && ReadScalar(VP, ZEnd, S))
                            if (!ParseInt(S, Z.Deck)) return false;
                        if (FindKeyInObject(P, ZEnd, "arg", VP) && ReadScalar(VP, ZEnd, S))
                            if (!ParseInt(S, Z.Arg)) return false;
                        if (FindKeyInObject(P, ZEnd, "priority", VP) && ReadScalar(VP, ZEnd, S))
                            if (!ParseInt(S, Z.Priority)) return false;
                        if (FindKeyInObject(P, ZEnd, "u0", VP) && ReadScalar(VP, ZEnd, S))
                            if (!ParseDouble(S, Z.U0)) return false;
                        if (FindKeyInObject(P, ZEnd, "v0", VP) && ReadScalar(VP, ZEnd, S))
                            if (!ParseDouble(S, Z.V0)) return false;
                        if (FindKeyInObject(P, ZEnd, "u1", VP) && ReadScalar(VP, ZEnd, S))
                            if (!ParseDouble(S, Z.U1)) return false;
                        if (FindKeyInObject(P, ZEnd, "v1", VP) && ReadScalar(VP, ZEnd, S))
                            if (!ParseDouble(S, Z.V1)) return false;

                        // Enforce Deck = -1 invariant on all shared center/cue/crossfader/RMX controls
                        if (IsSharedControlAction(Z.Action))
                            Z.Deck = -1;
                        Z.U0 = std::max(0.0, std::min(1.0, Z.U0));
                        Z.V0 = std::max(0.0, std::min(1.0, Z.V0));
                        Z.U1 = std::max(Z.U0, std::min(1.0, Z.U1));
                        Z.V1 = std::max(Z.V0, std::min(1.0, Z.V1));

                        if (bReplaceZones)
                        {
                            Dest.Zones.push_back(Z);
                        }
                        else
                        {
                            bool bUpdated = false;
                            for (FControlZone& Existing : Dest.Zones)
                            {
                                if (Existing.Action == Z.Action && Existing.Deck == Z.Deck && Existing.Arg == Z.Arg)
                                {
                                    Existing = Z;
                                    bUpdated = true;
                                    break;
                                }
                            }
                            if (!bUpdated)
                                Dest.Zones.push_back(Z);
                        }
                        P = ZEnd + 1;
                    }
                }
            }

            *this = std::move(Next);
            return true;
        }
    };

    /** Pure hold-release state machine shared by 2D/3D console interactions and offline unit tests. */
    struct FConsoleHoldState
    {
        bool bHoldCue = false;
        int32_t HoldCueDeck = 0;
        bool bHoldRoll = false;
        int32_t HoldRollDeck = 0;
        float HoldRollBeats = 0.5f;
        bool bHoldBend = false;
        int32_t HoldBendDeck = 0;
        bool bHoldJogTop = false;
        int32_t HoldJogDeck = 0;
        bool bHoldRmxReleaseFx = false;
        int32_t SavedFxType = 0;
        bool bSavedFxWasOn = false;
        bool bHoldRmxXPad = false;
        bool bDragging = false;

        bool HasAnyHold() const
        {
            return bHoldCue || bHoldRoll || bHoldBend || bHoldJogTop || bHoldRmxReleaseFx || bHoldRmxXPad || bDragging;
        }

        template <typename OnCueFn, typename OnRollFn, typename OnBendFn, typename OnJogFn, typename OnRmxRelFn,
                  typename OnRmxPadFn>
        void ReleaseAll(OnCueFn&& OnCueRelease, OnRollFn&& OnRollRelease, OnBendFn&& OnBendRelease,
                        OnJogFn&& OnJogRelease, OnRmxRelFn&& OnRmxReleaseFxEnd, OnRmxPadFn&& OnRmxXPadEnd)
        {
            if (bHoldCue)
            {
                bHoldCue = false;
                OnCueRelease(HoldCueDeck);
            }
            if (bHoldRoll)
            {
                bHoldRoll = false;
                OnRollRelease(HoldRollDeck, HoldRollBeats);
            }
            if (bHoldBend)
            {
                bHoldBend = false;
                OnBendRelease(HoldBendDeck);
            }
            if (bHoldJogTop)
            {
                bHoldJogTop = false;
                OnJogRelease(HoldJogDeck);
            }
            if (bHoldRmxReleaseFx)
            {
                bHoldRmxReleaseFx = false;
                OnRmxReleaseFxEnd(SavedFxType, bSavedFxWasOn);
            }
            if (bHoldRmxXPad)
            {
                bHoldRmxXPad = false;
                OnRmxXPadEnd(bSavedFxWasOn);
            }
            bDragging = false;
        }
    };

    // ---- Single Source of Truth for 1280x720 CDJ Interactive Touchscreen (shared by Draw() and 3D hit-tester)
    enum class ECdjScreenTab : int32_t
    {
        Perform = 0,
        Prefs = 1,
        Browse = 2,
        Count = 3
    };

    enum class ECdjScreenButton : int32_t
    {
        None = 0,
        TabPerform,
        TabPrefs,
        TabBrowse,
        // PERFORM tab quick-status toggles
        PerfKeyLock,
        PerfSlip,
        PerfQuantize,
        PerfPfl,
        PerfColorFx,
        PerfBeatFx,
        // PREFS / UTILITY tab controls
        PrefCueRouting,
        PrefSplitCue,
        PrefCueMixDown,
        PrefCueMixUp,
        PrefKeyLock,
        PrefFilterMode,
        PrefQuantize,
        PrefFilterRes,
        PrefTempoRange,
        PrefCrossCurve,
        PrefOpenBrowse,
        // BROWSE tab button
        BrowseOpenLibrary
    };

    struct FCdjScreenRect
    {
        ECdjScreenTab Tab = ECdjScreenTab::Perform;
        bool bAlwaysVisible = false;
        ECdjScreenButton Id = ECdjScreenButton::None;
        const char* Label = "";
        double X0 = 0.0;
        double Y0 = 0.0;
        double X1 = 0.0;
        double Y1 = 0.0;

        bool VisibleOn(ECdjScreenTab ActiveTab) const { return bAlwaysVisible || Tab == ActiveTab; }
        bool Contains(double U, double V) const { return U >= X0 && U <= X1 && V >= Y0 && V <= Y1; }
    };

    inline const std::vector<FCdjScreenRect>& GetCdjScreenRects()
    {
        static const std::vector<FCdjScreenRect> Rects = {
            // Persistent Top Tab Bar (right half of top 74px bar at 1280x720)
            {ECdjScreenTab::Perform, true, ECdjScreenButton::TabPerform, "PERFORM", 0.594, 0.011, 0.720, 0.092},
            {ECdjScreenTab::Prefs, true, ECdjScreenButton::TabPrefs, "PREFS", 0.730, 0.011, 0.856, 0.092},
            {ECdjScreenTab::Browse, true, ECdjScreenButton::TabBrowse, "BROWSE", 0.866, 0.011, 0.990, 0.092},

            // PERFORM tab touch strip (y = 432..484 px, clean gutter between waveform and player/BPM row)
            {ECdjScreenTab::Perform, false, ECdjScreenButton::PerfKeyLock, "KEY LOCK", 0.016, 0.600, 0.168, 0.672},
            {ECdjScreenTab::Perform, false, ECdjScreenButton::PerfSlip, "SLIP", 0.182, 0.600, 0.334, 0.672},
            {ECdjScreenTab::Perform, false, ECdjScreenButton::PerfQuantize, "QUANTIZE", 0.348, 0.600, 0.500, 0.672},
            {ECdjScreenTab::Perform, false, ECdjScreenButton::PerfPfl, "CUE PFL", 0.514, 0.600, 0.666, 0.672},
            {ECdjScreenTab::Perform, false, ECdjScreenButton::PerfColorFx, "COLOR FX", 0.680, 0.600, 0.832, 0.672},
            {ECdjScreenTab::Perform, false, ECdjScreenButton::PerfBeatFx, "BEAT FX", 0.846, 0.600, 0.984, 0.672},

            // PREFS / UTILITY tab 2-col x 5-row grid (y = 112..612 px)
            {ECdjScreenTab::Prefs, false, ECdjScreenButton::PrefCueRouting, "AUDIO MODE", 0.040, 0.155, 0.480, 0.270},
            {ECdjScreenTab::Prefs, false, ECdjScreenButton::PrefSplitCue, "SPLIT CUE", 0.520, 0.155, 0.960, 0.270},
            {ECdjScreenTab::Prefs, false, ECdjScreenButton::PrefCueMixDown, "CUE MIX -", 0.040, 0.300, 0.250, 0.415},
            {ECdjScreenTab::Prefs, false, ECdjScreenButton::PrefCueMixUp, "CUE MIX +", 0.270, 0.300, 0.480, 0.415},
            {ECdjScreenTab::Prefs, false, ECdjScreenButton::PrefKeyLock, "KEY LOCK", 0.520, 0.300, 0.960, 0.415},
            {ECdjScreenTab::Prefs, false, ECdjScreenButton::PrefFilterMode, "COLOR FX", 0.040, 0.445, 0.480, 0.560},
            {ECdjScreenTab::Prefs, false, ECdjScreenButton::PrefQuantize, "QUANTIZE", 0.520, 0.445, 0.960, 0.560},
            {ECdjScreenTab::Prefs, false, ECdjScreenButton::PrefFilterRes, "RESONANCE", 0.040, 0.590, 0.480, 0.705},
            {ECdjScreenTab::Prefs, false, ECdjScreenButton::PrefTempoRange, "TEMPO RNG", 0.520, 0.590, 0.960, 0.705},
            {ECdjScreenTab::Prefs, false, ECdjScreenButton::PrefCrossCurve, "XFDR CURVE", 0.040, 0.735, 0.480, 0.850},
            {ECdjScreenTab::Prefs, false, ECdjScreenButton::PrefOpenBrowse, "LOAD TRACK", 0.520, 0.735, 0.960, 0.850},

            // BROWSE tab button
            {ECdjScreenTab::Browse, false, ECdjScreenButton::BrowseOpenLibrary, "OPEN MUSIC LIBRARY", 0.220, 0.380, 0.780, 0.580},
        };
        return Rects;
    }

    inline bool HitTestCdjScreen(ECdjScreenTab ActiveTab, double ScreenU, double ScreenV, FCdjScreenRect& OutRect)
    {
        for (const FCdjScreenRect& R : GetCdjScreenRects())
        {
            if (R.VisibleOn(ActiveTab) && R.Contains(ScreenU, ScreenV))
            {
                OutRect = R;
                return true;
            }
        }
        return false;
    }
}
