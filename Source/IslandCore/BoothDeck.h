// Plays a song and is the clock for the whole room.
#pragma once
#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "BoothSong.h"
#include "BoothMix.h"
#include "BoothBlend.h"
#include "BoothWobble.h"
#include "BoothDip.h"
#include "Booth8D.h"
#include "BoothRoom.h"
#include "BoothThump.h"
#include "BoothDrumBus.h"
#include "BoothRoll.h"
#include "BoothRollLights.h"
#include "BoothSnare.h"
#include "BoothSnareSpace.h"
#include "BoothAcoustics.h"
#include "BoothDeck.generated.h"

/** The last stage of the music, like the box in front of a club's amplifiers: more bass, louder, never over the
   roof. The song is cut in two at 180 Hz. When a kick needs more room than there is, only the lows give way, so the
   voices, the hats and the synths stay where they are. Three hands turn things down. The first holds the lows, slow
   enough to stay clean. It used to push the front of every kick down by 6 dB, which is where the punch went: now it
   lets the front through, and a second, very quick one takes off only the tips that don't fit. A third, gentle hand
   turns everything down for the few peaks the lows can't make room for. All see peaks coming 4 ms early, so nothing
   is squashed into distortion. */
struct FBoothLoud
{
    static constexpr float Lift = 5.5f, Corner = 100.f, Cut = 180.f, Drive = .85f, Roof = .84f, Share = .20f,
                           Early =
                               .004f; // dB of extra bass and below what pitch (Hz), where the song is cut in two
                                      // (Hz), how hard all of it is pushed, the level nothing gets over (-1.5 dB),
                                      // what the lows always keep of it, and how early peaks are seen (seconds)
    static constexpr float
        Stay = .010f,
        Back = .020f, Front = 3.f, Tip = .001f, TipBack = .0015f,
        Soft = .10f; // how long the first hand holds and how fast it lets go (seconds), how much more it lets
                     // through at the front of a kick (3 = up to four times what fits), how early and how fast the
                     // second hand is, and how round the top of the bass wave gets
    static constexpr float Fit = .62f; // how hard the drum bus is pushed instead of Drive

    struct FHand // turns down smoothly before a peak, waits for the wave to pass and comes back up
    {
        static constexpr int32 Size = 1024;
        float Past[Size] = {}, Low[Size] = {}, Env = 1, Up = 0;
        uint32 When[Size] = {}, First = 0, Last = 0;
        int32 Span = 192, Wait = 336;
        double Total = 0;

        void Init(float Rate, int32 InSpan, float Hold, float Slow)
        {
            Span = InSpan;
            Wait = FMath::Min(Span + FMath::RoundToInt(Rate * Hold), Size - 2);
            Up = 1 - FMath::Exp(-1 / (Slow * Rate));
            for (float& G : Past)
                G = 1;
            Total = Span;
            Env = 1;
            First = Last = 0;
        }

        FORCEINLINE float Run(float Need, uint32 Now)
        {
            constexpr uint32 M = Size - 1;
            while (First != Last && Low[(First - 1) & M] >= Need)
                --First; // Low and When keep the lowest gain asked for within the last Wait samples
            Low[First & M] = Need;
            When[First & M] = Now;
            ++First;
            while (Now - When[Last & M] >= uint32(Wait))
                ++Last;
            const float Least = Low[Last & M];
            Env = Least < Env ? Least : Env + (Least - Env) * Up;
            Total += double(Env) - Past[(Now - Span) & M];
            Past[Now & M] = Env;
            return float(
                Total /
                Span); // the average over the time it looks ahead is exactly low enough when the peak comes out
        }
    };

    /** At the decks the lows lean into the roof instead of stopping dead: quiet ones come up a touch, the top of
     * the wave is rounded. Only makes a third harmonic, nothing above it. */
    static FORCEINLINE float Bent(float X, float Bow)
    {
        const float Q = FMath::Min(1.f, X * X * (1 / (Roof * Roof)));
        return X * (1 + Bow * (1 - Q));
    }

    static FORCEINLINE float Unbent(float Y, float Bow)
    {
        float X = Y;
        for (int32 N = 0; N < 3; ++N)
            X = Y / (1 + Bow * (1 - X * X * (1 / (Roof * Roof))));
        return X;
    }

