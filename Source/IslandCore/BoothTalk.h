// What the guests say. One line at a time, from the mouth of a real person in the crowd, through the same room as
// everything else: placed around your head (Booth8D), the club's own echo (BoothRoom with the numbers of
// BoothAcoustics), the drinks (BoothWobble), the master. Other people stand in between, so the top gets softer and
// the voice quieter with distance and with how loud the crowd is.

#pragma once
#include "CoreMinimal.h"
#include "Booth8D.h"
#include "BoothRoom.h"
#include "BoothAcoustics.h"
#include "BoothDip.h"
#include <atomic>

/** Everything worth tuning. dialogue.txt is read at the start and wins over these, no compiling needed. */
struct FTalkNumbers
{
    float Subtitles = .42f, On = 1, HowOften = 1,
          HowLoud = .90f; // the two for everything, in dialogue.txt: 2 = twice as often, and the loudness of all
                          // lines (1 = as tuned, 1.4 = 3 dB up). On 0: nobody talks
    float
        Clear = .5f,
        Under = 5.75f, BreakWait = 10, FloorDb = -34, RoofDb = -22, MusicDip = 0,
        MurmurDip =
            0; // every line is set by itself to this many dB against music and crowd where words live (500 Hz to 4
               // kHz), wherever it comes from. FloorDb, RoofDb: that surrounding is never taken as softer or louder
               // than this. Under: but never closer than this many dB to all of the music and crowd together, even
               // if a word gets lost. BreakWait: how long a turn waits for a groove, in a break there is little to
               // stay under. Dips: dB the music gives way there, and the murmur, while somebody talks
    float LinesDb = 0, MurmurDb = 0, EventDb = 0,
          EventRate = 1; // one club only: its lines, its bed between drops, its single woos and whistles against
                         // that bed, and how many of those
    float GapMin = 58, GapMax = 104, FirstMin = 30, FirstMax = 60, Most = 3,
          MixWait = 8; // quiet seconds between two turns (a pair is one), and before the first one after you land.
                       // Most: no more turns than this in any 3 minutes, in this club. MixWait: how long a turn
                       // waits for a mix to be over
    float LoudGap = 0, AfterDrop = 12, BeforeDrop = 1.5f,
          DropFade = .12f; // seconds without lines after a drop, how long before one a line has to be over, and how
                           // fast a line goes under if a drop comes anyway
    float PairMin = .35f, PairMax = .75f; // pause between the two halves of a pair
    float Near = 130, Far = 600, LevelUp = 60, LevelDown = 90; // cm: who may talk, counted from your head
    float MuffleNear = 6400, MuffleFar = 4050, ThinNear = 155,
          ThinFar = 230; // nothing above and nothing below these pitches (Hz), at 1 m and at 6 m: heads and bodies
                         // in between, and faces turned away
    float CrowdOctaves = .38f, CrowdDuck = .8f,
          CrowdLoud = .09f; // a loud crowd closes the filter this much further and takes this many dB off.
                            // CrowdLoud: the crowd's level that counts as fully loud
    float Reverb = .35f, ReverbNear = -2.9f,
          FollowMaster = 1; // share of the club's own echo (1 = as much as the music gets), dB less of it at 1 m,
                            // and 1 = the master knob turns the voices down too

    float* Find(const FString& Name)
    {
        const TPair<const TCHAR*, float*> All[] = {{TEXT("subtitles"), &Subtitles},
                                                   {TEXT("on"), &On},
                                                   {TEXT("how_often"), &HowOften},
                                                   {TEXT("how_loud"), &HowLoud},
                                                   {TEXT("lines_db"), &LinesDb},
                                                   {TEXT("murmur_db"), &MurmurDb},
                                                   {TEXT("event_db"), &EventDb},
                                                   {TEXT("event_rate"), &EventRate},
                                                   {TEXT("gap_min"), &GapMin},
                                                   {TEXT("gap_max"), &GapMax},
                                                   {TEXT("first_min"), &FirstMin},
                                                   {TEXT("first_max"), &FirstMax},
                                                   {TEXT("most_in_3_min"), &Most},
                                                   {TEXT("mix_wait"), &MixWait},
                                                   {TEXT("clear_db"), &Clear},
                                                   {TEXT("under_db"), &Under},
                                                   {TEXT("break_wait"), &BreakWait},
                                                   {TEXT("floor_db"), &FloorDb},
                                                   {TEXT("roof_db"), &RoofDb},
                                                   {TEXT("music_dip_db"), &MusicDip},
                                                   {TEXT("murmur_dip_db"), &MurmurDip},
                                                   {TEXT("loud_gap"), &LoudGap},
                                                   {TEXT("after_drop"), &AfterDrop},
                                                   {TEXT("before_drop"), &BeforeDrop},
                                                   {TEXT("drop_fade"), &DropFade},
                                                   {TEXT("pair_pause_min"), &PairMin},
                                                   {TEXT("pair_pause_max"), &PairMax},
                                                   {TEXT("near_cm"), &Near},
                                                   {TEXT("far_cm"), &Far},
                                                   {TEXT("level_up_cm"), &LevelUp},
                                                   {TEXT("level_down_cm"), &LevelDown},
                                                   {TEXT("muffle_near_hz"), &MuffleNear},
                                                   {TEXT("muffle_far_hz"), &MuffleFar},
                                                   {TEXT("thin_near_hz"), &ThinNear},
                                                   {TEXT("thin_far_hz"), &ThinFar},
                                                   {TEXT("reverb_near_db"), &ReverbNear},
                                                   {TEXT("crowd_muffle_octaves"), &CrowdOctaves},
                                                   {TEXT("crowd_duck_db"), &CrowdDuck},
                                                   {TEXT("crowd_loud"), &CrowdLoud},
                                                   {TEXT("reverb"), &Reverb},
                                                   {TEXT("follow_master"), &FollowMaster}};
        for (const auto& N : All)
            if (Name == N.Key)
                return N.Value;
        return nullptr;
    }
};

