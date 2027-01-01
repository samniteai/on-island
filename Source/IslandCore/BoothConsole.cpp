#include "BoothConsole.h"
#include "BoothDeck.h"
#include "BoothDspCore.h"
#include "BoothFxRack.h"
#include "BoothMenu.h"
#include "BoothMix.h"
#include "BoothScreens.h"
#include "BoothSettings.h"
#include "BoothShots.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/Canvas.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"

static TAutoConsoleVariable<int32> CVarConsoleMode(
    TEXT("Booth.ConsoleMode"), 0,
    TEXT("0: Auto (direct 3D raycast when BostromPlayer+BostromMixer bounds are valid, else 2D panel). 1: Force 3D. 2: Force 2D panel."));

static TAutoConsoleVariable<int32> CVarConsoleZones(
    TEXT("Booth.ConsoleZones"), 0,
    TEXT("1: Draw 3D console calibration overlay (projected zone quads, unit names, U/V axis arrows, hovered UV readout)."));

namespace
{
    static FLinearColor CHex(uint32 C, float A = 1.f)
    {
        auto Ch = [](uint32 V) {
            return FMath::Pow((V & 255) / 255.f, 2.2f);
        };
        return FLinearColor(Ch(C >> 16), Ch(C >> 8), Ch(C), A);
    }

    enum EConsoleAct : int32
    {
        Act_Play = 1,
        Act_Cue,
        Act_Sync,
        Act_KeyLock,
        Act_TempoRange,
        Act_BendMinus,
        Act_BendPlus,
        Act_HotCue,
        Act_LoopIn,
        Act_LoopOut,
        Act_LoopToggle,
        Act_LoopHalve,
        Act_LoopDouble,
        Act_LoopRoll,
        Act_BeatjumpMinus,
        Act_BeatjumpPlus,
        Act_BeatjumpStep,
        Act_Slip,
        Act_Quantize,
        Act_Pfl,
        Act_LoadTrack,
        Act_InstantDouble,
        Act_KillLow,
        Act_KillMid,
        Act_KillHigh,
        Act_ColorMode,
        Act_SplitCue,
        Act_CrossCurve,
        Act_BeatFxToggle,
        Act_BeatFxType,
        Act_BeatFxTarget,
        Act_BeatFxDiv,
        Act_RmxSceneMode,
        Act_RmxIsoMode,
        Act_RmxXPadVoice,
        Act_RmxReleaseMode,
        Act_RmxReleaseFx,
        Act_CdjScreenTouch,
        Act_ToggleHelp,
        // Continuous controls
        Act_TempoFader = 100,
        Act_Trim,
        Act_High,
        Act_Mid,
        Act_Low,
        Act_ColorKnob,
        Act_ColorRes,
        Act_ChannelFader,
        Act_Crossfader,
        Act_MasterKnob,
        Act_CueMix,
        Act_CueGain,
        Act_BeatFxDepth,
        Act_RmxSceneDepth,
        Act_RmxSceneSub,
        Act_RmxIsoLow,
        Act_RmxIsoMid,
        Act_RmxIsoHigh,
        Act_RmxXPadPitch,
        Act_RmxXPad,
        Act_JogPlatter,
    };

    static float InvKnob(float Gain)
    {
        if (Gain <= 1.f)
            return 0.5f * FMath::Sqrt(FMath::Clamp(Gain, 0.f, 1.f));
        return FMath::Clamp(0.5f + (Gain - 1.f) * 0.5f, 0.5f, 1.f);
    }

    static float InvColor(float Color)
    {
        return FMath::Clamp(Color * 0.5f + 0.5f, 0.f, 1.f);
    }

    static FString GainToDb(float Gain)
    {
        if (Gain <= 0.001f)
            return TEXT("-∞ dB");
        const float Db = 20.f * FMath::LogX(10.f, Gain);
        return FString::Printf(TEXT("%+.1f dB"), Db);
    }

    static void DrawKnobVisual(ABoothHud* Hud, FVector2D Center, float Radius, float Norm, const FString& Label,
                               FLinearColor Accent, bool bHover, bool bActive, float U, float Alpha)
    {
        Hud->Box(Center.X - Radius, Center.Y - Radius, Radius * 2.f, Radius * 2.f,
                 CHex(bActive ? 0x324066 : (bHover ? 0x262E44 : 0x171B26), 0.96f * Alpha), Radius);
        const float Inner = Radius * 0.78f;
        Hud->Box(Center.X - Inner, Center.Y - Inner, Inner * 2.f, Inner * 2.f, CHex(0x0D1018, 0.98f * Alpha), Inner);
        const float AngleDeg = FMath::Lerp(-135.f, 135.f, FMath::Clamp(Norm, 0.f, 1.f));
        const float Rad = FMath::DegreesToRadians(AngleDeg);
        const FVector2D Tip = Center + FVector2D(FMath::Sin(Rad), -FMath::Cos(Rad)) * (Radius * 0.84f);
        if (UCanvas* C = Hud->Paper())
        {
            FCanvasLineItem Line(Center, Tip);
            Line.SetColor(Accent * FLinearColor(1, 1, 1, Alpha));
            Line.LineThickness = FMath::Max(2.f, 2.5f * U);
            C->DrawItem(Line);
        }
        if (!Label.IsEmpty())
            Hud->Say(Label, Center.X, Center.Y + Radius + 9 * U, 10.f * U, CHex(0xA4AEC6, Alpha), false, 0.5f);
    }

    static void DrawMeterBar(ABoothHud* Hud, float X, float Y, float W, float H, float Level, float Alpha)
    {
        Hud->Box(X, Y, W, H, CHex(0x0B0E14, 0.95f * Alpha), 2.f);
        const float Clamped = FMath::Clamp(Level, 0.f, 1.f);
        const float FillH = H * Clamped;
        if (FillH > 1.f)
        {
            const FLinearColor Col = Clamped > 0.85f ? CHex(0xFF3344, Alpha)
                                     : Clamped > 0.62f ? CHex(0xFFB82E, Alpha)
                                                       : CHex(0x2EE676, Alpha);
            Hud->Box(X + 1.f, Y + H - FillH, FMath::Max(1.f, W - 2.f), FillH, Col, 1.5f);
        }
    }
}

FString FBoothConsole::FormatReadout(const ABoothDeck* Deck, const FControlHit& C) const
{
    if (!Deck || !Deck->Audio)
        return FString();
    const FBoothVoice& V = Deck->Audio->Deck[C.Deck & 1];
    switch (C.Action)
    {
    case Act_TempoFader:
    {
        const float Pct = (V.Tempo.load() - 1.f) * 100.f;
        const float Bpm = Deck->On[C.Deck] ? Deck->On[C.Deck]->Bpm * V.Tempo.load() : 0.f;
        return Bpm > 0.f ? FString::Printf(TEXT("DECK %d TEMPO: %+.2f%% (%.1f BPM)"), C.Deck + 1, Pct, Bpm)
                         : FString::Printf(TEXT("DECK %d TEMPO: %+.2f%%"), C.Deck + 1, Pct);
    }
    case Act_Trim:
        return FString::Printf(TEXT("CH %d TRIM: %s"), C.Deck + 1, *GainToDb(V.Trim.load()));
    case Act_High:
        return FString::Printf(TEXT("CH %d HIGH: %s"), C.Deck + 1,
                               V.bKillHigh.load() ? TEXT("KILL (-∞ dB)") : *GainToDb(V.High.load()));
    case Act_Mid:
        return FString::Printf(TEXT("CH %d MID: %s"), C.Deck + 1,
                               V.bKillMid.load() ? TEXT("KILL (-∞ dB)") : *GainToDb(V.Mid.load()));
    case Act_Low:
        return FString::Printf(TEXT("CH %d LOW: %s"), C.Deck + 1,
                               V.bKillLow.load() ? TEXT("KILL (-∞ dB)") : *GainToDb(V.Low.load()));
    case Act_ColorKnob:
    {
        const float Col = V.Color.load();
        const int32 Mode = V.ColorFxMode.load();
        if (Mode == 0)
        {
            if (FMath::Abs(Col) < 0.005f)
                return FString::Printf(TEXT("CH %d FILTER: BYPASS"), C.Deck + 1);
            if (Col < 0.f)
                return FString::Printf(TEXT("CH %d LPF: %.0f Hz"), C.Deck + 1, FBoothSweep::LowHz(Col));
            return FString::Printf(TEXT("CH %d HPF: %.0f Hz"), C.Deck + 1, FBoothSweep::HighHz(Col));
        }
        return FString::Printf(TEXT("CH %d %s: %+.0f%%"), C.Deck + 1,
                               UTF8_TO_TCHAR(BoothFxRack::ColorFxName(Mode)), Col * 100.f);
    }
    case Act_ColorRes:
        return FString::Printf(TEXT("CH %d RESONANCE: %d%%"), C.Deck + 1,
                               FMath::RoundToInt(V.ColorRes.load() * 100.f));
    case Act_ChannelFader:
        return FString::Printf(TEXT("CH %d FADER: %d%%"), C.Deck + 1, FMath::RoundToInt(V.Fader.load() * 100.f));
    case Act_Crossfader:
    {
        const float X = Deck->GetCrossAt();
        if (FMath::Abs(X - 0.5f) < 0.02f)
            return FString::Printf(TEXT("CROSSFADER: CENTER (%s)"),
                                   UTF8_TO_TCHAR(BoothDsp::CrossfaderCurveLabel(Deck->CrossfaderCurve)));
        return FString::Printf(TEXT("CROSSFADER: A %d%% / B %d%% (%s)"), FMath::RoundToInt((1.f - X) * 100.f),
                               FMath::RoundToInt(X * 100.f),
                               UTF8_TO_TCHAR(BoothDsp::CrossfaderCurveLabel(Deck->CrossfaderCurve)));
    }
    case Act_MasterKnob:
        return FString::Printf(TEXT("MASTER LEVEL: %d%%"), FMath::RoundToInt(Deck->Audio->Master.load() * 100.f));
    case Act_CueMix:
        return FString::Printf(TEXT("CUE / MASTER MIX: %d%% CUE / %d%% MST"),
                               FMath::RoundToInt((1.f - Deck->Audio->CueMix.load()) * 100.f),
                               FMath::RoundToInt(Deck->Audio->CueMix.load() * 100.f));
    case Act_CueGain:
        return FString::Printf(TEXT("HEADPHONE GAIN: %d%%"), FMath::RoundToInt(Deck->Audio->CueGain.load() * 100.f));
    case Act_BeatFxDepth:
        return FString::Printf(TEXT("BEAT FX %s: %d%% (%s BEAT)"),
                               UTF8_TO_TCHAR(BoothFxRack::BeatFxName(Deck->Audio->BeatFxType.load())),
                               FMath::RoundToInt(Deck->Audio->BeatFxDepth.load() * 100.f),
                               UTF8_TO_TCHAR(BoothFxRack::BeatDivisionLabel(Deck->Audio->BeatFxDivIdx.load())));
    case Act_RmxSceneDepth:
        return FString::Printf(TEXT("RMX SCENE %s: %d%%"),
                               UTF8_TO_TCHAR(BoothFxRack::RmxSceneModeName(Deck->Audio->RmxSceneMode.load())),
                               FMath::RoundToInt(Deck->Audio->RmxSceneDepth.load() * 100.f));
    case Act_RmxSceneSub:
        return FString::Printf(TEXT("RMX SCENE SUB: %d%%"),
                               FMath::RoundToInt(Deck->Audio->RmxSceneSub.load() * 100.f));
    case Act_RmxIsoLow:
        return FString::Printf(TEXT("RMX ISO %s LOW: %d%%"),
                               UTF8_TO_TCHAR(BoothFxRack::RmxIsoModeName(Deck->Audio->RmxIsoMode.load())),
                               FMath::RoundToInt(Deck->Audio->RmxIsoLow.load() * 100.f));
    case Act_RmxIsoMid:
        return FString::Printf(TEXT("RMX ISO %s MID: %d%%"),
                               UTF8_TO_TCHAR(BoothFxRack::RmxIsoModeName(Deck->Audio->RmxIsoMode.load())),
                               FMath::RoundToInt(Deck->Audio->RmxIsoMid.load() * 100.f));
    case Act_RmxIsoHigh:
        return FString::Printf(TEXT("RMX ISO %s HIGH: %d%%"),
                               UTF8_TO_TCHAR(BoothFxRack::RmxIsoModeName(Deck->Audio->RmxIsoMode.load())),
                               FMath::RoundToInt(Deck->Audio->RmxIsoHigh.load() * 100.f));
    case Act_RmxXPadPitch:
        return FString::Printf(TEXT("RMX X-PAD PITCH: %+.1f ST"), Deck->Audio->RmxXPadPitch.load());
    case Act_RmxXPad:
        return FString::Printf(TEXT("RMX X-PAD %s: %d%% (%+.1f ST)"),
                               UTF8_TO_TCHAR(BoothFxRack::RmxXPadVoiceName(Deck->Audio->RmxXPadVoice.load())),
                               FMath::RoundToInt(Deck->Audio->RmxXPadPos.load() * 100.f),
                               Deck->Audio->RmxXPadPitch.load());
    case Act_JogPlatter:
        return Holds.bDragging
                   ? (Holds.bHoldJogTop ? FString::Printf(TEXT("DECK %d JOG: SCRATCH (PLATTER)"), C.Deck + 1)
                                        : FString::Printf(TEXT("DECK %d JOG: PITCH NUDGE (RIM)"), C.Deck + 1))
                   : FString::Printf(TEXT("DECK %d JOG: Center=Scratch  |  Outer Rim=Pitch Nudge"), C.Deck + 1);
    default:
        return FString();
    }
}

