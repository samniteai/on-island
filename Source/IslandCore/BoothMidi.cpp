#include "BoothMidi.h"
#include "BoothDeck.h"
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
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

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
    const FString Dir = ABoothDeck::ShipDir() / TEXT("controllers");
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
        for (const auto& V : J->GetArrayField(TEXT("controls")))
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
            if (O->TryGetNumberField(TEXT("beats"), N))
                K.Beats = float(N);
            K.bRelative = O->HasField(TEXT("relative")) && O->GetBoolField(TEXT("relative"));
            const TSharedPtr<FJsonValue> Main = O->TryGetField(TEXT("midi")), Fine = O->TryGetField(TEXT("fine"));
            if (!Main)
                continue;
            K.Main = Code(Main);
            M.Knobs.Add(K.Main, K);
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
            else if (K.Do == "fx_on" && !M.FxLamp)
                M.FxLamp = K.Main;
        }
        Maps.Add(M);
        UE_LOG(LogBooth, Display, TEXT("Controller file: %s, %d controls"), *M.Name, M.Knobs.Num());
    }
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
    for (const FMIDIDeviceInfo& D : I)
    {
        Seen += D.DeviceName + TEXT("; ");
        for (int32 M = 0; M < Maps.Num() && At < 0; ++M)
            for (const FString& N : Maps[M].Match)
                if (D.DeviceName.Contains(N))
                {
                    At = D.DeviceID;
                    Which = M;
                    break;
                }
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
            Found = Maps[Which].Name;
            LastHeard = LastScan;
            High.Reset();
            FMemory::Memset(Lit, -1);
            FxLit = -1;
            In->OnMIDIRawEvent.AddWeakLambda(
                this, [this](UMIDIDeviceInputController*, int32, int32 Type, int32 Channel, int32 A, int32 B) {
                    Feed((Type << 4) | ((Channel - 1) & 15), A, B);
                });
            for (const FMIDIDeviceInfo& D : O)
                for (const FString& N : Maps[Which].Match)
                    if (!Out && D.DeviceName.Contains(N))
                        Out = UMIDIDeviceManager::CreateMIDIDeviceOutputController(D.DeviceID);
            if (Out)
                for (const TArray<int32>& B : Maps[Which].Hello)
                    Out->SendMIDIControlChange(
                        B[0] & 15, B[1],
                        B[2]); // the engine counts channels from 0 when sending and from 1 when receiving
            Help = Maps[Which].Help;
            UE_LOG(LogBooth, Display, TEXT("Controller connected: %s (lights %s)"), *Found,
                   Out ? TEXT("yes") : TEXT("no"));
            if (!bFirst)
                ABoothHud::Tell(TEXT("DJ controller connected"));
        }
    }
    else
    {
        FMemory::Memset(Lit, -1);
        FxLit = -1;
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
    if (!B || !Maps.Num() || B->FilmClock >= 0)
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
    if (const int32 C = Maps[Using].FxLamp; C && FxLit != int8(B->bFx))
    {
        FxLit = B->bFx;
        Out->SendMIDINoteOn((C >> 8) & 15, C & 127, B->bFx ? 127 : 0);
    }
}

void UBoothMidi::Feed(int32 Status, int32 A, int32 B)
{
    ++Heard;
    LastHeard = FPlatformTime::Seconds();
    if (!Maps.Num())
        return;
    const TMap<int32, FMidiKnob>& Knobs = Maps[FMath::Max(0, Using)].Knobs;
    if ((Status & 0xF0) == 0x80)
    {
        Status |= 0x10;
        B = 0;
    } // note off is the same as a note at zero
    const int32 Code = (Status << 8) | A;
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
    else if (Do == "loop" || Do == "loop_in" || Do == "loop_out" || Do == "loop_half" || Do == "loop_double" ||
             Do == "reloop")
    {
        if (!bDown)
            return;
        B->Touched();
        if (Do == "loop")
            B->LoopBeats(K.Deck, K.Beats);
        else if (Do == "loop_in")
            B->LoopIn(K.Deck);
        else if (Do == "loop_out")
            B->LoopOut(K.Deck);
        else if (Do == "reloop")
            B->Reloop(K.Deck);
        else
            B->LoopScale(K.Deck, Do == "loop_half" ? .5f : 2.f);
    }
    else if (Do == "fx_level" || Do == "fx_send")
    {
        B->Touched();
        if (Do == "fx_level")
            B->FxDepth(V);
        else
            B->FxSend(K.Deck, bDown);
    }
    else if (Do == "fx_on" || Do == "fx_cut" || Do == "fx_next" || Do == "fx_prev" || Do == "fx_less" ||
             Do == "fx_more")
    {
        if (!bDown)
            return;
        B->Touched();
        if (Do == "fx_on" || Do == "fx_cut")
            B->FxSwitch(Do == "fx_cut");
        else if (Do == "fx_next" || Do == "fx_prev")
            B->FxPick(Do == "fx_next" ? 1 : -1);
        else
            B->FxTime(Do == "fx_more" ? 1 : -1);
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
}
