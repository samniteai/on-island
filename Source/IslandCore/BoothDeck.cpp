#include "BoothDeck.h"
#include "BoothCueAudio.h"
#include "BoothDspCore.h"
#include "BoothScreens.h"
#include "BoothSettings.h"
#if PLATFORM_MAC
#include "IslandAudio.h"
#endif
#include "BoothHear.h"
#include "BoothLag.h"
#include "BoothFx.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "BoothCarry.h"
#include "IslandCore.h"
#include "Async/Async.h"
#include "EngineUtils.h"
#include "Misc/Paths.h"
#include "Kismet/GameplayStatics.h"
#include "Algo/BinarySearch.h"
#include "BoothIntro.h"
#include "BoothMenu.h"
#include "BoothShots.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Camera/PlayerCameraManager.h"
#include "AudioDevice.h"
#include "AudioMixerBlueprintLibrary.h"
#include "SubmixEffects/AudioMixerSubmixEffectDynamicsProcessor.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<int32> OpeningOn(
    TEXT("Booth.Opening"), 1,
    TEXT("1: the game opens with its own song (Content/Data/theme/opening.txt). 0: with the one in start.txt"));
static bool GBoothOpeningPlayed = false; // game thread, once per play session
#if PLATFORM_MAC
namespace
{
    struct FDeckWorkers
    {
        IslandAudio::FLoadQueue Side[UBoothAudio::Decks];
    };
    TMap<TWeakObjectPtr<ABoothDeck>, TSharedPtr<FDeckWorkers, ESPMode::ThreadSafe>> GDeckWorkers;
}
#endif

bool UBoothAudio::Init(int32& SampleRate)
{
    NumChannels = 2;
    Rate = SampleRate;
    Delay.SetNumZeroed(Rate * 2); // up to 1 s, stereo
    Room.Init(Rate, Acoustics.Decay, Acoustics.SkyScale, Acoustics.bLoft, TravelSky);
    Final.Init(Rate);
    Bus.Init(Rate);
    Rolls.Init(Rate);
    SnareSpace.Init(Rate, Acoustics);
    BeatFx.Init(Rate);
    RmxFx.Prepare(Rate);
    for (FBoothVoice& V : Deck)
        V.PrepareDsp(Rate);
    CueScratch.SetNumZeroed(16384);
    const FBoothAcoustics Shared = FBoothAcoustics::Lobby();
    LobbyRoom.Init(Rate, Shared.Decay, Shared.SkyScale);
    LobbyMix = FlightLanding.load() == InLobby ? 1.f : 0.f;
    return true;
}

void UBoothAudio::BeginDestroy()
{
    BoothCueAudio::ReleaseProducer(this);
    Super::BeginDestroy();
}
struct FBusEase
{
    static constexpr float Push = -6.7f, Back = 4.5f;
    static constexpr float Ride = .75f, Roof = 1.84f, Weight = 3.8f;
    static constexpr float Lows = .6f, Note = 1.1f;
    static constexpr float Scoop = .75f, Top = 1.35f;
    static void Run(FBoothDrumBusSettings& Is)
    {
        Is.Output += Push;
        Is.Level += Back;
        Is.Ride = Ride;
        Is.Weight = Weight;
        Is.LowRoof *= Roof;
        Is.Scoop *= Scoop;
        Is.Damp = FMath::Min(20000.f, Is.Damp * Top);
        if (Is.Boom <= 37.f)
        {
            Is.Boom *= Lows;
            Is.BoomDepth *= Note / Lows;
        }
    }
};

void UBoothAudio::ReadBus(const FString& File)
{
    FBoothDrumBusSettings Is;
    TArray<FString> Lines;
    const bool bThere = FFileHelper::LoadFileToStringArray(Lines, *File);
    int32 Known = 0;
    for (const FString& Line : Lines)
    {
        FString Name, Value;
        if (Line.Split(TEXT(" "), &Name, &Value))
            Known += Is.Read(TCHAR_TO_ANSI(*Name), FCString::Atof(*Value));
    }
    if (bThere && Known)
    {
        UE_LOG(LogBooth, Display, TEXT("Drum bus: %d settings from %s"), Known, *File);
    }
    else
    {
        UE_LOG(LogBooth, Warning, TEXT("Drum bus: %s in %s, its built-in settings are used"),
               bThere ? TEXT("no settings") : TEXT("can't read the file"), *File);
    }
    FBusEase::Run(Is);
    FScopeLock L(&Lock);
    Bus.Set(Is);
}

void UBoothAudio::SetSong(TSharedPtr<FBoothSong> S, int32 D)
{
    FScopeLock L(&Lock);
    Deck[D].Load(S);
}

void UBoothAudio::SeekTo(double Seconds, int32 D)
{
    FScopeLock L(&Lock);
    Deck[D].Seek(Seconds);
}

/** Under the lock, before a piece of sound is made. Both engines read the same clock at the same step, so whoever
 * takes over can work out to the sample where the other one is. */
void UBoothAudio::PassOn(int32 Num)
{
    bQuiet = false;
    if (!Clocked || (!Gives && !Takes))
        return;
    const double Clock = Clocked->GetAudioClock();
    FBoothVoice& V = Deck[Lead];
    if (!V.Song)
        return;
    if (Takes)
    {
        FScopeLock G(&Takes->Lock);
        Waited += Num / 2;
        // Gives stamps the first request at each clock tick. Align on the
        // receiver's first request too, even if warm-up ended mid-tick.
        if (Takes->Swap < 0 && Takes->Clock >= 0 && Waited > Rate * .2f && Clock > RelayClock)
        {
            V.Jump((Takes->At + (Clock - Takes->Clock) * Takes->Speed) * V.Song->SampleRate);
            Takes->Swap = Clock + .06;
        }
        RelayClock = Clock;
        bQuiet = Takes->Swap < 0 || Clock < Takes->Swap - .0001;
    }
    // Unreal asks twice for one block with the clock standing still: only the first answer belongs to that moment,
    // the second is half a block further on
    if (Gives)
    {
        FScopeLock G(&Gives->Lock);
        if (Clock > Gives->Clock)
        {
            Gives->Clock = Clock;
            Gives->At = V.Frame / V.Song->SampleRate;
            Gives->Speed = V.Speed;
        }
        bQuiet |= Gives->Swap >= 0 && Clock >= Gives->Swap - .0001;
    }
}

