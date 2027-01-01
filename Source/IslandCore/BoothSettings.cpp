#include "BoothSettings.h"
#include "BoothCueAudio.h"
#include "BoothDeck.h"
#include "BoothFx.h"
#include "BoothMenu.h"
#include "BoothMidi.h"
#include "BoothPlayer.h"
#include "BoothScreens.h"
#include "BoothShots.h"
#include "IslandCore.h"
#include "Engine/Canvas.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
    static FLinearColor SHex(uint32 C, float A = 1.f)
    {
        auto Ch = [](uint32 V) {
            return FMath::Pow((V & 255) / 255.f, 2.2f);
        };
        return FLinearColor(Ch(C >> 16), Ch(C >> 8), Ch(C), A);
    }

    struct FMidiLearnRow
    {
        const TCHAR* Label;
        const TCHAR* Action;
        int32 Deck;
    };

    static const FMidiLearnRow GMidiRows[] = {
        {TEXT("Deck 1 Play/Pause"), TEXT("play"), 0},
        {TEXT("Deck 1 Cue"), TEXT("cue"), 0},
        {TEXT("Deck 1 Sync"), TEXT("sync"), 0},
        {TEXT("Deck 1 Headphone PFL"), TEXT("pfl"), 0},
        {TEXT("Deck 1 Hot Cue 1"), TEXT("hot_cue_1"), 0},
        {TEXT("Deck 1 Auto Loop"), TEXT("loop_toggle"), 0},
        {TEXT("Deck 2 Play/Pause"), TEXT("play"), 1},
        {TEXT("Deck 2 Cue"), TEXT("cue"), 1},
        {TEXT("Deck 2 Headphone PFL"), TEXT("pfl"), 1},
        {TEXT("Crossfader"), TEXT("cross"), 0},
        {TEXT("Beat FX On/Off"), TEXT("beat_fx_toggle"), 0},
        {TEXT("Beat FX Depth"), TEXT("beat_fx_depth"), 0},
    };
}

FBoothSettings& FBoothSettings::Get()
{
    static FBoothSettings Instance;
    return Instance;
}

FString FBoothSettings::FilePath() const
{
    return ABoothDeck::MusicSettingsDir() / TEXT("settings.json");
}

void FBoothSettings::Load()
{
    if (bLoaded)
        return;
    bLoaded = true;
    Data = FBoothSettingsData{};
    FString Text;
    if (FFileHelper::LoadFileToString(Text, *FilePath()))
    {
        const std::string Utf8(TCHAR_TO_UTF8(*Text));
        Data.FromJson(Utf8);
    }
    else
    {
        Data.bReducedFlashing = !ABoothShow::Flashing();
    }
    Data.Clamp();
}

void FBoothSettings::Save() const
{
    const FString Path = FilePath();
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
    const std::string Json = Data.ToJson();
    FFileHelper::SaveStringToFile(UTF8_TO_TCHAR(Json.c_str()), *Path);
}

void FBoothSettings::Apply(const UObject* World)
{
    Data.Clamp();
    if (ABoothShow::Flashing() != !Data.bReducedFlashing)
        ABoothShow::SetFlashing(!Data.bReducedFlashing);
    if (!World)
        return;
    if (Data.MixMode == 0)
    {
        if (ABoothPlayer* Player = Cast<ABoothPlayer>(UGameplayStatics::GetPlayerPawn(World, 0)))
            if (Player->IsBentIn())
                Player->SetBentIn(false);
    }
    if (ABoothDeck* Deck = ABoothDeck::Get(World))
    {
        const int32 PrevMode = Deck->Mode;
        Deck->Mode = Data.MixMode;
        if (PrevMode == 1 && Data.MixMode == 0)
        {
            if (FBoothMenu* Menu = ABoothHud::Menu(World))
                Menu->CancelAllHolds();
            Deck->LetGo();
            Deck->ResetManualState();
        }
        Deck->SetTempoRangeIndex(Data.TempoRangeIndex);
        Deck->SetCrossfaderCurve(Data.CrossfaderCurve);
        Deck->SetCueMix(Data.CueMix);
        Deck->SetCueGain(Data.CueGain);
        Deck->SetSplitCue(Data.bSplitCue);
        if (Deck->Audio)
        {
            Deck->Audio->bManualMode.store(Data.MixMode == 1, std::memory_order_relaxed);
            Deck->Audio->BeatFxDepth = Data.BeatFxWetDry;
            if (PrevMode == 0 && Data.MixMode == 1)
            {
                for (int32 D = 0; D < UBoothAudio::Decks; ++D)
                {
                    Deck->Audio->Deck[D].bKeyLock = Data.bKeyLockDefault;
                    Deck->bQuantize[D] = Data.bQuantizeDefault;
                }
            }
            BoothCueAudio::Configure(Data.AudioOutputMode, Data.MasterDeviceUid, Data.CueDeviceUid,
                                     Deck->Audio->SampleRateHz(), Data.AudioBufferFrames);
        }
    }
    if (ABoothScreens* Screens = ABoothScreens::Get(World))
    {
        Screens->Seconds = Data.WaveformZoom;
    }
}