    void Init(float Rate)
    {
        Hz = Rate;
        Slid = 0;
        const float A = FMath::Pow(10.f, Lift / 40), W = 2 * PI * Corner / Rate, Co = FMath::Cos(W),
                    Al = FMath::Sin(W) * .70710678f, R = 2 * FMath::Sqrt(A) * Al,
                    N = 1 / ((A + 1) + (A - 1) * Co + R);
        B[0][0] = A * ((A + 1) - (A - 1) * Co + R) * N;
        B[0][1] = 2 * A * ((A - 1) - (A + 1) * Co) * N;
        B[0][2] = A * ((A + 1) - (A - 1) * Co - R) * N;
        B[0][3] = -2 * ((A - 1) + (A + 1) * Co) * N;
        B[0][4] = ((A + 1) + (A - 1) * Co - R) * N;
        const float V = 2 * PI * 24.f / Rate, Cv = FMath::Cos(V), Av = FMath::Sin(V) * .70710678f, M = 1 / (1 + Av);
        B[1][0] = B[1][2] = (1 + Cv) * .5f * M;
        B[1][1] = -(1 + Cv) * M;
        B[1][3] = -2 * Cv * M;
        B[1][4] = (1 - Av) * M; // below 24 Hz nobody hears it, it only eats room
        Thump.Init(Rate);
        Ahead = FMath::Clamp(FMath::RoundToInt(Rate * Early), 8, 500);
        const int32 Quick = FMath::Clamp(FMath::RoundToInt(Rate * Tip), 4, Ahead / 2);
        Lows.Init(Rate, Ahead - Quick + 1, Stay, Back);
        Tips.Init(Rate, Quick, 0, TipBack);
        All.Init(Rate, Ahead, .003f, .040f);
        for (FBoothSplit& S : Split)
        {
            S = FBoothSplit();
            S.Set(Cut, Rate);
        }
        At = 0;
        FMemory::Memzero(Line, sizeof(Line));
        FMemory::Memzero(Line2, sizeof(Line2));
        Near = 0;
        FMemory::Memzero(Z, sizeof(Z));
    }

    /** What the lows may keep, 0 to 1, so that they fit under the roof together with the rest. */
    static FORCEINLINE float Fits(float Lo, float Hi, float Bow)
    {
        const float Way = Lo < 0 ? -1.f : 1.f, Own = Lo * Way, Left = Roof - Hi * Way;
        if (Own <= Roof && Bent(Own, Bow) <= Left)
            return 1;
        return FMath::Min(1.f, FMath::Max(Left > 0 ? Unbent(FMath::Min(Left, Roof), Bow) : 0.f,
                                          FMath::Min(Own, Unbent(Share, Bow))) /
                                   Own);
    }