int32 UBoothAudio::OnGenerateAudio(float* Out, int32 Num)
{
    FMemory::Memzero(Out, Num * sizeof(float));
    FScopeLock L(&Lock);
    PassOn(Num);
    for (FBoothVoice& V : Deck)
        V.Begin(Rate);
    float SumL = 0, SumR = 0;
    int32 Heads = 0;
    const FBoothVoice& ClockVoice = Deck[Lead.load()];
    const FBoothSong* Grid = ClockVoice.Song.Get();
    const bool bMusic = Grid && Grid->SampleRate > 0 && ClockVoice.bRun.load();
    FBoothRollClock Clock;
    const bool bWantRmxXPad = bManualMode.load(std::memory_order_relaxed) && bRmxXPadOn.load(std::memory_order_relaxed);
    if (Pad.Key() || bTapSnare || Rolls.Active() || bWantRmxXPad)
    {
        Rolls.Set(bMusic ? Pad.Key() : 0, Pad.Pitch(), Pad.bKick, FBoothRoom::Open.load() > .5f, Acoustics.bLoft);
        if (!bMusic || !Pad.bArmed || Pad.bKick)
            Rolls.CancelTap();
        else if (bTapSnare)
            Rolls.Tap();
        bTapSnare = false;
        if (bMusic)
            Clock.Init(Grid->Beats.GetData(), Grid->Beats.Num(), Grid->BeatNumber.Num() ? Grid->BeatNumber[0] : 1,
                       Grid->SampleRate, Grid->Bpm, ClockVoice.Frame);
    }
    const bool bRoll = Rolls.Active();
    const bool bSnaring = bMusic && Pad.Key() && !Pad.bKick;
#if !UE_BUILD_SHIPPING
    ReleasePeak = 0.f;
#endif
    // Measure music alone so a roll can never turn itself up. Keep the
    // transient clear on drops and ease it down with a quiet breakdown.
    float MusicEnergy = 0;
    const float Target = FMath::Min(.90f, 2.8f * FMath::Sqrt(SongPower));
    const float DeltaGain = (Target - RollGain) / FMath::Max(1, Num / 2);
    const float Landing = FlightLanding.load();
    const bool bFlying = Landing >= 0.f;
    const bool bLobby = Landing == InLobby;
    const bool bApproach = bLobby || bFlying;
    const FBoothAcoustics Space = bLobby ? FBoothAcoustics::Lobby() : Acoustics;
    const bool bInside = InBooth.load();
    // The title and the flight both hear the PA from the rail. Outside
    // still controls the level rise and crowd, never the room send.
    const float Rail = bInside || bApproach ? 1.f : 0.f;
    const float TargetBus = bInside ? 1.f : 0.f;
    const float Vol = Volume * Master, OpenGoal = bMute ? 0 : 1, Far = Outside,
                MufGoal = Far * Walls * (1 - .55f * FBoothRoom::Open);
    const float MonGoal = FMath::Lerp(Monitor.load(), FBoothAcoustics::Monitor, Rail);
    const float Around = FBoothRoom::Around.load();
    const float WetGoal = bInside
                              ? Space.BoothWet()
                              : (bApproach ? Space.ApproachWet(FMath::Clamp(Landing, 0.f, 1.f)) : Around * .80f);
    const float LobbyStep = (bLobby ? 1.f : -1.f) / (.22f * Rate);
#if !UE_BUILD_SHIPPING
    WetTarget = WetGoal;
    DecayTarget = Space.Decay;
    SkyTarget = bLobby ? LobbyRoom.SkyTarget() : Room.SkyTarget();
#endif
    // Only the music uses the rail perspective. The crowd, glasses and other
    // localized sounds still track the actual listener.
    FBooth8D::FHead Head;
    Perspective += (Rail - Perspective) * (1.f - FMath::Exp(-.5f * Num / (.105f * Rate)));
    const float Out8 = bApproach || bInside ? Perspective : Around;
    if (bApproach)
    {
        Head.At = FVector3f(-60, 0, 168);
        Head.Ahead = FVector3f(1, 0, 0);
        Head.Right = FVector3f(0, 1, 0);
        Head.Up = FVector3f(0, 0, 1);
    }
    else
        Head.At = FMath::Lerp(FVector3f(-60, 0, 168), Head.At, Around);
    if (Perspective > 0.f)
    {
        if (Perspective > .999f)
            Perspective = 1.f;
        Head.At = FMath::Lerp(Head.At, FVector3f(-334, 0, Space.Height), Perspective);
        Head.Ahead = FMath::Lerp(Head.Ahead, FVector3f(1, 0, 0), Perspective);
        Head.Right = FMath::Lerp(Head.Right, FVector3f(0, 1, 0), Perspective);
        Head.Up = FMath::Lerp(Head.Up, FVector3f(0, 0, 1), Perspective);
    }
    const float Bend = FMath::Max(Out8, FMath::Abs(Head.Ahead.Y)), FlatGoal = FBooth8D::Mode == 0 ? 1 : 0;
    const int32 Block = Num / 2;
    const float Close = FMath::SmoothStep(.35f, 1.f, Mon), Warm = 1 - FMath::Exp(-2 * PI * Echo / Rate);
    for (int32 S = 0; S < 2; ++S)
    {
        Weight[S].Set(Heart, Rate);
        Thin[S].Set(Heart * FMath::Pow(Echo / Heart, Close), Rate);
    } // Close: 1 between the monitors, 0 from the shots table on
    for (int32 S = 0; S < 2; ++S)
    {
        const float Y = S ? 1 : -1;
        auto Aim = [&](FBoothSpot& Q, const FVector3f& At, float G) {
            Q.Aim(Head.To(At), G, Block, Rate, .65f + .25f * Bend, .8f * Bend);
        };
        Aim(Side[S], FVector3f(-33, Y * 131, 140), .60f);
        if (Space.bLoft)
        {
            // ROOM SIX. Two front yokes and two stereo fills follow the
            // offset sides of the Terrace. Each yoke carries two cabinets.
            Aim(Hang[S], FVector3f(130, Y * 397, 248), .48f);
            Aim(Hang[S + 2], FVector3f(880, S ? 424.f : -774.f, 243), .22f);
        }
        else
        {
            Aim(Hang[S], FVector3f(81, Y * 331, 297), .40f);
            Aim(Hang[S + 2], FVector3f(5, Y * 335, 297), .30f);
        }
    }
    // The fills follow the front pair. At the Terrace rail the front pair
    // travels 615.88 cm against 329.46 cm for the monitors.
    const int32 Late = Space.bLoft ? FMath::RoundToInt(Rate * .00835027f) : Rate * 8 / 1000;
    const bool bCueOut = BoothCueAudio::IsProducer(this) && BoothCueAudio::IsRunning();
    const float CueMixNow = FMath::Clamp(CueMix.load(std::memory_order_relaxed), 0.f, 1.f);
    const float CueGainNow = FMath::Clamp(CueGain.load(std::memory_order_relaxed), 0.f, 1.5f);
    const bool bSplitNow = bSplitCue.load(std::memory_order_relaxed);
    const int32 CueCap = CueScratch.Num();
    const bool bManualNow = bManualMode.load(std::memory_order_relaxed);
    const bool bFxActive = bManualNow && (bBeatFxOn.load(std::memory_order_relaxed) || BeatFx.Wet > 0.0005f);
    const bool bRecordFxHistory = bManualNow && !bFxActive;
    const int32 FxType = BeatFxType.load(std::memory_order_relaxed);
    const int32 FxTarget = BeatFxTarget.load(std::memory_order_relaxed);
    const int32 FxDivIdx =
        FMath::Clamp(BeatFxDivIdx.load(std::memory_order_relaxed), 0, BoothFxRack::NumBeatDivisions - 1);
    const float FxDepth = BeatFxDepth.load(std::memory_order_relaxed);
    const bool bFxOn = bBeatFxOn.load(std::memory_order_relaxed);
    const float FxBps =
        (Grid && Grid->Bpm > 20.f ? Grid->Bpm : 124.f) / 60.f * FMath::Max(0.25f, ClockVoice.Tempo.load());
    const float FxDivBeats = BoothFxRack::BeatDivisions[FxDivIdx];
    BoothFxRack::FRmxParams RmxNow;
    if (bManualNow)
    {
        RmxNow.SceneMode = RmxSceneMode.load(std::memory_order_relaxed);
        RmxNow.SceneDepth = RmxSceneDepth.load(std::memory_order_relaxed);
        RmxNow.SceneSub = RmxSceneSub.load(std::memory_order_relaxed);
        RmxNow.IsoMode = RmxIsoMode.load(std::memory_order_relaxed);
        RmxNow.IsoLow = RmxIsoLow.load(std::memory_order_relaxed);
        RmxNow.IsoMid = RmxIsoMid.load(std::memory_order_relaxed);
        RmxNow.IsoHigh = RmxIsoHigh.load(std::memory_order_relaxed);
        RmxNow.bXPadOn = bRmxXPadOn.load(std::memory_order_relaxed);
        RmxNow.XPadVoice = RmxXPadVoice.load(std::memory_order_relaxed);
        RmxNow.XPadPos = RmxXPadPos.load(std::memory_order_relaxed);
        RmxNow.XPadPitch = RmxXPadPitch.load(std::memory_order_relaxed);
        RmxNow.bReleaseHeld = bRmxReleaseHeld.load(std::memory_order_relaxed);
        RmxNow.ReleaseMode = RmxReleaseMode.load(std::memory_order_relaxed);
    }
    const bool bRmxActive = bManualNow && (RmxNow.IsAnyActive() || RmxFx.IsTailActive());
    const bool bRecordRmxHistory = bManualNow && !bRmxActive;
    double FallbackRmxBeat = bMusic ? Clock.At(ClockVoice.Frame) : 0.0;
    const double FallbackBeatStep = double(FxBps) / double(FMath::Max(8000, Rate));
    for (int32 I = 0; I + 1 < Num; I += 2)
    {
        Mon += (MonGoal - Mon) * 0.0002f;
        Muf += (MufGoal - Muf) * 0.0003f;
        const double FrameAt = ClockVoice.Frame;
        float A = 0, B = 0;
        float PflL = 0, PflR = 0;
        for (int32 D = 0; D < Decks; ++D)
        {
            float DL = 0, DR = 0;
            Deck[D].Add(DL, DR, bCueOut ? &PflL : nullptr, bCueOut ? &PflR : nullptr);
            if (FxTarget == D)
            {
                if (bFxActive)
                    BeatFx.Process(FxType, bFxOn, FxDepth, FxBps, FxDivBeats, DL, DR);
                else if (bRecordFxHistory)
                    BeatFx.RecordHistory(DL, DR);
            }
            A += DL;
            B += DR;
        }
        if (FxTarget == 2)
        {
            if (bFxActive)
                BeatFx.Process(FxType, bFxOn, FxDepth, FxBps, FxDivBeats, A, B);
            else if (bRecordFxHistory)
                BeatFx.RecordHistory(A, B);
        }
        if (bRmxActive)
        {
            const double BeatVal = bMusic ? Clock.At(FrameAt) : FallbackRmxBeat;
            RmxFx.Process(RmxNow, FxBps, BeatVal, A, B);
            if (RmxFx.ConsumeReleaseReset())
            {
                RmxSceneDepth.store(0.f, std::memory_order_relaxed);
                RmxIsoLow.store(0.5f, std::memory_order_relaxed);
                RmxIsoMid.store(0.5f, std::memory_order_relaxed);
                RmxIsoHigh.store(0.5f, std::memory_order_relaxed);
                bRmxXPadOn.store(false, std::memory_order_relaxed);
                RmxNow.SceneDepth = 0.f;
                RmxNow.IsoLow = RmxNow.IsoMid = RmxNow.IsoHigh = 0.5f;
                RmxNow.bXPadOn = false;
            }
        }
        else if (bRecordRmxHistory)
        {
            RmxFx.RecordHistory(A, B);
        }
        FallbackRmxBeat += FallbackBeatStep;
        if (bCueOut && I + 1 < CueCap)
        {
            float OutCueL, OutCueR;
            if (bSplitNow)
            {
                OutCueL = (PflL + PflR) * 0.5f * CueGainNow;
                OutCueR = (A + B) * 0.5f * CueGainNow;
            }
            else
            {
                OutCueL = FMath::Lerp(PflL, A, CueMixNow) * CueGainNow;
                OutCueR = FMath::Lerp(PflR, B, CueMixNow) * CueGainNow;
            }
            CueScratch[I] = FMath::Clamp(OutCueL, -1.f, 1.f);
            CueScratch[I + 1] = FMath::Clamp(OutCueR, -1.f, 1.f);
        }
        MusicEnergy += A * A + B * B;

        float SnareSend = 0.f;
        if (bRoll)
        {
            float LHit = 0.f, RHit = 0.f;
            const unsigned BeforeHit = Rolls.Hits();
            const float Snare = Rolls.Add(LHit, RHit, Clock.At(FrameAt));
            if (BeforeHit != Rolls.Hits() && OpenGoal > 0 && Vol > 0)
                LampClock.Strike(Pad.bKick, I / 2, Rate);
            RollGain += DeltaGain;
            SnareSend = Snare * RollGain;
            A += LHit * RollGain;
            B += RHit * RollGain;
        }
        // The pad goes through the music's mute, speakers, room, effects and master.
        Open += (OpenGoal - Open) * .003f;
        A *= Open;
        B *= Open;
        SumL += A * A;
        SumR += B * B;
        ++Heads;
        // room: late, darker, with a tail
        Delay[DelayAt * 2] = A;
        Delay[DelayAt * 2 + 1] = B;
        const int32 R = (DelayAt - Late + Rate) % Rate;
        const float DA = Delay[R * 2], DB = Delay[R * 2 + 1];
        DelayAt = (DelayAt + 1) % Rate;
        // Crossfade reflections only. The dry path and the song clock each run once.
        LobbyMix = FMath::Clamp(LobbyMix + LobbyStep, 0.f, 1.f);
        float WetL = 0.f, WetR = 0.f;
        if (LobbyMix < 1.f)
            Room.Run(A, B, WetL, WetR);
        if (LobbyMix > 0.f)
        {
            float SharedL, SharedR;
            LobbyRoom.Run(A, B, SharedL, SharedR);
            WetL = FMath::Lerp(WetL, SharedL, LobbyMix);
            WetR = FMath::Lerp(WetR, SharedR, LobbyMix);
        }
        Wet += (WetGoal - Wet) * .00008f;
        float X, Y;
        // 8D: the same three layers, each from its own place. The bass is taken out first and goes to both ears
        // alike, so it keeps its weight. It has to come from one place only: played twice, 8 ms apart, it cancels
        // itself. Between the monitors the late copy ate 8 dB of the kick at 85 Hz and 10 dB at 200 Hz, so there
        // the hangs only play the higher half and the monitors carry the rest
        Flat += (FlatGoal - Flat) * .0004f;
        const float Air = .30f + .55f * (1 - Mon), Near = .75f * Mon, Over = 1.15f - .73f * Mon;
        HallL += (DA - HallL) * Air;
        HallR += (DB - HallR) * Air;
        const float Dry[2] = {A, B}, Hall[2] = {HallL, HallR};
        float Top[4], Mid = 0, EL = 0, ER = 0;
        for (int32 S = 0; S < 2; ++S)
        {
            float Lo, Hi, Gone, High;
            Weight[S].Run(Dry[S], Lo, Hi);
            Thin[S].Run(Hall[S], Gone, High);
            Body[S] += (Hi - Body[S]) * Warm;
            Mid += Lo * .5f * (Near + Over);
            Top[S] = Hi * Near + Body[S] * Over * Fill * Close;
            Top[S + 2] = High * Over;
        }
        Side[0].Add(Top[0], EL, ER);
        Side[1].Add(Top[1], EL, ER);
        Hang[0].Add(Top[2], EL, ER);
        Hang[1].Add(Top[3], EL, ER);
        Hang[2].Add(Top[2], EL, ER);
        Hang[3].Add(Top[3], EL, ER);
        X = FMath::Lerp(EL, Top[0] + Top[2], Flat) + Mid + WetL * Wet;
        Y = FMath::Lerp(ER, Top[1] + Top[3], Flat) + Mid + WetR * Wet;
        // The release outlives the last hit. Keep it upstream of the same
        // effects and master without adding the music or kick to its send.
        if (SnareSend != 0.f || SnareSpace.Active())
        {
            float TailL, TailR;
            SnareSpace.Run(SnareSend, bSnaring || Rolls.Ringing(), Open, TailL, TailR);
            X += TailL;
            Y += TailR;
#if !UE_BUILD_SHIPPING
            ReleasePeak = FMath::Max3(ReleasePeak, FMath::Abs(TailL), FMath::Abs(TailR));
#endif
        }
        const float K = FMath::Lerp(1.f, 0.03f, Muf);
        LowL += (X - LowL) * K;
        LowR += (Y - LowR) * K;
        Out[I] = LowL;
        Out[I + 1] = LowR;
    }
    LampClock.Finish(Heads, Rate);
    RollGain = Target;
    if (Heads)
        SongPower += (MusicEnergy / (2.f * Heads) - SongPower) * (1.f - FMath::Exp(-Heads / (.35f * Rate)));
    Tipsy.Run(Out, Num, Rate);
    BlockPeak = 0.f;
    // Both paths process the song during preroll. Fade only their outputs so
    // delays, reflections and the look-ahead limiter are warm on takeover.
    const float RelayStep = (bQuiet ? -1.f : 1.f) / (.032f * Rate);
    for (int32 I = 0; I + 1 < Num; I += 2) // last: the bass, the loudness and the limiters. The master knob turns
                                           // it down behind them; only above normal it pushes harder into them
    {
        Vol2 += (Vol - Vol2) * .002f;
        Street += (Far - Street) * .0002f;
        const float Down = FMath::Min(1.f, Vol2) * (1 - .35f * Street);
        // One calibrated insert on the DJ master, including both decks, pad and stereo reverb.
        Dip.Run(Out[I], Out[I + 1], Rate);
        Bus.Run(Out[I], Out[I + 1], TargetBus);
        Final.Run(Out[I], Out[I + 1], FMath::Max(1.f, Vol2), TargetBus, Bus.Near);
        RelayPhase = FMath::Clamp(RelayPhase + RelayStep, 0.f, 1.f);
        const float Level = Down * (RelayPhase * RelayPhase * (3.f - 2.f * RelayPhase));
        Out[I] *= Level;
        Out[I + 1] *= Level;
        Words.Add(Out[I], Out[I + 1], Rate);
#if !UE_BUILD_SHIPPING
        BlockPeak = FMath::Max3(BlockPeak, FMath::Abs(Out[I]), FMath::Abs(Out[I + 1]));
#endif
    }
    FBoothDip::Music = Words.Power;
    FBoothDip::MusicAll = Words.All;
#if !UE_BUILD_SHIPPING
    FBoothHear::Put(FBoothHear::Music, Out, Num);
#endif
    for (FBoothVoice& V : Deck)
        V.End();
    if (Heads)
    {
        const float M = Master;
        LoudL = FMath::Sqrt(SumL / Heads) * M;
        LoudR = FMath::Sqrt(SumR / Heads) * M;
        // Post-PA Master & Headphone Cue routing (wait-free in-flight producer gate)
        if (BoothCueAudio::FProducerScope ProducerGuard(this); ProducerGuard)
        {
            const uint32 SafeFrames = uint32(FMath::Min(Heads, CueCap / 2));
            const bool bRunningNow = BoothCueAudio::IsRunning();
            const bool bSplitModeNow = BoothCueAudio::IsSplitMode();
            const bool bMasterExtNow = BoothCueAudio::IsMasterRoutedExternally();
            float* CueBuf = nullptr;
            if (bRunningNow && SafeFrames > 0)
            {
                if (!bCueOut)
                    FMemory::Memzero(CueScratch.GetData(), SafeFrames * 2 * sizeof(float));
                CueBuf = CueScratch.GetData();
            }
            BoothCueAudio::MixTestTone(Out, CueBuf, SafeFrames, Rate);
            if (bSplitModeNow)
            {
                BoothCueAudio::PushSplitAudio(Out, CueBuf, SafeFrames);
                FMemory::Memzero(Out, Num * sizeof(float));
            }
            else
            {
                if (bRunningNow && CueBuf)
                    BoothCueAudio::PushCueAudio(CueBuf, SafeFrames);
                if (bMasterExtNow)
                {
                    BoothCueAudio::PushMasterAudio(Out, SafeFrames);
                    FMemory::Memzero(Out, Num * sizeof(float));
                }
            }
        }
        else if (BoothCueAudio::IsMasterRoutedExternally() || BoothCueAudio::IsSplitMode())
        {
            // Secondary engine during level handoff: silence USynthComponent output to avoid OS default leak
            FMemory::Memzero(Out, Num * sizeof(float));
        }
    }
    return Num;
}

ABoothDeck::ABoothDeck()
{
    PrimaryActorTick.bCanEverTick = true;
    Audio = CreateDefaultSubobject<UBoothAudio>(TEXT("Audio"));
    RootComponent = Audio;
    Audio->bAllowSpatialization = false;
    Audio->bAutoActivate = false;
}

FString ABoothDeck::LibraryHome()
{
#if !UE_BUILD_SHIPPING
    FString Home;
    if (FParse::Value(FCommandLine::Get(), TEXT("IslandHome="), Home) && !FPaths::IsRelative(Home))
        return Home;
#endif
    return FString();
}