int32 FBoothConsole::GetConsoleModeCVar()
{
    return FMath::Clamp(CVarConsoleMode.GetValueOnGameThread(), 0, 2);
}

void FBoothConsole::SetConsoleModeCVar(int32 Mode)
{
    CVarConsoleMode->Set(FMath::Clamp(Mode, 0, 2), ECVF_SetByCode);
}

bool FBoothConsole::GetShowZonesCVar()
{
    return CVarConsoleZones.GetValueOnGameThread() != 0;
}

void FBoothConsole::SetShowZonesCVar(bool bShow)
{
    CVarConsoleZones->Set(bShow ? 1 : 0, ECVF_SetByCode);
}

bool FBoothConsole::IsUsing3D(const UObject* World) const
{
    const int32 Mode = GetConsoleModeCVar();
    if (Mode == 2)
        return false;
    const ABoothScreens* Sc = ABoothScreens::Get(World);
    if (Mode == 1)
        return Sc != nullptr;
    return Sc && Sc->HasValid3DConsole();
}

bool FBoothConsole::Raycast3D(const UObject* World, FVector2D ScreenPos, F3DRayHit& OutHit) const
{
    OutHit = {};
    const ABoothScreens* Sc = ABoothScreens::Get(World);
    const APlayerController* PC = UGameplayStatics::GetPlayerController(World, 0);
    if (!Sc || !PC)
        return false;

    FVector RayOrigin, RayDir;
    if (!PC->DeprojectScreenPositionToWorld(float(ScreenPos.X), float(ScreenPos.Y), RayOrigin, RayDir))
        return false;

    const BoothConsoleMath::FVec3 Orig{RayOrigin.X, RayOrigin.Y, RayOrigin.Z};
    const BoothConsoleMath::FVec3 Dir{RayDir.X, RayDir.Y, RayDir.Z};

    double BestT = TNumericLimits<double>::Max();
    const BoothConsoleMath::FUnitSurface* BestSurface = nullptr;
    for (int32 I = 0; I < static_cast<int32>(BoothConsoleMath::EHardwareUnit::Count); ++I)
    {
        const auto UnitId = static_cast<BoothConsoleMath::EHardwareUnit>(I);
        const BoothConsoleMath::FUnitSurface* Surf = Sc->GetUnitSurface(UnitId);
        if (!Surf)
            continue;
        double U = 0.0, V = 0.0, T = 0.0;
        BoothConsoleMath::FVec3 WorldHit;
        if (BoothConsoleMath::IntersectTopFace(*Surf, Orig, Dir, U, V, WorldHit, T) && T < BestT)
        {
            BestT = T;
            BestSurface = Surf;
            OutHit.bSurfaceHit = true;
            OutHit.Unit = UnitId;
            OutHit.SurfaceU = U;
            OutHit.SurfaceV = V;
            OutHit.DistanceT = T;
            OutHit.WorldHit = WorldHit;
        }
    }

    if (BestSurface)
        OutHit.bZoneHit = BoothConsoleMath::HitTestZone(*BestSurface, OutHit.SurfaceU, OutHit.SurfaceV, OutHit.Zone);
    return OutHit.bSurfaceHit;
}

FBoothConsole::FControlHit FBoothConsole::MakeControlHitFrom3D(const ABoothDeck* Deck,
                                                               const BoothConsoleMath::FZoneHit& Z) const
{
    using namespace BoothConsoleMath;
    FControlHit H;
    H.Deck = Z.Deck;
    H.Arg = Z.Arg;
    switch (Z.Kind)
    {
    case EControlZoneKind::Knob: H.Kind = EControlKind::Knob; break;
    case EControlZoneKind::VFader: H.Kind = EControlKind::VFader; break;
    case EControlZoneKind::HFader: H.Kind = EControlKind::HFader; break;
    case EControlZoneKind::JogScratch:
    case EControlZoneKind::JogNudge: H.Kind = EControlKind::Jog; break;
    case EControlZoneKind::Button:
    default: H.Kind = EControlKind::Button; break;
    }

    const int32 SafeDeck = Z.Deck >= 0 ? (Z.Deck & 1) : 0;
    const FBoothVoice* Voice = (Deck && Deck->Audio) ? &Deck->Audio->Deck[SafeDeck] : nullptr;

    switch (Z.Action)
    {
    case EControlZoneAction::Play: H.Action = Act_Play; break;
    case EControlZoneAction::Cue: H.Action = Act_Cue; break;
    case EControlZoneAction::Sync: H.Action = Act_Sync; break;
    case EControlZoneAction::KeyLock: H.Action = Act_KeyLock; break;
    case EControlZoneAction::TempoRange: H.Action = Act_TempoRange; break;
    case EControlZoneAction::BendMinus: H.Action = Act_BendMinus; break;
    case EControlZoneAction::BendPlus: H.Action = Act_BendPlus; break;
    case EControlZoneAction::HotCue: H.Action = Act_HotCue; break;
    case EControlZoneAction::LoopIn: H.Action = Act_LoopIn; break;
    case EControlZoneAction::LoopOut: H.Action = Act_LoopOut; break;
    case EControlZoneAction::LoopToggle: H.Action = Act_LoopToggle; break;
    case EControlZoneAction::LoopHalve: H.Action = Act_LoopHalve; break;
    case EControlZoneAction::LoopDouble: H.Action = Act_LoopDouble; break;
    case EControlZoneAction::LoopRoll: H.Action = Act_LoopRoll; break;
    case EControlZoneAction::BeatjumpMinus: H.Action = Act_BeatjumpMinus; break;
    case EControlZoneAction::BeatjumpPlus: H.Action = Act_BeatjumpPlus; break;
    case EControlZoneAction::Slip: H.Action = Act_Slip; break;
    case EControlZoneAction::Quantize: H.Action = Act_Quantize; break;
    case EControlZoneAction::InstantDouble: H.Action = Act_InstantDouble; break;
    case EControlZoneAction::LoadTrack: H.Action = Act_LoadTrack; break;
    case EControlZoneAction::CdjScreen: H.Action = Act_CdjScreenTouch; break;
    case EControlZoneAction::JogScratch:
    case EControlZoneAction::JogNudge: H.Action = Act_JogPlatter; break;
    case EControlZoneAction::KillHigh: H.Action = Act_KillHigh; break;
    case EControlZoneAction::KillMid: H.Action = Act_KillMid; break;
    case EControlZoneAction::KillLow: H.Action = Act_KillLow; break;
    case EControlZoneAction::ColorMode: H.Action = Act_ColorMode; break;
    case EControlZoneAction::Pfl: H.Action = Act_Pfl; break;
    case EControlZoneAction::SplitCue: H.Action = Act_SplitCue; break;
    case EControlZoneAction::CrossCurve: H.Action = Act_CrossCurve; break;
    case EControlZoneAction::BeatFxToggle: H.Action = Act_BeatFxToggle; break;
    case EControlZoneAction::BeatFxType: H.Action = Act_BeatFxType; break;
    case EControlZoneAction::BeatFxTarget: H.Action = Act_BeatFxTarget; break;
    case EControlZoneAction::BeatFxDiv: H.Action = Act_BeatFxDiv; break;
    case EControlZoneAction::RmxSceneMode: H.Action = Act_RmxSceneMode; break;
    case EControlZoneAction::RmxIsoMode: H.Action = Act_RmxIsoMode; break;
    case EControlZoneAction::RmxXPadVoice: H.Action = Act_RmxXPadVoice; break;
    case EControlZoneAction::RmxReleaseMode: H.Action = Act_RmxReleaseMode; break;
    case EControlZoneAction::RmxReleaseFx: H.Action = Act_RmxReleaseFx; break;
    case EControlZoneAction::TempoFader:
        H.Action = Act_TempoFader;
        H.DefaultValue = 0.5f;
        H.Value = (Deck && Voice)
                      ? FMath::Clamp(0.5f + (Voice->Tempo.load() - 1.f) / (2.f * FMath::Max(0.01f, Deck->TempoRange)),
                                     0.f, 1.f)
                      : 0.5f;
        break;
    case EControlZoneAction::Trim:
        H.Action = Act_Trim;
        H.DefaultValue = 0.5f;
        H.Value = Voice ? InvKnob(Voice->Trim.load()) : 0.5f;
        break;
    case EControlZoneAction::High:
        H.Action = Act_High;
        H.DefaultValue = 0.5f;
        H.Value = Voice ? InvKnob(Voice->High.load()) : 0.5f;
        break;
    case EControlZoneAction::Mid:
        H.Action = Act_Mid;
        H.DefaultValue = 0.5f;
        H.Value = Voice ? InvKnob(Voice->Mid.load()) : 0.5f;
        break;
    case EControlZoneAction::Low:
        H.Action = Act_Low;
        H.DefaultValue = 0.5f;
        H.Value = Voice ? InvKnob(Voice->Low.load()) : 0.5f;
        break;
    case EControlZoneAction::ColorKnob:
        H.Action = Act_ColorKnob;
        H.DefaultValue = 0.5f;
        H.Value = Voice ? InvColor(Voice->Color.load()) : 0.5f;
        break;
    case EControlZoneAction::ColorRes:
        H.Action = Act_ColorRes;
        H.DefaultValue = 0.35f;
        H.Value = Voice ? Voice->ColorRes.load() : 0.35f;
        break;
    case EControlZoneAction::ChannelFader:
        H.Action = Act_ChannelFader;
        H.DefaultValue = 1.f;
        H.Value = Voice ? FMath::Clamp(Voice->Fader.load(), 0.f, 1.f) : 1.f;
        break;
    case EControlZoneAction::Crossfader:
        H.Action = Act_Crossfader;
        H.DefaultValue = 0.5f;
        H.Value = Deck ? FMath::Clamp(Deck->GetCrossAt(), 0.f, 1.f) : 0.5f;
        break;
    case EControlZoneAction::MasterKnob:
        H.Action = Act_MasterKnob;
        H.DefaultValue = 0.8f;
        H.Value = (Deck && Deck->Audio) ? FMath::Clamp(Deck->Audio->Master.load() / 1.25f, 0.f, 1.f) : 0.8f;
        break;
    case EControlZoneAction::CueMix:
        H.Action = Act_CueMix;
        H.DefaultValue = 0.f;
        H.Value = (Deck && Deck->Audio) ? Deck->Audio->CueMix.load() : 0.f;
        break;
    case EControlZoneAction::CueGain:
        H.Action = Act_CueGain;
        H.DefaultValue = 0.57f;
        H.Value = (Deck && Deck->Audio) ? FMath::Clamp(Deck->Audio->CueGain.load() / 1.5f, 0.f, 1.f) : 0.57f;
        break;
    case EControlZoneAction::BeatFxDepth:
        H.Action = Act_BeatFxDepth;
        H.DefaultValue = 0.5f;
        H.Value = (Deck && Deck->Audio) ? Deck->Audio->BeatFxDepth.load() : 0.5f;
        break;
    case EControlZoneAction::RmxSceneDepth:
        H.Action = Act_RmxSceneDepth;
        H.DefaultValue = 0.f;
        H.Value = (Deck && Deck->Audio) ? Deck->Audio->RmxSceneDepth.load() : 0.f;
        break;
    case EControlZoneAction::RmxSceneSub:
        H.Action = Act_RmxSceneSub;
        H.DefaultValue = 0.5f;
        H.Value = (Deck && Deck->Audio) ? Deck->Audio->RmxSceneSub.load() : 0.5f;
        break;
    case EControlZoneAction::RmxIsoLow:
        H.Action = Act_RmxIsoLow;
        H.DefaultValue = 0.5f;
        H.Value = (Deck && Deck->Audio) ? Deck->Audio->RmxIsoLow.load() : 0.5f;
        break;
    case EControlZoneAction::RmxIsoMid:
        H.Action = Act_RmxIsoMid;
        H.DefaultValue = 0.5f;
        H.Value = (Deck && Deck->Audio) ? Deck->Audio->RmxIsoMid.load() : 0.5f;
        break;
    case EControlZoneAction::RmxIsoHigh:
        H.Action = Act_RmxIsoHigh;
        H.DefaultValue = 0.5f;
        H.Value = (Deck && Deck->Audio) ? Deck->Audio->RmxIsoHigh.load() : 0.5f;
        break;
    case EControlZoneAction::RmxXPadPitch:
        H.Action = Act_RmxXPadPitch;
        H.DefaultValue = 0.5f;
        H.Value = (Deck && Deck->Audio) ? FMath::Clamp((Deck->Audio->RmxXPadPitch.load() + 12.f) / 24.f, 0.f, 1.f)
                                        : 0.5f;
        break;
    case EControlZoneAction::RmxXPad:
        H.Action = Act_RmxXPad;
        H.DefaultValue = 0.5f;
        H.Value = float(FMath::Clamp(Z.LocalU, 0.0, 1.0));
        break;
    default:
        break;
    }
    return H;
}

