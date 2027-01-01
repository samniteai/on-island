// Draws the players' screens live from the song: big scrolling waveform, beat ticks, overview, time, tempo, key.
#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "BoothSong.h"
#include "BoothPlatter.h"
#include "BoothConsoleMath.h"
#include "BoothScreens.generated.h"

class UTextureRenderTarget2D;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;
class UCanvas;
class UFont;

// One immutable, width-specific reduction per display. Weak ownership is
// important here. The overview should never keep an old PCM buffer alive.
struct FBoothOverview
{
    TWeakPtr<FBoothSong> Source;
    TArray<FVector3f> Samples;
    float Step = 0.f;
    void Prepare(const TSharedPtr<FBoothSong>& Song, float Pitch, int32 Count, bool bHud);
};

USTRUCT()
struct FPlayerFace
{
    GENERATED_BODY()
    UPROPERTY()
    TObjectPtr<UTextureRenderTarget2D> Screen;
    UPROPERTY()
    TObjectPtr<UTextureRenderTarget2D> Jog;
    UPROPERTY()
    TArray<TObjectPtr<UMaterialInstanceDynamic>> Mats;
    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Wheel;
    FBoothOverview Overview;
    bool bTransport = false, bBuiltIn = false;
    FVector WheelMid = FVector::ZeroVector;
    FTransform WheelRest;
    float Angle = 0;
    TSharedPtr<FBoothSong> Song;
    double At = 0, Cue = -1;
    FString Id;
    float Tempo = 1;
};

/** Captured 3D hardware mesh transform, bounds, and asset-blind top-face surface for interactive console mode. */
struct FBoothHardwareUnit
{
    TWeakObjectPtr<UStaticMeshComponent> Mesh;
    TWeakObjectPtr<UStaticMeshComponent> ScreenMesh;
    TWeakObjectPtr<UStaticMeshComponent> JogWheelMesh;
    FTransform WorldTransform = FTransform::Identity;
    FBox LocalBounds = FBox(ForceInit);
    FBox WorldBounds = FBox(ForceInit);
    BoothConsoleMath::FUnitSurface Surface;
    bool bValid = false;
};

/** Finds the players by their tags P1 to P4. The master player shows the song that is playing; the others hold the
 * next ones. */
UCLASS()
class ABoothScreens : public AActor
{
    GENERATED_BODY()
public:
    ABoothScreens();
    virtual void BeginPlay() override;
    virtual void Tick(float Dt) override;
    static ABoothScreens* Get(const UObject* World);
    TOptional<FVector> PlayerAnchor[2], MixerEdge;
    FVector MixerTop = FVector::ZeroVector;
    TOptional<FVector> RollAnchor; // world position of the effects unit's upper lip

    // Asset-blind 3D hardware spatial capture (P2, BostromMixer, P3, BostromFX, plus optional P1/P4)
    FBoothHardwareUnit HardwareUnits[static_cast<int32>(BoothConsoleMath::EHardwareUnit::Count)];
    BoothConsoleMath::FAxisAdjust HardwareAdjust[static_cast<int32>(BoothConsoleMath::EHardwareUnit::Count)];
    BoothConsoleMath::FConsoleLayoutConfig ConsoleLayout = BoothConsoleMath::FConsoleLayoutConfig::MakeDefault();
    BoothConsoleMath::FBoothFrame ConsoleFrame;
    FBox ConsoleUnionBounds = FBox(ForceInit);

    void RebuildConsoleSurfaces();
    bool ReloadConsoleLayout(FString* OutSourcePath = nullptr);
    bool HasValid3DConsole() const;
    void LogHardwareLayout() const;
    static FString ConsoleLayoutFilePath();
    const BoothConsoleMath::FUnitSurface* GetUnitSurface(BoothConsoleMath::EHardwareUnit Unit) const;
    FBox GetFocusBounds(BoothConsoleMath::EConsoleFocus Focus) const;
    BoothConsoleMath::ECdjScreenTab GetDeckScreenTab(int32 DeckIdx) const;
    void SetDeckScreenTab(int32 DeckIdx, BoothConsoleMath::ECdjScreenTab Tab);
    void MarkScreenDirty(int32 DeckIdx);
    void Zoom(int32 Steps); // + closer, - further out. Both decks together, so the beats stay comparable
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Seconds = 7; // how much music fits across the screen
    void Whole(FCanvas* C, int32 Deck, float X, float Y, float W, float H, float U,
               bool bNow) const; // the whole song as one bar: where you are, or where it will come in
    void Strip(FCanvas* C, int32 Deck, float X, float Y, float W, float H,
               float U) const; // the same waveform straight onto the player's view, every frame // a deck's screen,
                               // for the strip at the top of the view
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    int32 Master = 2; // deck 1 is this player, deck 2 the one on the other side of the mixer
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    FIntPoint ScreenSize = FIntPoint(1280, 720);
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    TArray<FString> Waiting; // song ids for the other players
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float DrawsPerSecond = 30;

private:
    TWeakObjectPtr<UStaticMeshComponent> Record[2];
    FBoothPlatter Motor[2];
    void InstallTurntables();
    void TurnRecords(float Dt, const class ABoothDeck* Booth);

    bool HasRecord(int32 I) const { return (I == 0 && Record[0].IsValid()) || (I == 3 && Record[1].IsValid()); }
    UPROPERTY()
    TArray<FPlayerFace> Faces;
    mutable FBoothOverview HudOverview[2];
    UPROPERTY()
    TObjectPtr<UFont> Font;
    float Wait = 0;
    int32 Turn = 0;
    bool bStale[2] = {}, bAgain = false;
    BoothConsoleMath::ECdjScreenTab DeckScreenTab[2] = {BoothConsoleMath::ECdjScreenTab::Perform,
                                                        BoothConsoleMath::ECdjScreenTab::Perform};
    uint32 LastTelemetryHash[2] = {};
    void Draw(FPlayerFace& F, int32 Number, bool bPlaying);
    void DrawJog(FPlayerFace& F, int32 DeckIdx, bool bPlaying);
    void Text(FCanvas* C, float X, float Y, const FString& S, float Px, FLinearColor Col, int32 Align = 0);
};
