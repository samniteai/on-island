// The shots table behind the DJ. You hold out a glass, a hostess pours tequila or vodka from a bottle with a lit
// sparkler, seven shots at most. Every one blurs the view and works the sound filter a little harder, and it takes
// a couple of minutes to wear off.
#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/HUD.h"
#include "Components/SynthComponent.h"
#include "BoothSong.h"
#include "Booth8D.h"
#include "BoothShots.generated.h"

class UStaticMesh;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UPostProcessComponent;
class UPointLightComponent;
class UMaterialInstanceDynamic;
class UTexture2D;

/** Plays the short sounds: cork, pour, clink, gulp, thunk, and the drone's rush of air. */
UCLASS()
class UShotAudio : public USynthComponent
{
    GENERATED_BODY()
public:
    static constexpr int32 Clips = 6;

    // Alternating scanner passes have independent playheads so their tails can overlap.
    void Sweep(bool bReverse) { ++Scan[bReverse ? 1 : 0]; }

    FVector3f Where = {-410, 0, 150};
    bool LoadAll(const FString& Folder);

    void Play(int32 C)
    {
        if (C >= 0 && C < Clips)
            Asked[C] = Asked[C] + 1;
    }

protected:
    virtual bool Init(int32& SampleRate) override
    {
        NumChannels = 2;
        Rate = SampleRate;
        return true;
    }

    virtual int32 OnGenerateAudio(float* Out, int32 NumSamples) override;

private:
    FBoothSong Scanner;
    std::atomic<int32> Scan[2] = {};
    int32 Scanned[2] = {};
    double Cursor[2] = {-1., -1.};
    FBoothSpot Table;
    FBoothSong Clip[Clips];
    std::atomic<int32> Asked[Clips] = {};
    int32 Seen[Clips] = {}, Rate = 48000;
    int64 At[Clips] = {-1, -1, -1, -1, -1, -1};
};

USTRUCT(BlueprintType)
struct FHostess
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shots")
    FVector At = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shots")
    float Yaw = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shots")
    TObjectPtr<UStaticMesh> Mesh;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shots")
    TObjectPtr<UStaticMesh> Skirt;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shots")
    TObjectPtr<UMaterialInterface> Skin;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shots")
    int32 Job = 2; // 0 pours tequila, 1 pours vodka, 2 carries a bottle on a shoulder tray, 3 and 4 hold trays of
                   // tequila and vodka shots
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shots")
    FLinearColor Dress = FLinearColor(.20f, .006f, .012f);
};

UCLASS()
class AShotsTable : public AActor
{
    GENERATED_BODY()
public:
    AShotsTable();
    virtual void BeginPlay() override;
    virtual void Tick(float Dt) override;
    virtual void EndPlay(const EEndPlayReason::Type Why) override;
    static AShotsTable* Get(const UObject* World);
    static constexpr int32 Most = 7;

    // Facing the bar (-X), the vodka host (+Y) is on the left in all five booths.
    static constexpr int32 DrinkForCard(int32 Card) { return Card == 0 ? 1 : 0; }

    int32 SelectedCard() const { return Pick == DrinkForCard(0) ? 0 : 1; }
    UFUNCTION(BlueprintCallable, Category = "Shots")
    void Choose(int32 Which); // 0 tequila, 1 vodka
    UFUNCTION(BlueprintCallable, Category = "Shots")
    bool Drink();

    void Sweep(bool bReverse) { Sound->Sweep(bReverse); }

