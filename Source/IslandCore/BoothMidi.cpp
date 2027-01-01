#include "BoothMidi.h"
#include "BoothDeck.h"
#include "BoothFxRack.h"
#include "BoothIntro.h"
#include "BoothMenu.h"
#include "BoothShots.h"
#include "IslandCore.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "MIDIDeviceInputController.h"
#include "MIDIDeviceManager.h"
#include "MIDIDeviceOutputController.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

void UBoothMidi::OnWorldBeginPlay(UWorld& W)
{
    Super::OnWorldBeginPlay(W);
    ReadMaps();
}

void UBoothMidi::Deinitialize()
{
    if (Out && Using >= 0)
        for (const TArray<int32>& B : Maps[Using].Bye)
            Out->SendMIDIControlChange(B[0] & 15, B[1], B[2]);
    if (In)
        In->ShutdownDevice();
    if (Out)
        Out->ShutdownDevice();
    In = nullptr;
    Out = nullptr;
    Super::Deinitialize();
}

void UBoothMidi::ReadMaps()
{
    Maps.Reset();
    UserKnobs.Reset();
    ReadMapsFromDir(ABoothDeck::ShipDir() / TEXT("controllers"), false);
    ReadMapsFromDir(ABoothDeck::MusicSettingsDir() / TEXT("controllers"), true);
}

void UBoothMidi::ReadMapsFromDir(const FString& Dir, bool bUserDir)
{
    TArray<FString> Files;
    IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.json")), true, false);
    for (const FString& F : Files)
    {
        FString Text;
        TSharedPtr<FJsonObject> J;
        if (!FFileHelper::LoadFileToString(Text, *(Dir / F)) ||
            !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) || !J)
        {
            UE_LOG(LogBooth, Warning, TEXT("Controller file %s is broken"), *F);
            continue;
        }
        FMap M;
        M.Name = J->GetStringField(TEXT("name"));
        J->TryGetStringArrayField(TEXT("match"), M.Match);
        J->TryGetStringField(TEXT("help"), M.Help);
        const auto Code = [](const TSharedPtr<FJsonValue>& V) {
            const TArray<TSharedPtr<FJsonValue>>& P = V->AsArray();
            return P.Num() > 1 ? (int32(P[0]->AsNumber()) << 8) | int32(P[1]->AsNumber()) : 0;
        };
        const auto Say = [&](const TCHAR* Which, TArray<TArray<int32>>& To) {
            const TArray<TSharedPtr<FJsonValue>>* Hi;
            if (J->TryGetArrayField(Which, Hi))
                for (const auto& V : *Hi)
                {
                    TArray<int32> B;
                    for (const auto& Q : V->AsArray())
                        B.Add(int32(Q->AsNumber()));
                    if (B.Num() == 3 && (B[0] >> 4) == 11)
                        To.Add(B);
                }
        };
        Say(TEXT("hello"), M.Hello);
        Say(TEXT("bye"), M.Bye); // hands the mixer over to the game, and back to its owner afterwards
        const TArray<TSharedPtr<FJsonValue>>* Controls = nullptr;
        if (J->TryGetArrayField(TEXT("controls"), Controls))
        {
            for (const auto& V : *Controls)
            {
                const TSharedPtr<FJsonObject> O = V->AsObject();
                if (!O)
                    continue;
                FMidiKnob K;
                K.Do = *O->GetStringField(TEXT("do"));
                double N;
                if (O->TryGetNumberField(TEXT("deck"), N))
                    K.Deck = FMath::Clamp(int32(N) - 1, 0, 1);
                if (O->TryGetNumberField(TEXT("per_turn"), N) && N != 0)
                    K.Turn = 1 / N;
                K.bRelative = O->HasField(TEXT("relative")) && O->GetBoolField(TEXT("relative"));
                const TSharedPtr<FJsonValue> Main = O->TryGetField(TEXT("midi")),
                                             Fine = O->TryGetField(TEXT("fine"));
                if (!Main)
                    continue;
                K.Main = Code(Main);
                M.Knobs.Add(K.Main, K);
                if (bUserDir && F == TEXT("user_custom.json"))
                    UserKnobs.Add(K.Main, K);
                if (Fine)
                {
                    FMidiKnob L = K;
                    L.bFine = true;
                    M.Knobs.Add(Code(Fine), L);
                }
                if (K.Do == "play" && !M.Lamp[K.Deck][0])
                    M.Lamp[K.Deck][0] = K.Main;
                else if (K.Do == "cue" && !M.Lamp[K.Deck][1])
                    M.Lamp[K.Deck][1] = K.Main;
            }
        }
        if (bUserDir && F == TEXT("user_custom.json"))
        {
            UE_LOG(LogBooth, Display, TEXT("User MIDI bindings loaded: %d controls"), UserKnobs.Num());
            continue;
        }
        Maps.Add(M);
        UE_LOG(LogBooth, Display, TEXT("Controller file: %s, %d controls"), *M.Name, M.Knobs.Num());
    }
}