struct FTalkCue
{
    float Start;
    FString Words;
};

struct FTalkLine
{
    TArray<FTalkCue> Cues;
    FString Name, By, After;
    bool bWoman = false;
    int32 Clip = -1;
    float Seconds = 0, Trim = 0, Weight = 1, Reach = 250;
    FVector At = FVector::ZeroVector;
    int32 Mood = 0;
    bool bLoud = false;
}; // Mood: two lines of the same mood don't follow each other. bLoud: shouting and panic, those stay LoudGap apart

// By: any, near (a spot), at (a spot, nobody there), twophones, beside. After: the line this one answers

/** The voice itself, on the sound's own thread. The game only says: this clip, from there. */
struct FBoothTalk
{
    struct FClip
    {
        TArray<int16> Pcm;
        int32 Hz = 44100;
        float Band = .05f, Full = .1f;
    }; // Band: how strong it is from 500 Hz to 4 kHz while somebody speaks

    TArray<FClip> Clips;
    FTalkNumbers Is;
    FBoothAcoustics Club; // set once, before the sound starts
    std::atomic<int32> Clip{-1}, Ask{0}, Cut{0}, Done{0}; // Ask: counts up for every new line. Done: the last one
                                                          // that is over. Cut: counts up to end a line early
    std::atomic<float> X{0}, Y{0}, Z{160}, Turned{1},
        Trim{1}; // the mouth, cm, the master knob, and the trim of this line and club
    // Updated by the mixer once per buffer. Never advance a caption from the render clock.
    std::atomic<float> AudibleSeconds{-1};
    FBoothBand Near; // the crowd, where words live
    float Echo[2] = {}; // the echo part of the last sample, for measuring

    bool Talking() const { return Done != Ask; }

    void Init(int32 InRate)
    {
        Rate = InRate;
        Room.Init(Rate, Club.Decay, Club.SkyScale, Club.bLoft);
    }