    /** Booth: 1 between the monitors, 0 out in the room, where the kick is plain again. Bus: how much of the drum
       bus is in what comes in. It brings its own bass, its own harmonics and its own flat top, so by as much the
       bass shelf, the thump and the push stand back here, and the level is set so that its tops fit under the roof:
       turned down as a whole, never squashed a second time. The cut at 180 Hz slides away under the bass for the
       same reason: it turns the phase of the kick, and that alone made 4 dB of new peaks out of the flat tops. */
    FORCEINLINE void Run(float& L, float& R, float Push, float Booth, float Bus = 0)
    {
        constexpr uint32 M = FHand::Size - 1;
        const float Gain = Push * FMath::Lerp(Drive, Fit, Bus);
        float X[2] = {L * Gain, R * Gain}, Lo[2], Hi[2], Give = 1, Most = Roof;
        Near += (Booth * (1 - Bus) - Near) * .0005f;
        if ((At & 31) == 0 && FMath::Abs(Bus - Slid) > .0005f)
        {
            Slid = Bus;
            for (FBoothSplit& S : Split)
                S.Set(Cut * FMath::Pow(1 / Cut, Slid), Hz);
        }
        for (int32 C = 0; C < 2; ++C)
        {
            for (int32 N = 0; N < 2; ++N)
            {
                float* Q = Z[C][N];
                const float* K = B[N];
                const float Y = K[0] * X[C] + Q[0];
                Q[0] = K[1] * X[C] - K[3] * Y + Q[1];
                Q[1] = K[2] * X[C] - K[4] * Y;
                X[C] = FMath::Lerp(Y, X[C], Bus);
            }
            Split[C].Run(X[C], Lo[C], Hi[C]);
        }
        const float More = Thump.Run((Lo[0] + Lo[1]) * .5f, (X[0] + X[1]) * .5f) * Near, Bow = Soft * Near;
        for (int32 C = 0; C < 2; ++C)
        {
            Lo[C] += More;
            Give = FMath::Min(Give, Fits(Lo[C], Hi[C], Bow));
        }
        for (int32 C = 0; C < 2; ++C)
            Most = FMath::Max(Most, FMath::Max(FMath::Abs(Hi[C]), FMath::Abs(Hi[C] + Bent(Lo[C] * Give, Bow))));
        float* New = Line[At & M];
        New[0] = Lo[0];
        New[1] = Lo[1];
        New[2] = Hi[0];
        New[3] = Hi[1];
        const float* Old = Line[(At - Lows.Span + 1) & M];
        float* Mid = Line2[At & M];
        const float G = Lows.Run(FMath::Min(1.f, Give * (1 + Front * Near * Thump.Hit)), At);
        for (int32 C = 0; C < 2; ++C)
        {
            Mid[C] = Old[C] * G;
            Mid[C + 2] = Old[C + 2];
        }
        const float K = Tips.Run(FMath::Min(Fits(Mid[0], Mid[2], Bow), Fits(Mid[1], Mid[3], Bow)), At),
                    H = All.Run(Roof / Most, At);
        const float* Go = Line2[(At - Tips.Span + 1) & M];
        ++At;
        L = (Bent(Go[0] * K, Bow) + Go[2]) * H;
        R = (Bent(Go[1] * K, Bow) + Go[3]) * H;
    }

private:
    FBoothSplit Split[2];
    FBoothThump Thump;
    FHand Lows, Tips, All;
    float B[2][5] = {}, Z[2][2][2] = {}, Line[FHand::Size][4] = {}, Line2[FHand::Size][4] = {}, Near = 0,
          Hz = 48000, Slid = 0;
    uint32 At = 0;
    int32 Ahead = 192;
};

/** The audio itself. Mixes dry booth monitors with the delayed, darker room system depending on where you stand. */
UCLASS()
class UBoothAudio : public USynthComponent
{
    GENERATED_BODY()
public:
    static constexpr int32 Decks = 2;
    FBoothVoice Deck[Decks];
    std::atomic<int32> Lead{0}; // the deck the room is dancing to
    std::atomic<float> Master{1.f}, LoudL{0.f},
        LoudR{0.f}; // the two sides of what leaves the mixer, for the level lights
    // Opt-in Beat FX, RMX-1000 Multi-FX & Headphone Cue (PFL) controls (completely inert when Mode == 0)
    std::atomic<bool> bManualMode{false};
    std::atomic<int32> BeatFxType{0}, BeatFxTarget{2}, BeatFxDivIdx{4}; // Target: 0=Deck1, 1=Deck2, 2=Master
    std::atomic<float> BeatFxDepth{0.5f};
    std::atomic<bool> bBeatFxOn{false};
    // Pioneer RMX-1000 parameters (Scene FX, 3-Band Isolator FX, X-Pad FX, Release FX Lever)
    std::atomic<int32> RmxSceneMode{0};
    std::atomic<float> RmxSceneDepth{0.f}, RmxSceneSub{0.5f};
    std::atomic<int32> RmxIsoMode{0};
    std::atomic<float> RmxIsoLow{0.5f}, RmxIsoMid{0.5f}, RmxIsoHigh{0.5f};
    std::atomic<bool> bRmxXPadOn{false};
    std::atomic<int32> RmxXPadVoice{0};
    std::atomic<float> RmxXPadPos{0.5f}, RmxXPadPitch{0.f};
    std::atomic<bool> bRmxReleaseHeld{false};
    std::atomic<int32> RmxReleaseMode{0};
    std::atomic<float> CueMix{0.f}, CueGain{0.85f};
    std::atomic<bool> bSplitCue{false};
    bool bIsCarrier = false;
    int32 SampleRateHz() const { return Rate; }
    virtual void BeginDestroy() override;
    void SetSong(TSharedPtr<FBoothSong> S, int32 D);
    void ReadBus(const FString& File); // the knobs of the drum bus, one a line. Before Start
    void SeekTo(double Seconds, int32 D);