FString FBoothConsole::FormatDiegeticTooltip(const ABoothDeck* Deck, const BoothConsoleMath::FZoneHit& Z) const
{
    using namespace BoothConsoleMath;
    const FControlHit C = MakeControlHitFrom3D(Deck, Z);
    const FString Shortcut = UTF8_TO_TCHAR(ControlActionShortcut(Z.Action));
    const FString Continuous = FormatReadout(Deck, C);
    if (!Continuous.IsEmpty())
        return FString::Printf(TEXT("%s  |  %s"), *Continuous, *Shortcut);

    FString ValueStr;
    if (Deck && Deck->Audio)
    {
        const int32 D = Z.Deck >= 0 ? (Z.Deck & 1) : 0;
        const FBoothVoice& V = Deck->Audio->Deck[D];
        switch (Z.Action)
        {
        case EControlZoneAction::Play:
            ValueStr = V.bRun.load() ? TEXT("PLAYING") : TEXT("PAUSED");
            break;
        case EControlZoneAction::Cue:
            ValueStr = FString::Printf(TEXT("%02d:%02d"), int32(Deck->CuePoint(D)) / 60, int32(Deck->CuePoint(D)) % 60);
            break;
        case EControlZoneAction::KeyLock:
            ValueStr = V.bKeyLock.load() ? TEXT("ON") : TEXT("OFF");
            break;
        case EControlZoneAction::Slip:
            ValueStr = V.bSlipMode.load() ? TEXT("ON") : TEXT("OFF");
            break;
        case EControlZoneAction::Quantize:
            ValueStr = Deck->bQuantize[D] ? TEXT("ON") : TEXT("OFF");
            break;
        case EControlZoneAction::LoopToggle:
        case EControlZoneAction::LoopRoll:
        case EControlZoneAction::LoopHalve:
        case EControlZoneAction::LoopDouble:
            ValueStr = FString::Printf(TEXT("LOOP %.4g"), Deck->LoopBeats[D]);
            break;
        case EControlZoneAction::HotCue:
        {
            const auto& HC = Deck->HotCues[D][FMath::Clamp(Z.Arg, 0, ABoothDeck::NumHotCues - 1)];
            ValueStr = HC.TimeSec >= 0.0
                           ? FString::Printf(TEXT("CUE %s %02d:%02d"), *HC.Label, int32(HC.TimeSec) / 60,
                                             int32(HC.TimeSec) % 60)
                           : FString::Printf(TEXT("CUE %s EMPTY"), *HC.Label);
            break;
        }
        case EControlZoneAction::TempoRange:
            ValueStr = UTF8_TO_TCHAR(FBoothSettingsData::TempoRangeLabel(Deck->TempoRangeIndex));
            break;
        case EControlZoneAction::Pfl:
            ValueStr = V.bCuePfl.load() ? TEXT("CUE ON") : TEXT("OFF");
            break;
        case EControlZoneAction::SplitCue:
            ValueStr = Deck->Audio->bSplitCue.load() ? TEXT("ON") : TEXT("OFF");
            break;
        case EControlZoneAction::CrossCurve:
            ValueStr = UTF8_TO_TCHAR(BoothDsp::CrossfaderCurveLabel(Deck->CrossfaderCurve));
            break;
        case EControlZoneAction::BeatFxToggle:
            ValueStr = Deck->Audio->bBeatFxOn.load() ? TEXT("ACTIVE") : TEXT("BYPASS");
            break;
        case EControlZoneAction::BeatFxType:
            ValueStr = UTF8_TO_TCHAR(BoothFxRack::BeatFxName(Deck->Audio->BeatFxType.load()));
            break;
        case EControlZoneAction::BeatFxTarget:
        {
            static const TCHAR* Tgt[3] = {TEXT("DECK 1"), TEXT("DECK 2"), TEXT("MASTER")};
            ValueStr = Tgt[FMath::Clamp(Deck->Audio->BeatFxTarget.load(), 0, 2)];
            break;
        }
        case EControlZoneAction::BeatFxDiv:
            ValueStr = FString::Printf(TEXT("%s BEAT"),
                                       UTF8_TO_TCHAR(BoothFxRack::BeatDivisionLabel(Deck->Audio->BeatFxDivIdx.load())));
            break;
        case EControlZoneAction::RmxSceneMode:
            ValueStr = UTF8_TO_TCHAR(BoothFxRack::RmxSceneModeName(Deck->Audio->RmxSceneMode.load()));
            break;
        case EControlZoneAction::RmxIsoMode:
            ValueStr = UTF8_TO_TCHAR(BoothFxRack::RmxIsoModeName(Deck->Audio->RmxIsoMode.load()));
            break;
        case EControlZoneAction::RmxXPadVoice:
            ValueStr = UTF8_TO_TCHAR(BoothFxRack::RmxXPadVoiceName(Deck->Audio->RmxXPadVoice.load()));
            break;
        case EControlZoneAction::RmxReleaseMode:
            ValueStr = UTF8_TO_TCHAR(BoothFxRack::RmxReleaseModeName(Deck->Audio->RmxReleaseMode.load()));
            break;
        case EControlZoneAction::RmxReleaseFx:
            ValueStr = FString::Printf(
                TEXT("%s%s"), UTF8_TO_TCHAR(BoothFxRack::RmxReleaseModeName(Deck->Audio->RmxReleaseMode.load())),
                Holds.bHoldRmxReleaseFx ? TEXT(" ACTIVE") : TEXT(""));
            break;
        case EControlZoneAction::CdjScreen:
        {
            const ABoothScreens* Sc = ABoothScreens::Get(Deck);
            const ECdjScreenTab Tab = Sc ? Sc->GetDeckScreenTab(D) : ECdjScreenTab::Perform;
            FCdjScreenRect HitRect;
            if (HitTestCdjScreen(Tab, Z.LocalU, Z.LocalV, HitRect))
                return FString::Printf(TEXT("D%d SCREEN  |  %s  |  Click"), D + 1, UTF8_TO_TCHAR(HitRect.Label));
            ValueStr = Tab == ECdjScreenTab::Prefs ? TEXT("PREFS") : (Tab == ECdjScreenTab::Browse ? TEXT("BROWSE") : TEXT("PERFORM"));
            break;
        }
        default:
            ValueStr = UTF8_TO_TCHAR(HardwareUnitShortName(Z.Unit));
            break;
        }
    }
    const FString Name = Z.Deck >= 0 ? FString::Printf(TEXT("D%d %s"), Z.Deck + 1, UTF8_TO_TCHAR(ControlActionName(Z.Action)))
                                     : FString(UTF8_TO_TCHAR(ControlActionName(Z.Action)));
    return FString::Printf(TEXT("%s  |  %s  |  %s"), *Name, *ValueStr, *Shortcut);
}

void FBoothConsole::DrawCalibrationZones(ABoothHud* Hud, const ABoothScreens* Sc, const F3DRayHit& Hover, float W,
                                         float H, float U, float Alpha) const
{
    using namespace BoothConsoleMath;
    const APlayerController* PC = UGameplayStatics::GetPlayerController(Hud, 0);
    UCanvas* C = Hud->Paper();
    if (!PC || !C || !Sc)
        return;

    auto Project = [&](const FVec3& P, FVector2D& Out) -> bool {
        return PC->ProjectWorldLocationToScreen(FVector(P.X, P.Y, P.Z), Out, true);
    };
    auto DrawLine = [&](FVector2D A, FVector2D B, FLinearColor Col, float Thick) {
        FCanvasLineItem Line(A, B);
        Line.SetColor(Col);
        Line.LineThickness = Thick;
        C->DrawItem(Line);
    };

    for (int32 I = 0; I < static_cast<int32>(EHardwareUnit::Count); ++I)
    {
        const auto UnitId = static_cast<EHardwareUnit>(I);
        const FUnitSurface* S = Sc->GetUnitSurface(UnitId);
        if (!S)
            continue;

        // Unit outer boundary + unit name
        FVector2D UCorners[4];
        const FVec3 WCorners[4] = {
            SurfaceUvToWorld(*S, 0.0, 0.0),
            SurfaceUvToWorld(*S, 1.0, 0.0),
            SurfaceUvToWorld(*S, 1.0, 1.0),
            SurfaceUvToWorld(*S, 0.0, 1.0),
        };
        bool bAllUnit = true;
        for (int32 K = 0; K < 4; ++K)
            bAllUnit &= Project(WCorners[K], UCorners[K]);
        if (bAllUnit)
        {
            const FLinearColor Border = CHex(0x52FF9A, 0.85f * Alpha);
            for (int32 K = 0; K < 4; ++K)
                DrawLine(UCorners[K], UCorners[(K + 1) % 4], Border, 2.f * U);
            const FVector2D LabelPos = (UCorners[0] + UCorners[1]) * 0.5f - FVector2D(0, 14 * U);
            Hud->Say(UTF8_TO_TCHAR(HardwareUnitShortName(UnitId)), LabelPos.X, LabelPos.Y, 13 * U,
                     CHex(0x52FF9A, Alpha), true, 0.5f);
        }

        // U axis arrow (0,0)->(1,0) in cyan, V axis arrow (0,0)->(0,1) in amber
        FVector2D P00, P10, P01;
        if (Project(WCorners[0], P00))
        {
            if (Project(WCorners[1], P10))
            {
                DrawLine(P00, P10, CHex(0x30E8FF, Alpha), 2.5f * U);
                Hud->Say(TEXT("U"), P10.X + 8 * U, P10.Y, 11 * U, CHex(0x30E8FF, Alpha), true, 0.5f);
            }
            if (Project(WCorners[3], P01))
            {
                DrawLine(P00, P01, CHex(0xFFB82E, Alpha), 2.5f * U);
                Hud->Say(TEXT("V"), P01.X, P01.Y + 10 * U, 11 * U, CHex(0xFFB82E, Alpha), true, 0.5f);
            }
        }

        // All zones' 4 projected corners
        for (const FControlZone& Z : S->Zones)
        {
            FVec3 ZWorld[4];
            ZoneToWorldCorners(*S, Z, ZWorld);
            FVector2D ZScr[4];
            bool bOk = true;
            for (int32 K = 0; K < 4; ++K)
                bOk &= Project(ZWorld[K], ZScr[K]);
            if (!bOk)
                continue;
            const FLinearColor ZCol = Z.Deck < 0 ? CHex(0xFF9F1C, 0.72f * Alpha) : CHex(0x3C9EFF, 0.72f * Alpha);
            for (int32 K = 0; K < 4; ++K)
                DrawLine(ZScr[K], ZScr[(K + 1) % 4], ZCol, 1.25f * U);
            const FVector2D Mid = (ZScr[0] + ZScr[1] + ZScr[2] + ZScr[3]) * 0.25f;
            Hud->Say(UTF8_TO_TCHAR(ControlActionName(Z.Action)), Mid.X, Mid.Y, 8.5f * U, CHex(0xE8EEF8, 0.85f * Alpha),
                     false, 0.5f);
        }

        // F.Wheel-anchored 2-zone jog rings
        if (S->Jog.bValid && S->Jog.WorldRadiusCm > 1e-2)
        {
            auto DrawJogRing = [&](double RadiusCm, FLinearColor Col) {
                constexpr int32 Segs = 24;
                FVector2D Prev;
                bool bHasPrev = false;
                for (int32 K = 0; K <= Segs; ++K)
                {
                    const double Ang = (2.0 * Pi * K) / Segs;
                    const FVec3 WP = S->Jog.WorldCenter +
                                     S->AxisU * (std::cos(Ang) * RadiusCm) +
                                     S->AxisV * (std::sin(Ang) * RadiusCm);
                    FVector2D SP;
                    const bool bP = Project(WP, SP);
                    if (bP && bHasPrev)
                        DrawLine(Prev, SP, Col, 1.5f * U);
                    Prev = SP;
                    bHasPrev = bP;
                }
            };
            DrawJogRing(S->Jog.WorldRadiusCm, CHex(0x30E8FF, 0.85f * Alpha));
            DrawJogRing(S->Jog.WorldRadiusCm * S->Jog.InnerPlatterRatio, CHex(0xFF4268, 0.85f * Alpha));
        }
    }

    // Hovered (u, v) coordinate readout to 3 decimal places for dropping straight into ConsoleLayout.json
    const FString UvText =
        Hover.bSurfaceHit
            ? FString::Printf(TEXT("CALIBRATION  |  %s  u=%.3f  v=%.3f  |  %s  |  Booth.ConsoleReload"),
                              UTF8_TO_TCHAR(HardwareUnitShortName(Hover.Unit)), Hover.SurfaceU, Hover.SurfaceV,
                              Hover.bZoneHit ? UTF8_TO_TCHAR(ControlActionName(Hover.Zone.Action)) : TEXT("(empty)"))
            : TEXT("CALIBRATION  |  Hover any 3D unit for (u, v)  |  Booth.ConsoleLog / Booth.ConsoleReload");
    const float BW = 660 * U;
    Hud->Box((W - BW) * 0.5f, 16 * U, BW, 28 * U, CHex(0x0B0E18, 0.90f * Alpha), 6 * U);
    Hud->Say(UvText, W * 0.5f, 30 * U, 12 * U, CHex(0x52FF9A, Alpha), true, 0.5f);
    (void)H;
}

