// A real DJ controller over USB. Which knob does what is in game/data/controllers, one file for each model, so
// others can be added without touching the game.
#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "BoothMidi.generated.h"

class UMIDIDeviceInputController;
class UMIDIDeviceOutputController;

struct FMidiKnob
{
    FName Do;
    int32 Deck = 0;
    float Turn = 1;
    bool bFine = false, bRelative = false;
    int32 Main = 0;
};

UCLASS()
class UBoothMidi : public UTickableWorldSubsystem
{
    GENERATED_BODY()
public:
    virtual void OnWorldBeginPlay(UWorld& W) override;
    virtual void Deinitialize() override;
    virtual void Tick(float Dt) override;

    virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UBoothMidi, STATGROUP_Tickables); }

    virtual bool DoesSupportWorldType(const EWorldType::Type T) const override
    {
        return T == EWorldType::Game || T == EWorldType::PIE;
    }
    /** One message, as if it came from the controller. */
    UFUNCTION(BlueprintCallable, Category = "Booth")
    void Feed(int32 Status, int32 A, int32 B);
    UFUNCTION(BlueprintCallable, Category = "Booth")
    FString Look(); // scans for controllers now, says what it sees
    UPROPERTY(BlueprintReadOnly, Category = "Booth")
    FString Found; // the connected controller's name, empty if there is none
    UPROPERTY(BlueprintReadOnly, Category = "Booth")
    FString Help; // what to press on the unit itself
    UPROPERTY(BlueprintReadOnly, Category = "Booth")
    int32 Heard = 0; // messages so far
    // ---- MIDI Learn & user custom mappings (saved to MusicSettingsDir() / "controllers/user_custom.json")
    void StartLearn(FName Action, int32 Deck);
    void CancelLearn();
    bool IsLearning() const { return !LearnAction.IsNone(); }
    FName LearningAction() const { return LearnAction; }
    int32 LearningDeck() const { return LearnDeck; }
    FString LearnStatus() const;
    bool SaveUserMap() const;
    void ClearUserMap();
    const TMap<int32, FMidiKnob>& UserBindings() const { return UserKnobs; }
    FString DescribeBinding(FName Action, int32 Deck) const;
private:
    struct FMap
    {
        FString Name, Help;
        TArray<TArray<int32>> Hello, Bye;
        TArray<FString> Match;
        TMap<int32, FMidiKnob> Knobs;
        int32 Lamp[2][2] = {};
    };

    TArray<FMap> Maps;
    int32 Using = -1;
    UPROPERTY()
    TObjectPtr<UMIDIDeviceInputController> In;
    UPROPERTY()
    TObjectPtr<UMIDIDeviceOutputController> Out;
    TMap<int32, int32> High;
    TMap<int32, FMidiKnob> UserKnobs;
    FName LearnAction;
    int32 LearnDeck = 0;
    FString LastLearnNote;
    double LastScan = -100, LastHeard = 0;
    int8 Lit[2][2] = {{-1, -1}, {-1, -1}};
    bool bFirst = true;
    void ReadMaps();
    void ReadMapsFromDir(const FString& Dir, bool bUserDir);
    void Act(const FMidiKnob& K, float V, int32 Raw);
};