    double Position(int32 D = -1) const { return Deck[D < 0 ? Lead.load() : D].Heard; }

    bool Running(int32 D = -1) const { return Deck[D < 0 ? Lead.load() : D].bRun; }

    std::atomic<float> Monitor{1.f}; // how close you are to the booth monitors, 0 to 1
    std::atomic<float> Muffle{0.f}; // not listened to any more: the smoke leaves the music alone. Can go once
                                    // BoothFx.cpp stops setting it
    std::atomic<float> Volume{1.f};
    std::atomic<bool> bMute{false}; // the song runs on, you just don't hear it
    std::atomic<float> Outside{0.f}; // 1 = you are on the start screen, 0 = you are in
    static constexpr float Walls = 0.f; // how much the walls take off the top out there. Nothing: the opening song
                                        // is meant to be heard. .95 was a club from the street
protected:
    virtual bool Init(int32& SampleRate) override;
    virtual int32 OnGenerateAudio(float* Out, int32 NumSamples) override;

private:
    FBoothDip Dip;
    FBoothBand Words;
    FBoothWobble Tipsy;
    float Street = 0;
    FCriticalSection Lock;
    friend class ABoothDeck;
    friend struct FBoothCarrier;
    friend struct FBoothCarry;
    void PassOn(int32 Num);
    TSharedPtr<struct FBoothRelay> Gives, Takes;
    class FAudioDevice* Clocked = nullptr;
    int32 Waited = 0;
    bool bQuiet =
        false; // Gives, Takes: the song goes from one club to the next (BoothCarry.h). bQuiet: the other one has it
    float RelayPhase = 1.f; // Post-master handoff between the two level engines.
    double RelayClock = -1.; // Align the first audio request at each clock tick.
    int32 Rate = 48000;
    TArray<float> Delay;
    int32 DelayAt = 0;
    FBoothRoom Room, LobbyRoom;
    float Wet = 0;
    float TravelSky = -1.f, LobbyMix = 0.f;
    float LowL = 0, LowR = 0, Open = 1, Vol2 = 1, Mon = 1, Muf = 0;
    // Render-thread data. Only the small pad state is copied under Lock.
    FBoothRoll Pad;
    bool bTapSnare = false; // consumed at the start of the next audio buffer under Lock
    FBoothSnare Rolls;
    FBoothSnareSpace SnareSpace;
    static constexpr float InLobby = -2.f;
    std::atomic<float> FlightLanding{-1.f}; // -2 shared menu, -1 off the drone, 0 confirmed/in flight, 1 on landing
    FBoothAcoustics Acoustics;
    std::atomic<bool> InBooth{false}; // game camera state, sampled once per audio block
    float Perspective = 0.f, BlockPeak = 0.f;
#if !UE_BUILD_SHIPPING
    float ReleasePeak = 0.f;
    float WetTarget = 0.f, DecayTarget = 0.f, SkyTarget = 0.f;
#endif
    FBoothRollLights LampClock;
    float SongPower = .04f, RollGain = 0.f;
    FBoothDrumBus Bus; // the crunch and the long low note of the booth monitors
    FBoothLoud Final;
    BoothFxRack::FBoothBeatFx BeatFx;
    BoothFxRack::FBoothRmx1000 RmxFx;
    TArray<float> CueScratch;
    FBoothSpot Side[2], Hang[4];
    float HallL = 0, HallR = 0, Body[2] = {}, Flat = 0;
    FBoothSplit Weight[2], Thin[2];
    static constexpr float
        Heart = 122.f,
        Echo = 600.f,
        Fill = .80f; // 8D: the two booth monitors, the four big hangs, and the bass, which stays in the middle.
                     // Heart: up to where the bass comes from one place (Hz). 122 is one wave in the 8 ms the hangs
                     // are late, so both meet in step. Echo: at the decks the hangs only play above this (Hz), and
                     // Fill is how much of the rest the monitors take over
};