void FBoothConsole::Draw3D(ABoothHud* Hud, ABoothDeck* Deck, float W, float H, float Alpha, FVector2D Mouse)
{
    using namespace BoothConsoleMath;
    const ABoothScreens* Sc = ABoothScreens::Get(Hud);
    const APlayerController* PC = UGameplayStatics::GetPlayerController(Hud, 0);
    UCanvas* C = Hud->Paper();
    if (!Sc || !PC || !C)
        return;

    F3DRayHit Hover;
    Raycast3D(Hud, Mouse, Hover);

    const float U = FMath::Min(H / 1080.f, W / 1620.f);
    if (GetShowZonesCVar())
        DrawCalibrationZones(Hud, Sc, Hover, W, H, U, Alpha);

    const F3DRayHit& Active = bDragging3D ? ActiveDrag3D : Hover;
    if (Active.bZoneHit)
    {
        const FUnitSurface* S = Sc->GetUnitSurface(Active.Unit);
        auto Project = [&](const FVec3& P, FVector2D& Out) -> bool {
            return PC->ProjectWorldLocationToScreen(FVector(P.X, P.Y, P.Z), Out, true);
        };
        auto DrawLine = [&](FVector2D A, FVector2D B, FLinearColor Col, float Thick) {
            FCanvasLineItem Line(A, B);
            Line.SetColor(Col);
            Line.LineThickness = Thick;
            C->DrawItem(Line);
        };

        FVector2D AnchorScreen = Mouse;
        const FLinearColor HiCol = bDragging3D ? CHex(0x52FF9A, Alpha) : CHex(0x38D6FF, Alpha);
        if (S && (Active.Zone.Kind == EControlZoneKind::JogScratch || Active.Zone.Kind == EControlZoneKind::JogNudge) &&
            S->Jog.bValid)
        {
            const double R = (Active.Zone.Kind == EControlZoneKind::JogScratch)
                                 ? (S->Jog.WorldRadiusCm * S->Jog.InnerPlatterRatio)
                                 : S->Jog.WorldRadiusCm;
            constexpr int32 Segs = 28;
            FVector2D Prev;
            bool bHasPrev = false;
            for (int32 K = 0; K <= Segs; ++K)
            {
                const double Ang = (2.0 * Pi * K) / Segs;
                const FVec3 WP =
                    S->Jog.WorldCenter + S->AxisU * (std::cos(Ang) * R) + S->AxisV * (std::sin(Ang) * R);
                FVector2D SP;
                const bool bP = Project(WP, SP);
                if (bP && bHasPrev)
                    DrawLine(Prev, SP, HiCol, 2.5f * U);
                Prev = SP;
                bHasPrev = bP;
            }
            Project(S->Jog.WorldCenter, AnchorScreen);
        }
        else if (S)
        {
            for (const FControlZone& Z : S->Zones)
            {
                if (Z.Action == Active.Zone.Action && Z.Deck == Active.Zone.Deck && Z.Arg == Active.Zone.Arg)
                {
                    FControlZone DrawZone = Z;
                    if (Z.Action == EControlZoneAction::CdjScreen)
                    {
                        const int32 D = Z.Deck >= 0 ? (Z.Deck & 1) : 0;
                        FCdjScreenRect HitRect;
                        if (HitTestCdjScreen(Sc->GetDeckScreenTab(D), Active.Zone.LocalU, Active.Zone.LocalV, HitRect))
                        {
                            DrawZone.U0 = Z.U0 + HitRect.X0 * (Z.U1 - Z.U0);
                            DrawZone.U1 = Z.U0 + HitRect.X1 * (Z.U1 - Z.U0);
                            DrawZone.V0 = Z.V0 + HitRect.Y0 * (Z.V1 - Z.V0);
                            DrawZone.V1 = Z.V0 + HitRect.Y1 * (Z.V1 - Z.V0);
                        }
                    }
                    FVec3 ZWorld[4];
                    ZoneToWorldCorners(*S, DrawZone, ZWorld);
                    FVector2D ZScr[4];
                    if (Project(ZWorld[0], ZScr[0]) && Project(ZWorld[1], ZScr[1]) && Project(ZWorld[2], ZScr[2]) &&
                        Project(ZWorld[3], ZScr[3]))
                    {
                        for (int32 K = 0; K < 4; ++K)
                            DrawLine(ZScr[K], ZScr[(K + 1) % 4], HiCol, 2.5f * U);
                        AnchorScreen = (ZScr[0] + ZScr[1] + ZScr[2] + ZScr[3]) * 0.25f;
                    }
                    break;
                }
            }
        }

        // Compact diegetic tooltip near projected control
        const FString Tip = FormatDiegeticTooltip(Deck, Active.Zone);
        const float TipW = FMath::Clamp(Tip.Len() * 7.6f + 26.f, 200.f, 640.f) * U;
        const float TipH = 28 * U;
        const float TX = FMath::Clamp(float(AnchorScreen.X) - TipW * 0.5f, 14 * U, W - TipW - 14 * U);
        const float TY = FMath::Clamp(float(AnchorScreen.Y) - 44 * U, 52 * U, H - TipH - 14 * U);
        Hud->Box(TX - 1.5f * U, TY - 1.5f * U, TipW + 3 * U, TipH + 3 * U, HiCol * FLinearColor(1, 1, 1, 0.7f),
                 6 * U);
        Hud->Box(TX, TY, TipW, TipH, CHex(0x0A0E18, 0.92f * Alpha), 5 * U);
        Hud->Say(Tip, TX + TipW * 0.5f, TY + TipH * 0.5f, 12 * U, CHex(0xF0F5FF, Alpha), true, 0.5f);
    }

    if (bShowHelp)
        DrawHelpOverlay(Hud, W, H, U, Alpha);
}

void FBoothConsole::DrawHelpOverlay(ABoothHud* Hud, float W, float H, float U, float Alpha) const
{
    const float HW = 760 * U;
    const float HH = 340 * U;
    const float HX = (W - HW) * 0.5f;
    const float HY = (H - HH) * 0.5f - 20 * U;
    Hud->Box(HX - 2 * U, HY - 2 * U, HW + 4 * U, HH + 4 * U, CHex(0x3C9EFF, 0.9f * Alpha), 10 * U);
    Hud->Box(HX, HY, HW, HH, CHex(0x0D111C, 0.97f * Alpha), 8 * U);
    Hud->Say(TEXT("MANUAL DJ CONSOLE — SHORTCUTS & FOCUS  (Press ? or ESC to close)"), HX + HW * 0.5f, HY + 22 * U,
             13.5f * U, CHex(0xFFD048, Alpha), true, 0.5f);
    static const TCHAR* LeftCol[] = {
        TEXT("F / ESC      Stand up / Close cheatsheet"),
        TEXT("TAB / Alt1-5 Cycle or jump 3D camera focus"),
        TEXT("R-Click Drag Pan camera  |  Shift+Drag 4x fine"),
        TEXT("Q            Switch Active Deck (1 / 2)"),
        TEXT("P / SPACE    Play / Pause active deck"),
        TEXT("C (hold)     Cue preview (release returns)"),
        TEXT("Y / D        Sync beat  |  Instant Doubles"),
        TEXT(", / . (hold) Pitch Bend - / +"),
        TEXT("1-8 / F1-F8  Hot Cues 1-8 (R-Click/Shift clears)"),
    };
    static const TCHAR* RightCol[] = {
        TEXT("L / [ / ]    Auto-Loop / Halve / Double"),
        TEXT("I / J        Set Loop In / Loop Out"),
        TEXT("R (hold)     Momentary Slip Loop Roll"),
        TEXT("LEFT / RIGHT Beatjump backward / forward"),
        TEXT("H            Headphone PFL toggle"),
        TEXT("M / G / U    Key Lock / Slip / Quantize"),
        TEXT("B            Beat FX On / Off toggle"),
        TEXT("- / = / 0    Color FX sweep / reset"),
        TEXT("Z / X / V    Low / Mid / High EQ Kill"),
    };
    for (int32 I = 0; I < UE_ARRAY_COUNT(LeftCol); ++I)
    {
        const float LY = HY + 54 * U + I * 26 * U;
        Hud->Say(LeftCol[I], HX + 24 * U, LY, 12.f * U, CHex(0xDCE4F8, Alpha), false, 0.f);
        Hud->Say(RightCol[I], HX + HW * 0.5f + 12 * U, LY, 12.f * U, CHex(0xDCE4F8, Alpha), false, 0.f);
    }
}

void FBoothConsole::Draw(ABoothHud* Hud, float W, float H, float Alpha, FVector2D Mouse)
{
    if (!bVisible || Alpha < 0.02f || !Hud || !Hud->Paper())
        return;
    ABoothDeck* Deck = ABoothDeck::Get(Hud);
    if (!Deck || !Deck->Audio)
        return;

    Controls.Reset();
    if (IsUsing3D(Hud))
    {
        Draw3D(Hud, Deck, W, H, Alpha, Mouse);
        return;
    }
    Draw2D(Hud, Deck, W, H, Alpha, Mouse);
}