void UBoothMidi::StartLearn(FName Action, int32 Deck)
{
    LearnAction = Action;
    LearnDeck = FMath::Clamp(Deck, 0, 1);
    if (!In)
        Look();
    LastLearnNote = FString::Printf(TEXT("Move a MIDI control for %s (Deck %d)..."), *Action.ToString(), LearnDeck + 1);
}

void UBoothMidi::CancelLearn()
{
    LearnAction = NAME_None;
    LastLearnNote.Reset();
}

FString UBoothMidi::LearnStatus() const
{
    return LastLearnNote;
}

bool UBoothMidi::SaveUserMap() const
{
    const FString Dir = ABoothDeck::MusicSettingsDir() / TEXT("controllers");
    IFileManager::Get().MakeDirectory(*Dir, true);
    TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(TEXT("name"), TEXT("User Custom MIDI"));
    TArray<TSharedPtr<FJsonValue>> MatchArr;
    MatchArr.Add(MakeShared<FJsonValueString>(TEXT("")));
    Root->SetArrayField(TEXT("match"), MatchArr);
    TArray<TSharedPtr<FJsonValue>> Controls;
    for (const auto& Pair : UserKnobs)
    {
        TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
        Obj->SetStringField(TEXT("do"), Pair.Value.Do.ToString());
        Obj->SetNumberField(TEXT("deck"), Pair.Value.Deck + 1);
        TArray<TSharedPtr<FJsonValue>> MidiPair;
        MidiPair.Add(MakeShared<FJsonValueNumber>((Pair.Key >> 8) & 0xFF));
        MidiPair.Add(MakeShared<FJsonValueNumber>(Pair.Key & 0x7F));
        Obj->SetArrayField(TEXT("midi"), MidiPair);
        Controls.Add(MakeShared<FJsonValueObject>(Obj));
    }
    Root->SetArrayField(TEXT("controls"), Controls);
    FString OutStr;
    TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutStr);
    if (!FJsonSerializer::Serialize(Root.ToSharedRef(), Writer))
        return false;
    return FFileHelper::SaveStringToFile(OutStr, *(Dir / TEXT("user_custom.json")));
}

void UBoothMidi::ClearUserMap()
{
    UserKnobs.Reset();
    LearnAction = NAME_None;
    LastLearnNote = TEXT("Cleared custom MIDI bindings.");
    const FString File = ABoothDeck::MusicSettingsDir() / TEXT("controllers/user_custom.json");
    IFileManager::Get().Delete(*File, false, true, true);
}

FString UBoothMidi::DescribeBinding(FName Action, int32 Deck) const
{
    for (const auto& Pair : UserKnobs)
    {
        if (Pair.Value.Do == Action && Pair.Value.Deck == Deck)
        {
            const int32 Status = (Pair.Key >> 8) & 0xFF;
            const int32 Data = Pair.Key & 0x7F;
            const TCHAR* Kind = (Status & 0xF0) == 0xB0 ? TEXT("CC") : TEXT("Note");
            return FString::Printf(TEXT("Ch%d %s %d"), (Status & 0x0F) + 1, Kind, Data);
        }
    }
    return TEXT("--");
}