static FString UserDir()
{
#if !UE_BUILD_SHIPPING
    if (FString Home = ABoothDeck::LibraryHome(); Home.Len())
        return Home / TEXT("Library/Application Support/IslandCore");
#endif
    return FPaths::Combine(FPlatformProcess::GetApplicationSettingsDir(
                               {FPlatformProcess::ApplicationSettingsContext::Context::LocalUser, false}),
                           TEXT("IslandCore"));
}

FString ABoothDeck::ShipDir()
{
    return FPaths::ProjectContentDir() / TEXT("Data");
}

// Keep the optional studio exporter separate from the player's own index.
static std::atomic<bool> GIslandNative{false};

void ABoothDeck::UseNativeLibrary(bool bNative)
{
    GIslandNative = bNative;
}

FString ABoothDeck::MusicSettingsDir()
{
    return UserDir();
}

FString ABoothDeck::MakerRoot()
{
    return GIslandNative.load() ? FString() : ConfiguredMakerRoot();
}

FString ABoothDeck::ConfiguredMakerRoot()
{
    return FString();
}

FString ABoothDeck::DataDir()
{
    const FString M = MakerRoot();
    return M.Len() ? M / TEXT("game/data") : UserDir() / TEXT("Songs");
}

FString ABoothDeck::CacheDir()
{
    const FString M = MakerRoot();
    return M.Len() ? M / TEXT("game/cache") : UserDir() / TEXT("Sound");
}

FString ABoothDeck::OpeningDirectory()
{
    return ShipDir() / TEXT("theme");
}

bool ABoothDeck::IsOpeningFile(const FString& Path)
{
    return FPaths::GetPath(Path) == OpeningDirectory();
}

FString ABoothDeck::SongFile(const FString& Id, bool bBundled)
{
    return (bBundled ? OpeningDirectory() : DataDir()) / (Id + TEXT(".json"));
}

ABoothDeck* ABoothDeck::Get(const UObject* Ctx)
{
    UWorld* W = Ctx ? Ctx->GetWorld() : nullptr;
    if (!W)
        return nullptr;
    TActorIterator<ABoothDeck> It(W);
    return It ? *It : nullptr;
}

// Everything that sounds adds up in one place, and the music alone already fills it. So the whole sum gets a
// limiter too, and the 5 dB the engine keeps free below full (PlatformHeadroomDB) can go to loudness. One limiter
// for as long as the game runs: it hears 1 ms ahead, so taking it out and putting a new one in at every club was 1
// ms of dead silence in the middle of the opening song.
static USubmixEffectDynamicsProcessorPreset* GRoof = nullptr;
static uint32 GRoofOn = 0;

void ABoothDeck::Guard()
{
    if (FAudioDevice* D = GetWorld()->GetAudioDeviceRaw())
    {
        D->SetPlatformAudioHeadroom(1.f);
        if (GRoof && GRoofOn == D->DeviceID)
        {
            Roof = GRoof;
            return;
        }
        GRoofOn = D->DeviceID;
    }
    else
        return;
    if (GRoof)
        GRoof->RemoveFromRoot();
    GRoof = Roof = NewObject<USubmixEffectDynamicsProcessorPreset>(GetTransientPackage());
    GRoof->AddToRoot();
    FSubmixEffectDynamicsProcessorSettings& S = Roof->Settings;
    S.DynamicsProcessorType = ESubmixEffectDynamicsProcessorType::Limiter;
    S.PeakMode = ESubmixEffectDynamicsPeakMode::Peak;
    S.LinkMode = ESubmixEffectDynamicsChannelLinkMode::Peak;
    S.InputGainDb = 1.f;
    S.ThresholdDb = -.5f;
    S.KneeBandwidthDb = 0;
    S.LookAheadMsec = 1;
    S.AttackTimeMsec = .1f;
    S.ReleaseTimeMsec = 250;
    S.bAnalogMode = false;
    UAudioMixerBlueprintLibrary::ClearMasterSubmixEffects(this);
    UAudioMixerBlueprintLibrary::AddMasterSubmixEffect(this, Roof);
}

void ABoothDeck::EndPlay(const EEndPlayReason::Type Why)
{
    if (FBoothMenu* Menu = ABoothHud::Menu(this))
        Menu->CancelAllHolds();
    ReleaseRoll();
    HoldBendDir[0] = HoldBendDir[1] = 0;
    bCueHeld[0] = bCueHeld[1] = false;
    if (Audio)
        BoothCueAudio::ReleaseProducer(Audio);
#if PLATFORM_MAC
    if (auto* Workers = GDeckWorkers.Find(this))
    {
        for (auto& Side : (*Workers)->Side)
            Side.Cancel();
        GDeckWorkers.Remove(this);
        for (int32& Ticket : LoadTicket)
            ++Ticket;
    }
#endif
    if (Why == EEndPlayReason::Quit || Why == EEndPlayReason::EndPlayInEditor ||
        (Why == EEndPlayReason::Destroyed && !FBoothCarry::Busy()))
    {
        BoothCueAudio::Shutdown();
        GBoothOpeningPlayed = false;
        FBoothCarry::Drop();
        if (GRoof)
        {
            UAudioMixerBlueprintLibrary::ClearMasterSubmixEffects(this);
            GRoof->RemoveFromRoot();
            GRoof = nullptr;
        }
    }
    Super::EndPlay(Why);
}

/** The opener must be complete inside the game, even on the development Mac. */
static bool HasSound(const FString& Json)
{
    if (!IFileManager::Get().FileExists(*Json))
        return false;
    TUniquePtr<FArchive> F(IFileManager::Get().CreateFileReader(*FPaths::ChangeExtension(Json, TEXT("wav"))));
    if (!F || F->TotalSize() <= 100000)
        return false;
    ANSICHAR Head[4] = {};
    F->Serialize(Head, 4);
    return !FMemory::Memcmp(Head, "RIFF", 4);
}
static float GFloor = 1.f;

void ABoothDeck::BeginPlay()
{
    Super::BeginPlay();
    FBoothSettings::Get().Load();
    Guard();
    const int32 Club = FBoothVenues::Here(this);
    Audio->Acoustics = FBoothAcoustics::Venue(Club);
    GFloor = Club == 4 ? Audio->Acoustics.Wet / .80f : 1.f;
    Audio->ReadBus(ShipDir() / TEXT("sound/drumbus.txt"));
    Audio->Clocked = GetWorld()->GetAudioDeviceRaw();
    TArray<FString> Own;
    if (OpeningOn.GetValueOnGameThread())
    {
        FString Says;
        FFileHelper::LoadFileToString(Says, *(OpeningDirectory() / TEXT("opening.txt")));
        Says.ParseIntoArrayWS(Own);
    } // "id, seconds where it starts, seconds where it goes back there while you're still on the start screen"
    if (Own.Num() > 2)
    {
        LoopFrom = FCString::Atod(*Own[1]);
        LoopTo = FCString::Atod(*Own[2]);
    }
    Audio->FlightLanding = FBoothVenues::Arriving >= 0 ? 0.f : UBoothAudio::InLobby;
    if (FBoothCarry::Give(this))
    {
        Audio->Start();
        FBoothSettings::Get().Apply(this);
        return;
    } // it came along from the club before
    BoothCueAudio::ClaimProducer(Audio);
    Audio->Start();
    if (FirstSong.IsEmpty() && Own.Num() > 2)
    {
        const FString Theme = SongFile(Own[0], true);
        if (HasSound(Theme))
        {
            FirstSong = Theme;
            FirstSongStart = LoopFrom;
            bOpening = true;
        }
    }
    StartFirst();
    FBoothSettings::Get().Apply(this);
}

void ABoothDeck::LibraryRefreshed()
{
    if (!HasActorBegunPlay() || bDeparting)
        return;
    // A reconnect can withdraw songs that were waiting for an automatic mix.
    // A record already playing is in memory and can finish uninterrupted.
    const auto& Allowed = FBoothCrate::Get().ById;
    Bag.Reset();
    BagAt = 0;
    BagName.Reset();
    Line.RemoveAll([&](const FQueued& Item) { return !Allowed.Contains(Item.Id); });
    Past.RemoveAll([&](const FString& Id) { return !Allowed.Contains(Id); });
    if (!Allowed.Contains(Wanted))
        Wanted.Reset();
    if (Song || Asked[0] > 0 || Asked[1] > 0)
        return;
    FirstSong.Reset();
    FirstSongStart = 0;
    StartFirst();
    FBoothSettings::Get().Apply(this);
}

void ABoothDeck::StartFirst() // the opening song if there is one, else the one in start.txt, else the first in the
                              // library
{
    // The bundled opener is already local. Never use an old start.txt or
    // yesterday's crate to touch a library file ahead of today's check.
    const auto& Library = FBoothCrate::Get();
    if (!bOpening && !Library.bReady)
        return;
    if (FirstSong.IsEmpty())
    {
        TArray<FString> L;
        FFileHelper::LoadFileToStringArray(L, *(DataDir() / TEXT("start.txt")));
        FString At;
        if (L.Num() && !L[0].TrimStartAndEnd().Split(TEXT(" "), &FirstSong, &At))
            FirstSong = L[0].TrimStartAndEnd();
        FirstSongStart = FCString::Atof(*At);
    } // "id seconds"
    if (!bOpening && !Library.ById.Contains(FirstSong))
    {
        FirstSong.Reset();
        FirstSongStart = 0;
    }
    if (FirstSong.IsEmpty() && Library.bReady && Library.Lists.Num() && Library.Lists[0].Songs.Num())
    {
        const auto& C = FBoothCrate::Get();
        FirstSong = C.Songs[C.Lists[0].Songs[0]].Id;
        if (MakerRoot().IsEmpty())
        {
            // Prefer the first full, analyzed track in the first playlist for the opening.
            const auto& Picks = C.Lists[C.Lists.Num() > 1 && C.Lists[1].Songs.Num() ? 1 : 0].Songs;
            for (int32 Index : Picks)
                if (C.Songs[Index].Seconds >= 60 && C.Songs[Index].Bpm > 0)
                {
                    FirstSong = C.Songs[Index].Id;
                    break;
                }
        }
    }
    if (!FirstSong.IsEmpty())
        LoadSong(FirstSong, FirstSongStart);
}

void ABoothDeck::LoadSong(const FString& Id, float StartAt, int32 D, bool bGo)
{
    D &= 1;
    const FString Path = Id.EndsWith(TEXT(".json")) ? Id : SongFile(Id);
    const int32 Ticket = ++LoadTicket[D];
    Asked[D] = FPlatformTime::Seconds();
    const auto& Library = FBoothCrate::Get();
    const FString Session = Library.ById.Contains(Id) && !FBoothCrate::Checking() ? Library.Session : FString();
    auto Work = [Weak = TWeakObjectPtr<ABoothDeck>(this), Path, Ticket, StartAt, D, bGo, Session] {
#if PLATFORM_MAC
        if (IslandAudio::FLoadQueue::Cancelled() || IsEngineExitRequested())
            return;
#endif
        FString Error;
        const FString Bare = FPaths::GetBaseFilename(Path);
        const bool bHere = ABoothDeck::IsOpeningFile(Path) ||
                           (IFileManager::Get().FileExists(*Path) &&
                            (IFileManager::Get().FileExists(*(ABoothDeck::CacheDir() / Bare + TEXT(".wav"))) ||
                             IFileManager::Get().FileExists(*FPaths::ChangeExtension(Path, TEXT("wav")))));
        TSharedPtr<FBoothSong> S;
        if (bHere || ABoothDeck::MakerRoot().IsEmpty() || FBoothCrate::Export(Bare, Session))
            S = FBoothSong::Load(Path, Error);
        else
            Error = TEXT("song unavailable in this session");
#if PLATFORM_MAC
        if (IslandAudio::FLoadQueue::Cancelled() || IsEngineExitRequested())
            return;
#endif
        AsyncTask(ENamedThreads::GameThread, [Weak, S, Error, Bare, Ticket, StartAt, D, bGo] {
            ABoothDeck* B = Weak.Get();
            if (!B || Ticket != B->LoadTicket[D])
                return;
            if (!S)
            {
                UE_LOG(LogBooth, Error, TEXT("Song didn't load: %s"), *Error);
                B->Asked[D] = 0;
                if (B->bOpening && !B->Song)
                {
                    B->bOpening = false;
                    B->FirstSong.Reset();
                    B->FirstSongStart = 0;
                    B->StartFirst();
                    return;
                }
                ABoothHud::Tell(TEXT("That song wouldn't open. Is its drive plugged in?"));
                if (B->Wanted == Bare)
                {
                    if (B->Line.Num() && B->Line[0].Id == Bare)
                        B->Line.RemoveAt(0);
                    B->Wanted.Reset();
                    B->bPicked = B->bReturn = B->bHop = false;
                }
                B->NotBefore = FPlatformTime::Seconds() + FMath::Min(20, 1 << FMath::Min(++B->Fails, 5));
                return;
            }
            B->Put(S, Ticket, StartAt, D, bGo);
        });
    };
#if PLATFORM_MAC
    auto& Workers = GDeckWorkers.FindOrAdd(this);
    if (!Workers)
        Workers = MakeShared<FDeckWorkers, ESPMode::ThreadSafe>();
    if (Workers->Side[D].Submit(MoveTemp(Work)))
        Async(EAsyncExecution::Thread, [Workers, D] { Workers->Side[D].Drain(); });
#else
    Async(EAsyncExecution::Thread, MoveTemp(Work));
#endif
}