void FBoothConsole::Draw2D(ABoothHud* Hud, ABoothDeck* Deck, float W, float H, float Alpha, FVector2D Mouse)
{
    const float U = FMath::Min(H / 1080.f, W / 1620.f);
    const float DeckW = 470 * U;
    const float MixerW = 540 * U;
    const float TotalW = DeckW * 2.f + MixerW + 24 * U;
    const float ConsoleH = 544 * U;
    const float X0 = (W - TotalW) * 0.5f;
    const float Y0 = H - ConsoleH - 20 * U;

    auto AddBtn = [&](float BX, float BY, float BW, float BH, const FString& Text, bool bLit, FLinearColor LitCol,
                      int32 Act, int32 D = 0, int32 Arg = 0, float FontPx = 11.f) {
        const FBox2D Box(FVector2D(BX, BY), FVector2D(BX + BW, BY + BH));
        const bool bOver = Box.IsInside(Mouse);
        FLinearColor Fill = bLit ? LitCol : (bOver ? CHex(0x2A3248) : CHex(0x181C28));
        Fill.A *= Alpha;
        Hud->Box(BX, BY, BW, BH, Fill, 4 * U);
        Hud->Say(Text, BX + BW * 0.5f, BY + BH * 0.5f, FontPx * U,
                 bLit ? CHex(0x0A0C12, Alpha) : CHex(0xE8EEF8, Alpha), bLit, 0.5f);
        Controls.Add({Box, EControlKind::Button, Act, D, Arg, 0.f, 0.f});
    };

    auto AddKnob = [&](FVector2D Center, float Radius, float Norm, float Def, const FString& Label, FLinearColor Accent,
                       int32 Act, int32 D = 0) {
        const FBox2D Box(Center - FVector2D(Radius, Radius), Center + FVector2D(Radius, Radius));
        const bool bAct = Holds.bDragging && ActiveDrag.Action == Act && ActiveDrag.Deck == D;
        DrawKnobVisual(Hud, Center, Radius, Norm, Label, Accent, Box.IsInside(Mouse), bAct, U, Alpha);
        Controls.Add({Box, EControlKind::Knob, Act, D, 0, Norm, Def});
    };

    // ---- Stacked Beat-Aligned Live Scrolling Waveforms Bridge directly above the console
    const float WaveH = 122 * U;
    const float WaveY = Y0 - WaveH - 36 * U;
    Hud->Box(X0 - 2 * U, WaveY - 2 * U, TotalW + 4 * U, WaveH + 4 * U, CHex(0x222A3E, 0.85f * Alpha), 8 * U);
    Hud->Box(X0, WaveY, TotalW, WaveH, CHex(0x090C14, 0.92f * Alpha), 6 * U);
    if (const ABoothScreens* Sc = ABoothScreens::Get(Hud))
    {
        const float StripX = X0 + 136 * U;
        const float StripW = TotalW - 272 * U;
        const float OneH = 50 * U;
        for (int32 D = 0; D < 2; ++D)
        {
            const float SY = WaveY + 8 * U + D * (OneH + 6 * U);
            const FBoothVoice& V = Deck->Audio->Deck[D];
            Hud->Say(FString::Printf(TEXT("DECK %d"), D + 1), X0 + 14 * U, SY + 15 * U, 12.f * U,
                     D == Deck->ActiveDeck ? CHex(0x52FF9A, Alpha) : CHex(0x98A4BE, Alpha), true, 0.f);
            const float Bpm = Deck->On[D] ? Deck->On[D]->Bpm * V.Tempo.load() : 0.f;
            Hud->Say(Bpm > 0.f ? FString::Printf(TEXT("%.1f BPM"), Bpm) : TEXT("--.-"), X0 + 14 * U, SY + 34 * U,
                     11.5f * U, CHex(0xFFD048, Alpha), false, 0.f);
            Sc->Strip(Hud->Paper()->Canvas, D, StripX, SY, StripW, OneH, U);
            // Status badges on right edge of waveform strip
            const FString Key = Deck->On[D] ? Deck->On[D]->Key : TEXT("");
            const FString RightLine = FString::Printf(TEXT("%s %s%s"), *Key, V.bKeyLock.load() ? TEXT("MT ") : TEXT(""),
                                                      V.bLoopActive.load() ? TEXT("LOOP") : TEXT(""));
            Hud->Say(RightLine, X0 + TotalW - 14 * U, SY + 16 * U, 11.5f * U, CHex(0xDCE4F8, Alpha), true, 1.f);
            const double Rem = Deck->On[D] ? FMath::Max(0.0, Deck->On[D]->Seconds - Deck->Heard(D)) : 0.0;
            Hud->Say(FString::Printf(TEXT("-%02d:%02d"), int32(Rem) / 60, int32(Rem) % 60), X0 + TotalW - 14 * U,
                     SY + 35 * U, 11.f * U, CHex(0x909AB2, Alpha), false, 1.f);
        }
        // Beat Phase-Match Indicator Bar between the two stacked waveforms
        if (Deck->On[0] && Deck->On[1])
        {
            const float B0 = FMath::Frac(Deck->On[0]->At(Deck->Heard(0)).Beat);
            const float B1 = FMath::Frac(Deck->On[1]->At(Deck->Heard(1)).Beat);
            float PhaseErr = B1 - B0;
            if (PhaseErr > 0.5f)
                PhaseErr -= 1.f;
            if (PhaseErr < -0.5f)
                PhaseErr += 1.f;
            const float MidX = StripX + StripW * 0.5f;
            const float BarY = WaveY + 8 * U + OneH + 1.5f * U;
            const float MeterHalf = 80 * U;
            const bool bLocked = FMath::Abs(PhaseErr) < 0.04f;
            Hud->Box(MidX - MeterHalf, BarY, MeterHalf * 2.f, 3 * U, CHex(0x1E2538, Alpha), 1.f);
            Hud->Box(MidX + PhaseErr * 2.f * MeterHalf - 6 * U, BarY - 1 * U, 12 * U, 5 * U,
                     bLocked ? CHex(0x2EE676, Alpha) : CHex(0xFF9F1C, Alpha), 2.f);
        }
    }

    // ---- Hint & Live Parameter Readout Bar above the console
    Hud->Box(X0, Y0 - 30 * U, TotalW - 116 * U, 24 * U, CHex(0x080A12, 0.85f * Alpha), 5 * U);
    AddBtn(X0 + TotalW - 110 * U, Y0 - 30 * U, 110 * U, 24 * U, bShowHelp ? TEXT("? HIDE KEYS") : TEXT("? SHORTCUTS"),
           bShowHelp, CHex(0x3C9EFF), Act_ToggleHelp, 0, 0, 10.5f);

    // ---- Draw Left CDJ (Deck 0) and Right CDJ (Deck 1)
    for (int32 D = 0; D < 2; ++D)
    {
        const float DX = D == 0 ? X0 : (X0 + DeckW + MixerW + 24 * U);
        const FBoothVoice& V = Deck->Audio->Deck[D];
        const bool bPlaying = V.bRun.load();
        const bool bFocused = Deck->ActiveDeck == D;

        Hud->Box(DX - 2 * U, Y0 - 2 * U, DeckW + 4 * U, ConsoleH + 4 * U,
                 bFocused ? CHex(0x2F78FF, 0.85f * Alpha) : CHex(0x202636, 0.75f * Alpha), 10 * U);
        Hud->Box(DX, Y0, DeckW, ConsoleH, CHex(0x0E111A, 0.95f * Alpha), 8 * U);

        // Top deck header bar + Instant Doubles + Load Track
        const FString Title = Deck->On[D] ? Deck->On[D]->Title : TEXT("No Track Loaded");
        const float LiveBpm = Deck->On[D] ? Deck->On[D]->Bpm * V.Tempo.load() : 0.f;
        Hud->Say(FString::Printf(TEXT("D%d  %s"), D + 1, *Hud->Fit(Title, 12.5f * U, 200 * U, true)), DX + 14 * U,
                 Y0 + 18 * U, 12.5f * U, CHex(0xF2F6FF, Alpha), true, 0.f);
        Hud->Say(LiveBpm > 0.f ? FString::Printf(TEXT("%.1f"), LiveBpm) : TEXT("---.-"), DX + DeckW - 156 * U,
                 Y0 + 18 * U, 12.5f * U, CHex(0xFFD048, Alpha), true, 1.f);
        AddBtn(DX + DeckW - 148 * U, Y0 + 6 * U, 64 * U, 24 * U, TEXT("DOUBLE"), false, CHex(0xD946EF),
               Act_InstantDouble, D, 0, 10.f);
        AddBtn(DX + DeckW - 78 * U, Y0 + 6 * U, 66 * U, 24 * U, TEXT("LOAD"), false, CHex(0x3B82F6), Act_LoadTrack, D,
               0, 10.5f);

        // Top mode toggles row: PFL, KEY LOCK, SLIP, QUANTIZE, TEMPO RANGE, SYNC
        const float Row1Y = Y0 + 38 * U;
        AddBtn(DX + 14 * U, Row1Y, 62 * U, 26 * U, TEXT("PFL"), V.bCuePfl.load(), CHex(0xFF9F1C), Act_Pfl, D);
        AddBtn(DX + 82 * U, Row1Y, 76 * U, 26 * U, TEXT("KEY LOCK"), V.bKeyLock.load(), CHex(0x38D47A), Act_KeyLock, D,
               0, 10.f);
        AddBtn(DX + 164 * U, Row1Y, 58 * U, 26 * U, TEXT("SLIP"), V.bSlipMode.load(), CHex(0xFF4268), Act_Slip, D);
        AddBtn(DX + 228 * U, Row1Y, 62 * U, 26 * U, TEXT("QUANT"), Deck->bQuantize[D], CHex(0x3C9EFF), Act_Quantize, D,
               0, 10.f);
        AddBtn(DX + 296 * U, Row1Y, 76 * U, 26 * U,
               UTF8_TO_TCHAR(FBoothSettingsData::TempoRangeLabel(Deck->TempoRangeIndex)), false, CHex(0x4E64A8),
               Act_TempoRange, D, 0, 10.f);
        AddBtn(DX + 378 * U, Row1Y, 78 * U, 26 * U, TEXT("SYNC"), false, CHex(0xFF9F1C), Act_Sync, D);

        // Loop & Beatjump strip
        const float Row2Y = Y0 + 72 * U;
        AddBtn(DX + 14 * U, Row2Y, 42 * U, 26 * U, TEXT("IN"), false, CHex(0xFFB82E), Act_LoopIn, D);
        AddBtn(DX + 60 * U, Row2Y, 46 * U, 26 * U, TEXT("OUT"), false, CHex(0xFFB82E), Act_LoopOut, D);
        AddBtn(DX + 110 * U, Row2Y, 82 * U, 26 * U, FString::Printf(TEXT("LOOP %.4g"), Deck->LoopBeats[D]),
               V.bLoopActive.load(), CHex(0x2EE676), Act_LoopToggle, D, 0, 10.f);
        AddBtn(DX + 196 * U, Row2Y, 34 * U, 26 * U, TEXT("1/2"), false, CHex(0x3C9EFF), Act_LoopHalve, D, 0, 10.f);
        AddBtn(DX + 234 * U, Row2Y, 34 * U, 26 * U, TEXT("2X"), false, CHex(0x3C9EFF), Act_LoopDouble, D, 0, 10.f);
        AddBtn(DX + 274 * U, Row2Y, 48 * U, 26 * U, TEXT("ROLL"), V.bLoopRoll.load(), CHex(0xD946EF), Act_LoopRoll, D,
               0, 10.f);
        AddBtn(DX + 328 * U, Row2Y, 34 * U, 26 * U, TEXT("<<"), false, CHex(0x3C9EFF), Act_BeatjumpMinus, D, 0, 10.5f);
        AddBtn(DX + 366 * U, Row2Y, 52 * U, 26 * U, FString::Printf(TEXT("BJ %.0f"), Deck->BeatjumpBeats[D]), false,
               CHex(0x3C9EFF), Act_BeatjumpStep, D, 0, 10.f);
        AddBtn(DX + 422 * U, Row2Y, 34 * U, 26 * U, TEXT(">>"), false, CHex(0x3C9EFF), Act_BeatjumpPlus, D, 0, 10.5f);

        // Two-Zone Jog Wheel: Outer Nudge Rim + Inner Scratch Platter
        const float JogR = 104 * U;
        const float RimInnerR = JogR * 0.72f;
        const FVector2D JogCenter(DX + 162 * U, Y0 + 230 * U);
        const FBox2D JogBox(JogCenter - FVector2D(JogR, JogR), JogCenter + FVector2D(JogR, JogR));
        const float MouseDist = float(FVector2D::Distance(Mouse, JogCenter));
        const bool bJogOver = MouseDist <= JogR;
        const bool bOverPlatter = bJogOver && MouseDist < RimInnerR;
        const bool bOverRim = bJogOver && MouseDist >= RimInnerR;
        // Outer metallic nudge rim
        Hud->Box(JogCenter.X - JogR, JogCenter.Y - JogR, JogR * 2.f, JogR * 2.f,
                 CHex(bOverRim ? 0x3D4966 : 0x262D3F, 0.96f * Alpha), JogR);
        // Inner dark touch-sensitive scratch platter
        Hud->Box(JogCenter.X - RimInnerR, JogCenter.Y - RimInnerR, RimInnerR * 2.f, RimInnerR * 2.f,
                 CHex(bOverPlatter || V.bHand.load() ? 0x161D2E : 0x0B0D14, 0.98f * Alpha), RimInnerR);
        const float RingR = JogR * 0.56f;
        Hud->Box(JogCenter.X - RingR, JogCenter.Y - RingR, RingR * 2.f, RingR * 2.f,
                 (V.bHand.load() ? CHex(0xFF4268, 0.55f * Alpha)
                  : bPlaying     ? CHex(0x1E6FFF, 0.35f * Alpha)
                                 : CHex(0x282E3F, 0.55f * Alpha)),
                 RingR);
        const float JogAngle = FMath::DegreesToRadians(float(FMath::Fmod(Deck->Heard(D) * 200.0, 360.0)));
        const FVector2D NeedleEnd =
            JogCenter + FVector2D(FMath::Sin(JogAngle), -FMath::Cos(JogAngle)) * (RimInnerR * 0.94f);
        if (UCanvas* C = Hud->Paper())
        {
            FCanvasLineItem Line(JogCenter, NeedleEnd);
            Line.SetColor(CHex(bPlaying ? 0xFF3344 : 0xDCE2F2, Alpha));
            Line.LineThickness = FMath::Max(2.5f, 3.5f * U);
            C->DrawItem(Line);
        }
        Hud->Say(FString::Printf(TEXT("%+.2f%%"), (V.Tempo.load() - 1.f) * 100.f), JogCenter.X, JogCenter.Y - 6 * U,
                 14.5f * U, CHex(0xF4F6FF, Alpha), true, 0.5f);
        const TCHAR* ZoneHint = V.bHand.load()  ? TEXT("SCRATCH")
                                : bOverPlatter  ? TEXT("SCRATCH")
                                : bOverRim      ? TEXT("NUDGE RIM")
                                                : TEXT("PLATTER / RIM");
        Hud->Say(ZoneHint, JogCenter.X, JogCenter.Y + 14 * U, 9.5f * U,
                 bOverPlatter || V.bHand.load() ? CHex(0xFF7B93, Alpha)
                 : bOverRim                     ? CHex(0x52FF9A, Alpha)
                                                : CHex(0x7E8AA6, Alpha),
                 true, 0.5f);
        Controls.Add({JogBox, EControlKind::Jog, Act_JogPlatter, D, 0, 0.f, 0.f});

        // Hold-and-Release Pitch Bend (- / +) beside jog
        AddBtn(DX + 286 * U, Y0 + 130 * U, 56 * U, 32 * U, TEXT("BEND-"), Deck->HoldBendDir[D] < 0, CHex(0x3C9EFF),
               Act_BendMinus, D, 0, 10.f);
        AddBtn(DX + 286 * U, Y0 + 168 * U, 56 * U, 32 * U, TEXT("BEND+"), Deck->HoldBendDir[D] > 0, CHex(0x3C9EFF),
               Act_BendPlus, D, 0, 10.f);

        // Tempo Fader (right side of deck)
        const float TFx = DX + 382 * U;
        const float TFy = Y0 + 124 * U;
        const float TFw = 46 * U;
        const float TFh = 200 * U;
        const float TempoNorm =
            FMath::Clamp(0.5f + (V.Tempo.load() - 1.f) / (2.f * FMath::Max(0.01f, Deck->TempoRange)), 0.f, 1.f);
        Hud->Box(TFx + TFw * 0.5f - 3 * U, TFy, 6 * U, TFh, CHex(0x22283A, Alpha), 3 * U);
        Hud->Box(TFx + 8 * U, TFy + TFh * 0.5f - 1 * U, TFw - 16 * U, 2 * U, CHex(0x52FF9A, 0.6f * Alpha), 1.f);
        const float KnobY = TFy + TempoNorm * (TFh - 22 * U);
        Hud->Box(TFx + 4 * U, KnobY, TFw - 8 * U, 22 * U, CHex(0xDCE4F8, Alpha), 4 * U);
        Hud->Say(TEXT("TEMPO"), TFx + TFw * 0.5f, TFy + TFh + 14 * U, 10.5f * U, CHex(0x98A2B8, Alpha), false, 0.5f);
        Controls.Add({FBox2D(FVector2D(TFx, TFy), FVector2D(TFx + TFw, TFy + TFh)), EControlKind::VFader,
                      Act_TempoFader, D, 0, TempoNorm, 0.5f});

        // Transport buttons: CUE (hold-aware) and PLAY/PAUSE
        AddBtn(DX + 18 * U, Y0 + 356 * U, 84 * U, 52 * U, TEXT("CUE"),
               (Holds.bHoldCue && Holds.HoldCueDeck == D) || (!bPlaying && Deck->On[D] != nullptr), CHex(0xFF9F1C),
               Act_Cue, D, 0, 14.f);
        AddBtn(DX + 112 * U, Y0 + 356 * U, 104 * U, 52 * U, bPlaying ? TEXT("PAUSE") : TEXT("PLAY"), bPlaying,
               CHex(0x2EE676), Act_Play, D, 0, 14.f);

        // Hot Cue Pads 1..8 (2 rows x 4 columns at bottom)
        const float PadW = (DeckW - 28 * U - 18 * U) / 4.f;
        const float PadH = 44 * U;
        for (int32 Slot = 0; Slot < ABoothDeck::NumHotCues; ++Slot)
        {
            const int32 Row = Slot / 4;
            const int32 Col = Slot % 4;
            const float PX = DX + 14 * U + Col * (PadW + 6 * U);
            const float PY = Y0 + 422 * U + Row * (PadH + 6 * U);
            const auto& HC = Deck->HotCues[D][Slot];
            const bool bSet = HC.TimeSec >= 0.0;
            const FString PadLabel = bSet ? FString::Printf(TEXT("%s %02d:%02d"), *HC.Label, int32(HC.TimeSec) / 60,
                                                            int32(HC.TimeSec) % 60)
                                          : FString::Printf(TEXT("CUE %s"), *HC.Label);
            AddBtn(PX, PY, PadW, PadH, PadLabel, bSet, HC.Color, Act_HotCue, D, Slot, 11.f);
        }
    }

    // ---- Draw Center Mixer + Resonance + Crossfader Curve + Beat FX Strip
    const float MX = X0 + DeckW + 12 * U;
    Hud->Box(MX - 2 * U, Y0 - 2 * U, MixerW + 4 * U, ConsoleH + 4 * U, CHex(0x283044, 0.85f * Alpha), 10 * U);
    Hud->Box(MX, Y0, MixerW, ConsoleH, CHex(0x10131E, 0.96f * Alpha), 8 * U);
    Hud->Say(TEXT("CLUB MIXER"), MX + MixerW * 0.5f, Y0 + 18 * U, 13 * U, CHex(0xB4C0DA, Alpha), true, 0.5f);

    for (int32 D = 0; D < 2; ++D)
    {
        const FBoothVoice& V = Deck->Audio->Deck[D];
        const float CX = MX + (D == 0 ? 72 * U : MixerW - 72 * U);
        const float KR = 17 * U;
        AddKnob(FVector2D(CX, Y0 + 52 * U), KR, InvKnob(V.Trim.load()), 0.5f, TEXT("TRIM"), CHex(0xF0F4FF), Act_Trim,
                D);
        AddKnob(FVector2D(CX, Y0 + 106 * U), KR, InvKnob(V.High.load()), 0.5f, TEXT("HIGH"), CHex(0x3C9EFF), Act_High,
                D);
        AddBtn(CX + (D == 0 ? 27 * U : -53 * U), Y0 + 96 * U, 26 * U, 20 * U, TEXT("K"), V.bKillHigh.load(),
               CHex(0xFF3344), Act_KillHigh, D, 0, 10.f);
        AddKnob(FVector2D(CX, Y0 + 160 * U), KR, InvKnob(V.Mid.load()), 0.5f, TEXT("MID"), CHex(0xFFB82E), Act_Mid, D);
        AddBtn(CX + (D == 0 ? 27 * U : -53 * U), Y0 + 150 * U, 26 * U, 20 * U, TEXT("K"), V.bKillMid.load(),
               CHex(0xFF3344), Act_KillMid, D, 0, 10.f);
        AddKnob(FVector2D(CX, Y0 + 214 * U), KR, InvKnob(V.Low.load()), 0.5f, TEXT("LOW"), CHex(0x2EE676), Act_Low, D);
        AddBtn(CX + (D == 0 ? 27 * U : -53 * U), Y0 + 204 * U, 26 * U, 20 * U, TEXT("K"), V.bKillLow.load(),
               CHex(0xFF3344), Act_KillLow, D, 0, 10.f);

        // Sound Color FX knob + Resonance mini-knob + Mode badge
        const int32 CMode = V.ColorFxMode.load();
        AddKnob(FVector2D(CX - (D == 0 ? 12 * U : -12 * U), Y0 + 272 * U), KR + 1 * U, InvColor(V.Color.load()), 0.5f,
                TEXT("COLOR"), CHex(0xD946EF), Act_ColorKnob, D);
        AddKnob(FVector2D(CX + (D == 0 ? 32 * U : -32 * U), Y0 + 272 * U), 13 * U, V.ColorRes.load(), 0.35f,
                TEXT("RES"), CHex(0xFF9F1C), Act_ColorRes, D);
        AddBtn(CX - 38 * U, Y0 + 306 * U, 76 * U, 22 * U, UTF8_TO_TCHAR(BoothFxRack::ColorFxName(CMode)), CMode > 0,
               CHex(0xD946EF), Act_ColorMode, D, 0, 9.5f);

        // Channel Fader + live level meter
        const float Fx = CX - 18 * U;
        const float Fy = Y0 + 338 * U;
        const float Fw = 36 * U;
        const float Fh = 114 * U;
        const float FVal = FMath::Clamp(V.Fader.load(), 0.f, 1.f);
        Hud->Box(Fx + Fw * 0.5f - 2.5f * U, Fy, 5 * U, Fh, CHex(0x22283A, Alpha), 2.5f * U);
        const float CapY = Fy + (1.f - FVal) * (Fh - 18 * U);
        Hud->Box(Fx + 3 * U, CapY, Fw - 6 * U, 18 * U, CHex(0xEEF2FF, Alpha), 3 * U);
        Controls.Add({FBox2D(FVector2D(Fx, Fy), FVector2D(Fx + Fw, Fy + Fh)), EControlKind::VFader, Act_ChannelFader, D,
                      0, FVal, 1.f});
        DrawMeterBar(Hud, CX + (D == 0 ? 28 * U : -38 * U), Fy, 10 * U, Fh, D == 0 ? Deck->Meters.R : Deck->Meters.G,
                     Alpha);
    }

    // Center Column: Master + Meters + Headphones + Beat FX (Deck = -1 so center controls never change ActiveDeck)
    const float MidX = MX + MixerW * 0.5f;
    AddKnob(FVector2D(MidX - 46 * U, Y0 + 62 * U), 20 * U, FMath::Clamp(Deck->Audio->Master.load() / 1.25f, 0.f, 1.f),
            0.8f, TEXT("MASTER"), CHex(0xFF4268), Act_MasterKnob, -1);
    DrawMeterBar(Hud, MidX + 18 * U, Y0 + 38 * U, 10 * U, 64 * U, Deck->Meters.B, Alpha);
    DrawMeterBar(Hud, MidX + 32 * U, Y0 + 38 * U, 10 * U, 64 * U, Deck->Meters.A, Alpha);

    Hud->Say(TEXT("HEADPHONES"), MidX, Y0 + 122 * U, 10.5f * U, CHex(0x98A2B8, Alpha), true, 0.5f);
    AddKnob(FVector2D(MidX - 46 * U, Y0 + 154 * U), 16 * U, Deck->Audio->CueMix.load(), 0.f, TEXT("CUE/MST"),
            CHex(0xFF9F1C), Act_CueMix, -1);
    AddKnob(FVector2D(MidX + 46 * U, Y0 + 154 * U), 16 * U, FMath::Clamp(Deck->Audio->CueGain.load() / 1.5f, 0.f, 1.f),
            0.57f, TEXT("LEVEL"), CHex(0xFF9F1C), Act_CueGain, -1);
    AddBtn(MidX - 52 * U, Y0 + 190 * U, 104 * U, 24 * U,
           Deck->Audio->bSplitCue.load() ? TEXT("SPLIT CUE: ON") : TEXT("SPLIT CUE"), Deck->Audio->bSplitCue.load(),
           CHex(0xFF9F1C), Act_SplitCue, -1, 0, 10.f);

    // Beat FX Unit with live wet/dry & routing banner
    const int32 FxType = Deck->Audio->BeatFxType.load();
    const int32 FxTarget = Deck->Audio->BeatFxTarget.load();
    const int32 FxDiv = Deck->Audio->BeatFxDivIdx.load();
    const bool bFxOn = Deck->Audio->bBeatFxOn.load();
    static const TCHAR* TargetLabels[3] = {TEXT("DECK 1"), TEXT("DECK 2"), TEXT("MASTER")};
    Hud->Box(MidX - 110 * U, Y0 + 224 * U, 220 * U, 206 * U,
             bFxOn ? CHex(0x13223A, 0.96f * Alpha) : CHex(0x141826, 0.96f * Alpha), 6 * U);
    Hud->Say(FString::Printf(TEXT("BEAT FX  [%s  %d%%]"), TargetLabels[FMath::Clamp(FxTarget, 0, 2)],
                             FMath::RoundToInt(Deck->Audio->BeatFxDepth.load() * 100.f)),
             MidX, Y0 + 238 * U, 10.5f * U, bFxOn ? CHex(0x52FF9A, Alpha) : CHex(0x3C9EFF, Alpha), true, 0.5f);
    AddBtn(MidX - 98 * U, Y0 + 254 * U, 196 * U, 26 * U, UTF8_TO_TCHAR(BoothFxRack::BeatFxName(FxType)), false,
           CHex(0x3C9EFF), Act_BeatFxType, -1, 0, 11.5f);
    AddBtn(MidX - 98 * U, Y0 + 286 * U, 94 * U, 24 * U, TargetLabels[FMath::Clamp(FxTarget, 0, 2)], false,
           CHex(0x3C9EFF), Act_BeatFxTarget, -1, 0, 10.f);
    AddBtn(MidX + 4 * U, Y0 + 286 * U, 94 * U, 24 * U,
           FString::Printf(TEXT("%s BEAT"), UTF8_TO_TCHAR(BoothFxRack::BeatDivisionLabel(FxDiv))), false,
           CHex(0x3C9EFF), Act_BeatFxDiv, -1, 0, 10.f);
    AddKnob(FVector2D(MidX - 48 * U, Y0 + 354 * U), 20 * U, Deck->Audio->BeatFxDepth.load(), 0.5f, TEXT("WET/DRY"),
            CHex(0x3C9EFF), Act_BeatFxDepth, -1);
    AddBtn(MidX + 6 * U, Y0 + 334 * U, 92 * U, 44 * U, bFxOn ? TEXT("FX ON") : TEXT("FX OFF"), bFxOn, CHex(0x3C9EFF),
           Act_BeatFxToggle, -1, 0, 12.5f);

    // Crossfader + Crossfader Curve Selector
    const float CFw = 240 * U;
    const float CFh = 36 * U;
    const float CFx = MidX - CFw * 0.5f;
    const float CFy = Y0 + ConsoleH - 52 * U;
    const float Cross = FMath::Clamp(Deck->GetCrossAt(), 0.f, 1.f);
    Hud->Box(CFx, CFy + CFh * 0.5f - 3 * U, CFw, 6 * U, CHex(0x22283A, Alpha), 3 * U);
    Hud->Box(MidX - 1 * U, CFy + 4 * U, 2 * U, CFh - 8 * U, CHex(0x6E7A96, Alpha), 1.f);
    Hud->Box(CFx + Cross * (CFw - 24 * U), CFy + 4 * U, 24 * U, CFh - 8 * U, CHex(0xEEF2FF, Alpha), 4 * U);
    Hud->Say(TEXT("CROSSFADER"), MidX - 42 * U, CFy - 12 * U, 10 * U, CHex(0x98A2B8, Alpha), false, 0.5f);
    AddBtn(MidX + 22 * U, CFy - 23 * U, 96 * U, 20 * U,
           UTF8_TO_TCHAR(BoothDsp::CrossfaderCurveLabel(Deck->CrossfaderCurve)), false, CHex(0x3C9EFF), Act_CrossCurve,
           -1, 0, 9.5f);
    Controls.Add({FBox2D(FVector2D(CFx, CFy), FVector2D(CFx + CFw, CFy + CFh)), EControlKind::HFader, Act_Crossfader, -1,
                  0, Cross, 0.5f});

    // ---- Populate Live Numeric Readout in Top Bar (Active Drag or Hovered Continuous Control)
    FString Readout;
    if (Holds.bDragging)
        Readout = FormatReadout(Deck, ActiveDrag);
    else
    {
        for (int32 I = Controls.Num() - 1; I >= 0; --I)
        {
            if (Controls[I].Kind != EControlKind::Button && Controls[I].Box.IsInside(Mouse))
            {
                Readout = FormatReadout(Deck, Controls[I]);
                break;
            }
        }
    }
    if (Readout.IsEmpty())
        Readout =
            TEXT("CONSOLE MODE  |  Drag/Scroll controls  |  Shift+Drag = 4x fine  |  Double-click = Reset  |  F/ESC = Stand Up");
    Hud->Say(Readout, X0 + (TotalW - 116 * U) * 0.5f, Y0 - 18 * U, 11.5f * U,
             Holds.bDragging ? CHex(0xFFD048, Alpha) : CHex(0xB8C6E0, Alpha), Holds.bDragging, 0.5f);

    // ---- Toggleable Keyboard Shortcut Cheatsheet Overlay
    if (bShowHelp)
        DrawHelpOverlay(Hud, W, H, U, Alpha);
}