void FBoothSettingsUI::RefreshDevices()
{
    AudioDevices.Reset();
    const auto Devs = BoothCueAudio::ListOutputDevices();
    for (const auto& D : Devs)
    {
        FAudioDevEntry E;
        E.Uid = UTF8_TO_TCHAR(D.Uid.c_str());
        E.Name = UTF8_TO_TCHAR(D.Name.c_str());
        E.OutChannels = D.OutputChannels;
        AudioDevices.Add(MoveTemp(E));
    }
}

void FBoothSettingsUI::Open(const UObject* World)
{
    FBoothSettings::Get().Load();
    FBoothSettings::Get().Data.bReducedFlashing = !ABoothShow::Flashing();
    bOpen = true;
    DragAction = 0;
    RefreshDevices();
    if (World)
    {
        if (UWorld* W = World->GetWorld())
            if (UBoothMidi* Midi = W->GetSubsystem<UBoothMidi>())
                Midi->CancelLearn();
    }
}

void FBoothSettingsUI::Close(const UObject* World)
{
    if (!bOpen)
        return;
    bOpen = false;
    DragAction = 0;
    FBoothSettings::Get().Save();
    FBoothSettings::Get().Apply(World);
    if (World)
    {
        if (UWorld* W = World->GetWorld())
            if (UBoothMidi* Midi = W->GetSubsystem<UBoothMidi>())
                Midi->CancelLearn();
    }
}

