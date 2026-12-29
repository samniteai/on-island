// One song: rekordbox's beats, phrases and 3-band waveform, plus its audio in memory.
#pragma once
#include "BoothPulse.h"
#include "BoothAccents.h"
#include "BoothSong.generated.h"

UENUM(BlueprintType)
enum class ESongPart : uint8
{
    Intro,
    Groove,
    Build,
    Breakdown,
    Drop,
    Outro
};

/** What the song is doing at one moment. Everything in the room (crowd, lights, screens) reads this. */
USTRUCT(BlueprintType)
struct FSongMoment
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    bool bPlaying = false;
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    float Seconds = 0;
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    float Beat = 0; // beats since the first one, with fraction
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    int32 BeatInBar = 1; // 1 to 4
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    ESongPart Part = ESongPart::Intro;
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    float PartProgress = 0; // 0 at its start, 1 at its end
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    float BeatsSinceDrop = 1000;
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    float BeatsToDrop = 1000;
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    float Low = 0; // 0 to 1, from the waveform
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    float Mid = 0;
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    float High = 0;
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    float Hype = 0; // 0 calm, 1 the room goes off
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    int32 Look = 0; // counts blocks of 32 beats, starting again wherever a new part of the song begins: when the
                    // lights change their picture
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    float Ahead = 0; // beats the sound engine runs ahead of what you see, for sounds that must land on the beat

    UPROPERTY(BlueprintReadOnly, Category = "Song")
    float Tension = 0; // 0 nothing coming. Climbs through a break, steeper from 32 beats out, 1 on the last beat
                       // before the drop
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    float Energy = 0; // 0 to 1: how full the song is here, smooth over about 8 beats, against its own fullest part
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    float DropSize = 0; // 0 to 1: how big the drop is that is coming, or that you are in. A long break and all the
                        // bass gone before it make it big
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    int32 DropNumber = 0; // which drop is coming or playing, from 1. 0 if there is none
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    int32 Drops = 0; // how many real drops the song has
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    float BreakBeats = 0; // how long the break before that drop is
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    bool bKick = false; // a kick drum is playing right now
    UPROPERTY(BlueprintReadOnly, Category = "Song")
    bool bBass = false;
    FSongPattern Play; // a bassline is playing right now. Play: what repeats right now, note by note: kick,
                       // bassline, plucks, snares, the hammering before a drop (BoothPulse.h)
};

struct FSongPhrase
{
    ESongPart Part;
    double Start;
    double End;
    float Size = 0;
}; // Size: for a drop, how big it is, 0 to 1

namespace BoothArc
{
    struct FArc;
}

namespace BoothPattern
{
    struct FPattern;
}

class FBoothSong
{
public:
    FString Id, Title, Artist, Key;
    bool bMeasuredTempo = false;
    bool bIncluded = false; // Keep the opening record unlabelled across decks and map transfers.

    struct FDrop
    {
        double Break, Build, Start, End;
        float Size, Beats;
    }; // seconds. Break: where the break before it begins, Build: where that starts to climb. Beats: how long the
       // break is

    TArray<FDrop> Drops;
    float Bpm = 0;
    double Seconds = 0;
    float Even = 1; // Even: turns loud songs down and quiet ones up a little, so a mix never jumps
    TArray<double> Beats;
    TArray<uint8> BeatNumber;
    TArray<FSongPhrase> Phrases;
    double BassIn = 0; // seconds: where the first real bassline starts, on a bar line. Not the kick
    double MixOut = 0; // seconds: where the bassline leaves for the last time, on a bar line. The end of the song
                       // if it never does
    TArray<uint8> Wave; // 3 bytes a column: mid, high, low
    int32 WavePerSecond = 150;
    TArray<int16> Pcm; // interleaved
    int32 Channels = 2, SampleRate = 44100;

    static TSharedPtr<FBoothSong> Load(const FString& JsonPath, FString& Error, bool bWithAudio = true);
    FSongMoment At(double Time) const;
    void AddAccents(FBoothAccents& Out, double Time, float Speed, float Low, float Top, bool Calm) const;
    void Column(int32 I, float& Low, float& Mid, float& High) const;

    bool LoadWav(const FString& Path, FString& Error);

private:
    void FindArc(); // breaks, build-ups, drops and the first bassline, from the sound itself (BoothArc.h). Fills
                    // everything below, Phrases, BassIn and MixOut
    void FindPattern(const BoothArc::FArc& Arc); // what repeats, note by note (BoothPattern.h). Fills Notes
    void PatternAt(FSongMoment& M, double Beat) const;
    TSharedPtr<BoothPattern::FPattern> Notes; // empty for a song with fewer than 32 beats
    void PhrasesFromLabels(const TArray<FSongPhrase>& Labels); // only for a song without a waveform or audio
    TArray<uint8> Plays; // per beat: 1 kick, 2 bassline
    TArray<float> Full; // per beat: how full the song is, 0 to 1
    TArray<int32> Borders; // beats where rekordbox puts a phrase border: a hint, not the truth
};