void FBoothConsole::ApplyContinuous(const UObject* World, const FControlHit& C, float Norm)
{
    ABoothDeck* Deck = ABoothDeck::Get(World);
    if (!Deck || !Deck->Audio)
        return;
    Norm = FMath::Clamp(Norm, 0.f, 1.f);
    Deck->Touched();
    switch (C.Action)
    {
    case Act_TempoFader:
        Deck->Turn(C.Deck, "tempo", Norm);
        break;
    case Act_Trim:
        Deck->Turn(C.Deck, "trim", Norm);
        break;
    case Act_High:
        Deck->Turn(C.Deck, "high", Norm);
        break;
    case Act_Mid:
        Deck->Turn(C.Deck, "mid", Norm);
        break;
    case Act_Low:
        Deck->Turn(C.Deck, "low", Norm);
        break;
    case Act_ColorKnob:
        Deck->Turn(C.Deck, "filter", Norm);
        break;
    case Act_ColorRes:
        Deck->SetColorResonance(C.Deck, Norm);
        break;
    case Act_ChannelFader:
        Deck->Turn(C.Deck, "fader", Norm);
        break;
    case Act_Crossfader:
        Deck->Turn(0, "cross", Norm);
        break;
    case Act_MasterKnob:
        Deck->Turn(0, "master", Norm);
        break;
    case Act_CueMix:
        Deck->SetCueMix(Norm);
        break;
    case Act_CueGain:
        Deck->SetCueGain(Norm * 1.5f);
        break;
    case Act_BeatFxDepth:
        Deck->Audio->BeatFxDepth = Norm;
        break;
    case Act_RmxSceneDepth:
        Deck->Audio->RmxSceneDepth = Norm;
        break;
    case Act_RmxSceneSub:
        Deck->Audio->RmxSceneSub = Norm;
        break;
    case Act_RmxIsoLow:
        Deck->Audio->RmxIsoLow = Norm;
        break;
    case Act_RmxIsoMid:
        Deck->Audio->RmxIsoMid = Norm;
        break;
    case Act_RmxIsoHigh:
        Deck->Audio->RmxIsoHigh = Norm;
        break;
    case Act_RmxXPadPitch:
        Deck->Audio->RmxXPadPitch = (Norm - 0.5f) * 24.f;
        break;
    case Act_RmxXPad:
        Deck->Audio->RmxXPadPos = Norm;
        break;
    default:
        break;
    }
}