void FBoothSettingsUI::Draw(ABoothHud* Hud, float W, float H, float, FVector2D Mouse)
{
    if (!bOpen || !Hud || !Hud->Paper())
        return;
    Hits.Reset();
    const float U = FMath::Min(H / 1080.f, W / 1620.f);
    const float PanelW = FMath::Min(W - 80 * U, 1120 * U);
    const float PanelH = FMath::Min(H - 80 * U, 780 * U);
    const float X0 = (W - PanelW) * 0.5f;
    const float Y0 = (H - PanelH) * 0.5f;

    // Backdrop & Frame
    Hud->Box(0, 0, W, H, SHex(0x04020C, 0.78f), 0);
    Hud->Box(X0 - 2 * U, Y0 - 2 * U, PanelW + 4 * U, PanelH + 4 * U, SHex(0x2E5BFF, 0.9f), 10 * U);
    Hud->Box(X0, Y0, PanelW, PanelH, SHex(0x0D0F18, 0.97f), 8 * U);

    // Header
    Hud->Say(TEXT("SETTINGS"), X0 + 28 * U, Y0 + 30 * U, 24 * U, SHex(0xF4F2FF), true, 0.f);
    Hud->Say(TEXT("ESC  CLOSE & SAVE"), X0 + PanelW - 28 * U, Y0 + 30 * U, 14 * U, SHex(0x98A2B8), false, 1.f);

    // Tabs
    static const TCHAR* TabNames[4] = {TEXT("MIX MODE"), TEXT("AUDIO OUTPUT"), TEXT("DJ PREFERENCES"),
                                       TEXT("CONTROLS & MIDI")};
    const float TabY = Y0 + 62 * U;
    const float TabH = 38 * U;
    const float TabW = (PanelW - 56 * U - 30 * U) / 4.f;
    for (int32 T = 0; T < 4; ++T)
    {
        const float TX = X0 + 28 * U + T * (TabW + 10 * U);
        const FBox2D Box(FVector2D(TX, TabY), FVector2D(TX + TabW, TabY + TabH));
        const bool bOver = Box.IsInside(Mouse);
        const bool bSel = Tab == T;
        Hud->Box(TX, TabY, TabW, TabH, bSel ? SHex(0x1E46B8) : (bOver ? SHex(0x1D2233) : SHex(0x151926)), 6 * U);
        Hud->Say(TabNames[T], TX + TabW * 0.5f, TabY + TabH * 0.5f, 14 * U, bSel ? SHex(0xFFFFFF) : SHex(0xB4BCD0),
                 bSel, 0.5f);
        Hits.Add({Box, 1, T});
    }

    auto& Cfg = FBoothSettings::Get().Data;
    const float CX = X0 + 32 * U;
    const float CW = PanelW - 64 * U;
    float Y = TabY + TabH + 28 * U;

    auto DrawButton = [&](float BX, float BY, float BW, float BH, const FString& Label, bool bOn, int32 Act,
                          int32 Arg) {
        const FBox2D Box(FVector2D(BX, BY), FVector2D(BX + BW, BY + BH));
        const bool bOver = Box.IsInside(Mouse);
        const FLinearColor Fill = bOn ? SHex(0x1E7A4C) : (bOver ? SHex(0x283048) : SHex(0x181D2B));
        Hud->Box(BX, BY, BW, BH, Fill, 6 * U);
        Hud->Say(Label, BX + BW * 0.5f, BY + BH * 0.5f, 14 * U, SHex(0xF4F6FF), bOn, 0.5f);
        Hits.Add({Box, Act, Arg});
    };

    auto DrawSlider = [&](const FString& Label, const FString& ValText, float Norm, int32 Act) {
        Hud->Say(Label, CX, Y + 16 * U, 15 * U, SHex(0xDCE2F2), false, 0.f);
        Hud->Say(ValText, CX + CW, Y + 16 * U, 15 * U, SHex(0xFFD048), true, 1.f);
        const float SX = CX + 280 * U;
        const float SW = CW - 390 * U;
        const float SY = Y + 8 * U;
        const float SH = 18 * U;
        Hud->Box(SX, SY + 5 * U, SW, 8 * U, SHex(0x22283A), 4 * U);
        Hud->Box(SX, SY + 5 * U, SW * FMath::Clamp(Norm, 0.f, 1.f), 8 * U, SHex(0x3C82FF), 4 * U);
        Hud->Box(SX + SW * FMath::Clamp(Norm, 0.f, 1.f) - 7 * U, SY, 14 * U, SH, SHex(0xF4F6FF), 4 * U);
        Hits.Add({FBox2D(FVector2D(SX, SY - 4 * U), FVector2D(SX + SW, SY + SH + 4 * U)), Act, 0});
        Y += 48 * U;
    };

    if (Tab == 0)
    {
        Hud->Say(TEXT("Select how the DJ booth operates:"), CX, Y, 16 * U, SHex(0xB8C0D6), false, 0.f);
        Y += 32 * U;
        const float CardW = (CW - 20 * U) * 0.5f;
        const float CardH = 180 * U;
        for (int32 M = 0; M < 2; ++M)
        {
            const float MX = CX + M * (CardW + 20 * U);
            const FBox2D Box(FVector2D(MX, Y), FVector2D(MX + CardW, Y + CardH));
            const bool bSel = Cfg.MixMode == M;
            const bool bOver = Box.IsInside(Mouse);
            Hud->Box(MX - 2 * U, Y - 2 * U, CardW + 4 * U, CardH + 4 * U,
                     bSel ? SHex(0x38D47A) : (bOver ? SHex(0x4A60A8) : SHex(0x22283A)), 8 * U);
            Hud->Box(MX, Y, CardW, CardH, bSel ? SHex(0x13241D) : SHex(0x141824), 7 * U);
            Hud->Say(M == 0 ? TEXT("AUTO-MIX (DEFAULT)") : TEXT("MANUAL MIX (CONSOLE + MIDI)"), MX + 20 * U,
                     Y + 34 * U, 18 * U, bSel ? SHex(0x52FF9A) : SHex(0xF0F4FF), true, 0.f);
            Hud->Say(M == 0 ? TEXT("Stock On Island experience: automatic beat-matched")
                            : TEXT("Full interactive DJ console: press F to bend into the"),
                     MX + 20 * U, Y + 74 * U, 14 * U, SHex(0xC2CADE), false, 0.f);
            Hud->Say(M == 0 ? TEXT("blends, club acoustics, lighting, crowd & roll pad.")
                            : TEXT("decks, touch every knob/pad, Hot Cues, Loops, FX & MIDI."),
                     MX + 20 * U, Y + 98 * U, 14 * U, SHex(0xC2CADE), false, 0.f);
            Hud->Say(bSel ? TEXT("ACTIVE") : TEXT("CLICK TO ENABLE"), MX + 20 * U, Y + 144 * U, 13 * U,
                     bSel ? SHex(0x52FF9A) : SHex(0x8894B0), true, 0.f);
            Hits.Add({Box, 10, M});
        }
        Y += CardH + 34 * U;
        Hud->Say(TEXT("Tip: You can switch between Auto-Mix and Manual Mix at any time."), CX, Y, 14 * U,
                 SHex(0x8E98B0), false, 0.f);
    }
    else if (Tab == 1)
    {
        Hud->Say(TEXT("AUDIO ROUTING MODE"), CX, Y, 14 * U, SHex(0x98A2B8), true, 0.f);
        Y += 24 * U;
        const float ModeW = (CW - 20 * U) / 3.f;
        DrawButton(CX, Y, ModeW, 42 * U, TEXT("Game Default"), Cfg.AudioOutputMode == 0, 20, 0);
        DrawButton(CX + ModeW + 10 * U, Y, ModeW, 42 * U, TEXT("Dual Output (Master + Cue)"),
                   Cfg.AudioOutputMode == 1, 20, 1);
        DrawButton(CX + (ModeW + 10 * U) * 2.f, Y, ModeW, 42 * U, TEXT("4-Ch Split (1-2 / 3-4)"),
                   Cfg.AudioOutputMode == 2, 20, 2);
        Y += 64 * U;

        // Device selection
        auto DeviceNameFor = [&](const std::string& Uid) -> FString {
            if (Uid.empty())
                return TEXT("System Default");
            const FString Target = UTF8_TO_TCHAR(Uid.c_str());
            for (const auto& D : AudioDevices)
                if (D.Uid == Target)
                    return FString::Printf(TEXT("%s (%d ch)"), *D.Name, D.OutChannels);
            return Target;
        };
        Hud->Say(TEXT("Master Output Device:"), CX, Y + 18 * U, 15 * U, SHex(0xDCE2F2), false, 0.f);
        DrawButton(CX + 260 * U, Y, CW - 380 * U, 36 * U, DeviceNameFor(Cfg.MasterDeviceUid), false, 21, 0);
        DrawButton(CX + CW - 110 * U, Y, 110 * U, 36 * U, TEXT("REFRESH"), false, 23, 0);
        Y += 48 * U;

        Hud->Say(TEXT("Headphone / Cue Device:"), CX, Y + 18 * U, 15 * U, SHex(0xDCE2F2), false, 0.f);
        DrawButton(CX + 260 * U, Y, CW - 260 * U, 36 * U, DeviceNameFor(Cfg.CueDeviceUid), false, 22, 0);
        Y += 56 * U;

        DrawSlider(TEXT("Cue / Master Mix"), FString::Printf(TEXT("%d%% MST"), FMath::RoundToInt(Cfg.CueMix * 100.f)),
                   Cfg.CueMix, 24);
        DrawSlider(TEXT("Headphone Gain"), FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Cfg.CueGain * 100.f)),
                   Cfg.CueGain / 1.5f, 25);

        Hud->Say(TEXT("Split Cue (L=Cue / R=Master):"), CX, Y + 18 * U, 15 * U, SHex(0xDCE2F2), false, 0.f);
        DrawButton(CX + 280 * U, Y, 140 * U, 36 * U, Cfg.bSplitCue ? TEXT("ON") : TEXT("OFF"), Cfg.bSplitCue, 26, 0);
        Y += 50 * U;

        Hud->Say(TEXT("CoreAudio Buffer Size:"), CX, Y + 18 * U, 15 * U, SHex(0xDCE2F2), false, 0.f);
        static const int32 Bufs[4] = {128, 256, 512, 1024};
        for (int32 I = 0; I < 4; ++I)
            DrawButton(CX + 280 * U + I * 105 * U, Y, 95 * U, 36 * U, FString::Printf(TEXT("%d"), Bufs[I]),
                       Cfg.AudioBufferFrames == Bufs[I], 27, Bufs[I]);
        Y += 50 * U;

        Hud->Say(TEXT("Verify Output Routing:"), CX, Y + 18 * U, 15 * U, SHex(0xDCE2F2), false, 0.f);
        const int32 ActiveTone = BoothCueAudio::ActiveTestTone();
        DrawButton(CX + 280 * U, Y, 200 * U, 36 * U,
                   ActiveTone == 1 ? TEXT("PLAYING MASTER...") : TEXT("TEST MASTER (440 Hz)"), ActiveTone == 1, 28, 1);
        DrawButton(CX + 492 * U, Y, 200 * U, 36 * U,
                   ActiveTone == 2 ? TEXT("PLAYING CUE...") : TEXT("TEST CUE (660 Hz)"), ActiveTone == 2, 28, 2);
        Y += 48 * U;

        const FString StatusMsg =
            BoothCueAudio::IsSplitMode()
                ? TEXT("Status: 4-Ch Single-Clock USB Split ACTIVE (Ch 1-2 Master / Ch 3-4 Cue)")
            : BoothCueAudio::IsRunning()
                ? (BoothCueAudio::IsMasterRoutedExternally()
                       ? TEXT("Status: Dual Output ACTIVE (Custom CoreAudio Master + Headphone Cue)")
                       : TEXT("Status: Dual Output ACTIVE (System Default Master + CoreAudio Headphone Cue)"))
                : TEXT("Status: Game Default output (Headphone Cue inactive)");
        Hud->Say(StatusMsg, CX, Y, 13.5f * U, BoothCueAudio::IsRunning() ? SHex(0x52FF9A) : SHex(0x909AB2), false,
                 0.f);
    }
    else if (Tab == 2)
    {
        Hud->Say(TEXT("Key Lock (Master Tempo) Default:"), CX, Y + 18 * U, 15 * U, SHex(0xDCE2F2), false, 0.f);
        DrawButton(CX + 320 * U, Y, 140 * U, 36 * U, Cfg.bKeyLockDefault ? TEXT("ON") : TEXT("OFF"),
                   Cfg.bKeyLockDefault, 30, 0);
        Y += 50 * U;

        Hud->Say(TEXT("Beat Quantize Default:"), CX, Y + 18 * U, 15 * U, SHex(0xDCE2F2), false, 0.f);
        DrawButton(CX + 320 * U, Y, 140 * U, 36 * U, Cfg.bQuantizeDefault ? TEXT("ON") : TEXT("OFF"),
                   Cfg.bQuantizeDefault, 31, 0);
        Y += 50 * U;

        Hud->Say(TEXT("Tempo Fader Range:"), CX, Y + 18 * U, 15 * U, SHex(0xDCE2F2), false, 0.f);
        for (int32 I = 0; I < 4; ++I)
            DrawButton(CX + 320 * U + I * 112 * U, Y, 102 * U, 36 * U,
                       UTF8_TO_TCHAR(FBoothSettingsData::TempoRangeLabel(I)), Cfg.TempoRangeIndex == I, 32, I);
        Y += 58 * U;

        DrawSlider(TEXT("Waveform Zoom"), FString::Printf(TEXT("%.1f s"), Cfg.WaveformZoom),
                   (Cfg.WaveformZoom - 2.5f) / (60.f - 2.5f), 33);
        DrawSlider(TEXT("Beat FX Wet/Dry"),
                   FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Cfg.BeatFxWetDry * 100.f)), Cfg.BeatFxWetDry, 34);

        Hud->Say(TEXT("Reduced Flashing Lights:"), CX, Y + 18 * U, 15 * U, SHex(0xDCE2F2), false, 0.f);
        DrawButton(CX + 320 * U, Y, 140 * U, 36 * U, Cfg.bReducedFlashing ? TEXT("REDUCED") : TEXT("FULL SHOW"),
                   Cfg.bReducedFlashing, 35, 0);
        Y += 50 * U;

        Hud->Say(TEXT("3D Console Mode / Calibration:"), CX, Y + 18 * U, 15 * U, SHex(0xDCE2F2), false, 0.f);
        const int32 CMode = FBoothConsole::GetConsoleModeCVar();
        static const TCHAR* ModeLabels[3] = {TEXT("AUTO 3D/2D"), TEXT("FORCE 3D"), TEXT("FORCE 2D")};
        DrawButton(CX + 320 * U, Y, 145 * U, 36 * U, ModeLabels[FMath::Clamp(CMode, 0, 2)], CMode != 2, 36, 0);
        const bool bZones = FBoothConsole::GetShowZonesCVar();
        DrawButton(CX + 477 * U, Y, 165 * U, 36 * U, bZones ? TEXT("ZONES: ON") : TEXT("ZONES: OFF"), bZones, 37, 0);
    }
    else if (Tab == 3)
    {
        // Left column: Keyboard shortcut reference
        const float HalfW = (CW - 24 * U) * 0.5f;
        Hud->Say(TEXT("MANUAL MIX KEYBOARD SHORTCUTS"), CX, Y, 14 * U, SHex(0xFFD048), true, 0.f);
        static const TCHAR* Keys[] = {
            TEXT("F              Bend into / stand up from Console"),
            TEXT("O              Open / Close Settings"),
            TEXT("TAB            Music Library (Load to Deck 1/2)"),
            TEXT("P / SPACE*     Play / Pause active deck (*bent in)"),
            TEXT("C              Cue (hold to preview, release returns)"),
            TEXT("Y              Sync active deck to other deck"),
            TEXT(", / .          Pitch Bend / Nudge (- / +)"),
            TEXT("1-8* / F1-F8   Hot Cues 1-8 (Shift clears)"),
            TEXT("L / [ / ]      Auto-Loop toggle / Halve / Double"),
            TEXT("I / J          Loop In / Loop Out"),
            TEXT("LEFT / RIGHT*  Beatjump backward / forward"),
            TEXT("H              Headphone PFL toggle"),
            TEXT("M / G / U      Key Lock / Slip Mode / Quantize"),
            TEXT("B              Beat FX On / Off toggle"),
            TEXT("- / = / 0      Color FX sweep down / up / reset"),
            TEXT("Z / X / V*     Low / Mid / High EQ Kill (*bent in)"),
        };
        float KY = Y + 26 * U;
        for (const TCHAR* Line : Keys)
        {
            Hud->Say(Line, CX, KY, 13 * U, SHex(0xCCD4E8), false, 0.f);
            KY += 24 * U;
        }

        // Right column: MIDI Learn mapper
        const float RX = CX + HalfW + 24 * U;
        UBoothMidi* Midi = Hud->GetWorld() ? Hud->GetWorld()->GetSubsystem<UBoothMidi>() : nullptr;
        Hud->Say(TEXT("MIDI LEARN & CUSTOM MAPPING"), RX, Y, 14 * U, SHex(0x52FF9A), true, 0.f);
        const FString DevLine = Midi && !Midi->Found.IsEmpty()
                                    ? FString::Printf(TEXT("Controller: %s"), *Midi->Found)
                                    : TEXT("Controller: Any connected USB MIDI");
        Hud->Say(DevLine, RX, Y + 24 * U, 13 * U, SHex(0x98A6C0), false, 0.f);
        DrawButton(RX + HalfW - 210 * U, Y + 10 * U, 98 * U, 28 * U, TEXT("RESCAN"), false, 41, 0);
        DrawButton(RX + HalfW - 104 * U, Y + 10 * U, 104 * U, 28 * U, TEXT("CLEAR MAP"), false, 42, 0);

        float MY = Y + 52 * U;
        for (int32 I = 0; I < UE_ARRAY_COUNT(GMidiRows); ++I)
        {
            const FMidiLearnRow& R = GMidiRows[I];
            const bool bLearningThis = Midi && Midi->IsLearning() && Midi->LearningAction() == FName(R.Action) &&
                                       Midi->LearningDeck() == R.Deck;
            const FString Bound = Midi ? Midi->DescribeBinding(FName(R.Action), R.Deck) : TEXT("--");
            Hud->Say(R.Label, RX, MY + 13 * U, 13 * U, SHex(0xDCE2F2), false, 0.f);
            DrawButton(RX + HalfW - 170 * U, MY, 170 * U, 26 * U, bLearningThis ? TEXT("WAITING...") : Bound,
                       bLearningThis, 40, I);
            MY += 31 * U;
        }
        if (Midi && !Midi->LearnStatus().IsEmpty())
            Hud->Say(Midi->LearnStatus(), RX, MY + 10 * U, 13 * U, SHex(0xFFD048), false, 0.f);
    }

    // Bottom close button
    DrawButton(X0 + PanelW - 176 * U, Y0 + PanelH - 58 * U, 148 * U, 38 * U, TEXT("DONE"), true, 99, 0);
}

