#pragma once
#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "InputCoreTypes.h"
#include "UObject/StrongObjectPtr.h"
#include "BoothVenues.generated.h"

class UTexture2D;
class UCanvas;
struct FCompositeFont;

/** One club you can play. */
struct FVenue
{
    FString Name;
    FName Level;
    FString Card;
    FLinearColor Edge;
};

/** The menu's little square-wave sounds. Made up here, no recording. */
UCLASS()
class UArcadeBeep : public USynthComponent
{
    GENERATED_BODY()
public:
    void Play(int32 Which)
    {
        Want = Which;
        ++Asked;
    } // 0 moving along, 1 start, 2 chosen, 3 back
protected:
    virtual bool Init(int32& SampleRate) override
    {
        NumChannels = 1;
        Rate = SampleRate;
        return true;
    }

    virtual int32 OnGenerateAudio(float* Out, int32 Num) override;

private:
    std::atomic<int32> Want{0}, Asked{0};
    int32 Rate = 48000, Seen = 0, Tune = -1, Sample = 0;
    double Phase = 0;
};

enum class EArcade : uint8
{
    Nothing,
    Fly,
    Quit,
    Connect,
    Settings
};

class FBoothVenues
{
public:
    explicit FBoothVenues(const UObject* World);
    static constexpr const TCHAR* PickerOption = TEXT("BoothClubPicker");
    static const TArray<FVenue>& All();
    static int32 Here(const UObject* World); // which club this level is
    static inline int32 Arriving = -1,
                        Bound = -1; // set while one club makes way for another: the way of playing you chose, and
                                    // the club you're going to. The new level flies you in without asking again
    bool bArrival = false; // the selected menu poster fades during the live flight
    int32 Page = 0, Pick = -1; // page 0 is START, page 1 the posters
    FName Elsewhere(const UObject* World)
        const; // the level to load first, if the club you picked isn't the one behind the menu
    EArcade Key(const UObject* World, const FKey& K, int32& Mode);
    EArcade Press(const UObject* World, FVector2D Mouse, int32& Mode);
    void Scroll(float Delta, bool bTrackpad);
    void Draw(const UObject* World, UCanvas* C, float A, FVector2D Mouse, int32& Mode, const FString& Songs,
              const FString& Controller, bool bChoosing);
    void Confirm(UCanvas* C, float A, bool bTitle, bool bMoved, FVector2D Mouse, int32& Choice, FBox2D* Buttons);
    void DrawSelection(UCanvas* C, int32 Venue, float FlightSeconds);
    bool Landed(const UObject* World); // true once, when a new level is ready for the flight
private:
    struct FHit
    {
        FBox2D Box;
        int32 Kind, Index;
    };

    TArray<FHit> Hits;
    double Turned = 0, Clock = 0, Was = 0;
    bool bReady = false;
    // Pick is the last poster to land. Travel is signed, in whole cards, including the current slide.
    int32 Travel = 0, Direction = 0;
    double SlideTime = 0, LastRoll = -1, LastStep = -1;
    float Wheel = 0;
    void Move(int32 By);
    float Advance(const UObject* World, double Seconds);
    // Only the current sprite frame crosses level travel. The new HUD
    // uses the same sprite sheet as the carousel in the previous room.
    static inline int32 ChosenFrame = 0;
    TArray<TStrongObjectPtr<UTexture2D>> Cards;
    TStrongObjectPtr<UTexture2D> Mark, Lines;
    TSharedPtr<const FCompositeFont> Face;
    void Ready();
    void Turn(const UObject* World, int32 To);
    void Beep(const UObject* World, int32 Tune) const;
    void Fill(UCanvas* C, float X, float Y, float W, float H, const FLinearColor& Col) const;
    void Tile(UCanvas* C, UTexture2D* T, float X, float Y, float W, float H, FVector2D U0, FVector2D U1,
              const FLinearColor& Col) const;
    float Say(UCanvas* C, const FString& T, float X, float Y, float Px, const FLinearColor& Col, float Align = .5f,
              float Shadow = 0, const FLinearColor& Shade = FLinearColor::Black) const; // returns the width
    void Frame(UCanvas* C, float X, float Y, float W, float H, float P, const FLinearColor& Col) const;
    void Poster(UCanvas* C, int32 V, float X, float Y, float P, int32 Step, float Bright, float A) const;
};