struct FQueued
{
    FString Id;
    bool bMine = false;
}; // bMine: you put it there. The rest follows from the playlist you are in

UCLASS()
class ABoothDeck : public AActor
{
    GENERATED_BODY()
public:
    ABoothDeck();
    FBoothRoll Roll;
    FBoothRollLights::FFrame PadLights;
    FBoothAccents SongLights(bool bCalm) const;
    bool UseRoll(int32 Button);
    void GlideRoll(float Dt);
    void ReleaseRoll();
    bool AtDecks() const;
    virtual void BeginPlay() override;
    virtual void Tick(float Dt) override;
    /** Loads a song by its rekordbox id (or a path to its data file). bGo: starts it at once. */
    UFUNCTION(BlueprintCallable, Category = "Booth")
    void LoadSong(const FString& Id, float StartAt = 0, int32 D = 0, bool bGo = true);
    UFUNCTION(BlueprintCallable, Category = "Booth")
    void PlayPause();
    UFUNCTION(BlueprintCallable, Category = "Booth")
    void Seek(float Seconds);
    // ---- what a controller or the keyboard can do to a deck
    UFUNCTION(BlueprintCallable, Category = "Booth")
    void Play(int32 D);
    UFUNCTION(BlueprintCallable, Category = "Booth")
    void Cue(int32 D, bool bDown); // like the real button: stopped it sets the cue point and plays while held,
                                   // playing it jumps back and stops
    UFUNCTION(BlueprintCallable, Category = "Booth")
    void Jog(int32 D, float Turns,
             bool bTop); // one turn is 1.8 seconds of record. On top it scratches, at the side it nudges
    UFUNCTION(BlueprintCallable, Category = "Booth")
    void Hand(int32 D, bool bOn);
    UFUNCTION(BlueprintCallable, Category = "Booth")
    void Sync(int32 D); // same tempo as the other deck, and on its beat
    // ---- Opt-in Manual DJ performance controls (Hot Cues, Loops, Beatjump, Slip, Quantize, Key Lock, PFL, FX)
    static constexpr int32 NumHotCues = 8;
    struct FHotCueSlot
    {
        double TimeSec = -1.0;
        FLinearColor Color = FLinearColor(0.18f, 0.80f, 0.24f);
        FString Label;
    };
    FHotCueSlot HotCues[UBoothAudio::Decks][NumHotCues];
    bool bQuantize[UBoothAudio::Decks] = {true, true};
    float LoopBeats[UBoothAudio::Decks] = {4.f, 4.f};
    float BeatjumpBeats[UBoothAudio::Decks] = {4.f, 4.f};
    int32 TempoRangeIndex = 0;
    int32 CrossfaderCurve = 0; // 0: Constant Power, 1: Linear, 2: Scratch Cut (Manual Mix only)
    int32 ActiveDeck = 0;
    int32 HoldBendDir[UBoothAudio::Decks] = {};
    float GetCrossAt() const { return CrossAt; }
    bool NearBooth() const;
    double SnapToBeat(int32 D, double Sec) const;
    void InstantDouble(int32 DestDeck);
    void SetCrossfaderCurve(int32 Curve);
    void SetColorResonance(int32 D, float Res);
    void SetPitchBendHold(int32 D, int32 Dir);
    void ResetManualState();
    void TriggerHotCue(int32 D, int32 Slot);
    void ClearHotCue(int32 D, int32 Slot);
    void AutoLoop(int32 D, float Beats);
    void LoopIn(int32 D);
    void LoopOut(int32 D);
    void LoopToggle(int32 D);
    void LoopHalve(int32 D);
    void LoopDouble(int32 D);
    void LoopRoll(int32 D, float Beats, bool bDown);
    void Beatjump(int32 D, float Beats);
    void SetSlip(int32 D, bool bOn);
    void SetQuantize(int32 D, bool bOn);
    void SetKeyLock(int32 D, bool bOn);
    void SetCuePfl(int32 D, bool bOn);
    void SetEqKill(int32 D, int32 Band, bool bOn);
    void SetColorFxMode(int32 D, int32 Mode);
    void SetTempoRangeIndex(int32 Index);
    void SetBeatFx(int32 Type, int32 Target, int32 DivIdx, float Depth, bool bOn);
    void ToggleBeatFx();
    void SetCueMix(float V);
    void SetCueGain(float V);
    void SetSplitCue(bool bOn);
    /** What: tempo (0 to 1, middle is normal), high, mid, low, trim, fader, cross (0 left, 1 right). All 0 to 1. */
    UFUNCTION(BlueprintCallable, Category = "Booth")
    void Turn(int32 D, FName What, float V);
    UFUNCTION(BlueprintPure, Category = "Booth")
    FString Report() const;
    void Touched(); // you are mixing now: the auto-mix keeps its hands off for good
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    int32 Mode = 0; // 0: your songs, mixed for you. 1: you mix, on a controller
    UFUNCTION(BlueprintCallable, Category = "Booth")
    void Pick(const FString& Id, const TArray<FString>& After,
              const FString& From); // your songs: this one comes next, and then these
    UFUNCTION(BlueprintCallable, Category = "Booth")
    void Skip(); // on to the next song, prefer the next 32. Press again to allow the next 16
    UFUNCTION(BlueprintCallable, Category = "Booth")
    void Scrub(float Seconds); // somewhere else in this song, without losing the beat
    UFUNCTION(BlueprintCallable, Category = "Booth")
    void SetCue(float Seconds); // where the next song comes in
    UFUNCTION(BlueprintCallable, Category = "Booth")
    bool Mute() { return Audio->bMute = !Audio->bMute; }