bool FBoothSettingsUI::HandleKeyDown(const UObject* World, const FKey& Key, bool)
{
    if (!bOpen)
        return false;
    if (Key == EKeys::Escape)
    {
        if (World)
            if (UWorld* W = World->GetWorld())
                if (UBoothMidi* Midi = W->GetSubsystem<UBoothMidi>(); Midi && Midi->IsLearning())
                {
                    Midi->CancelLearn();
                    return true;
                }
        Close(World);
        return true;
    }
    if (Key == EKeys::O)
    {
        Close(World);
        return true;
    }
    if (Key == EKeys::Left || Key == EKeys::Q)
    {
        Tab = (Tab + 3) % 4;
        return true;
    }
    if (Key == EKeys::Right || Key == EKeys::E || Key == EKeys::Tab)
    {
        Tab = (Tab + 1) % 4;
        return true;
    }
    return true;
}

void FBoothSettingsUI::ApplyDrag(const UObject* World, FVector2D Mouse)
{
    if (DragAction == 0)
        return;
    const float W = FMath::Max(1.f, float(DragBox.Max.X - DragBox.Min.X));
    const float Norm = FMath::Clamp(float((Mouse.X - DragBox.Min.X) / W), 0.f, 1.f);
    auto& Cfg = FBoothSettings::Get().Data;
    if (DragAction == 24)
        Cfg.CueMix = Norm;
    else if (DragAction == 25)
        Cfg.CueGain = Norm * 1.5f;
    else if (DragAction == 33)
        Cfg.WaveformZoom = FMath::Lerp(2.5f, 60.f, Norm);
    else if (DragAction == 34)
        Cfg.BeatFxWetDry = Norm;
    FBoothSettings::Get().Apply(World);
}