void ABoothDeck::Put(TSharedPtr<FBoothSong> S, int32 Ticket, double StartAt, int32 D,
                     bool bGo) // the record is on the platter
{
    ABoothDeck* B = this;
    FBoothVoice& V = Audio->Deck[D];
    V.bRun = false;
    B->bSynced[D] = false;
    B->On[D] = S;
    B->Audio->SetSong(S, D);
    double At = StartAt;
    if (At <= 0)
        for (int32 I = 0; I < S->Beats.Num() && I < 5; ++I)
            if (I == 0 || S->BeatNumber[I] == 1)
            {
                At = S->Beats[I];
                if (S->BeatNumber[I] == 1)
                    break;
            } // the first bar line
    if (bOpening && !Song && bGo && Audio->Lead == D && !GBoothOpeningPlayed)
    {
        // Start at the actual cue, preserving its fractional beat. Derive
        // the eighth beat from the supplied grid, with BPM as fallback.
        if (LoopFrom > 0.)
            At = LoopFrom;
        const double Finish = FBoothBlend::TimeAt(*S, FBoothBlend::BeatAt(*S, At) + 8.);
        FScopeLock OpenLock(&Audio->Lock);
        V.Opening.Arm(At * S->SampleRate, Finish * S->SampleRate);
        GBoothOpeningPlayed = true;
    }
    B->bOwnCue[D] = false;
    B->EndBeat[D] = FBoothBlend::EndOf(*S);
    B->OutAt[D] =
        FBoothBlend::TimeAt(*S, FBoothBlend::Leave(*S, FBoothBlend::Parts(*S, B->EndBeat[D]), B->EndBeat[D]));
    B->Fails = 0;
    B->Audio->SeekTo(At, D);
    B->CueAt[D] = At;
    B->Smooth[D] = At;
    V.bRun = bGo;
    B->Ready[D] = Ticket;
    if (B->Mode == 0)
        V.Trim = S->Even;
    else
    {
        const FBoothSettingsData& Cfg = FBoothSettings::Get().Data;
        V.bKeyLock = Cfg.bKeyLockDefault;
        bQuantize[D] = Cfg.bQuantizeDefault;
    }
    // Populate Hot Cues 1..8 from Rekordbox crate marks when available
    static const FLinearColor CuePalette[NumHotCues] = {
        FLinearColor(0.18f, 0.80f, 0.24f), FLinearColor(0.95f, 0.45f, 0.06f), FLinearColor(0.12f, 0.56f, 0.98f),
        FLinearColor(0.90f, 0.16f, 0.24f), FLinearColor(0.76f, 0.22f, 0.94f), FLinearColor(0.96f, 0.84f, 0.10f),
        FLinearColor(0.08f, 0.82f, 0.78f), FLinearColor(0.96f, 0.34f, 0.64f),
    };
    for (int32 Slot = 0; Slot < NumHotCues; ++Slot)
    {
        HotCues[D][Slot].TimeSec = -1.0;
        HotCues[D][Slot].Color = CuePalette[Slot];
        HotCues[D][Slot].Label = FString::Chr(TCHAR('A' + Slot));
    }
    if (const int32* Row = FBoothCrate::Get().ById.Find(S->Id))
    {
        const FCrateSong& Meta = FBoothCrate::Get().Songs[*Row];
        for (const FIntPoint& Mark : Meta.Marks)
        {
            const int32 Slot = Mark.X;
            if (Slot >= 0 && Slot < NumHotCues && S->Seconds > 0.0)
                HotCues[D][Slot].TimeSec = (double(Mark.Y) / 1000.0) * S->Seconds;
        }
    }
    if (B->Audio->Lead == D)
    {
        SwapDrop = -1e6f;
        if (B->Song && B->Song != S)
            B->bOpening = false;
        B->Song = S;
    }
    // Make the estimated tempo available in the browser for this session.
    if (S->bMeasuredTempo)
    {
        auto& Library = FBoothCrate::Get();
        if (const int32* Row = Library.ById.Find(S->Id))
            if (Library.Songs[*Row].Bpm <= 0.f)
                Library.Songs[*Row].Bpm = S->Bpm;
    }
    UE_LOG(LogBooth, Display, TEXT("Deck %d: %s - %s, %.1f bpm, %.0f s, %d beats, %d sections"), D + 1, *S->Artist,
           *S->Title, S->Bpm, S->Seconds, S->Beats.Num(), S->Phrases.Num());
}

void ABoothDeck::PlayPause()
{
    Play(Audio->Lead);
}

void ABoothDeck::Seek(float Seconds)
{
    SwapDrop = -1e6f;
    const int32 D = Audio->Lead;
    Audio->SeekTo(Seconds, D);
    Smooth[D] = Seconds;
}

void ABoothDeck::Play(int32 D)
{
    D &= 1;
    if (bCueHeld[D])
    {
        bCueHeld[D] = false;
        return;
    }
    if (!On[D])
        return;
    if (Audio->Deck[D].bRun)
    {
        Audio->Deck[D].bRun = false;
        return;
    }
    if (bSynced[D] && Audio->Deck[1 - D].bRun)
    {
        FScopeLock Still(&Audio->Lock);
        Sync(D);
        Audio->SeekTo(Audio->Deck[D].Heard + .0052 * Audio->Deck[D].Tempo, D);
        Audio->Deck[D].bRun = true;
    }
    else
        Audio->Deck[D].bRun =
            true; // SYNC stays on, like on the real unit: whenever you press play, it lands on the beat
}

void ABoothDeck::Cue(int32 D, bool bDown)
{
    D &= 1;
    FBoothVoice& V = Audio->Deck[D];
    if (!On[D])
        return;
    if (!bDown)
    {
        if (bCueHeld[D])
        {
            bCueHeld[D] = false;
            V.bRun = false;
            Audio->SeekTo(CueAt[D], D);
        }
        return;
    } // let go: back to the cue point
    if (V.bRun)
    {
        V.bRun = false;
        Audio->SeekTo(CueAt[D], D);
        return;
    }
    const double At = V.Heard;
    if (FMath::Abs(At - CueAt[D]) < .02)
    {
        bCueHeld[D] = true;
        V.bRun = true;
        return;
    }
    int32 I = Algo::LowerBound(On[D]->Beats, At);
    CueAt[D] = At;
    for (int32 K : {I - 1, I})
        if (On[D]->Beats.IsValidIndex(K) && FMath::Abs(On[D]->Beats[K] - At) < .06)
            CueAt[D] = On[D]->Beats[K];
    Audio->SeekTo(CueAt[D], D); // snaps to a beat that is very close
}

void ABoothDeck::Jog(int32 D, float Turns, bool bTop)
{
    FBoothVoice& V = Audio->Deck[D & 1];
    if (V.bRun)
        bSynced[D & 1] = false;
    if (bTop || !V.bRun)
        V.Shove(Turns * 1.8 * (bTop ? 1 : .5));
    else
        V.Bend = FMath::Clamp(V.Bend + Turns * 1.1f, -.35f, .35f);
}

void ABoothDeck::Turn(int32 D, FName What, float X)
{
    FBoothVoice& V = Audio->Deck[D & 1];
    X = FMath::Clamp(X, 0.f, 1.f);
    const auto Knob = FBoothVoice::Knob;
    if (What == "tempo")
        bSynced[D & 1] = false;
    if (What == "tempo")
        V.Tempo = 1 + (X - .5f) * 2 * TempoRange;
    else if (What == "high")
        V.High = Knob(X);
    else if (What == "mid")
        V.Mid = Knob(X);
    else if (What == "low")
        V.Low = Knob(X);
    else if (What == "trim")
        V.Trim = Knob(X);
    else if (What == "filter")
        V.Color = FBoothVoice::Tint(X);
    else if (What == "fader")
        V.Fader = X;
    else if (What == "master")
        Audio->Master = X * 1.25f;
    else if (What == "cross")
    {
        CrossAt = X;
        if (Mode == 0)
        {
            Audio->Deck[0].Cross = FMath::Clamp((1 - X) * 2, 0.f, 1.f);
            Audio->Deck[1].Cross = FMath::Clamp(X * 2, 0.f, 1.f);
        }
        else
        {
            float GainA = 1.f, GainB = 1.f;
            BoothDsp::ComputeCrossfaderGains(X, CrossfaderCurve, GainA, GainB);
            Audio->Deck[0].Cross = GainA;
            Audio->Deck[1].Cross = GainB;
        }
    } // Mode 0 preserves stock full-in-middle crossfade; Manual Mix uses selectable curve
}

void ABoothDeck::Hand(int32 D, bool bOn)
{
    D &= 1;
    FBoothVoice& V = Audio->Deck[D];
    const bool bWasHeld = V.bHand.exchange(bOn);
    if (bWasHeld && !bOn && V.bSlipMode.load() && On[D])
    {
        FScopeLock L(&Audio->Lock);
        if (V.SlipFrame >= 0.0)
            V.Jump(V.SlipFrame);
    }
}

double ABoothDeck::SnapToBeat(int32 D, double Sec) const
{
    D &= 1;
    if (!bQuantize[D] || !On[D] || On[D]->Beats.IsEmpty())
        return Sec;
    const TArray<double>& Beats = On[D]->Beats;
    const int32 Idx = Algo::LowerBound(Beats, Sec);
    double Best = Sec;
    double BestDist = 1e9;
    for (int32 K : {Idx - 1, Idx})
    {
        if (Beats.IsValidIndex(K))
        {
            const double Dist = FMath::Abs(Beats[K] - Sec);
            if (Dist < BestDist)
            {
                BestDist = Dist;
                Best = Beats[K];
            }
        }
    }
    return BestDist < 0.35 ? Best : Sec;
}

void ABoothDeck::TriggerHotCue(int32 D, int32 Slot)
{
    D &= 1;
    if (Slot < 0 || Slot >= NumHotCues || !On[D])
        return;
    Touched();
    FBoothVoice& V = Audio->Deck[D];
    FHotCueSlot& HC = HotCues[D][Slot];
    if (HC.TimeSec < 0.0)
    {
        HC.TimeSec = SnapToBeat(D, V.Heard.load());
        return;
    }
    {
        FScopeLock L(&Audio->Lock);
        V.Jump(FMath::Clamp(HC.TimeSec, 0.0, On[D]->Seconds) * On[D]->SampleRate);
    }
    V.Heard = HC.TimeSec;
    Smooth[D] = HC.TimeSec;
    if (!V.bRun)
        V.bRun = true;
}

void ABoothDeck::ClearHotCue(int32 D, int32 Slot)
{
    D &= 1;
    if (Slot < 0 || Slot >= NumHotCues)
        return;
    HotCues[D][Slot].TimeSec = -1.0;
}

bool ABoothDeck::AutoLoopLocked(int32 D, float Beats)
{
    if (!On[D] || On[D]->Bpm <= 0.f || !Audio)
        return false;
    FBoothVoice& V = Audio->Deck[D];
    const double CurSec = On[D]->SampleRate > 0 ? (V.Frame / On[D]->SampleRate) : V.Heard.load();
    const double StartSec = SnapToBeat(D, CurSec);
    const double BeatDur = 60.0 / FMath::Max(20.f, On[D]->Bpm);
    const double EndSec = FMath::Min(On[D]->Seconds - 0.02, StartSec + double(Beats) * BeatDur);
    if (EndSec <= StartSec + 0.02)
        return false;
    LoopBeats[D] = Beats;
    V.LoopInFrame = StartSec * On[D]->SampleRate;
    V.LoopOutFrame = EndSec * On[D]->SampleRate;
    V.bLoopActive = true;
    return true;
}

void ABoothDeck::AutoLoop(int32 D, float Beats)
{
    D &= 1;
    if (!On[D] || On[D]->Bpm <= 0.f || !Audio)
        return;
    Touched();
    FScopeLock L(&Audio->Lock);
    AutoLoopLocked(D, Beats);
}

void ABoothDeck::LoopIn(int32 D)
{
    D &= 1;
    if (!On[D])
        return;
    Touched();
    FBoothVoice& V = Audio->Deck[D];
    const double InSec = SnapToBeat(D, V.Heard.load());
    V.LoopInFrame = InSec * On[D]->SampleRate;
    if (V.LoopOutFrame.load() <= V.LoopInFrame.load())
        V.bLoopActive = false;
}

void ABoothDeck::LoopOut(int32 D)
{
    D &= 1;
    if (!On[D])
        return;
    Touched();
    FBoothVoice& V = Audio->Deck[D];
    const double OutSec = SnapToBeat(D, V.Heard.load());
    const double OutF = OutSec * On[D]->SampleRate;
    if (V.LoopInFrame.load() >= 0.0 && OutF > V.LoopInFrame.load() + 512.0)
    {
        V.LoopOutFrame = OutF;
        const double BeatDur = 60.0 / FMath::Max(20.f, On[D]->Bpm);
        LoopBeats[D] = float(((OutF - V.LoopInFrame.load()) / On[D]->SampleRate) / BeatDur);
        V.bLoopActive = true;
    }
}

void ABoothDeck::LoopToggle(int32 D)
{
    D &= 1;
    if (!On[D])
        return;
    Touched();
    FBoothVoice& V = Audio->Deck[D];
    if (V.bLoopActive.load())
    {
        V.bLoopActive = false;
        if (V.bSlipMode.load())
        {
            FScopeLock L(&Audio->Lock);
            if (V.SlipFrame >= 0.0)
                V.Jump(V.SlipFrame);
        }
    }
    else if (V.LoopInFrame.load() >= 0.0 && V.LoopOutFrame.load() > V.LoopInFrame.load() + 512.0)
    {
        V.bLoopActive = true;
    }
    else
    {
        AutoLoop(D, LoopBeats[D]);
    }
}

void ABoothDeck::LoopHalve(int32 D)
{
    D &= 1;
    if (!On[D])
        return;
    Touched();
    FBoothVoice& V = Audio->Deck[D];
    LoopBeats[D] = FMath::Max(0.125f, LoopBeats[D] * 0.5f);
    if (V.bLoopActive.load())
    {
        const double InF = V.LoopInFrame.load();
        const double Len = (V.LoopOutFrame.load() - InF) * 0.5;
        if (Len >= 256.0)
            V.LoopOutFrame = InF + Len;
    }
}