    int32 Front() const { return AutoStep > 0 ? int32(AutoFrom) : Audio->Lead.load(); } // the song you are in

    bool Blending() const { return AutoStep > 0; }

    bool BuildingToSwap() const { return bSwapBuild; }

    double SwapsAt() const
    {
        return (Blending() || HasNext()) && PlanFor[0] ? Plan.Swap : 0;
    } // seconds in the song you are in: where the next one's bassline takes over. 0 if there is no next one yet

    /** You pressed Next (or Back) and it waits for its beat: how many beats are left until you hear it. -1 if
     * nothing is waiting. */
    float WaitsFor() const
    {
        const int32 F = Front();
        return bPicked && HasNext() && PlanFor[0] && Plan.How != FBoothBlend::Normal && On[F]
                   ? FMath::Max(0.f, float(Plan.StartBeat - FBoothBlend::BeatAt(*On[F], Smooth[F] - LateNow)))
                   : -1;
    }

    bool Hurrying() const { return bPicked && bHurry; }

    bool NothingToMix() const; // the queue is empty and so is the library

    bool HasNext() const
    {
        const int32 N = 1 - Front();
        return AutoStep <= 0 && Line.Num() && Wanted == Line[0].Id && On[N] && Ready[N] == LoadTicket[N];
    }

    TArray<FQueued> Line;
    FString BagName; // the queue. The first one is already on the other deck
    void Add(const FString& Id, int32 At = -1);
    void Remove(int32 At);
    void Reorder(int32 From, int32 To); // At -1: behind the ones you added yourself
    UFUNCTION(BlueprintCallable, Category = "Booth")
    void Back(); // to the start of this song, or to the one before if you just started. While the next one waits
                 // for its beat: never mind, stay here

    double Heard(int32 D) const { return Smooth[D & 1]; }

    double CuePoint(int32 D) const { return CueAt[D & 1]; }

    FLinearColor Meters = FLinearColor(0, 0, 0, 0); // deck 1, deck 2, master left, master right: 0 to 1
    TSharedPtr<FBoothSong> On[UBoothAudio::Decks];
    float TempoRange = .06f;
    UPROPERTY(EditAnywhere, Category = "Booth")
    TArray<FString> Bag; // what the auto-mix plays next, in order
    UFUNCTION(BlueprintPure, Category = "Booth")
    FSongMoment Now() const { return Moment; }

    TSharedPtr<FBoothSong> Song;
    UPROPERTY(EditAnywhere, Category = "Booth")
    FString FirstSong;
    UPROPERTY(EditAnywhere, Category = "Booth")
    float FirstSongStart = 0;
    UPROPERTY(VisibleAnywhere, Category = "Booth")
    TObjectPtr<UBoothAudio> Audio;
    static ABoothDeck* Get(const UObject* World);
    void LetGo();
    float Thump = 0; // how much of the bass reaches the room right now, 0 to 1
    static FString ShipDir(); // sounds, fonts, pictures and controller files that come with the game
    static FString LibraryHome();
    void LibraryRefreshed();