    /** Once per piece of sound. */
    void Aim(const FBooth8D::FHead& Head, int32 Frames)
    {
        if (const int32 A = Ask; A != Seen)
        {
            Seen = A;
            Now = Clip;
            At = 0;
            SeenCut = Cut;
            bCut = false;
            Open = 1;
            Spot = FBoothSpot();
            S1 = S2 = H1 = H2 = 0;
            bNew = true;
            if (Tail <= 0)
                Wet = FBoothRoom::Around * Club.Wet;
            if (!Clips.IsValidIndex(Now) || Clips[Now].Pcm.Num() < 2)
            {
                Now = -1;
                Done = Seen;
            }
        }
        if (const int32 C = Cut; C != SeenCut)
        {
            SeenCut = C;
            bCut = true;
        }
        Fade = 1 - FMath::Exp(-1 / (FMath::Max(.005f, Is.DropFade) * Rate));
        AudibleSeconds = Now < 0 || bCut ? -1.f : float(At / Clips[Now].Hz);
        if (Now < 0)
        {
            // Finish the last few interaural delay samples without extrapolating
            // the last head turn across the entire four-second reverb tail.
            if (Tail > 0)
                Spot.Aim(Head.To(FVector3f(X, Y, Z)), 1, Frames, Rate, 1.06f, 1.f);
            return;
        }
        const FVector3f Mouth(X, Y, Z);
        const float D = FVector3f::Dist(Mouth, Head.At),
                    T = FMath::Clamp(FMath::Loge(FMath::Max(D, 1.f) / 100) / FMath::Loge(6.f), 0.f, 1.f),
                    Loud = FMath::Clamp(FMath::Sqrt(Crowd) / FMath::Max(.001f, Is.CrowdLoud), 0.f, 1.f);
        const float Hz = FMath::Clamp(Is.MuffleNear * FMath::Pow(Is.MuffleFar / Is.MuffleNear, T) *
                                          FMath::Pow(2.f, -Is.CrowdOctaves * Loud),
                                      300.f, Rate * .42f),
                    Duck = FMath::Pow(10.f, -Is.CrowdDuck * Loud / 20);
        Cutoff = bNew ? Hz : Cutoff + (Hz - Cutoff) * .15f;
        const float G = FMath::Tan(PI * Cutoff / Rate);
        A1 = 1 / (1 + G * (G + K));
        A2 = G * A1;
        A3 = G * A2;
        Thin = 1 - FMath::Exp(-2 * PI * Is.ThinNear * FMath::Pow(Is.ThinFar / Is.ThinNear, T) / Rate);
        // Keep the closest voice at the calibrated level. As the player walks
        // away, the direct path fades faster than the room reflections.
        const float Direct = 1.f / (1.f + FMath::Max(0.f, D - 100.f) / 740.f);
        const float SendTo = Is.Reverb * FMath::Pow(10.f, Is.ReverbNear * (1 - T) / 20) / FMath::Sqrt(Direct);
        Send = bNew ? SendTo : Send + (SendTo - Send) * .15f;
        const float Master = FMath::Lerp(1.f, FMath::Clamp(Turned.load(), 0.f, 1.f), Is.FollowMaster);
        const float Low = FMath::Pow(10.f, Is.FloorDb / 20) * Master,
                    High = FMath::Max(Low, FMath::Pow(10.f, Is.RoofDb / 20) * Master);
        const float Against = FMath::Clamp(FMath::Sqrt(FBoothDip::Music + Near.Power * Master * Master), Low, High);
        const float BandGain =
            FMath::Pow(10.f, Is.Clear / 20) * Trim * Against / FMath::Max(.002f, Clips[Now].Band);
        const float FullGain = FMath::Pow(10.f, -Is.Under / 20) *
                               FMath::Max(Low, FMath::Sqrt(FBoothDip::MusicAll + Near.All * Master * Master)) /
                               FMath::Max(.002f, Clips[Now].Full);
        const float To = Is.HowLoud * Duck * Direct * FMath::Min(BandGain, FullGain);
        if (bNew || Master < .001f)
            Gain = To;
        Step = (FMath::Lerp(Gain, To, FMath::Min(1.f, Frames / (.8f * Rate))) - Gain) / FMath::Max(1, Frames);
        bNew = false;
        Spot.Aim(Head.To(Mouth), 1, Frames, Rate, 1.06f, 1.f);
    }

    /** One sample. CrowdL, CrowdR: what the crowd does right now. Adds the voice, dry from its place plus its echo.
     */
    FORCEINLINE void Add(float CrowdL, float CrowdR, float Flat, float& L, float& R)
    {
        Near.Add(CrowdL, CrowdR, Rate);
        Crowd += ((CrowdL * CrowdL + CrowdR * CrowdR) * .5f - Crowd) * (1 / (.3f * Rate));
        Echo[0] = Echo[1] = 0;
        if (Now < 0 && Tail <= 0)
            return;
        float V = 0, EL = 0, ER = 0;
        if (Now >= 0)
        {
            const FClip& C = Clips[Now];
            const int64 F = int64(At);
            if (bCut)
                Open -= Open * Fade;
            if (F + 1 >= C.Pcm.Num() || Open < .001f)
            {
                Now = -1;
                Done = Seen;
            }
            else
            {
                const float T = float(At - F), In = FMath::Lerp(float(C.Pcm[F]), float(C.Pcm[F + 1]), T) / 32768.f;
                At += double(C.Hz) / Rate;
                const float V3 = In - S2, V1 = A1 * S1 + A2 * V3, V2 = S2 + A2 * S1 + A3 * V3;
                S1 = 2 * V1 - S1;
                S2 = 2 * V2 - S2;
                H1 += (V2 - H1) * Thin;
                const float Cut1 = V2 - H1;
                H2 += (Cut1 - H2) * Thin;
                Gain += Step;
                V = (Cut1 - H2) * Gain * Open;
            }
            Tail = Rate * 4; // the echo rings out after the last word
        }
        else
            --Tail;
        Spot.Add(V, EL, ER);
        float WL, WR;
        Room.Run(V, V, WL, WR);
        Wet += (FBoothRoom::Around * Club.Wet - Wet) * .00008f;
        const float W = Wet * Send;
        Echo[0] = WL * W;
        Echo[1] = WR * W;
        L += FMath::Lerp(EL, V * .8f, Flat) + WL * W;
        R += FMath::Lerp(ER, V * .8f, Flat) + WR * W;
    }

private:
    static constexpr float K = 1.41421356f;
    FBoothSpot Spot;
    FBoothRoom Room;
    int32 Rate = 48000, Now = -1, Seen = 0, SeenCut = 0, Tail = 0;
    double At = 0;
    bool bCut = false, bNew = true;
    float Crowd = 0, Open = 1, Fade = .01f, Gain = 0, Step = 0, Cutoff = 5000, A1 = 0, A2 = 0, A3 = 0, S1 = 0,
          S2 = 0, H1 = 0, H2 = 0, Thin = 0, Send = 1, Wet = 0;
};