void ABoothDeck::LoopDouble(int32 D)
{
    D &= 1;
    if (!On[D])
        return;
    Touched();
    FBoothVoice& V = Audio->Deck[D];
    LoopBeats[D] = FMath::Min(32.f, LoopBeats[D] * 2.f);
    if (V.bLoopActive.load())
    {
        const double InF = V.LoopInFrame.load();
        const double MaxF = (On[D]->Seconds - 0.02) * On[D]->SampleRate;
        const double Len = (V.LoopOutFrame.load() - InF) * 2.0;
        V.LoopOutFrame = FMath::Min(MaxF, InF + Len);
    }
}

void ABoothDeck::LoopRoll(int32 D, float Beats, bool bDown)
{
    D &= 1;
    if (!On[D] || !Audio)
        return;
    Touched();
    FBoothVoice& V = Audio->Deck[D];
    if (bDown)
    {
        FScopeLock L(&Audio->Lock);
        V.SlipFrame = V.Frame;
        if (AutoLoopLocked(D, Beats))
            V.bLoopRoll = true;
        else if (!V.bSlipMode.load(std::memory_order_relaxed))
            V.SlipFrame = -1.0;
    }
    else
    {
        FScopeLock L(&Audio->Lock);
        if (!V.bLoopRoll.load(std::memory_order_relaxed))
            return;
        V.bLoopActive = false;
        V.bLoopRoll = false;
        if (V.SlipFrame >= 0.0)
        {
            V.Jump(V.SlipFrame);
            V.SlipFrame = -1.0;
        }
    }
}

void ABoothDeck::Beatjump(int32 D, float Beats)
{
    D &= 1;
    if (!On[D] || On[D]->Bpm <= 0.f)
        return;
    Touched();
    FBoothVoice& V = Audio->Deck[D];
    const double BeatDur = 60.0 / FMath::Max(20.f, On[D]->Bpm);
    const double ToSec = FMath::Clamp(V.Heard.load() + double(Beats) * BeatDur, 0.0, On[D]->Seconds - 0.02);
    {
        FScopeLock L(&Audio->Lock);
        V.Jump(ToSec * On[D]->SampleRate);
    }
    V.Heard = ToSec;
    Smooth[D] = ToSec;
}

void ABoothDeck::SetSlip(int32 D, bool bOn)
{
    D &= 1;
    FBoothVoice& V = Audio->Deck[D];
    if (bOn)
    {
        FScopeLock L(&Audio->Lock);
        V.SlipFrame = V.Frame;
    }
    V.bSlipMode = bOn;
}

void ABoothDeck::SetQuantize(int32 D, bool bOn)
{
    bQuantize[D & 1] = bOn;
}

void ABoothDeck::SetKeyLock(int32 D, bool bOn)
{
    Audio->Deck[D & 1].bKeyLock = bOn;
}

void ABoothDeck::SetCuePfl(int32 D, bool bOn)
{
    Audio->Deck[D & 1].bCuePfl = bOn;
}

void ABoothDeck::SetEqKill(int32 D, int32 Band, bool bOn)
{
    FBoothVoice& V = Audio->Deck[D & 1];
    if (Band == 0)
        V.bKillLow = bOn;
    else if (Band == 1)
        V.bKillMid = bOn;
    else if (Band == 2)
        V.bKillHigh = bOn;
}

void ABoothDeck::SetColorFxMode(int32 D, int32 InMode)
{
    Audio->Deck[D & 1].ColorFxMode =
        FMath::Clamp(InMode, 0, static_cast<int32>(BoothFxRack::EColorFxMode::Count) - 1);
}

void ABoothDeck::SetTempoRangeIndex(int32 Index)
{
    TempoRangeIndex = FMath::Clamp(Index, 0, 3);
    TempoRange = FBoothSettingsData::TempoRangeForIndex(TempoRangeIndex);
}

void ABoothDeck::SetCrossfaderCurve(int32 Curve)
{
    CrossfaderCurve = FMath::Clamp(Curve, 0, static_cast<int32>(BoothDsp::ECrossfaderCurve::Count) - 1);
    if (Mode == 1)
        Turn(0, "cross", CrossAt);
}

void ABoothDeck::SetColorResonance(int32 D, float Res)
{
    Audio->Deck[D & 1].ColorRes = FMath::Clamp(Res, 0.f, 1.f);
}

void ABoothDeck::SetPitchBendHold(int32 D, int32 Dir)
{
    D &= 1;
    HoldBendDir[D] = FMath::Clamp(Dir, -1, 1);
    if (HoldBendDir[D] == 0)
        Audio->Deck[D].Bend = 0.f;
    else
    {
        bSynced[D] = false;
        Audio->Deck[D].Bend = HoldBendDir[D] * 0.08f;
    }
}

void ABoothDeck::ResetManualState()
{
    HoldBendDir[0] = HoldBendDir[1] = 0;
    bCueHeld[0] = bCueHeld[1] = false;
    bHands = false;
    CrossAt = 0.5f;
    if (!Audio)
        return;
    {
        FScopeLock L(&Audio->Lock);
        Audio->bManualMode = false;
        Audio->bBeatFxOn = false;
        Audio->BeatFx.Reset();
        Audio->RmxSceneDepth = 0.f;
        Audio->RmxIsoLow = Audio->RmxIsoMid = Audio->RmxIsoHigh = 0.5f;
        Audio->bRmxXPadOn = false;
        Audio->bRmxReleaseHeld = false;
        Audio->RmxFx.Reset();
        for (int32 D = 0; D < UBoothAudio::Decks; ++D)
        {
            FBoothVoice& V = Audio->Deck[D];
            V.bHand = false;
            V.Bend = 0.f;
            V.bLoopActive = false;
            V.bLoopRoll = false;
            V.bSlipMode = false;
            V.SlipFrame = -1.0;
            V.SlipHeard = -1.0;
            V.LoopInFrame = -1.0;
            V.LoopOutFrame = -1.0;
            V.bKeyLock = false;
            V.bCuePfl = false;
            V.bKillHigh = false;
            V.bKillMid = false;
            V.bKillLow = false;
            V.ColorFxMode = 0;
            V.ColorRes = 0.35f;
            V.Color = 0.f;
            V.Cross = 1.f;
        }
    }
}

void ABoothDeck::InstantDouble(int32 DestDeck)
{
    DestDeck &= 1;
    const int32 SrcDeck = 1 - DestDeck;
    if (!On[SrcDeck] || !Audio)
        return;
    Touched();
    const FBoothVoice& Src = Audio->Deck[SrcDeck];
    FBoothVoice& Dst = Audio->Deck[DestDeck];
    HoldBendDir[DestDeck] = 0;
    const int32 Ticket = ++LoadTicket[DestDeck];
    Ready[DestDeck] = Ticket;
    Asked[DestDeck] = 0;
    bSynced[DestDeck] = false;
    bOwnCue[DestDeck] = bOwnCue[SrcDeck];
    EndBeat[DestDeck] = EndBeat[SrcDeck];
    OutAt[DestDeck] = OutAt[SrcDeck];
    On[DestDeck] = On[SrcDeck];
    if (Audio->Lead == DestDeck)
        Song = On[SrcDeck];
    {
        FScopeLock L(&Audio->Lock);
        Dst.Load(On[SrcDeck]);
        Dst.Frame = Src.Frame;
        Dst.Heard = Src.Heard.load();
    }
    Dst.Tempo = Src.Tempo.load();
    Dst.bKeyLock = Src.bKeyLock.load();
    Dst.bSlipMode = Src.bSlipMode.load();
    bQuantize[DestDeck] = bQuantize[SrcDeck];
    LoopBeats[DestDeck] = LoopBeats[SrcDeck];
    CueAt[DestDeck] = CueAt[SrcDeck];
    Smooth[DestDeck] = Smooth[SrcDeck];
    for (int32 Slot = 0; Slot < NumHotCues; ++Slot)
        HotCues[DestDeck][Slot] = HotCues[SrcDeck][Slot];
    Dst.bRun = Src.bRun.load();
    ABoothHud::Tell(FString::Printf(TEXT("Instant Doubles: Deck %d -> Deck %d"), SrcDeck + 1, DestDeck + 1), 2.5f);
}

bool ABoothDeck::NearBooth() const
{
    if (FilmClock >= 0 || bDeparting)
        return false;
    const APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
    const APawn* DJ = PC ? PC->GetPawn() : nullptr;
    if (!DJ || PC->GetViewTarget() != DJ)
        return false;
    if (const ABoothIntro* Intro = ABoothIntro::Get(this); Intro && Intro->bShowing)
        return false;
    if (const AShotsTable* Table = AShotsTable::Get(this); Table && (Table->bAtTable || Table->bBusy))
        return false;
    FVector Anchor = GetActorLocation();
    if (const ABoothScreens* Sc = ABoothScreens::Get(this); Sc && !Sc->MixerTop.IsZero())
        Anchor = Sc->MixerTop;
    return FVector::Dist2D(DJ->GetActorLocation(), Anchor) <= 270.f;
}

void ABoothDeck::SetBeatFx(int32 Type, int32 Target, int32 DivIdx, float Depth, bool bOn)
{
    Audio->BeatFxType = FMath::Clamp(Type, 0, static_cast<int32>(BoothFxRack::EBeatFxType::Count) - 1);
    Audio->BeatFxTarget = FMath::Clamp(Target, 0, 2);
    Audio->BeatFxDivIdx = FMath::Clamp(DivIdx, 0, BoothFxRack::NumBeatDivisions - 1);
    Audio->BeatFxDepth = FMath::Clamp(Depth, 0.f, 1.f);
    Audio->bBeatFxOn = bOn;
}

void ABoothDeck::ToggleBeatFx()
{
    Audio->bBeatFxOn = !Audio->bBeatFxOn.load();
}

void ABoothDeck::SetCueMix(float V)
{
    Audio->CueMix = FMath::Clamp(V, 0.f, 1.f);
}

void ABoothDeck::SetCueGain(float V)
{
    Audio->CueGain = FMath::Clamp(V, 0.f, 1.5f);
}

void ABoothDeck::SetSplitCue(bool bOn)
{
    Audio->bSplitCue = bOn;
}

void ABoothDeck::Sync(int32 D)
{
    D &= 1;
    const int32 O = 1 - D;
    if (!On[0] || !On[1] || On[D]->Bpm <= 0 || On[O]->Bpm <= 0)
        return;
    FBoothVoice& V = Audio->Deck[D];
    const double Now = V.Heard, There = Audio->Deck[O].Heard;
    float R = On[O]->Bpm * Audio->Deck[O].Tempo / On[D]->Bpm;
    while (R > 1.4f)
        R /= 2;
    while (R < .7f)
        R *= 2;
    V.Tempo = R;
    bSynced[D] = true;
    const FSongMoment A = On[O]->At(There), B = On[D]->At(Now);
    float Gap = FMath::Frac(A.Beat) - FMath::Frac(B.Beat);
    if (Gap > .5f)
        Gap -= 1;
    if (Gap < -.5f)
        Gap += 1;
    double To = Now + Gap * 60 / On[D]->Bpm;
    if (To < 0)
        To += 60 / On[D]->Bpm;
    Audio->SeekTo(To, D);
}

FString ABoothDeck::Report() const
{
    FString R = FString::Printf(TEXT("swap at %.1f lead %d cross %.2f auto %.1f mute %d next %s"), SwapsAt(),
                                Audio->Lead.load() + 1, CrossAt, AutoStep, int32(Audio->bMute.load()),
                                HasNext() ? *On[1 - Front()]->Title.Left(18) : TEXT("-"));
    R += FString::Printf(TEXT(" queue %d past %d:"), Line.Num(), Past.Num());
    for (int32 I = 0; I < FMath::Min(5, Line.Num()); ++I)
    {
        const int32* K = FBoothCrate::Get().ById.Find(Line[I].Id);
        R += FString::Printf(TEXT(" [%s%s]"), Line[I].bMine ? TEXT("*") : TEXT(""),
                             K ? *FBoothCrate::Get().Songs[*K].Title.Left(12) : *Line[I].Id);
    }
    for (int32 D = 0; D < UBoothAudio::Decks; ++D)
    {
        const FBoothVoice& V = Audio->Deck[D];
        R += FString::Printf(
            TEXT(
                " | deck %d %s %s at %.2f cue %.2f speed %.3f tempo %.4f hi %.2f mid %.2f low %.2f trim %.2f filter %+.2f fader %.2f hand %d beat %.3f"),
            D + 1, On[D] ? *On[D]->Title.Left(18) : TEXT("empty"), V.bRun ? TEXT("PLAY") : TEXT("stop"),
            V.Heard.load(), CueAt[D], V.Speed.load(), V.Tempo.load(), V.High.load(), V.Mid.load(), V.Low.load(),
            V.Trim.load(), V.Color.load(), V.Fader.load(), int32(V.bHand), On[D] ? On[D]->At(V.Heard).Beat : 0.f);
    }
#if !UE_BUILD_SHIPPING
    {
        FScopeLock GuardRoll(&Audio->Lock);
        R += FString::Printf(TEXT(" | pad open=%d voice=%s key=%d semis=%.2f hits=%u gain=%.3f trim=%.2f"),
                             int32(Roll.bArmed), Roll.bKick ? TEXT("kick") : TEXT("snare"), Roll.Key(),
                             Roll.Pitch(), Audio->Rolls.Hits(), Audio->RollGain, 0.f);
        R += FString::Printf(TEXT(" cues=%u glow=%.3f"), Audio->LampClock.Sent, PadLights.Peak);
        R += FString::Printf(
            TEXT(
                " sky=%.2f booth=%d room=%.3f mon=%.3f bus=%.3f insert=%.3f decay=%.2f perspective=%.3f peak=%.4f"),
            FBoothRoom::Open.load(), int32(Audio->InBooth.load()), Audio->Wet, Audio->Mon, Audio->Bus.Near,
            Audio->Bus.Insert, Audio->Acoustics.Decay, Audio->Perspective, Audio->BlockPeak);
        R += FString::Printf(TEXT(" lift=%.3f build=%d since=%.2f"),
                             FMath::Max(Audio->Deck[0].AutoLift.load(), Audio->Deck[1].AutoLift.load()),
                             int32(BuildingToSwap()), Moment.BeatsSinceDrop);
        R += FString::Printf(TEXT(" landing=%.3f snareTail=%.7f"), Audio->FlightLanding.load(), Audio->ReleasePeak);
        const FBoothOpeningFilter& Filter = Audio->Deck[Audio->Lead.load()].Opening;
        R += FString::Printf(
            TEXT(" opening=%.5f wetLP=%.4f hzLP=%.0f lobby=%.3f wetGoal=%.3f decayGoal=%.2f skyGoal=%.2f"),
            Filter.Progress, Filter.Wet, Filter.Hz, Audio->LobbyMix, Audio->WetTarget, Audio->DecayTarget,
            Audio->SkyTarget);
    }
#endif
    return R;
}