    void ExitBooth()
    {
        ReleaseRoll();
        ResetManualState();
        bDeparting = true;
        Audio->InBooth = false;
    }

    static FString OpeningDirectory();
    static bool IsOpeningFile(const FString& Path);
    static FString MusicSettingsDir();
    static FString ConfiguredMakerRoot();
    static void UseNativeLibrary(bool bNative);
    static FString MakerRoot(); // the project folder on the Mac the game was made on, empty everywhere else
    static FString DataDir(); // the player's songs, made ready
    static FString CacheDir(); // and their sound
    static FString SongFile(const FString& Id, bool bBundled = false);
    virtual void EndPlay(const EEndPlayReason::Type Why) override;
    bool bOpening = false; // the song from the start screen is still on: nothing jumps in it, it just plays on

    void Load(const FString& Id, int32 D)
    {
        if (!bHands && !Blending() && D == 1 - Audio->Lead)
        {
            Add(Id, 0);
            Wanted = Id;
        }
        LoadSong(Id, 0, D, false);
    } // a song you put on the free deck is the one that gets mixed in

    double FilmClock = -1; // the film camera sets the time itself, frame by frame
private:
    bool bDeparting = false;
    friend struct FBoothCarry;
    bool AutoLoopLocked(int32 D, float Beats);
    void StartFirst();
    void Put(TSharedPtr<FBoothSong> S, int32 Ticket, double StartAt, int32 D, bool bGo);
    double LoopFrom = 0, LoopTo = 0; // on the start screen the opening song goes round between these two
    FSongMoment Moment;
    int32 LoadTicket[UBoothAudio::Decks] = {};
    double Asked[UBoothAudio::Decks] = {};
    double Smooth[UBoothAudio::Decks] = {}, CueAt[UBoothAudio::Decks] = {};
    bool bCueHeld[UBoothAudio::Decks] = {}, bHands = false, bPicked = false, bReturn = false, bHop = false,
         bHurry = false;
    double PressedAt = 0;
    int32 Ready[UBoothAudio::Decks] = {};
    float Shift = 0, NoBass = 0, OwnDrop = -1e6f, AutoStep = 0, AutoFrom = 0, AutoLong = 64;
    int32 BagAt = 0, Fails = 0;
    float CrossAt = .5f;
    FString Wanted;
    TArray<FString> Past;
    double NotBefore = 0;
    void Fill();
    void LeadTo(int32 D);
    float Idle = 0;
    bool bWent = false, bSynced[UBoothAudio::Decks] = {};
    double Late(float Dt), LateNow = 0;
#if !UE_BUILD_SHIPPING
    void SyncRow();
#endif
    float Frame = .02f, LagAt = 0;
    static constexpr double Queue =
        .042; // Queue: how long the engine itself holds a piece of sound, measured with Booth.SyncTest
    void Follow(float Dt);
    void AutoMix(float Dt);
    void Guard();
    float SwapDrop = -1e6f;
    bool bSwapBuild = false;
    FBoothBlend Plan;
    int32 PlanFor[4] = {};
    double PosWas = 0, EndBeat[UBoothAudio::Decks] = {}, OutAt[UBoothAudio::Decks] = {};
    bool bOwnCue[UBoothAudio::Decks] =
        {}; // how the next song comes in, what that was worked out for, the beat where each song's music ends and
            // the second where it would hand over its bass, and whether you set its start yourself
    bool Planned(int32 L, float Dt);

    void Flat(int32 D)
    {
        FBoothVoice& V = Audio->Deck[D];
        V.High = V.Mid = V.Low = V.Fader = 1;
        Audio->Deck[int32(AutoFrom)].AutoLift = 0; // also on Back, Skip and leaving a venue mid-blend
    }
    UPROPERTY()
    TObjectPtr<class USubmixEffectDynamicsProcessorPreset>
        Roof; // the limiter on everything together: music, crowd, smoke
    void Around(float Dt); // moves the music round your head
};