/** Who is next. Kept apart from the game so Booth.TalkSim can run the very same thing a thousand times. */
struct FTalkOrder
{
    TArray<FTalkLine> Lines;
    TArray<int32> Bag;
    FRandomStream Dice;
    int32 Last = INDEX_NONE;
    float Clock = 0, Waited = 0; // Clock: seconds until somebody may talk again

    static bool IncludesNeck(const FString& Venue)
    {
        return Venue == TEXT("IslandCore") || Venue == TEXT("Hillside") || Venue == TEXT("Loft");
    }

    // A venue with this single recorded guest should not repeat the same
    // sentence every minute. A fresh visit resets Last via Start().
    bool SoloDone() const { return Last == 0 && Lines.Num() == 1 && Lines[0].Name == TEXT("Neck"); }

    // The opener has a hard deadline. Later turns prefer a groove and
    // wait at most 21 seconds if a track never leaves the build.
    bool DueNow(const FTalkNumbers& Is, bool bFirst, float Elapsed) const
    {
        return bFirst ? Elapsed >= Is.FirstMax - .15f : Waited >= 21;
    }

    int32 Answers(int32 I) const
    {
        return Lines.IndexOfByPredicate([&](const FTalkLine& Q) { return Q.After == Lines[I].Name; });
    }

    void Start(const FTalkNumbers& Is, int32 Seed)
    {
        Dice.Initialize(Seed);
        Bag.Reset();
        Last = INDEX_NONE;
        Waited = 0;
        Clock = Dice.FRandRange(Is.FirstMin, FMath::Max(Is.FirstMin, Is.FirstMax));
    }

    /** The next one that fits: everybody once in shuffled order, only then a new round, and that never starts with
     * who was last. */
    int32 Pick(const FTalkNumbers& Is, TFunctionRef<bool(int32, int32, float, float)> Fits)
    {
        if (SoloDone())
            return INDEX_NONE;
        if (!Bag.Num())
        {
            TArray<int32> Out;
            for (int32 I = 0; I < Lines.Num(); ++I)
                if (Lines[I].After.IsEmpty() && Lines[I].Weight > 0)
                    (Dice.FRand() < Lines[I].Weight ? Bag : Out).Add(I);
            if (!Bag.Num() || (Bag.Num() == 1 && Bag[0] == Last))
            {
                Bag.Append(Out);
                if (Bag.Num() > 1)
                    Bag.Remove(Last);
            } // sitting out isn't possible if nobody else is left
            for (int32 I = Bag.Num() - 1; I > 0; --I)
                Bag.Swap(I, Dice.RandRange(0, I));
            if (Bag.Num() > 1 && Bag[0] == Last)
                Bag.Swap(0, Dice.RandRange(1, Bag.Num() - 1));
        }
        for (int32 Pass = 0; Pass < 2; ++Pass)
            for (int32 K = 0; K < Bag.Num(); ++K) // first another mood than the last one, then whatever is next
            {
                const int32 I = Bag[K];
                if ((I == Last && Bag.Num() > 1) ||
                    (Pass == 0 && Last >= 0 && Lines[I].Mood && Lines[I].Mood == Lines[Last].Mood))
                    continue;
                const int32 Second = Answers(I);
                const float Pause = Dice.FRandRange(Is.PairMin, Is.PairMax),
                            Long = Lines[I].Seconds + (Second >= 0 ? Pause + Lines[Second].Seconds : 0);
                if (!Fits(I, Second, Pause, Long))
                    continue;
                Bag.RemoveAt(K);
                Last = I;
                Waited = 0;
                Clock = Dice.FRandRange(Is.GapMin, FMath::Max(Is.GapMin, Is.GapMax));
                return I;
            }
        return INDEX_NONE;
    }
};