bool ABoothDeck::AtDecks() const
{
    if (Mode != 0 || FilmClock >= 0 || bDeparting)
        return false;
    if (const FBoothMenu* Menu = ABoothHud::Menu(this); Menu && Menu->Pointing())
        return false;
    const APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
    const APawn* DJ = PC ? PC->GetPawn() : nullptr;
    if (!DJ || PC->GetViewTarget() != DJ)
        return false;
    if (const ABoothIntro* Intro = ABoothIntro::Get(this); Intro && Intro->bShowing)
        return false;
    if (const AShotsTable* Table = AShotsTable::Get(this); Table && (Table->bAtTable || Table->bBusy))
        return false;
    const FVector At = DJ->GetActorLocation();
    const FRotator View = PC->GetControlRotation().GetNormalized();
    return FBoothRoll::InRange(At.X, At.Y, View.Yaw, Roll.bArmed, View.Pitch);
}

void ABoothDeck::ReleaseRoll()
{
    Roll.Release();
    FScopeLock GuardRoll(&Audio->Lock);
    Audio->Pad = Roll;
    Audio->bTapSnare = false;
    Audio->Rolls.Stop();
    Audio->LampClock.Clear();
    PadLights = {};
}

void ABoothDeck::GlideRoll(float Dt)
{
    if (!Roll.Glide(Dt))
        return;
    FScopeLock GuardRoll(&Audio->Lock);
    Audio->Pad = Roll;
}

bool ABoothDeck::UseRoll(int32 Button)
{
    if (Mode != 0 || (!Roll.bArmed && Button))
        return false;
    if (!AtDecks())
    {
        const bool bWasOpen = Roll.bArmed;
        ReleaseRoll();
        if (!Button && !bWasOpen)
            ABoothHud::Tell(TEXT("Face the decks in the booth to use the roll pad."));
        return Button == 0;
    }
    if (Roll.bKick && Button >= FBoothRoll::Strike)
        return false;
    Roll.Press(Button);
    FScopeLock GuardRoll(&Audio->Lock);
    Audio->Pad = Roll;
    if (Button == FBoothRoll::Strike)
        Audio->bTapSnare = true;
    if (!Roll.bArmed || Button == 8 || (Button == 5 && !Roll.bPlaying))
    {
        Audio->bTapSnare = false;
        if (!Roll.bArmed || Button == 5)
            Audio->Rolls.Stop();
        Audio->LampClock.Clear();
        PadLights = {};
    }
    return true;
}

void ABoothDeck::LeadTo(int32 D) // the room follows another deck from here, and its beat count runs on
{
    SwapDrop = -1e6f;
    const float Was = Moment.Beat;
    Audio->Lead = D;
    if (!On[D])
        return;
    if (Song != On[D])
        bOpening = false;
    Song = On[D];
    Smooth[D] = Audio->Position(D);
    Shift = FMath::RoundToFloat(Was - Song->At(Smooth[D] - LateNow).Beat);
    OwnDrop = -1e6f;
    NoBass = 0;
    Idle = 0;
}

/** Sound takes a moment to get out of the Mac, longest over Bluetooth, and a picture takes a moment to get on the
 * screen. This is the difference. */
double ABoothDeck::Late(float Dt)
{
    if (FilmClock >= 0)
        return LateNow = 0;
    Frame += (FMath::Min(Dt, .1f) - Frame) * .02f;
    if ((LagAt -= Dt) <= 0)
    {
        LagAt = 2;
        Async(EAsyncExecution::ThreadPool, [] { FBoothLag::Look(); });
    }
    const double Goal = FMath::Clamp(FBoothLag::Sound.load() + Queue - (Frame * 2.9 + .010), -.05, .40);
    return LateNow += FMath::Clamp(Goal - LateNow, -.05 * Dt, .05 * Dt);
}

FBoothAccents ABoothDeck::SongLights(bool bCalm) const
{
    FBoothAccents Out;
    if (!Moment.bPlaying || !Audio)
        return Out;
    // Each record has its own grid, heard time and fader. The room's cue
    // still follows the lead. A rising second deck can answer it on the rig.
    // The existing monitor mute deliberately keeps the light show running.
    for (int32 D = 0; D < UBoothAudio::Decks; ++D)
    {
        const FBoothVoice& Voice = Audio->Deck[D];
        const float Gain = Voice.Reaches();
        if (!On[D] || Gain <= .02f || Voice.bHand)
            continue;
        const float Speed = FilmClock >= 0 ? 1.f : Voice.Speed.load();
        const float Low = Gain * Voice.Bass() * (1.f - .85f * Voice.AutoLift.load());
        const float Tone = Voice.Color.load();
        const float Pass =
            (1.f - FMath::SmoothStep(.28f, .66f, -Tone)) * (1.f - FMath::SmoothStep(.79f, 1.f, Tone));
        const float Top = Gain * Pass * FMath::Min(1.f, .56f * Voice.Mid.load() + .44f * Voice.High.load());
        On[D]->AddAccents(Out, Smooth[D] - LateNow * Speed, Speed, Low, Top, bCalm);
    }
    return Out;
}

void ABoothDeck::Follow(float Dt)
{
    const bool bWasBuilding = bSwapBuild;
    bSwapBuild = false;
    // the louder deck is the one the room dances to; a close call keeps the one it had
    int32 L = Audio->Lead;
    const auto Pull = [&](int32 D) {
        const FBoothVoice& V = Audio->Deck[D];
        return V.Reaches() * (.35f + .65f * V.Bass());
    };
    if (FilmClock < 0 && On[1 - L] && Pull(1 - L) > Pull(L) * 1.2f + .04f)
    {
        L = 1 - L;
        const float Kept = NoBass;
        LeadTo(L);
        NoBass = Kept;
    }
    // the sound card reports in lumps of about 21 ms: run our own clocks and lean them gently toward the real ones,
    // or the dancing stutters
    for (int32 D = 0; D < UBoothAudio::Decks; ++D)
    {
        const FBoothVoice& Q = Audio->Deck[D];
        const double Real = Q.Heard, Adv = Q.bRun && !Q.bHand ? Dt * Q.Speed : 0, Off = Real - (Smooth[D] + Adv);
        Smooth[D] += Adv;
        Smooth[D] =
            FMath::Abs(Off) > .12 ? Real : Smooth[D] + Off * FMath::Min(1.f, Dt * (Q.bHand || !Q.bRun ? 30 : 4));
    }
    if (On[L])
        Song = On[L];
    if (!Song)
        return;
    const FBoothVoice& V = Audio->Deck[L];
    const bool bGo = V.bRun;
    if (FilmClock >= 0)
        Smooth[L] = FilmClock;
    const float Before = Moment.Beat;
    Moment = Song->At(Smooth[L] - Late(Dt) * V.Speed);
    Moment.Beat += Shift;
    Moment.Ahead = LateNow * V.Speed * Song->Bpm / 60;
    Moment.bPlaying = bGo && V.Reaches() > .02f;
    if (FilmClock < 0) // no music: a slow count keeps them swaying, and hands over on a whole beat
    {
        const float Whole = FMath::CeilToFloat(Idle);
        if (!Moment.bPlaying)
            Idle += Dt * 1.1f;
        else if (Idle > 0)
            Idle = FMath::Min(Whole, Idle + Dt * .5f);
        Moment.Beat += Idle;
        if (Moment.bPlaying && Idle > 0 && Idle >= Whole)
        {
            Shift += Whole;
            Idle = 0;
        }
    }
    const float Step = FMath::Clamp(Moment.Beat - Before, 0.f, 2.f);
    // play with the bass and the room follows: take it out for two bars or more and they wait for it, bring it back
    // and that is a drop
    float Bass = 0;
    for (const FBoothVoice& Q : Audio->Deck)
        Bass += Q.Reaches() * Q.Bass();
    Thump = Moment.bPlaying && !Audio->bMute ? FMath::Min(1.f, Bass) : 0.f;
    if (Moment.bPlaying && Bass < .3f)
    {
        NoBass += Step;
        if (NoBass > 4)
        {
            Moment.Part = ESongPart::Build;
            Moment.PartProgress = FMath::Min(1.f, NoBass / 32);
            Moment.BeatsToDrop = NoBass < 23 ? 24 - NoBass : 32;
            Moment.Tension = FMath::Max(Moment.Tension, FMath::Clamp((32 - Moment.BeatsToDrop) / 31, 0.f, 1.f));
            Moment.BeatsSinceDrop = 1000;
            Moment.Hype = .4f + .4f * Moment.PartProgress;
        }
    }
    else
    {
        if (NoBass >= 8 && Bass > .5f)
            OwnDrop = Moment.Beat;
        if (Bass > .5f)
            NoBass = 0;
    }
    const float Mine = Moment.Beat - OwnDrop;
    if (Mine >= 0 && Mine < 32 && Mine < Moment.BeatsSinceDrop && NoBass <= 4)
    {
        Moment.Part = ESongPart::Drop;
        Moment.BeatsSinceDrop = Mine;
        Moment.Hype = 1;
    }
    // The auto high-pass is independent of the low EQ. Count its build on the mix grid,
    // changing units when the room follows the incoming deck (some grids run at half speed).
    if (Mode == 0 && FilmClock < 0 && Moment.bPlaying && Blending() && Plan.HasLift())
    {
        const bool bIncoming = L != int32(AutoFrom);
        const float U = AutoStep - Plan.Before, To = Moment.Ahead - U * (bIncoming ? Plan.Q : 1.f);
        if (bWasBuilding && bIncoming && SwapDrop < -1e5f && (To <= 0 || U >= 0))
            SwapDrop =
                Moment.Beat + To; // keep the downbeat even if the fade ends before a delayed picture catches up
        const float Span = FBoothBlend::LiftBeats * (bIncoming ? Plan.Q : 1.f);
        if (U >= -FBoothBlend::LiftBeats && To > 0)
        {
            bSwapBuild = true;
            Moment.Part = ESongPart::Build;
            Moment.PartProgress = FMath::Clamp(1 - To / Span, 0.f, 1.f);
            Moment.BeatsToDrop = To;
            Moment.BeatsSinceDrop = 1000;
            Moment.DropSize = 1;
            Moment.BreakBeats = Span;
            Moment.Tension = FMath::Max(Moment.Tension, Moment.PartProgress);
            Moment.Hype = .4f + .4f * Moment.PartProgress;
        }
    }
    const float Since = Moment.Beat - SwapDrop;
    if (Mode == 0 && FilmClock < 0 && !bSwapBuild && Since >= 0 && Since < 32)
    {
        // A real drop on the same downbeat shares this reaction. A later drop or break takes over.
        if (Moment.BeatsSinceDrop + .25f < Since || (Since >= 8 && FBoothBlend::Soft(Moment.Part)))
            SwapDrop = -1e6f;
        else
        {
            Moment.Part = ESongPart::Drop;
            Moment.PartProgress = Since / 32;
            Moment.BeatsSinceDrop = Since;
            Moment.DropSize = 1;
            Moment.Hype = 1;
            if (Moment.BeatsToDrop + Since < .25f)
                Moment.BeatsToDrop = 1000;
        }
    }
    if (!Moment.bPlaying)
    {
        Moment.Low = Moment.Mid = Moment.High = 0;
        Moment.Hype = 0.1f;
    }
}

void ABoothDeck::Fill()
{
    if (!Bag.Num())
    {
        const auto& C = FBoothCrate::Get();
        const FCrateList* Take = C.Lists.Num() ? &C.Lists[0] : nullptr;
        for (const FCrateList& L : C.Lists)
            if (L.Songs.Num() >= 20 && L.Name != TEXT("All songs"))
            {
                Take = &L;
                break;
            }
        if (Take)
        {
            for (int32 I : Take->Songs)
                Bag.Add(C.Songs[I].Id);
            BagName = Take->Name;
        }
    } // nothing picked yet: your first real playlist
    int32 Auto = 0;
    for (const FQueued& Q : Line)
        Auto += !Q.bMine;
    const int32 Most = FMath::Min(20, Bag.Num());
    for (int32 Try = 0; Auto < Most && Try < 60; ++Try)
    {
        const FString& Id = Bag[BagAt++ % Bag.Num()];
        const FString Before = Line.Num() ? Line.Last().Id : On[Front()] ? On[Front()]->Id : FString();
        if (Bag.Num() > 1 && Before == Id)
            continue;
        Line.Add({Id, false});
        ++Auto;
    }
}

void ABoothDeck::Pick(const FString& Id, const TArray<FString>& After, const FString& From)
{
    Line.RemoveAll([](const FQueued& Q) { return !Q.bMine; });
    if (After.Num())
    {
        Bag = After;
        Bag.Add(Id);
        BagAt = 0;
        BagName = From;
    }
    Line.Insert({Id, true}, 0);
    bPicked = bReturn = bHop = bHurry = false;
    NotBefore = 0;
    Fill();
}