    void PlaySound(int32 C) { Sound->Play(C); }
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shots")
    TArray<FHostess> Girls;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shots")
    float HoldSeconds = 30;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shots")
    float FadeSeconds = 20; // then this long to clear
    UPROPERTY(BlueprintReadOnly, Category = "Shots")
    int32 Count = 0;
    UPROPERTY(BlueprintReadOnly, Category = "Shots")
    int32 Pick = 0;
    UPROPERTY(BlueprintReadWrite, Category = "Shots")
    float Drunk = 0; // 0 to 1, what the view and the sound follow
    UPROPERTY(BlueprintReadWrite, Category = "Shots")
    float SinceLast = 1e6f;
    UPROPERTY(BlueprintReadOnly, Category = "Shots")
    bool bAtTable = false;
    UPROPERTY(BlueprintReadOnly, Category = "Shots")
    bool bBusy = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shots")
    float LampPower = 1; // the small warm lamp over the table. These three are the first club's
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shots")
    FVector LampAt = FVector(30, 0, 178);
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shots")
    float LampReach = 310;
    float Menu = 0, Refuse = 0, HeadTilt = 0; // menu fade, "no more" shake, how far your head is back
private:
    struct FGirl
    {
        UInstancedStaticMeshComponent* Body = nullptr;
        UInstancedStaticMeshComponent* Skirt = nullptr;
        UStaticMeshComponent* Tray = nullptr;
        UStaticMeshComponent* Bottle = nullptr;
        float Turn = 0, Look = 0, Scale = 1, Pour = 0;
        FTransform TrayAt;
    };

    TArray<FGirl> Crew;
    UPROPERTY()
    TArray<TObjectPtr<UPrimitiveComponent>> Keep;
    UStaticMeshComponent* Thing(const TCHAR* Name, USceneComponent* To, UMaterialInterface* Skin = nullptr);
    UInstancedStaticMeshComponent* Many(UStaticMesh* M, UMaterialInterface* Skin, int32 Floats = 0);
    void Hand(float Dt);
    void Sparks(float Dt);
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Glasses;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Fills0;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Fills1;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Spark;
    UPROPERTY()
    TObjectPtr<USceneComponent> Arm;
    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> HandMesh;
    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> HandGlass;
    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> HandFill;
    UPROPERTY()
    TObjectPtr<UPostProcessComponent> Post;
    UPROPERTY()
    TObjectPtr<UPointLightComponent> Glow;
    UPROPERTY()
    TObjectPtr<UMaterialInstanceDynamic> Blur;
    UPROPERTY()
    TObjectPtr<UShotAudio> Sound;
    UPROPERTY()
    TObjectPtr<UMaterialInterface> Liquid[2];
    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Stream;
    int32 Poured = 0;
    float Step = -1, Time = 0;
    uint32 Did = 0;
    FVector Glass = FVector::ZeroVector;
};

UCLASS()
class ABoothHud : public AHUD
{
    GENERATED_BODY()
public:
    virtual void BeginPlay() override;
    virtual void DrawHUD() override;
    static inline FString Note;
    static inline float NoteFor = 0; // a line of text at the bottom for a few seconds

    static void Tell(const FString& T, float For = 4)
    {
        Note = T;
        NoteFor = For;
    }
    static class FBoothMenu* Menu(const UObject* World);
    virtual void EndPlay(const EEndPlayReason::Type Why) override;
    FString Fit(const FString& T, float Size, float Most,
                bool bBold) const; // cut short with dots if it is too wide
    void Box(float X, float Y, float W, float H, const FLinearColor& C, float R);
    void Pic(UTexture2D* T, float X, float Y, float W, float H, float A);
    void Say(const FString& T, float X, float Y, float Size, const FLinearColor& C, bool bBold, float Align = .5f,
             int32 Spacing = 0);
    TSharedPtr<const struct FCompositeFont> Face[2], CaptionFace;
    void DrawCaption(float W, float H);
    void DrawGardenFlare(float W, float H);
    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> FlareProfile;
    UPROPERTY()
    TObjectPtr<UTexture2D> Round;
    UPROPERTY()
    TObjectPtr<UTexture2D> IslandCore;
    UPROPERTY()
    TObjectPtr<UTexture2D> Island;
    UPROPERTY()
    TObjectPtr<UTexture2D> Icon0;
    UPROPERTY()
    TObjectPtr<UTexture2D> Icon1;
    UPROPERTY()
    TArray<TObjectPtr<UTexture2D>> Buttons; // back, sound, muted, next, up, close
    float Slide = 1, Hint = 0, Limit = 0, Title = 1;
    bool bHinted = false;
    TSharedPtr<class FBoothMenu> List;
    bool bClean = false;

    UCanvas* Paper() const { return Canvas; } // bClean: nothing written on the screen, for filming

    void Decks(float W, float H, float U);
};
