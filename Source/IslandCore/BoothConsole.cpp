#include "BoothConsole.h"
#include "BoothDeck.h"
#include "BoothFxRack.h"
#include "BoothMenu.h"
#include "BoothScreens.h"
#include "BoothSettings.h"
#include "BoothShots.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/Canvas.h"

namespace
{
    static FLinearColor CHex(uint32 C, float A = 1.f)
    {
        auto Ch = [](uint32 V) {
            return FMath::Pow((V & 255) / 255.f, 2.2f);
        };
        return FLinearColor(Ch(C >> 16), Ch(C >> 8), Ch(C), A);
    }

    // Action IDs for interactive console controls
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
        Act_KillLow,
        Act_KillMid,
        Act_KillHigh,
        Act_ColorMode,
        Act_SplitCue,
        Act_BeatFxToggle,
        Act_BeatFxType,
        Act_BeatFxTarget,
        Act_BeatFxDiv,
        // Continuous controls
        Act_TempoFader = 100,
        Act_Trim,
        Act_High,
        Act_Mid,
        Act_Low,
        Act_ColorKnob,
        Act_ChannelFader,
        Act_Crossfader,
        Act_MasterKnob,
        Act_CueMix,
        Act_CueGain,
        Act_BeatFxDepth,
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

    static void DrawKnobVisual(ABoothHud* Hud, FVector2D Center, float Radius, float Norm, const FString& Label,
                               FLinearColor Accent, bool bHover, float U, float Alpha)
    {
        Hud->Box(Center.X - Radius, Center.Y - Radius, Radius * 2.f, Radius * 2.f,
                 CHex(bHover ? 0x262E44 : 0x171B26, 0.96f * Alpha), Radius);
        const float Inner = Radius * 0.78f;
        Hud->Box(Center.X - Inner, Center.Y - Inner, Inner * 2.f, Inner * 2.f, CHex(0x0D1018, 0.98f * Alpha), Inner);
        // Indicator line from center to rim (-135 deg to +135 deg)
        const float AngleDeg = FMath::Lerp(-135.f, 135.f, FMath::Clamp(Norm, 0.f, 1.f));
        const float Rad = FMath::DegreesToRadians(AngleDeg);
        const FVector2D Tip = Center + FVector2D(FMath::Sin(Rad), -FMath::Cos(Rad)) * (Radius * 0.82f);
        if (UCanvas* C = Hud->Paper())
        {
            FCanvasLineItem Line(Center, Tip);
            Line.SetColor(Accent * FLinearColor(1, 1, 1, Alpha));
            Line.LineThickness = FMath::Max(2.f, 2.5f * U);
            C->DrawItem(Line);
        }
        if (!Label.IsEmpty())
            Hud->Say(Label, Center.X, Center.Y + Radius + 10 * U, 10.5f * U, CHex(0xA4AEC6, Alpha), false, 0.5f);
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

void FBoothConsole::Draw(ABoothHud* Hud, float W, float H, float Alpha, FVector2D Mouse)
{
    if (!bVisible || Alpha < 0.02f || !Hud || !Hud->Paper())
        return;
    ABoothDeck* Deck = ABoothDeck::Get(Hud);
    if (!Deck || !Deck->Audio)
        return;

    Controls.Reset();
    const float U = FMath::Min(H / 1080.f, W / 1620.f);
    const float DeckW = 470 * U;
    const float MixerW = 540 * U;
    const float TotalW = DeckW * 2.f + MixerW + 24 * U;
    const float ConsoleH = 540 * U;
    const float X0 = (W - TotalW) * 0.5f;
    const float Y0 = H - ConsoleH - 22 * U;

    auto AddBtn = [&](float BX, float BY, float BW, float BH, const FString& Text, bool bLit, FLinearColor LitCol,
                      int32 Act, int32 D = 0, int32 Arg = 0, float FontPx = 11.5f) {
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
        DrawKnobVisual(Hud, Center, Radius, Norm, Label, Accent, Box.IsInside(Mouse), U, Alpha);
        Controls.Add({Box, EControlKind::Knob, Act, D, 0, Norm, Def});
    };

    // Hint bar above the console
    Hud->Box(X0, Y0 - 30 * U, TotalW, 24 * U, CHex(0x080A12, 0.80f * Alpha), 5 * U);
    Hud->Say(
        TEXT("CONSOLE MODE   |   Click/Drag/Scroll controls   |   Double-click knob/fader to reset   |   Shift/Right-click Hot Cue to clear   |   F / ESC to stand up"),
        X0 + TotalW * 0.5f, Y0 - 18 * U, 11.5f * U, CHex(0xA6B4CE, Alpha), false, 0.5f);

    // ---- Draw Left CDJ (Deck 0) and Right CDJ (Deck 1)
    for (int32 D = 0; D < 2; ++D)
    {
        const float DX = D == 0 ? X0 : (X0 + DeckW + MixerW + 24 * U);
        const FBoothVoice& V = Deck->Audio->Deck[D];
        const bool bPlaying = V.bRun.load();
        const bool bFocused = Deck->ActiveDeck == D;

        // Deck chassis
        Hud->Box(DX - 2 * U, Y0 - 2 * U, DeckW + 4 * U, ConsoleH + 4 * U,
                 bFocused ? CHex(0x2F78FF, 0.85f * Alpha) : CHex(0x202636, 0.75f * Alpha), 10 * U);
        Hud->Box(DX, Y0, DeckW, ConsoleH, CHex(0x0E111A, 0.94f * Alpha), 8 * U);

        // Top deck header bar
        const FString Title = Deck->On[D] ? Deck->On[D]->Title : TEXT("No Track Loaded");
        const float LiveBpm = Deck->On[D] ? Deck->On[D]->Bpm * V.Tempo.load() : 0.f;
        Hud->Say(FString::Printf(TEXT("DECK %d  %s"), D + 1, *Hud->Fit(Title, 13 * U, 240 * U, true)), DX + 14 * U,
                 Y0 + 18 * U, 13 * U, CHex(0xF2F6FF, Alpha), true, 0.f);
        Hud->Say(LiveBpm > 0.f ? FString::Printf(TEXT("%.1f BPM"), LiveBpm) : TEXT("---.- BPM"), DX + DeckW - 96 * U,
                 Y0 + 18 * U, 12.5f * U, CHex(0xFFD048, Alpha), true, 1.f);
        AddBtn(DX + DeckW - 86 * U, Y0 + 6 * U, 74 * U, 24 * U, TEXT("LOAD"), false, CHex(0x3B82F6), Act_LoadTrack, D,
               0, 11.f);

        // Top mode toggles row: PFL, KEY LOCK, SLIP, QUANTIZE, TEMPO RANGE
        const float Row1Y = Y0 + 38 * U;
        AddBtn(DX + 14 * U, Row1Y, 64 * U, 26 * U, TEXT("PFL"), V.bCuePfl.load(), CHex(0xFF9F1C), Act_Pfl, D);
        AddBtn(DX + 84 * U, Row1Y, 76 * U, 26 * U, TEXT("KEY LOCK"), V.bKeyLock.load(), CHex(0x38D47A), Act_KeyLock, D,
               0, 10.5f);
        AddBtn(DX + 166 * U, Row1Y, 60 * U, 26 * U, TEXT("SLIP"), V.bSlipMode.load(), CHex(0xFF4268), Act_Slip, D);
        AddBtn(DX + 232 * U, Row1Y, 62 * U, 26 * U, TEXT("QUANT"), Deck->bQuantize[D], CHex(0x3C9EFF), Act_Quantize, D,
               0, 10.5f);
        AddBtn(DX + 300 * U, Row1Y, 72 * U, 26 * U,
               UTF8_TO_TCHAR(FBoothSettingsData::TempoRangeLabel(Deck->TempoRangeIndex)), false, CHex(0x4E64A8),
               Act_TempoRange, D, 0, 10.5f);
        AddBtn(DX + 378 * U, Row1Y, 78 * U, 26 * U, TEXT("SYNC"), false, CHex(0xFF9F1C), Act_Sync, D);

        // Loop & Beatjump strip
        const float Row2Y = Y0 + 72 * U;
        AddBtn(DX + 14 * U, Row2Y, 44 * U, 26 * U, TEXT("IN"), false, CHex(0xFFB82E), Act_LoopIn, D);
        AddBtn(DX + 62 * U, Row2Y, 48 * U, 26 * U, TEXT("OUT"), false, CHex(0xFFB82E), Act_LoopOut, D);
        AddBtn(DX + 114 * U, Row2Y, 82 * U, 26 * U,
               FString::Printf(TEXT("LOOP %.4g"), Deck->LoopBeats[D]), V.bLoopActive.load(), CHex(0x2EE676),
               Act_LoopToggle, D, 0, 10.5f);
        AddBtn(DX + 200 * U, Row2Y, 34 * U, 26 * U, TEXT("1/2"), false, CHex(0x3C9EFF), Act_LoopHalve, D, 0, 10.5f);
        AddBtn(DX + 238 * U, Row2Y, 34 * U, 26 * U, TEXT("2X"), false, CHex(0x3C9EFF), Act_LoopDouble, D, 0, 10.5f);
        AddBtn(DX + 278 * U, Row2Y, 44 * U, 26 * U, TEXT("ROLL"), V.bLoopRoll.load(), CHex(0xD946EF), Act_LoopRoll, D,
               0, 10.f);
        AddBtn(DX + 328 * U, Row2Y, 34 * U, 26 * U, TEXT("<<"), false, CHex(0x3C9EFF), Act_BeatjumpMinus, D, 0, 11.f);
        AddBtn(DX + 366 * U, Row2Y, 52 * U, 26 * U, FString::Printf(TEXT("BJ %.0f"), Deck->BeatjumpBeats[D]), false,
               CHex(0x3C9EFF), Act_BeatjumpStep, D, 0, 10.f);
        AddBtn(DX + 422 * U, Row2Y, 34 * U, 26 * U, TEXT(">>"), false, CHex(0x3C9EFF), Act_BeatjumpPlus, D, 0, 11.f);

        // Jog Wheel (center-left of deck)
        const float JogR = 104 * U;
        const FVector2D JogCenter(DX + 168 * U, Y0 + 232 * U);
        const FBox2D JogBox(JogCenter - FVector2D(JogR, JogR), JogCenter + FVector2D(JogR, JogR));
        const bool bJogOver = JogBox.IsInside(Mouse);
        Hud->Box(JogCenter.X - JogR, JogCenter.Y - JogR, JogR * 2.f, JogR * 2.f,
                 CHex(bJogOver ? 0x262D40 : 0x1A1F2D, 0.96f * Alpha), JogR);
        const float PlatterR = JogR * 0.84f;
        Hud->Box(JogCenter.X - PlatterR, JogCenter.Y - PlatterR, PlatterR * 2.f, PlatterR * 2.f,
                 CHex(0x0B0D14, 0.98f * Alpha), PlatterR);
        const float RingR = JogR * 0.62f;
        Hud->Box(JogCenter.X - RingR, JogCenter.Y - RingR, RingR * 2.f, RingR * 2.f,
                 (bPlaying ? CHex(0x1E6FFF, 0.35f * Alpha) : CHex(0x282E3F, 0.55f * Alpha)), RingR);
        // Rotating needle on jog wheel
        const float JogAngle = FMath::DegreesToRadians(float(FMath::Fmod(Deck->Heard(D) * 200.0, 360.0)));
        const FVector2D NeedleEnd =
            JogCenter + FVector2D(FMath::Sin(JogAngle), -FMath::Cos(JogAngle)) * (PlatterR * 0.92f);
        if (UCanvas* C = Hud->Paper())
        {
            FCanvasLineItem Line(JogCenter, NeedleEnd);
            Line.SetColor(CHex(bPlaying ? 0xFF3344 : 0xDCE2F2, Alpha));
            Line.LineThickness = FMath::Max(2.5f, 3.5f * U);
            C->DrawItem(Line);
        }
        Hud->Say(FString::Printf(TEXT("%+.1f%%"), (V.Tempo.load() - 1.f) * 100.f), JogCenter.X, JogCenter.Y, 15 * U,
                 CHex(0xF4F6FF, Alpha), true, 0.5f);
        Controls.Add({JogBox, EControlKind::Jog, Act_JogPlatter, D, 0, 0.f, 0.f});

        // Pitch Bend (- / +) beside jog
        AddBtn(DX + 292 * U, Y0 + 130 * U, 48 * U, 30 * U, TEXT("BEND-"), false, CHex(0x3C9EFF), Act_BendMinus, D, 0,
               10.f);
        AddBtn(DX + 292 * U, Y0 + 166 * U, 48 * U, 30 * U, TEXT("BEND+"), false, CHex(0x3C9EFF), Act_BendPlus, D, 0,
               10.f);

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

        // Transport buttons: CUE and PLAY/PAUSE (bottom left of deck)
        AddBtn(DX + 18 * U, Y0 + 356 * U, 84 * U, 52 * U, TEXT("CUE"), !bPlaying && Deck->On[D] != nullptr,
               CHex(0xFF9F1C), Act_Cue, D, 0, 14.f);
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

    // ---- Draw Center Mixer + Beat FX Strip
    const float MX = X0 + DeckW + 12 * U;
    Hud->Box(MX - 2 * U, Y0 - 2 * U, MixerW + 4 * U, ConsoleH + 4 * U, CHex(0x283044, 0.85f * Alpha), 10 * U);
    Hud->Box(MX, Y0, MixerW, ConsoleH, CHex(0x10131E, 0.96f * Alpha), 8 * U);
    Hud->Say(TEXT("CLUB MIXER"), MX + MixerW * 0.5f, Y0 + 18 * U, 13 * U, CHex(0xB4C0DA, Alpha), true, 0.5f);

    // Channel Strips (Ch 1 on left, Ch 2 on right, Master & Cue in middle)
    for (int32 D = 0; D < 2; ++D)
    {
        const FBoothVoice& V = Deck->Audio->Deck[D];
        const float CX = MX + (D == 0 ? 74 * U : MixerW - 74 * U);
        const float KR = 18 * U;
        AddKnob(FVector2D(CX, Y0 + 54 * U), KR, InvKnob(V.Trim.load()), 0.5f, TEXT("TRIM"), CHex(0xF0F4FF), Act_Trim,
                D);
        AddKnob(FVector2D(CX, Y0 + 110 * U), KR, InvKnob(V.High.load()), 0.5f, TEXT("HIGH"), CHex(0x3C9EFF), Act_High,
                D);
        AddBtn(CX + (D == 0 ? 28 * U : -54 * U), Y0 + 100 * U, 26 * U, 20 * U, TEXT("K"), V.bKillHigh.load(),
               CHex(0xFF3344), Act_KillHigh, D, 0, 10.f);
        AddKnob(FVector2D(CX, Y0 + 166 * U), KR, InvKnob(V.Mid.load()), 0.5f, TEXT("MID"), CHex(0xFFB82E), Act_Mid, D);
        AddBtn(CX + (D == 0 ? 28 * U : -54 * U), Y0 + 156 * U, 26 * U, 20 * U, TEXT("K"), V.bKillMid.load(),
               CHex(0xFF3344), Act_KillMid, D, 0, 10.f);
        AddKnob(FVector2D(CX, Y0 + 222 * U), KR, InvKnob(V.Low.load()), 0.5f, TEXT("LOW"), CHex(0x2EE676), Act_Low, D);
        AddBtn(CX + (D == 0 ? 28 * U : -54 * U), Y0 + 212 * U, 26 * U, 20 * U, TEXT("K"), V.bKillLow.load(),
               CHex(0xFF3344), Act_KillLow, D, 0, 10.f);

        // Sound Color FX knob + mode selector
        const int32 CMode = V.ColorFxMode.load();
        AddKnob(FVector2D(CX, Y0 + 282 * U), KR + 2 * U, InvColor(V.Color.load()), 0.5f, TEXT("COLOR"),
                CHex(0xD946EF), Act_ColorKnob, D);
        AddBtn(CX - 38 * U, Y0 + 314 * U, 76 * U, 22 * U, UTF8_TO_TCHAR(BoothFxRack::ColorFxName(CMode)), CMode > 0,
               CHex(0xD946EF), Act_ColorMode, D, 0, 10.f);

        // Channel Fader + live level meter
        const float Fx = CX - 18 * U;
        const float Fy = Y0 + 346 * U;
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

    // Center Column: Master Level + Stereo Meters + Headphone Cue Section + Beat FX Unit
    const float MidX = MX + MixerW * 0.5f;
    AddKnob(FVector2D(MidX - 46 * U, Y0 + 62 * U), 20 * U, FMath::Clamp(Deck->Audio->Master.load() / 1.25f, 0.f, 1.f),
            0.8f, TEXT("MASTER"), CHex(0xFF4268), Act_MasterKnob, 0);
    DrawMeterBar(Hud, MidX + 18 * U, Y0 + 38 * U, 10 * U, 64 * U, Deck->Meters.B, Alpha);
    DrawMeterBar(Hud, MidX + 32 * U, Y0 + 38 * U, 10 * U, 64 * U, Deck->Meters.A, Alpha);

    // Headphone Cue section
    Hud->Say(TEXT("HEADPHONES"), MidX, Y0 + 124 * U, 10.5f * U, CHex(0x98A2B8, Alpha), true, 0.5f);
    AddKnob(FVector2D(MidX - 46 * U, Y0 + 158 * U), 17 * U, Deck->Audio->CueMix.load(), 0.f, TEXT("CUE/MST"),
            CHex(0xFF9F1C), Act_CueMix, 0);
    AddKnob(FVector2D(MidX + 46 * U, Y0 + 158 * U), 17 * U, FMath::Clamp(Deck->Audio->CueGain.load() / 1.5f, 0.f, 1.f),
            0.57f, TEXT("LEVEL"), CHex(0xFF9F1C), Act_CueGain, 0);
    AddBtn(MidX - 52 * U, Y0 + 196 * U, 104 * U, 24 * U,
           Deck->Audio->bSplitCue.load() ? TEXT("SPLIT CUE: ON") : TEXT("SPLIT CUE"), Deck->Audio->bSplitCue.load(),
           CHex(0xFF9F1C), Act_SplitCue, 0, 0, 10.f);

    // Beat FX Unit
    Hud->Box(MidX - 110 * U, Y0 + 234 * U, 220 * U, 198 * U, CHex(0x141826, 0.96f * Alpha), 6 * U);
    Hud->Say(TEXT("BEAT FX"), MidX, Y0 + 248 * U, 11.5f * U, CHex(0x3C9EFF, Alpha), true, 0.5f);
    const int32 FxType = Deck->Audio->BeatFxType.load();
    const int32 FxTarget = Deck->Audio->BeatFxTarget.load();
    const int32 FxDiv = Deck->Audio->BeatFxDivIdx.load();
    const bool bFxOn = Deck->Audio->bBeatFxOn.load();
    static const TCHAR* TargetLabels[3] = {TEXT("DECK 1"), TEXT("DECK 2"), TEXT("MASTER")};
    AddBtn(MidX - 98 * U, Y0 + 262 * U, 196 * U, 26 * U, UTF8_TO_TCHAR(BoothFxRack::BeatFxName(FxType)), false,
           CHex(0x3C9EFF), Act_BeatFxType, 0, 0, 11.5f);
    AddBtn(MidX - 98 * U, Y0 + 294 * U, 94 * U, 24 * U, TargetLabels[FMath::Clamp(FxTarget, 0, 2)], false,
           CHex(0x3C9EFF), Act_BeatFxTarget, 0, 0, 10.5f);
    AddBtn(MidX + 4 * U, Y0 + 294 * U, 94 * U, 24 * U,
           FString::Printf(TEXT("%s BEAT"), UTF8_TO_TCHAR(BoothFxRack::BeatDivisionLabel(FxDiv))), false,
           CHex(0x3C9EFF), Act_BeatFxDiv, 0, 0, 10.5f);
    AddKnob(FVector2D(MidX - 48 * U, Y0 + 360 * U), 20 * U, Deck->Audio->BeatFxDepth.load(), 0.5f, TEXT("DEPTH"),
            CHex(0x3C9EFF), Act_BeatFxDepth, 0);
    AddBtn(MidX + 6 * U, Y0 + 340 * U, 92 * U, 44 * U, bFxOn ? TEXT("FX ON") : TEXT("FX OFF"), bFxOn, CHex(0x3C9EFF),
           Act_BeatFxToggle, 0, 0, 12.5f);

    // Crossfader (bottom center of mixer)
    const float CFw = 240 * U;
    const float CFh = 38 * U;
    const float CFx = MidX - CFw * 0.5f;
    const float CFy = Y0 + ConsoleH - 54 * U;
    const float Cross = FMath::Clamp(Deck->GetCrossAt(), 0.f, 1.f);
    Hud->Box(CFx, CFy + CFh * 0.5f - 3 * U, CFw, 6 * U, CHex(0x22283A, Alpha), 3 * U);
    Hud->Box(MidX - 1 * U, CFy + 4 * U, 2 * U, CFh - 8 * U, CHex(0x6E7A96, Alpha), 1.f);
    Hud->Box(CFx + Cross * (CFw - 24 * U), CFy + 4 * U, 24 * U, CFh - 8 * U, CHex(0xEEF2FF, Alpha), 4 * U);
    Hud->Say(TEXT("CROSSFADER"), MidX, CFy - 10 * U, 10 * U, CHex(0x98A2B8, Alpha), false, 0.5f);
    Controls.Add({FBox2D(FVector2D(CFx, CFy), FVector2D(CFx + CFw, CFy + CFh)), EControlKind::HFader, Act_Crossfader, 0,
                  0, Cross, 0.5f});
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
    default:
        break;
    }
}

void FBoothConsole::TriggerButton(const UObject* World, const FControlHit& C, bool bRightButton, bool bShift)
{
    ABoothDeck* Deck = ABoothDeck::Get(World);
    if (!Deck || !Deck->Audio)
        return;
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
        bHoldCue = true;
        HoldCueDeck = C.Deck;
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
        Deck->Jog(C.Deck, -0.06f, false);
        break;
    case Act_BendPlus:
        Deck->Jog(C.Deck, 0.06f, false);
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
        HoldRollBeats = FMath::Clamp(Deck->LoopBeats[C.Deck], 0.125f, 4.f);
        Deck->LoopRoll(C.Deck, HoldRollBeats, true);
        bHoldRoll = true;
        HoldRollDeck = C.Deck;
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
    default:
        break;
    }
}

bool FBoothConsole::HandleMouseDown(const UObject* World, FVector2D Mouse, bool bRightButton, bool bShift,
                                    bool bDoubleClick)
{
    if (!bVisible)
        return false;
    for (int32 I = Controls.Num() - 1; I >= 0; --I)
    {
        const FControlHit& C = Controls[I];
        if (!C.Box.IsInside(Mouse))
            continue;
        if (C.Kind == EControlKind::Button)
        {
            TriggerButton(World, C, bRightButton, bShift);
            return true;
        }
        if (C.Kind == EControlKind::Jog)
        {
            if (ABoothDeck* Deck = ABoothDeck::Get(World))
            {
                Deck->ActiveDeck = C.Deck;
                Deck->Touched();
                const float Dist = float(FVector2D::Distance(Mouse, C.Box.GetCenter()));
                const float Rim = float(C.Box.GetExtent().X) * 0.72f;
                bHoldJogTop = Dist < Rim;
                HoldJogDeck = C.Deck;
                if (bHoldJogTop)
                    Deck->Hand(C.Deck, true);
            }
            bDragging = true;
            ActiveDrag = C;
            DragStartMouse = LastMouse = Mouse;
            return true;
        }
        if (bDoubleClick)
        {
            ApplyContinuous(World, C, C.DefaultValue);
            return true;
        }
        bDragging = true;
        ActiveDrag = C;
        DragStartMouse = LastMouse = Mouse;
        DragStartValue = C.Value;
        if (C.Kind == EControlKind::HFader)
        {
            const float W = FMath::Max(1.f, float(C.Box.Max.X - C.Box.Min.X));
            ApplyContinuous(World, C, float((Mouse.X - C.Box.Min.X) / W));
        }
        else if (C.Kind == EControlKind::VFader)
        {
            const float H = FMath::Max(1.f, float(C.Box.Max.Y - C.Box.Min.Y));
            const float Raw = float((Mouse.Y - C.Box.Min.Y) / H);
            ApplyContinuous(World, C, C.Action == Act_TempoFader ? Raw : (1.f - Raw));
        }
        return true;
    }
    return false;
}

bool FBoothConsole::HandleMouseMove(const UObject* World, FVector2D Mouse)
{
    if (!bVisible || !bDragging)
        return false;
    const FVector2D Delta = Mouse - LastMouse;
    LastMouse = Mouse;
    if (ActiveDrag.Kind == EControlKind::Jog)
    {
        if (ABoothDeck* Deck = ABoothDeck::Get(World))
            Deck->Jog(HoldJogDeck, float(Delta.X) * 0.0045f, bHoldJogTop);
        return true;
    }
    if (ActiveDrag.Kind == EControlKind::Knob)
    {
        const float NewVal = DragStartValue + float(DragStartMouse.Y - Mouse.Y) * 0.006f;
        ApplyContinuous(World, ActiveDrag, NewVal);
        return true;
    }
    if (ActiveDrag.Kind == EControlKind::HFader)
    {
        const float W = FMath::Max(1.f, float(ActiveDrag.Box.Max.X - ActiveDrag.Box.Min.X));
        ApplyContinuous(World, ActiveDrag, float((Mouse.X - ActiveDrag.Box.Min.X) / W));
        return true;
    }
    if (ActiveDrag.Kind == EControlKind::VFader)
    {
        const float H = FMath::Max(1.f, float(ActiveDrag.Box.Max.Y - ActiveDrag.Box.Min.Y));
        const float Raw = float((Mouse.Y - ActiveDrag.Box.Min.Y) / H);
        ApplyContinuous(World, ActiveDrag, ActiveDrag.Action == Act_TempoFader ? Raw : (1.f - Raw));
        return true;
    }
    return true;
}

bool FBoothConsole::HandleMouseUp(const UObject* World)
{
    bool bHandled = false;
    if (bHoldCue)
    {
        bHoldCue = false;
        if (ABoothDeck* Deck = ABoothDeck::Get(World))
            Deck->Cue(HoldCueDeck, false);
        bHandled = true;
    }
    if (bHoldRoll)
    {
        bHoldRoll = false;
        if (ABoothDeck* Deck = ABoothDeck::Get(World))
            Deck->LoopRoll(HoldRollDeck, HoldRollBeats, false);
        bHandled = true;
    }
    if (bDragging)
    {
        if (ActiveDrag.Kind == EControlKind::Jog && bHoldJogTop)
        {
            if (ABoothDeck* Deck = ABoothDeck::Get(World))
                Deck->Hand(HoldJogDeck, false);
            bHoldJogTop = false;
        }
        bDragging = false;
        bHandled = true;
    }
    return bHandled;
}

bool FBoothConsole::HandleWheel(const UObject* World, FVector2D Mouse, float Delta)
{
    if (!bVisible)
        return false;
    for (int32 I = Controls.Num() - 1; I >= 0; --I)
    {
        const FControlHit& C = Controls[I];
        if (!C.Box.IsInside(Mouse))
            continue;
        if (C.Kind == EControlKind::Jog)
        {
            if (ABoothDeck* Deck = ABoothDeck::Get(World))
                Deck->Jog(C.Deck, Delta * 0.04f, false);
            return true;
        }
        if (C.Kind == EControlKind::Knob || C.Kind == EControlKind::VFader || C.Kind == EControlKind::HFader)
        {
            const float Step = Delta * 0.03f;
            ApplyContinuous(World, C, C.Value + Step);
            return true;
        }
    }
    return false;
}