void ABoothDeck::Add(const FString& Id, int32 At)
{
    if (Id.IsEmpty())
        return;
    int32 Mine = 0;
    while (Mine < Line.Num() && Line[Mine].bMine)
        ++Mine;
    if (At < 0)
        At = Mine;
    At = FMath::Clamp(At, 0, Line.Num());
    Line.Insert({Id, true}, At);
    for (int32 I = 0; I < At; ++I)
        Line[I].bMine = true;
    NotBefore = 0;
}

void ABoothDeck::Remove(int32 At)
{
    if (Line.IsValidIndex(At))
    {
        Line.RemoveAt(At);
        Fill();
    }
}

void ABoothDeck::Reorder(int32 From, int32 To)
{
    if (!Line.IsValidIndex(From) || To == From || To == From + 1)
        return;
    const FQueued Q = Line[From];
    Line.RemoveAt(From);
    if (To > From)
        --To;
    int32 Mine = 0;
    while (Mine < Line.Num() && Line[Mine].bMine)
        ++Mine;
    if (Q.bMine || To < Mine || To == 0)
        Add(Q.Id, To);
    else
        Line.Insert(Q, FMath::Clamp(To, 0, Line.Num()));
}

static double FirstBar(const FBoothSong& S)
{
    for (int32 I = 0; I < S.Beats.Num() && I < 5; ++I)
        if (S.BeatNumber[I] == 1)
            return S.Beats[I];
    return S.Beats.Num() ? S.Beats[0] : 0;
}

void ABoothDeck::Back()
{
    if (AutoStep > 0) // changed your mind in the middle of a mix: stay with the old one
    {
        const int32 O = int32(AutoFrom), N = 1 - O;
        Audio->Deck[N].bRun = false;
        Flat(O);
        LeadTo(O);
        AutoStep = 0;
        PlanFor[0] = 0;
        Audio->SeekTo(CueAt[N], N);
        Smooth[N] = CueAt[N]; // the deck that stops keeps its fader where it is, or you hear it jump back up
        if (bWent)
        {
            Past.Add(On[N]->Id);
            if (Line.Num() && Line[0].Id == On[O]->Id)
                Line.RemoveAt(0);
        }
        else
        {
            Line.Insert({On[N]->Id, true}, 0);
            Wanted = On[N]->Id;
            if (Past.Num())
                Past.Pop();
        }
        const double Beat = 60 / FMath::Max(60.f, On[O]->Bpm);
        if (OutAt[O] - Audio->Deck[O].Heard < 76 * Beat)
            Scrub(OutAt[O] - 132 * Beat);
        return; // so close to its way out it would only mix out again a second later
    }
    if (bPicked && bHop && !bReturn)
    {
        bPicked = bHop = bHurry = false;
        ABoothHud::Tell(TEXT("Staying with this one"));
        return;
    } // Next was pressed and still waits for its beat
    const int32 D = Front();
    if (!On[D])
        return;
    const double First = FirstBar(*On[D]);
    if (!Past.Num() || Audio->Deck[D].Heard > First + 8)
    {
        Scrub(First);
        return;
    }
    const FString Was = Past.Pop();
    if (!bReturn)
        Line.Insert({On[D]->Id, true}, 0);
    Line.Insert({Was, true}, 0);
    bPicked = bReturn = true;
    bHop = bHurry = false;
    NotBefore = 0;
}

bool ABoothDeck::NothingToMix() const
{
    return !Line.Num() && !FBoothCrate::Get().Songs.Num();
}

void ABoothDeck::Skip()
{
    const double T = FPlatformTime::Seconds();
    if (T - PressedAt < .3)
        return;
    PressedAt = T; // a double click is one press
    // A second tap can shorten the tail. Once the intro is playing, never jump its
    // playhead or move its planned bass change to a random four-beat boundary.
    if (AutoStep > 0)
    {
        Plan.After = FMath::Min(Plan.After, FMath::Max(AutoStep - Plan.Before, 0.f) + 4);
        return;
    }
    if (const float Wait = WaitsFor(); Wait >= 0 && Wait < .35f)
        return; // it comes in this very moment
    bHurry = bPicked && (bHop || bReturn);
    bPicked = bHop = true;
    NotBefore = 0; // pressed again while it waits for its line: allow the next 16 instead
}

void ABoothDeck::Scrub(float Sec)
{
    const int32 D = Front();
    if (!On[D] || AutoStep > 0)
        return;
    const FBoothSong& S = *On[D];
    const double Now = Audio->Deck[D].Heard;
    double To = FMath::Clamp(double(Sec), 0.0, FMath::Max(0.0, S.Seconds - 20 * 60 / FMath::Max(60.f, S.Bpm)));
    const int32 A = Algo::UpperBound(S.Beats, Now) - 1, B = Algo::UpperBound(S.Beats, To) - 1;
    int32 Best = -1;
    if (S.Beats.IsValidIndex(A))
        for (int32 K = B - 4; K <= B + 4; ++K)
            if (S.Beats.IsValidIndex(K) && S.BeatNumber[K] == S.BeatNumber[A] &&
                (Best < 0 || FMath::Abs(S.Beats[K] - To) < FMath::Abs(S.Beats[Best] - To)))
                Best = K;
    if (Best >= 0)
        To =
            S.Beats[Best] +
            FMath::Min(
                Now - S.Beats[A],
                60.0 / FMath::Max(
                           60.f, S.Bpm)); // lands on the same beat of the bar, exactly as far into it: nobody trips
    Shift += FMath::RoundToFloat(S.At(Now).Beat - S.At(To).Beat);
    SwapDrop = OwnDrop = -1e6f;
    NoBass = 0;
    Audio->SeekTo(To, D);
    Smooth[D] = To;
    if (Mode == 0)
        Audio->Deck[D].bRun = true;
}

void ABoothDeck::SetCue(float Sec)
{
    if (!HasNext())
        return;
    const int32 D = 1 - Front();
    const FBoothSong& S = *On[D];
    double To = FMath::Clamp(double(Sec), 0.0, S.Seconds * .8);
    double Near = S.Seconds * .008;
    const auto Stick = [&](double At) {
        if (At > 0 && FMath::Abs(At - Sec) < Near)
        {
            Near = FMath::Abs(At - Sec);
            To = At;
        }
    };
    for (const FSongPhrase& P : S.Phrases)
        Stick(P.Start);
    Stick(S.BassIn); // sticks to where a part begins, and to the first bassline
    int32 Best = -1;
    for (int32 K = 0; K < S.Beats.Num(); ++K)
        if (S.BeatNumber[K] == 1 && (Best < 0 || FMath::Abs(S.Beats[K] - To) < FMath::Abs(S.Beats[Best] - To)))
            Best = K;
    if (Best >= 0)
        To = S.Beats[Best];
    CueAt[D] = To;
    bOwnCue[D] = true;
    PlanFor[0] = 0;
    Audio->SeekTo(To, D);
    Smooth[D] = To;
}

void ABoothDeck::Touched()
{
    if (Mode != 1 || bHands)
        return;
    bHands = true;
    if (AutoStep > 0)
    {
        const int32 O = int32(AutoFrom);
        Audio->Deck[O].bRun = false;
        AutoStep = 0;
    }
    PlanFor[0] = 0;
    for (int32 D = 0; D < UBoothAudio::Decks; ++D)
    {
        Flat(D);
        Audio->Deck[D].Color = 0;
    }
    UE_LOG(LogBooth, Display, TEXT("You have the decks"));
}

void ABoothDeck::LetGo() // the controller is gone: the club mixes for itself again
{
    if (!bHands)
        return;
    bHands = false;
    const int32 L = Audio->Lead;
    for (int32 D = 0; D < UBoothAudio::Decks; ++D)
    {
        Audio->Deck[D].bHand = false;
        Audio->Deck[D].Bend = 0;
        bCueHeld[D] = false;
    }
    FBoothVoice& V = Audio->Deck[L];
    V.High = V.Mid = V.Low = V.Trim = V.Fader = V.Cross = 1;
    V.Color = 0;
    Audio->Deck[1 - L].bRun = false;
    AutoStep = 0;
    PlanFor[0] = 0;
    if (Line.Num() && On[L] && Line[0].Id == On[L]->Id)
        Line.RemoveAt(0);
    Wanted.Reset();
    NotBefore = 0;
}

/** Works out how the next song comes in, again whenever something about it changed. False: not yet. */
bool ABoothDeck::Planned(int32 L, float Dt)
{
    const int32 N = 1 - L;
    const FBoothSong &S = *On[L], &Z = *On[N];
    const FBoothVoice& V = Audio->Deck[L];
    const double Pos = V.Heard;
    const bool bJump = Pos < PosWas - .2 || Pos > PosWas + .6 + 2 * Dt;
    PosWas = Pos;
    const FBoothBlend::EHow How = bReturn ? FBoothBlend::Again : bPicked ? FBoothBlend::Hop : FBoothBlend::Normal;
    float R = S.Bpm * V.Tempo / FMath::Max(1.f, Z.Bpm);
    while (R > 1.4f)
        R /= 2;
    while (R > .01f && R < .7f)
        R *= 2;
    const bool bFar = FMath::Abs(R - 1) > .07f;
    const int32 For[4] = {LoadTicket[L] * 2 + L + 1, LoadTicket[N],
                          int32(How) * 8 + bHurry * 4 + bOwnCue[N] * 2 + (!bPicked && bFar), int32(V.bRun)};
    const bool bLate =
        AutoStep <= 0 &&
        Pos > Plan.Start + 90 / FMath::Max(60.f, S.Bpm); // bLate: its moment went by, because something held it up
    if (bJump || bLate || FMemory::Memcmp(For, PlanFor, sizeof(For)))
    {
        FMemory::Memcpy(PlanFor, For, sizeof(For));
        Plan =
            FBoothBlend::Make(S, Z, Pos, V.Tempo, EndBeat[L], How, bOwnCue[N] ? CueAt[N] : -1, bHurry, Mode == 0);
        if (Mode == 0 && !bOwnCue[N])
        {
            CueAt[N] = Plan.Spot;
            Audio->SeekTo(Plan.Spot, N);
            Smooth[N] = Plan.Spot;
        } // so you can see where it will come in
    }
    return Pos >= Plan.Start || !V.bRun;
}