FString UBoothMidi::Look()
{
    const double T0 = FPlatformTime::Seconds();
    TArray<FMIDIDeviceInfo> I, O;
    UMIDIDeviceManager::FindAllMIDIDeviceInfo(I, O);
    LastScan = FPlatformTime::Seconds();
    FString Seen;
    if (In && !IsValid(In))
    {
        In = nullptr;
        Out = nullptr;
    }
    int32 At = -1, Which = -1;
    FString GenericName;
    for (const FMIDIDeviceInfo& D : I)
    {
        Seen += D.DeviceName + TEXT("; ");
        for (int32 M = 0; M < Maps.Num() && At < 0; ++M)
            for (const FString& N : Maps[M].Match)
                if (!N.IsEmpty() && D.DeviceName.Contains(N))
                {
                    At = D.DeviceID;
                    Which = M;
                    break;
                }
    }
    if (At < 0 && I.Num() > 0 && (!UserKnobs.IsEmpty() || !LearnAction.IsNone()))
    {
        At = I[0].DeviceID;
        Which = -1;
        GenericName = I[0].DeviceName;
    }
    if (At < 0)
    {
        if (Found.Len())
        {
            UE_LOG(LogBooth, Display, TEXT("Controller gone: %s"), *Found);
            ABoothHud::Tell(TEXT("Your DJ controller was unplugged"));
            if (ABoothDeck* B = ABoothDeck::Get(this))
                B->LetGo();
        }
        Found.Reset();
        Using = -1;
        In = nullptr;
        Out = nullptr;
    }
    else if (!In)
    {
        In = UMIDIDeviceManager::CreateMIDIDeviceInputController(At, 4096);
        if (In)
        {
            Using = Which;
            Found = Which >= 0 ? Maps[Which].Name : GenericName;
            LastHeard = LastScan;
            High.Reset();
            FMemory::Memset(Lit, -1);
            In->OnMIDIRawEvent.AddWeakLambda(
                this, [this](UMIDIDeviceInputController*, int32, int32 Type, int32 Channel, int32 A, int32 B) {
                    Feed((Type << 4) | ((Channel - 1) & 15), A, B);
                });
            if (Which >= 0)
            {
                for (const FMIDIDeviceInfo& D : O)
                    for (const FString& N : Maps[Which].Match)
                        if (!Out && !N.IsEmpty() && D.DeviceName.Contains(N))
                            Out = UMIDIDeviceManager::CreateMIDIDeviceOutputController(D.DeviceID);
                if (Out)
                    for (const TArray<int32>& B : Maps[Which].Hello)
                        Out->SendMIDIControlChange(
                            B[0] & 15, B[1],
                            B[2]); // the engine counts channels from 0 when sending and from 1 when receiving
                Help = Maps[Which].Help;
            }
            else
            {
                Help = TEXT("Custom MIDI bindings active (configure in Settings -> Controls & MIDI).");
            }
            UE_LOG(LogBooth, Display, TEXT("Controller connected: %s (lights %s)"), *Found,
                   Out ? TEXT("yes") : TEXT("no"));
            if (!bFirst)
                ABoothHud::Tell(TEXT("DJ controller connected"));
        }
    }
    else
    {
        FMemory::Memset(Lit, -1);
        if (Out && Using >= 0)
            for (const TArray<int32>& B : Maps[Using].Hello)
                Out->SendMIDIControlChange(B[0] & 15, B[1], B[2]);
    } // it may have been unplugged for a moment: say hello again
    bFirst = false;
    return FString::Printf(TEXT("%s| using '%s' | %.1f ms"), *Seen, *Found, (FPlatformTime::Seconds() - T0) * 1000);
}

void UBoothMidi::Tick(float Dt)
{
    const ABoothDeck* B = ABoothDeck::Get(this);
    const ABoothIntro* I = ABoothIntro::Get(this);
    if (!B || (Maps.IsEmpty() && UserKnobs.IsEmpty() && LearnAction.IsNone()) || B->FilmClock >= 0)
        return;
    const double T = FPlatformTime::Seconds();
    const bool bStart = I && I->bShowing && !I->bFlying;
    if ((bStart || B->Mode == 1) && !(I && I->bFlying) && T - LastScan > (In ? 20 : 3) &&
        (!In || T - LastHeard > 20))
        Look(); // looking takes a moment, so never in the middle of a mix
    if (!Out || Using < 0)
        return;
    for (int32 D = 0; D < 2; ++D)
        for (int32 L = 0; L < 2; ++L)
        {
            const int32 C = Maps[Using].Lamp[D][L];
            const bool bRun = B->Audio->Deck[D].bRun, bOn = L ? B->On[D] && !bRun : bRun;
            if (!C || Lit[D][L] == int8(bOn))
                continue;
            Lit[D][L] = bOn;
            Out->SendMIDINoteOn((C >> 8) & 15, C & 127, bOn ? 127 : 0);
        }
}