void FBoothConsole::TriggerButton(const UObject* World, const FControlHit& C, bool bRightButton, bool bShift)
{
    if (C.Action == Act_ToggleHelp)
    {
        ToggleHelp();
        return;
    }
    ABoothDeck* Deck = ABoothDeck::Get(World);
    if (!Deck || !Deck->Audio)
        return;
    if (C.Deck >= 0)
        Deck->ActiveDeck = C.Deck;
    switch (C.Action)
    {
    case Act_Play:
        Deck->Touched();
        Deck->Play(C.Deck);
        break;
    case Act_Cue:
        Deck->Touched();
        Deck->Cue(C.Deck, true);
        Holds.bHoldCue = true;
        Holds.HoldCueDeck = C.Deck;
        break;
    case Act_Sync:
        Deck->Touched();
        Deck->Sync(C.Deck);
        break;
    case Act_KeyLock:
        Deck->SetKeyLock(C.Deck, !Deck->Audio->Deck[C.Deck].bKeyLock.load());
        break;
    case Act_TempoRange:
        Deck->SetTempoRangeIndex((Deck->TempoRangeIndex + 1) % 4);
        break;
    case Act_BendMinus:
        Deck->SetPitchBendHold(C.Deck, -1);
        Holds.bHoldBend = true;
        Holds.HoldBendDeck = C.Deck;
        break;
    case Act_BendPlus:
        Deck->SetPitchBendHold(C.Deck, 1);
        Holds.bHoldBend = true;
        Holds.HoldBendDeck = C.Deck;
        break;
    case Act_HotCue:
        if (bRightButton || bShift)
            Deck->ClearHotCue(C.Deck, C.Arg);
        else
            Deck->TriggerHotCue(C.Deck, C.Arg);
        break;
    case Act_LoopIn:
        Deck->LoopIn(C.Deck);
        break;
    case Act_LoopOut:
        Deck->LoopOut(C.Deck);
        break;
    case Act_LoopToggle:
        Deck->LoopToggle(C.Deck);
        break;
    case Act_LoopHalve:
        Deck->LoopHalve(C.Deck);
        break;
    case Act_LoopDouble:
        Deck->LoopDouble(C.Deck);
        break;
    case Act_LoopRoll:
        Holds.HoldRollBeats = FMath::Clamp(Deck->LoopBeats[C.Deck], 0.125f, 4.f);
        Deck->LoopRoll(C.Deck, Holds.HoldRollBeats, true);
        Holds.bHoldRoll = true;
        Holds.HoldRollDeck = C.Deck;
        break;
    case Act_BeatjumpMinus:
        Deck->Beatjump(C.Deck, -Deck->BeatjumpBeats[C.Deck]);
        break;
    case Act_BeatjumpPlus:
        Deck->Beatjump(C.Deck, Deck->BeatjumpBeats[C.Deck]);
        break;
    case Act_BeatjumpStep:
    {
        static const float Steps[5] = {1.f, 4.f, 8.f, 16.f, 32.f};
        int32 Next = 0;
        for (int32 I = 0; I < 5; ++I)
            if (FMath::IsNearlyEqual(Deck->BeatjumpBeats[C.Deck], Steps[I], 0.1f))
                Next = (I + 1) % 5;
        Deck->BeatjumpBeats[C.Deck] = Steps[Next];
        break;
    }
    case Act_Slip:
        Deck->SetSlip(C.Deck, !Deck->Audio->Deck[C.Deck].bSlipMode.load());
        break;
    case Act_Quantize:
        Deck->SetQuantize(C.Deck, !Deck->bQuantize[C.Deck]);
        break;
    case Act_Pfl:
        Deck->SetCuePfl(C.Deck, !Deck->Audio->Deck[C.Deck].bCuePfl.load());
        break;
    case Act_InstantDouble:
        Deck->InstantDouble(C.Deck);
        break;
    case Act_LoadTrack:
        PendingLoadDeck = C.Deck;
        if (FBoothMenu* Menu = ABoothHud::Menu(World))
            Menu->Open(true);
        break;
    case Act_KillLow:
        Deck->SetEqKill(C.Deck, 0, !Deck->Audio->Deck[C.Deck].bKillLow.load());
        break;
    case Act_KillMid:
        Deck->SetEqKill(C.Deck, 1, !Deck->Audio->Deck[C.Deck].bKillMid.load());
        break;
    case Act_KillHigh:
        Deck->SetEqKill(C.Deck, 2, !Deck->Audio->Deck[C.Deck].bKillHigh.load());
        break;
    case Act_ColorMode:
        Deck->SetColorFxMode(C.Deck, (Deck->Audio->Deck[C.Deck].ColorFxMode.load() + 1) %
                                         static_cast<int32>(BoothFxRack::EColorFxMode::Count));
        break;
    case Act_SplitCue:
        Deck->SetSplitCue(!Deck->Audio->bSplitCue.load());
        break;
    case Act_CrossCurve:
        Deck->SetCrossfaderCurve((Deck->CrossfaderCurve + 1) %
                                 static_cast<int32>(BoothDsp::ECrossfaderCurve::Count));
        FBoothSettings::Get().Data.CrossfaderCurve = Deck->CrossfaderCurve;
        FBoothSettings::Get().Save();
        break;
    case Act_BeatFxToggle:
        Deck->ToggleBeatFx();
        break;
    case Act_BeatFxType:
        Deck->Audio->BeatFxType =
            (Deck->Audio->BeatFxType.load() + 1) % static_cast<int32>(BoothFxRack::EBeatFxType::Count);
        break;
    case Act_BeatFxTarget:
        Deck->Audio->BeatFxTarget = (Deck->Audio->BeatFxTarget.load() + 1) % 3;
        break;
    case Act_BeatFxDiv:
        Deck->Audio->BeatFxDivIdx = (Deck->Audio->BeatFxDivIdx.load() + 1) % BoothFxRack::NumBeatDivisions;
        break;
    case Act_RmxSceneMode:
        Deck->Audio->RmxSceneMode =
            (Deck->Audio->RmxSceneMode.load() + 1) % static_cast<int32>(BoothFxRack::ERmxSceneMode::Count);
        break;
    case Act_RmxIsoMode:
        Deck->Audio->RmxIsoMode =
            (Deck->Audio->RmxIsoMode.load() + 1) % static_cast<int32>(BoothFxRack::ERmxIsoMode::Count);
        break;
    case Act_RmxXPadVoice:
        Deck->Audio->RmxXPadVoice =
            (Deck->Audio->RmxXPadVoice.load() + 1) % static_cast<int32>(BoothFxRack::ERmxXPadVoice::Count);
        break;
    case Act_RmxReleaseMode:
        Deck->Audio->RmxReleaseMode =
            (Deck->Audio->RmxReleaseMode.load() + 1) % static_cast<int32>(BoothFxRack::ERmxReleaseMode::Count);
        break;
    case Act_RmxReleaseFx:
        Holds.bHoldRmxReleaseFx = true;
        Deck->Audio->bRmxReleaseHeld = true;
        break;
    default:
        break;
    }
}