void ABoothDeck::AutoMix(float Dt)
{
    if (FilmClock >= 0 || bHands)
        return;
    const int32 L = Audio->Lead, N = AutoStep > 0 ? 1 - int32(AutoFrom) : 1 - L;
    FBoothVoice& Next = Audio->Deck[N];
    FBoothVoice& Old = Audio->Deck[1 - N];
    if (AutoStep <= 0)
    {
        const float T = Audio->Deck[L].Tempo;
        if (!bPicked)
            Audio->Deck[L].Tempo =
                T +
                FMath::Clamp(1.f - T, -.002f * Dt,
                             .002f * Dt); // after a mix the song slides back to its own speed, too slowly to hear
        if (!On[L]) // the first song wouldn't open: start with the next one that does
        {
            if ((!Fails && !(Line.Num() && Line[0].bMine)) || FPlatformTime::Seconds() < NotBefore)
                return;
            Fill();
            if (!Line.Num())
                return;
            const FString Id = Line[0].Id;
            Line.RemoveAt(0);
            Wanted.Reset();
            bPicked = false;
            NotBefore = FPlatformTime::Seconds() + 20;
            LoadSong(Id, 0, L, true);
            return;
        }
        const FBoothSong& S = *On[L];
        const double Pos = Audio->Position(L);
        const float Beat = 60 / FMath::Max(60.f, S.Bpm), Left = (S.Seconds - Pos) / FMath::Max(.5f, T);
        if (const ABoothIntro* In = ABoothIntro::Get(this); bOpening && In && In->bShowing && !In->bFlying)
        {
            if (((LoopTo > LoopFrom && Pos >= LoopTo) || !Old.bRun) && FBoothVenues::Arriving < 0 &&
                !FBoothCarry::Busy())
            {
                Scrub(LoopFrom);
                Audio->Deck[L].bRun = true;
            }
            return;
        } // still on the start screen: the opening song goes round, bar on bar, and nothing is mixed into it
        if ((Mode == 0 || Left <= 1) && !Old.bRun && !HasNext())
        {
            Scrub(FirstBar(S));
            Audio->Deck[L].bRun = true;
            bPicked = true;
            return;
        } // nothing else will open: this one again, never silence. With a controller only once it is over, because
          // you may have stopped it yourself
        if (Mode != 0 && !bPicked && !Audio->Running(L) && Left > 1)
            return; // on a controller you may have stopped it yourself
        const ABoothIntro* In = ABoothIntro::Get(this);
        const bool bEarly =
            Mode == 0 && !(In && In->bShowing); // with your own songs the next one is always ready and waiting, so
                                                // you can see it and set where it comes in
        if (!(bPicked || bEarly || Pos > OutAt[L] - 130 * Beat))
            return;
        Fill();
        if (Line.Num() && Wanted != Line[0].Id)
        {
            if (FPlatformTime::Seconds() < NotBefore)
                return;
            Wanted = Line[0].Id;
            LoadSong(Wanted, 0, N, false);
            return;
        } // whatever is first in the queue belongs on the other deck
        if (!HasNext() || !Planned(L, Dt))
            return;
        AutoFrom = L;
        AutoLong = Plan.Before + Plan.After;
        bWent = bReturn;
        const bool bAlone = !Old.bRun;
        Next.High = Next.Mid = Next.Cross = 1;
        Next.Color = 0;
        Next.Trim = On[N]->Even;
        Next.Tempo = 1;
        {
            FScopeLock Still(&Audio->Lock); // the sound may not move on between lining up and starting
            double To = bOwnCue[N] ? CueAt[N] : Plan.Spot;
            if (!bAlone)
            {
                if (!Plan.bFar)
                {
                    Sync(N);
                    Next.Tempo = Old.Tempo * Plan.Q * FBoothBlend::Pace(*On[N], Plan.SpotBeat) /
                                 FBoothBlend::Pace(S, Plan.StartBeat);
                }
                To = FBoothBlend::TimeAt(
                         *On[N], Plan.SpotBeat +
                                     FMath::Max(0.0, FBoothBlend::BeatAt(S, Old.Heard) - Plan.StartBeat) * Plan.Q) +
                     .0052 * Next.Tempo;
            } // Sync gives it the speed, the plan the beat. Too far apart in speed it keeps its own, and the change
              // is a quick one
            Audio->SeekTo(To, N);
            Smooth[N] = To;
            const FBoothBlend::FHands H = Plan.At(-Plan.Before);
            Next.Fader = bAlone ? 1 : H.NewFade;
            Next.Low = bAlone ? 1 : H.NewLow;
            if (!bAlone)
            {
                Next.Mid = H.NewMid;
                Next.High = H.NewHigh;
                if (Plan.bCut)
                    Old.Low = H.OldLow;
            }
            Old.AutoLift = Mode == 0 && !bAlone ? Plan.BassLift(-Plan.Before) : 0.f;
            Next.bRun = true;
        }
        AutoStep = bAlone ? AutoLong : .001f;
        if (!bReturn)
        {
            Past.Add(On[L]->Id);
            if (Past.Num() > 60)
                Past.RemoveAt(0);
        }
        Line.RemoveAt(0);
        Wanted.Reset();
        bPicked = bReturn = bHop = bHurry = false;
        UE_LOG(
            LogBooth, Display,
            TEXT(
                "Auto-mix into %s: from %.1f s, its bassline at %.1f s lands on %.1f s of the old one (beat %.0f), %.0f beats in, %.0f beats out%s"),
            *On[N]->Title, Plan.Spot, FBoothBlend::TimeAt(*On[N], Plan.InBeat), Plan.Swap, Plan.SwapBeat,
            Plan.Before, Plan.After, Plan.bFar ? TEXT(", quick: too far apart in speed") : TEXT(""));
        if (bAlone)
        {
            LeadTo(N);
            AutoStep = 0;
        }
        return;
    }
    // its kick and hats come up without their lows, its first bassline takes over from the old one's within a beat,
    // the old one goes. Counted on the new record itself, so it can't drift away from the music
    const float U = (FBoothBlend::BeatAt(*On[N], Next.Heard) - Plan.InBeat) / Plan.Q;
    AutoStep = FMath::Max(.001f, U + Plan.Before);
    if (!Plan.bFar && Old.bRun &&
        Next.bRun) // a finger on the record: songs with a live drummer would slide apart over 64 beats
    {
        const double There = FBoothBlend::BeatAt(*On[1 - N], Old.Heard), Gap = There - Plan.SwapBeat - U,
                     Off = Gap - FMath::RoundToInt(Gap);
        const float T = Next.Tempo,
                    Want = Old.Tempo * Plan.Q * FBoothBlend::Pace(*On[N], Plan.InBeat + U * Plan.Q) /
                           FBoothBlend::Pace(*On[1 - N], There) * (1 + FMath::Clamp(Off * .15, -.012, .012));
        Next.Tempo = T + FMath::Clamp(Want - T, -.03f * Dt, .03f * Dt);
    }
    const FBoothBlend::FHands H = Plan.At(U);
    Next.Fader = H.NewFade;
    Next.Low = H.NewLow;
    Next.Mid = H.NewMid;
    Next.High = H.NewHigh;
    Old.Fader = FMath::Max(H.OldFade, Old.Fader - 2 * Dt);
    Old.Low = H.OldLow;
    Old.Mid = H.OldMid;
    Old.High = H.OldHigh;
    Old.AutoLift = Mode == 0 ? Plan.BassLift(U) : 0.f;
    if (U >= Plan.After || !Old.bRun || !Next.bRun)
    {
        Old.bRun = false;
        Flat(N);
        AutoStep = 0;
        PlanFor[0] = 0;
    }
}

void ABoothDeck::Tick(float Dt)
{
    Super::Tick(Dt);
    if (Audio)
        Audio->bManualMode.store(Mode == 1, std::memory_order_relaxed);
    if (Roll.bArmed && !AtDecks())
        ReleaseRoll();
    for (int32 D = 0; D < UBoothAudio::Decks; ++D)
    {
        FBoothVoice& V = Audio->Deck[D];
        if (HoldBendDir[D] != 0)
            V.Bend = HoldBendDir[D] * 0.08f;
        else
            V.Bend = FMath::Abs(V.Bend.load()) < .001f ? 0.f : V.Bend * FMath::Exp(-Dt * 9);
    }
    AutoMix(Dt);
    Follow(Dt);
    Around(Dt);
    FBoothCarry::Settle(this);
    const bool bLit = Roll.bArmed && Moment.bPlaying && !Audio->bMute && Audio->Master > 0 && Audio->Volume > 0;
    const ABoothShow* Show = bLit ? ABoothShow::Get(this) : nullptr;
    PadLights = Audio->LampClock.Read(Dt, LateNow + FBoothLoud::Early, bLit,
                                      bLit && ((Show && Show->bReduceFlashing) || !ABoothShow::Flashing()));
#if !UE_BUILD_SHIPPING
    SyncRow();
#endif
    for (int32 D = 0; D < UBoothAudio::Decks; ++D)
        if (Asked[D] > 0)
        {
            if (Ready[D] == LoadTicket[D])
                Asked[D] = 0;
            else if (FPlatformTime::Seconds() - Asked[D] > 7)
            {
                Asked[D] = 0;
                ABoothHud::Tell(
                    TEXT("Still opening that song. Your computer may be asking if the game can read its folder."),
                    9);
            }
        }
    const auto Bounce = [&](float& Was, float Loud) {
        const float To = Loud > 1e-4f ? FMath::Clamp((20 * FMath::LogX(10.f, Loud) + 30) / 28, 0.f, 1.f) : 0.f;
        Was = FMath::Max(To, Was - Dt * 2.2f);
    }; // up at once, down in half a second, like the real lights
    if (FilmClock >= 0)
    {
        const float X = .30f + .55f * Moment.Low + .10f * Moment.Mid;
        Meters = FLinearColor(Audio->Lead == 0 ? X : 0, Audio->Lead == 1 ? X : 0, X, X * .97f);
    }
    else
    {
        Bounce(Meters.R, Audio->Deck[0].Loud);
        Bounce(Meters.G, Audio->Deck[1].Loud);
        Bounce(Meters.B, Audio->LoudL);
        Bounce(Meters.A, Audio->LoudR);
    }
}

void ABoothDeck::Around(float Dt)
{
    const ABoothIntro* In = ABoothIntro::Get(this);
    const APlayerController* OwnerPC = UGameplayStatics::GetPlayerController(this, 0);
    const bool bInside = !bDeparting && (!In || !In->bShowing) && FBoothVenues::Arriving < 0 && OwnerPC &&
                         OwnerPC->GetPawn() && OwnerPC->GetViewTarget() == OwnerPC->GetPawn();
    // Do not let the old distance curve dry up the mix as the camera
    // crosses the decks. The drum bus remains tied to actual player control.
    const bool bFlying = In && In->bShowing && In->bFlying && !bDeparting;
    const float Landing = bFlying ? FMath::SmoothStep(In->Length() - 1.5f, In->Length() - .05f, In->Clock) : -1.f;
    Audio->InBooth = bInside;
    const bool bLobby = In && In->bShowing && !bFlying && !bDeparting && FBoothVenues::Arriving < 0;
    Audio->FlightLanding = bLobby ? UBoothAudio::InLobby : (FBoothVenues::Arriving >= 0 ? 0.f : Landing);
    if (const APlayerCameraManager* C = UGameplayStatics::GetPlayerCameraManager(this, 0))
    {
        FVector P = C->GetCameraLocation();
        FRotator R = C->GetCameraRotation().GetNormalized();
        if (In && In->bShowing)
        {
            // Keep the room in motion through every shot. Follow a single
            // arc past the floor, then meet the real listener on landing.
            const float Travel = FMath::Max(.1f, In->Length() - 1.5f);
            const auto Arc = [Travel](float Seconds) {
                const float T = FMath::Clamp(Seconds / Travel, 0.f, 1.f);
                const float Across = FMath::Square(FMath::Sin(PI * T));
                return FVector2f(Across, Across * FMath::Sin(2.f * PI * T));
            };
            const FVector2f Now = bFlying ? Arc(In->Clock) : FVector2f::ZeroVector;
            const FVector2f Point = In->SkipFrom < 0 ? Now : FMath::Lerp(Now, Arc(In->SkipFrom), In->BeforeSkip());
            const float Across = Point.X, Swing = Point.Y;
            const FVector Ear(-60 + 488 * Across, 155 * Swing, 168 + 76 * Across);
            const FRotator Look(-9 * Across, 34 * Swing, 0);
            P = FMath::Lerp(Ear, P, FMath::Max(0.f, Landing));
            R = FQuat::Slerp(Look.Quaternion(), R.Quaternion(), FMath::Max(0.f, Landing)).Rotator();
#if !UE_BUILD_SHIPPING
            static const bool bTraceEar = FParse::Param(FCommandLine::Get(), TEXT("FlightTrace"));
            if (bTraceEar && bFlying)
                UE_LOG(LogBooth, Display, TEXT("Ear %.4f %.2f %.2f %.2f %.3f"), In->Clock, P.X, P.Y, P.Z, R.Yaw);
#endif
        }
        FBooth8D::X = P.X;
        FBooth8D::Y = P.Y;
        FBooth8D::Z = P.Z;
        const float Off = FVector2D(FMath::Max3(-130.f - float(P.X), 0.f, float(P.X) - 60.f),
                                    FMath::Max(0.f, FMath::Abs(float(P.Y)) - 130.f))
                              .Size();
        // Crowd and ambient sounds stay spatial as the drone passes the booth.
        FBoothRoom::Around =
            bFlying ? (1.f - Audio->Outside.load()) * FMath::Min(1.f, Audio->Acoustics.FlightWet(Landing) / .80f)
                    : (bInside ? Audio->Acoustics.Wet / .80f : FMath::SmoothStep(0.f, 205.f, Off) * GFloor);
        FBooth8D::Yaw = FMath::DegreesToRadians(R.Yaw);
        FBooth8D::Pitch = FMath::DegreesToRadians(R.Pitch);
        FBooth8D::Roll = FMath::DegreesToRadians(R.Roll);
    }
}

#if !UE_BUILD_SHIPPING
#include "AudioDevice.h"
#include "ISubmixBufferListener.h"
#include "Sound/SoundSubmix.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"

struct FBoothEar : ISubmixBufferListener
{
    FCriticalSection L;
    TArray<float> Heard;
    TArray<double> When;
    TArray<int32> Where;
    int32 Hz = 48000;

    virtual void OnNewSubmixBuffer(const USoundSubmix*, float* D, int32 N, int32 Ch, const int32 Rate,
                                   double) override
    {
        FScopeLock K(&L);
        Hz = Rate;
        When.Add(FPlatformTime::Seconds());
        Where.Add(Heard.Num());
        for (int32 I = 0; I < N; I += Ch)
            Heard.Add(D[I]);
    }

    virtual const FString& GetListenerName() const override
    {
        static FString N = TEXT("BoothSyncTest");
        return N;
    }
};

static TSharedPtr<FBoothEar> GEar;
static FString GRows;
static double GUntil = 0;

void ABoothDeck::SyncRow()
{
    if (!GEar)
        return;
    const double T = FPlatformTime::Seconds();
    const int32 D = Audio->Lead;
    GRows += FString::Printf(TEXT("%.5f,%.5f,%.5f,%.4f,%.4f,%.4f,%.4f,%d,%.5f\n"), T, double(Audio->Deck[D].Heard),
                             Smooth[D], Moment.Beat, FBoothLag::Seen[0], FBoothLag::Seen[1], FBoothLag::Seen[2],
                             int32(Moment.Part), LateNow);
    if (T < GUntil)
        return;
    const FString Dir = FPaths::ProjectSavedDir() / TEXT("Sync");
    FAudioDevice* A = GetWorld()->GetAudioDeviceRaw();
    A->UnregisterSubmixBufferListener(GEar.ToSharedRef(), A->GetMainSubmixObject());
    FScopeLock K(&GEar->L);
    FString W = FString::Printf(TEXT("%d,%.5f\n"), GEar->Hz, FBoothLag::Sound.load());
    for (int32 I = 0; I < GEar->When.Num(); ++I)
        W += FString::Printf(TEXT("%.5f,%d\n"), GEar->When[I], GEar->Where[I]);
    FFileHelper::SaveStringToFile(GRows, *(Dir / TEXT("seen.csv")));
    FFileHelper::SaveStringToFile(W, *(Dir / TEXT("when.csv")));
    FFileHelper::SaveArrayToFile(
        TArrayView<const uint8>((const uint8*)GEar->Heard.GetData(), GEar->Heard.Num() * 4),
        *(Dir / TEXT("heard.f32")));
    UE_LOG(LogBooth, Display, TEXT("Sync test saved"));
    GRows.Reset();
    K.Unlock();
    GEar.Reset();
}

static FAutoConsoleCommandWithWorldAndArgs GSyncTest(
    TEXT("Booth.SyncTest"), TEXT("Booth.SyncTest seconds"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
        FAudioDevice* D = W ? W->GetAudioDeviceRaw() : nullptr;
        if (!D || GEar)
            return;
        GEar = MakeShared<FBoothEar>();
        GUntil = FPlatformTime::Seconds() + (A.Num() ? FCString::Atof(*A[0]) : 20);
        D->RegisterSubmixBufferListener(GEar.ToSharedRef(), D->GetMainSubmixObject());
    }));
#endif