void UBoothMidi::Feed(int32 Status, int32 A, int32 B)
{
    ++Heard;
    LastHeard = FPlatformTime::Seconds();
    if ((Status & 0xF0) == 0x80)
    {
        Status |= 0x10;
        B = 0;
    } // note off is the same as a note at zero
    const int32 Code = (Status << 8) | A;
    if (!LearnAction.IsNone())
    {
        // Ignore Note Off (velocity 0) when learning so button press binds cleanly
        if ((Status & 0xF0) == 0x90 && B == 0)
            return;
        FMidiKnob Learned;
        Learned.Do = LearnAction;
        Learned.Deck = LearnDeck;
        Learned.Main = Code;
        // Remove previous binding for this exact (Action, Deck)
        for (auto It = UserKnobs.CreateIterator(); It; ++It)
            if (It->Value.Do == LearnAction && It->Value.Deck == LearnDeck)
                It.RemoveCurrent();
        UserKnobs.Add(Code, Learned);
        SaveUserMap();
        LastLearnNote = FString::Printf(TEXT("Mapped %s (Deck %d) -> %s"), *LearnAction.ToString(), LearnDeck + 1,
                                        *DescribeBinding(LearnAction, LearnDeck));
        LearnAction = NAME_None;
        return;
    }
    if (const FMidiKnob* UK = UserKnobs.Find(Code))
    {
        High.Add(Code, B);
        Act(*UK, B / 127.f, B);
        return;
    }
    if (!Maps.IsValidIndex(Using))
        return;
    const TMap<int32, FMidiKnob>& Knobs = Maps[Using].Knobs;
    const FMidiKnob* K = Knobs.Find(Code);
    if (!K)
        return;
    if (K->bFine)
    {
        const int32* H = High.Find(K->Main);
        if (H)
            Act(*K, ((*H << 7) | B) / 16383.f, B);
        return;
    }
    High.Add(Code, B);
    Act(*K, B / 127.f, B);
}