bool FBoothConsole::HandleMouseDown(const UObject* World, FVector2D Mouse, bool bRightButton, bool bShift,
                                    bool bDoubleClick)
{
    if (!bVisible)
        return false;

    if (IsUsing3D(World))
    {
        F3DRayHit Hit;
        if (!Raycast3D(World, Mouse, Hit) || !Hit.bZoneHit)
            return false;
        ABoothDeck* Deck = ABoothDeck::Get(World);
        if (!Deck || !Deck->Audio)
            return false;
        if (Hit.Zone.Action == BoothConsoleMath::EControlZoneAction::CdjScreen)
        {
            if (bRightButton)
                return false;
            ABoothScreens* Sc = ABoothScreens::Get(World);
            const int32 D = Hit.Zone.Deck >= 0 ? (Hit.Zone.Deck & 1) : 0;
            Deck->ActiveDeck = D;
            const BoothConsoleMath::ECdjScreenTab Tab =
                Sc ? Sc->GetDeckScreenTab(D) : BoothConsoleMath::ECdjScreenTab::Perform;
            BoothConsoleMath::FCdjScreenRect Rect;
            if (!BoothConsoleMath::HitTestCdjScreen(Tab, Hit.Zone.LocalU, Hit.Zone.LocalV, Rect))
                return true;
            using Btn = BoothConsoleMath::ECdjScreenButton;
            switch (Rect.Id)
            {
            case Btn::TabPerform:
                if (Sc) Sc->SetDeckScreenTab(D, BoothConsoleMath::ECdjScreenTab::Perform);
                break;
            case Btn::TabPrefs:
                if (Sc) Sc->SetDeckScreenTab(D, BoothConsoleMath::ECdjScreenTab::Prefs);
                break;
            case Btn::TabBrowse:
            case Btn::PrefOpenBrowse:
            case Btn::BrowseOpenLibrary:
                PendingLoadDeck = D;
                if (FBoothMenu* Menu = ABoothHud::Menu(World))
                    Menu->Open(true);
                break;
            case Btn::PerfKeyLock:
            case Btn::PrefKeyLock:
                Deck->SetKeyLock(D, !Deck->Audio->Deck[D].bKeyLock.load());
                break;
            case Btn::PerfSlip:
                Deck->SetSlip(D, !Deck->Audio->Deck[D].bSlipMode.load());
                break;
            case Btn::PerfQuantize:
            case Btn::PrefQuantize:
                Deck->SetQuantize(D, !Deck->bQuantize[D]);
                break;
            case Btn::PerfPfl:
                Deck->SetCuePfl(D, !Deck->Audio->Deck[D].bCuePfl.load());
                break;
            case Btn::PerfColorFx:
            case Btn::PrefFilterMode:
                Deck->SetColorFxMode(D, (Deck->Audio->Deck[D].ColorFxMode.load() + 1) %
                                            static_cast<int32>(BoothFxRack::EColorFxMode::Count));
                break;
            case Btn::PerfBeatFx:
                Deck->ToggleBeatFx();
                break;
            case Btn::PrefCueRouting:
            {
                auto& Cfg = FBoothSettings::Get().Data;
                Cfg.AudioOutputMode = (Cfg.AudioOutputMode + 1) % 3;
                FBoothSettings::Get().Save();
                FBoothSettings::Get().Apply(World);
                break;
            }
            case Btn::PrefSplitCue:
                Deck->SetSplitCue(!Deck->Audio->bSplitCue.load());
                break;
            case Btn::PrefCueMixDown:
                Deck->SetCueMix(FMath::Clamp(Deck->Audio->CueMix.load() - 0.1f, 0.f, 1.f));
                break;
            case Btn::PrefCueMixUp:
                Deck->SetCueMix(FMath::Clamp(Deck->Audio->CueMix.load() + 0.1f, 0.f, 1.f));
                break;
            case Btn::PrefFilterRes:
            {
                const float Cur = Deck->Audio->Deck[D].ColorRes.load();
                const float Next = Cur < 0.3f ? 0.35f : (Cur < 0.6f ? 0.65f : (Cur < 0.85f ? 0.90f : 0.15f));
                Deck->SetColorResonance(D, Next);
                break;
            }
            case Btn::PrefTempoRange:
                Deck->SetTempoRangeIndex((Deck->TempoRangeIndex + 1) % 4);
                break;
            case Btn::PrefCrossCurve:
                Deck->SetCrossfaderCurve((Deck->CrossfaderCurve + 1) %
                                         static_cast<int32>(BoothDsp::ECrossfaderCurve::Count));
                FBoothSettings::Get().Data.CrossfaderCurve = Deck->CrossfaderCurve;
                FBoothSettings::Get().Save();
                break;
            default:
                break;
            }
            if (Sc)
                Sc->MarkScreenDirty(D);
            return true;
        }
        const FControlHit C = MakeControlHitFrom3D(Deck, Hit.Zone);
        if (bRightButton && C.Action != Act_HotCue)
            return false;
        if (C.Kind == EControlKind::Button)
        {
            TriggerButton(World, C, bRightButton, bShift);
            return true;
        }
        if (C.Kind == EControlKind::Jog)
        {
            if (C.Deck >= 0)
                Deck->ActiveDeck = C.Deck;
            Deck->Touched();
            Holds.bHoldJogTop = (Hit.Zone.Kind == BoothConsoleMath::EControlZoneKind::JogScratch);
            Holds.HoldJogDeck = C.Deck >= 0 ? C.Deck : 0;
            if (Holds.bHoldJogTop)
                Deck->Hand(Holds.HoldJogDeck, true);
            Holds.bDragging = true;
            bDragging3D = true;
            ActiveDrag = C;
            ActiveDrag3D = Hit;
            DragStartMouse = LastMouse = Mouse;
            return true;
        }
        if (bDoubleClick && C.Action != Act_RmxXPad)
        {
            ApplyContinuous(World, C, C.DefaultValue);
            return true;
        }
        if (C.Action == Act_RmxXPad)
        {
            Holds.bHoldRmxXPad = true;
            Deck->Audio->bRmxXPadOn = true;
            DragAccumValue = C.Value;
            ApplyContinuous(World, C, DragAccumValue);
        }
        else
        {
            DragAccumValue = C.Value;
        }
        if (C.Deck >= 0)
            Deck->ActiveDeck = C.Deck;
        Holds.bDragging = true;
        bDragging3D = true;
        ActiveDrag = C;
        ActiveDrag3D = Hit;
        DragStartMouse = LastMouse = Mouse;
        return true;
    }

    for (int32 I = Controls.Num() - 1; I >= 0; --I)
    {
        const FControlHit& C = Controls[I];
        if (!C.Box.IsInside(Mouse))
            continue;
        if (bRightButton && C.Action != Act_HotCue)
            return false; // Allow right-click drag anywhere outside Hot Cue pads to pan console focus
        if (C.Kind == EControlKind::Button)
        {
            TriggerButton(World, C, bRightButton, bShift);
            return true;
        }
        if (C.Kind == EControlKind::Jog)
        {
            const float Dist = float(FVector2D::Distance(Mouse, C.Box.GetCenter()));
            const float MaxR = float(C.Box.GetExtent().X);
            if (Dist > MaxR)
                continue;
            if (ABoothDeck* Deck = ABoothDeck::Get(World))
            {
                if (C.Deck >= 0)
                    Deck->ActiveDeck = C.Deck;
                Deck->Touched();
                Holds.bHoldJogTop = Dist < MaxR * 0.72f;
                Holds.HoldJogDeck = C.Deck;
                if (Holds.bHoldJogTop)
                    Deck->Hand(C.Deck, true);
            }
            Holds.bDragging = true;
            bDragging3D = false;
            ActiveDrag = C;
            DragStartMouse = LastMouse = Mouse;
            return true;
        }
        if (bDoubleClick)
        {
            ApplyContinuous(World, C, C.DefaultValue);
            return true;
        }
        Holds.bDragging = true;
        bDragging3D = false;
        ActiveDrag = C;
        DragStartMouse = LastMouse = Mouse;
        DragAccumValue = C.Value;
        if (!bShift)
        {
            if (C.Kind == EControlKind::HFader)
            {
                const float W = FMath::Max(1.f, float(C.Box.Max.X - C.Box.Min.X));
                DragAccumValue = FMath::Clamp(float((Mouse.X - C.Box.Min.X) / W), 0.f, 1.f);
                ApplyContinuous(World, C, DragAccumValue);
            }
            else if (C.Kind == EControlKind::VFader)
            {
                const float H = FMath::Max(1.f, float(C.Box.Max.Y - C.Box.Min.Y));
                const float Raw = float((Mouse.Y - C.Box.Min.Y) / H);
                DragAccumValue = FMath::Clamp(C.Action == Act_TempoFader ? Raw : (1.f - Raw), 0.f, 1.f);
                ApplyContinuous(World, C, DragAccumValue);
            }
        }
        return true;
    }
    return false;
}

bool FBoothConsole::HandleMouseMove(const UObject* World, FVector2D Mouse, bool bShift)
{
    if (!bVisible || !Holds.bDragging)
        return false;
    const FVector2D Delta = Mouse - LastMouse;
    LastMouse = Mouse;
    const float Precision = bShift ? 0.25f : 1.0f; // Shift+drag = 4x fine precision
    if (ActiveDrag.Kind == EControlKind::Jog)
    {
        if (ABoothDeck* Deck = ABoothDeck::Get(World))
            Deck->Jog(Holds.HoldJogDeck, float(Delta.X) * 0.0045f * Precision, Holds.bHoldJogTop);
        return true;
    }
    if (ActiveDrag.Kind == EControlKind::Knob)
    {
        DragAccumValue = FMath::Clamp(DragAccumValue - float(Delta.Y) * 0.006f * Precision, 0.f, 1.f);
        ApplyContinuous(World, ActiveDrag, DragAccumValue);
        return true;
    }
    if (ActiveDrag.Kind == EControlKind::HFader)
    {
        const float Span = bDragging3D ? 180.f : FMath::Max(1.f, float(ActiveDrag.Box.Max.X - ActiveDrag.Box.Min.X));
        DragAccumValue = FMath::Clamp(DragAccumValue + float(Delta.X) / Span * Precision, 0.f, 1.f);
        ApplyContinuous(World, ActiveDrag, DragAccumValue);
        return true;
    }
    if (ActiveDrag.Kind == EControlKind::VFader)
    {
        const float Span = bDragging3D ? 160.f : FMath::Max(1.f, float(ActiveDrag.Box.Max.Y - ActiveDrag.Box.Min.Y));
        const float Sign = ActiveDrag.Action == Act_TempoFader ? 1.f : -1.f;
        DragAccumValue = FMath::Clamp(DragAccumValue + Sign * float(Delta.Y) / Span * Precision, 0.f, 1.f);
        ApplyContinuous(World, ActiveDrag, DragAccumValue);
        return true;
    }
    return true;
}

void FBoothConsole::ReleaseAllHolds(const UObject* World)
{
    ABoothDeck* Deck = ABoothDeck::Get(World);
    Holds.ReleaseAll(
        [&](int32 D) {
            if (Deck)
                Deck->Cue(D, false);
        },
        [&](int32 D, float Beats) {
            if (Deck)
                Deck->LoopRoll(D, Beats, false);
        },
        [&](int32 D) {
            if (Deck)
                Deck->SetPitchBendHold(D, 0);
        },
        [&](int32 D) {
            if (Deck)
                Deck->Hand(D, false);
        },
        [&](int32, bool) {
            if (Deck && Deck->Audio)
                Deck->Audio->bRmxReleaseHeld = false;
        },
        [&](bool) {
            if (Deck && Deck->Audio)
                Deck->Audio->bRmxXPadOn = false;
        });
    bDragging3D = false;
}

bool FBoothConsole::HandleMouseUp(const UObject* World)
{
    const bool bAny = Holds.HasAnyHold() || bDragging3D;
    ReleaseAllHolds(World);
    return bAny;
}

bool FBoothConsole::HandleWheel(const UObject* World, FVector2D Mouse, float Delta, bool bShift)
{
    if (!bVisible)
        return false;
    const float Precision = bShift ? 0.25f : 1.0f;

    if (IsUsing3D(World))
    {
        F3DRayHit Hit;
        if (!Raycast3D(World, Mouse, Hit) || !Hit.bZoneHit)
            return false;
        ABoothDeck* Deck = ABoothDeck::Get(World);
        if (!Deck || !Deck->Audio)
            return false;
        const FControlHit C = MakeControlHitFrom3D(Deck, Hit.Zone);
        if (C.Kind == EControlKind::Jog)
        {
            Deck->Jog(C.Deck >= 0 ? C.Deck : 0, Delta * 0.04f * Precision, false);
            return true;
        }
        if (C.Kind == EControlKind::Knob || C.Kind == EControlKind::VFader || C.Kind == EControlKind::HFader)
        {
            ApplyContinuous(World, C, C.Value + Delta * 0.025f * Precision);
            return true;
        }
        return false;
    }

    for (int32 I = Controls.Num() - 1; I >= 0; --I)
    {
        const FControlHit& C = Controls[I];
        if (!C.Box.IsInside(Mouse))
            continue;
        if (C.Kind == EControlKind::Jog)
        {
            if (ABoothDeck* Deck = ABoothDeck::Get(World))
                Deck->Jog(C.Deck, Delta * 0.04f * Precision, false);
            return true;
        }
        if (C.Kind == EControlKind::Knob || C.Kind == EControlKind::VFader || C.Kind == EControlKind::HFader)
        {
            ApplyContinuous(World, C, C.Value + Delta * 0.025f * Precision);
            return true;
        }
    }
    return false;
}