bool FBoothSettingsUI::HandleMouseDown(const UObject* World, FVector2D Mouse)
{
    if (!bOpen)
        return false;
    auto& Cfg = FBoothSettings::Get().Data;
    for (const FHit& H : Hits)
    {
        if (!H.Box.IsInside(Mouse))
            continue;
        switch (H.Action)
        {
        case 1:
            Tab = H.Arg;
            if (Tab == 1)
                RefreshDevices();
            return true;
        case 10:
            Cfg.MixMode = H.Arg;
            FBoothSettings::Get().Save();
            FBoothSettings::Get().Apply(World);
            return true;
        case 20:
            Cfg.AudioOutputMode = H.Arg;
            FBoothSettings::Get().Save();
            FBoothSettings::Get().Apply(World);
            return true;
        case 21:
        case 22:
        {
            std::string& Target = H.Action == 21 ? Cfg.MasterDeviceUid : Cfg.CueDeviceUid;
            if (AudioDevices.IsEmpty())
                RefreshDevices();
            int32 Idx = -1;
            const FString Cur = UTF8_TO_TCHAR(Target.c_str());
            for (int32 I = 0; I < AudioDevices.Num(); ++I)
                if (AudioDevices[I].Uid == Cur)
                    Idx = I;
            if (Idx + 1 < AudioDevices.Num())
                Target = TCHAR_TO_UTF8(*AudioDevices[Idx + 1].Uid);
            else
                Target.clear();
            FBoothSettings::Get().Save();
            FBoothSettings::Get().Apply(World);
            return true;
        }
        case 23:
            RefreshDevices();
            return true;
        case 24:
        case 25:
        case 33:
        case 34:
            DragAction = H.Action;
            DragBox = H.Box;
            ApplyDrag(World, Mouse);
            return true;
        case 26:
            Cfg.bSplitCue = !Cfg.bSplitCue;
            FBoothSettings::Get().Save();
            FBoothSettings::Get().Apply(World);
            return true;
        case 27:
            Cfg.AudioBufferFrames = H.Arg;
            FBoothSettings::Get().Save();
            FBoothSettings::Get().Apply(World);
            return true;
        case 28:
            if (H.Arg == 2 && !BoothCueAudio::IsRunning())
                ABoothHud::Tell(TEXT("Enable Dual Output or 4-Ch Split to test Headphone Cue."), 3.f);
            else
                BoothCueAudio::TriggerTestTone(BoothCueAudio::ActiveTestTone() == H.Arg ? 0 : H.Arg);
            return true;
        case 30:
            Cfg.bKeyLockDefault = !Cfg.bKeyLockDefault;
            FBoothSettings::Get().Save();
            FBoothSettings::Get().Apply(World);
            return true;
        case 31:
            Cfg.bQuantizeDefault = !Cfg.bQuantizeDefault;
            FBoothSettings::Get().Save();
            FBoothSettings::Get().Apply(World);
            return true;
        case 32:
            Cfg.TempoRangeIndex = H.Arg;
            FBoothSettings::Get().Save();
            FBoothSettings::Get().Apply(World);
            return true;
        case 35:
            Cfg.bReducedFlashing = !Cfg.bReducedFlashing;
            FBoothSettings::Get().Save();
            FBoothSettings::Get().Apply(World);
            return true;
        case 36:
            FBoothConsole::SetConsoleModeCVar((FBoothConsole::GetConsoleModeCVar() + 1) % 3);
            return true;
        case 37:
            FBoothConsole::SetShowZonesCVar(!FBoothConsole::GetShowZonesCVar());
            return true;
        case 40:
            if (World)
                if (UWorld* W = World->GetWorld())
                    if (UBoothMidi* Midi = W->GetSubsystem<UBoothMidi>())
                        if (H.Arg >= 0 && H.Arg < UE_ARRAY_COUNT(GMidiRows))
                            Midi->StartLearn(FName(GMidiRows[H.Arg].Action), GMidiRows[H.Arg].Deck);
            return true;
        case 41:
            if (World)
                if (UWorld* W = World->GetWorld())
                    if (UBoothMidi* Midi = W->GetSubsystem<UBoothMidi>())
                        Midi->Look();
            return true;
        case 42:
            if (World)
                if (UWorld* W = World->GetWorld())
                    if (UBoothMidi* Midi = W->GetSubsystem<UBoothMidi>())
                        Midi->ClearUserMap();
            return true;
        case 99:
            Close(World);
            return true;
        default:
            break;
        }
    }
    return true;
}

bool FBoothSettingsUI::HandleMouseMove(const UObject* World, FVector2D Mouse)
{
    if (!bOpen)
        return false;
    if (DragAction != 0)
        ApplyDrag(World, Mouse);
    return true;
}

bool FBoothSettingsUI::HandleMouseUp(const UObject* World)
{
    if (!bOpen)
        return false;
    if (DragAction != 0)
    {
        DragAction = 0;
        FBoothSettings::Get().Save();
    }
    return true;
}