void UBoothMidi::Act(const FMidiKnob& K, float V, int32 Raw)
{
    ABoothDeck* B = ABoothDeck::Get(this);
    if (!B)
        return;
    const ABoothIntro* I = ABoothIntro::Get(this);
    if ((I && I->bShowing) || B->Mode != 1)
        return;
    const bool bDown = Raw > 0;
    static const TSet<FName> Turns = {"tempo", "high", "mid", "low", "trim", "filter", "fader", "cross", "master"};
    FBoothMenu* M = ABoothHud::Menu(this);
    const FName Do = K.Do;
    if (Do == "zoom")
    {
        if (M)
            M->Zoom(Raw < 64 ? 1 : -1);
        return;
    }
    if (Do == "browse")
    {
        if (M)
            M->Move(Raw < 64 ? Raw : Raw - 128);
        return;
    }
    if (Do == "browse_press")
    {
        if (M && bDown)
            M->Enter();
        return;
    }
    if (Do == "back")
    {
        if (M && bDown)
        {
            M->Side(-1);
        }
        return;
    }
    if (Do == "load")
    {
        if (M && bDown)
            M->Enter(K.Deck);
        return;
    }
    if (Turns.Contains(Do))
    {
        B->Touched();
        B->Turn(K.Deck, Do, V);
        return;
    }
    if (Do == "play")
    {
        if (bDown)
        {
            B->Touched();
            B->Play(K.Deck);
        }
    }
    else if (Do == "cue")
    {
        B->Touched();
        B->Cue(K.Deck, bDown);
    }
    else if (Do == "sync")
    {
        if (bDown)
        {
            B->Touched();
            B->Sync(K.Deck);
        }
    }
    else if (Do == "jog_touch")
    {
        B->Touched();
        B->Hand(K.Deck, bDown);
    }
    else if (Do == "jog_top" || Do == "jog_side")
    {
        B->Touched();
        B->Jog(K.Deck, (Raw - 64) * K.Turn, Do == "jog_top" && B->Audio->Deck[K.Deck].bHand);
    }
    else if (Do == "pfl")
    {
        if (bDown)
            B->SetCuePfl(K.Deck, !B->Audio->Deck[K.Deck].bCuePfl.load());
    }
    else if (Do == "key_lock")
    {
        if (bDown)
            B->SetKeyLock(K.Deck, !B->Audio->Deck[K.Deck].bKeyLock.load());
    }
    else if (Do == "slip")
    {
        if (bDown)
            B->SetSlip(K.Deck, !B->Audio->Deck[K.Deck].bSlipMode.load());
    }
    else if (Do == "quantize")
    {
        if (bDown)
            B->SetQuantize(K.Deck, !B->bQuantize[K.Deck]);
    }
    else if (Do == "loop_toggle")
    {
        if (bDown)
            B->LoopToggle(K.Deck);
    }
    else if (Do == "loop_in")
    {
        if (bDown)
            B->LoopIn(K.Deck);
    }
    else if (Do == "loop_out")
    {
        if (bDown)
            B->LoopOut(K.Deck);
    }
    else if (Do == "loop_halve")
    {
        if (bDown)
            B->LoopHalve(K.Deck);
    }
    else if (Do == "loop_double")
    {
        if (bDown)
            B->LoopDouble(K.Deck);
    }
    else if (Do == "loop_roll")
    {
        B->LoopRoll(K.Deck, B->LoopBeats[K.Deck], bDown);
    }
    else if (Do == "beatjump_back")
    {
        if (bDown)
            B->Beatjump(K.Deck, -B->BeatjumpBeats[K.Deck]);
    }
    else if (Do == "beatjump_fwd")
    {
        if (bDown)
            B->Beatjump(K.Deck, B->BeatjumpBeats[K.Deck]);
    }
    else if (Do == "kill_low")
    {
        if (bDown)
            B->SetEqKill(K.Deck, 0, !B->Audio->Deck[K.Deck].bKillLow.load());
    }
    else if (Do == "kill_mid")
    {
        if (bDown)
            B->SetEqKill(K.Deck, 1, !B->Audio->Deck[K.Deck].bKillMid.load());
    }
    else if (Do == "kill_high")
    {
        if (bDown)
            B->SetEqKill(K.Deck, 2, !B->Audio->Deck[K.Deck].bKillHigh.load());
    }
    else if (Do == "color_fx_mode")
    {
        if (bDown)
            B->SetColorFxMode(K.Deck,
                              (B->Audio->Deck[K.Deck].ColorFxMode.load() + 1) %
                                  static_cast<int32>(BoothFxRack::EColorFxMode::Count));
    }
    else if (Do == "beat_fx_toggle")
    {
        if (bDown)
            B->ToggleBeatFx();
    }
    else if (Do == "beat_fx_depth")
    {
        B->Audio->BeatFxDepth = FMath::Clamp(V, 0.f, 1.f);
    }
    else if (Do == "beat_fx_next")
    {
        if (bDown)
            B->Audio->BeatFxType = (B->Audio->BeatFxType.load() + 1) %
                                   static_cast<int32>(BoothFxRack::EBeatFxType::Count);
    }
    else if (Do == "beat_fx_div")
    {
        if (bDown)
            B->Audio->BeatFxDivIdx = (B->Audio->BeatFxDivIdx.load() + 1) % BoothFxRack::NumBeatDivisions;
    }
    else if (Do == "cue_mix")
    {
        B->SetCueMix(V);
    }
    else if (Do == "cue_gain")
    {
        B->SetCueGain(V * 1.5f);
    }
    else if (Do == "split_cue")
    {
        if (bDown)
            B->SetSplitCue(!B->Audio->bSplitCue.load());
    }
    else
    {
        const FString DoStr = Do.ToString();
        if (DoStr.StartsWith(TEXT("hot_cue_")) && bDown)
        {
            const int32 Slot = FCString::Atoi(*DoStr.RightChop(8)) - 1;
            if (Slot >= 0 && Slot < ABoothDeck::NumHotCues)
                B->TriggerHotCue(K.Deck, Slot);
        }
    }
}
