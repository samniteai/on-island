// The room's light show and the CO2 smoke. Both read the song from ABoothDeck.
#pragma once
#include "BoothWobble.h"
#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "GameFramework/Actor.h"
#include "BoothSong.h"
#include "Booth8D.h"
#include "BoothLights.h"
#include "BoothRollLights.h"
#include "BoothSmoke.h"
#include "BoothFx.generated.h"

class ULocalFogVolumeComponent;
class UInstancedStaticMeshComponent;
class USpotLightComponent;
class USkyLightComponent;
class UMaterialParameterCollection;
class UStaticMesh;
class UMaterialInterface;

UENUM(BlueprintType)
enum class EBoothFixture : uint8
{
    Beam,
    Wash,
    Strobe,
    Laser,
    Key,
    Down
}; // Down: a still column of light straight to the floor

USTRUCT(BlueprintType)
struct FBoothFixture
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    EBoothFixture Kind = EBoothFixture::Beam;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    FVector At = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    FVector Aim = FVector::ZeroVector; // where it points at rest
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    int32 Group = 0; // fixtures in one group move together
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    bool bRealLight = false; // also lights the room (keep to a few)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    bool bHead = true; // draw a moving head here
};

/** Follows the arc of a song: a few slow lamps, more with every 32 beats, near darkness in the break, faster and
 * faster flashes, black, and then everything at once. What each lamp does is decided in BoothLights.h; this class
 * hangs it all in the room. */
UCLASS()
class ABoothShow : public AActor
{
    GENERATED_BODY()
public:
    ABoothShow();
    virtual void BeginPlay() override;
    virtual void Tick(float Dt) override;
    virtual void EndPlay(const EEndPlayReason::Type Why) override;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    TArray<FBoothFixture> Fixtures;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float BeamPower = 1.f; // the beams you see in the air
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float LightPower = 1.f; // the real lamps that light people and things
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float FillPower = 1.f; // the soft light from everywhere that follows them
    /** Calm lights for this room only: no strobes, at most two fast flashes a second, soft swells. The player's own
     * choice is Flashing(), below. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    bool bReduceFlashing = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float OpenAir = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    bool bSmoke = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float HazePower = 1.35f;
    void Haze(
        float Power); // OpenAir: 1 for a stage under the open sky: no echo of a room (BoothRoom.h). bSmoke: false
                      // for a club without any smoke, then Space does nothing and the haze stays as the level has
                      // it. HazePower: how much more light hangs in the haze than the level asks for (first guess)
    UPROPERTY(BlueprintReadOnly, Category = "Booth")
    FLinearColor RoomColor = FLinearColor::Black; // light in the air right now
    UPROPERTY(BlueprintReadOnly, Category = "Booth")
    float White = 0; // 0 to 1, a white hit
    static ABoothShow* Get(const UObject* World);

    const FSongMoment& SongMoment() const { return Now.M; }

    float DeckFlash() const
    {
        return Now.bCalm || Now.bBlack ? 0.f : FMath::Max(White, Now.bHard ? Now.Flash : 0.f);
    }
    /** For the start screen: true is the full show with strobes up to 5 flashes a second, false the calm one. Works
     * at once, also in the middle of a drop, and is remembered. Same as the console command Booth.Flash 0|1. */
    UFUNCTION(BlueprintCallable, Category = "Booth")
    static void SetFlashing(bool bFull);
    UFUNCTION(BlueprintPure, Category = "Booth")
    static bool Flashing();

    struct FRay
    {
        FVector At, Dir;
        float Long, Wide;
        FLinearColor Light;
    };

    TArray<FRay> Rays; // the beams that are lit right now, so the smoke can catch them
protected:
    /** The arc of the song as light, without any lamps in it. A club of its own (a child class) reads this and
     * moves its own fixtures by it. */
    struct FArcNow
    {
        FSongMoment M;
        float Bps = 2.1f; // the song itself, and its beats a second
        FBoothLights::EStage Stage = FBoothLights::Idle;
        bool bBlack = false, bDrop = false,
             bCalm = false; // bBlack: nothing may be lit. bCalm: reduced flashing, no strobes
        float Room = 0, White = 0, Punch = 0,
              Tension = 0; // how light the room is, the white hit in it, the kick, how close the drop feels
        float Flash = 0, FlashEvery = 0;
        bool bHard = false; // the flash that is on now, beats from one to the next (0: none), and whether it goes
                            // on and off like a strobe
        float ToDrop = 1000, SinceDrop = 1000, Size = 0,
              Heat = 0; // beats, how big this drop is, how wild it is right now
        int32 Scene = 0, Pair = 0;
        const TCHAR* SceneName = TEXT(""); // which of the six ways to play a drop, and which pair of colours
        FLinearColor Main, Warm, Tone; // the air, the beams, the panels
    } Now;

    FBoothLights Desk;
    FBoothRollLights::FFrame PadLights;
    FBoothAccents Accents;
    TArray<int32> MusicBank;
    void SongLamp(int32 Fixture, float& Lens, FLinearColor& Glass, float& Shaft, FLinearColor& Tint,
                  bool bNarrow = true) const;
    void SongBulb(int32 Bank, float& Lens, FLinearColor& Glass) const;
    // A moving accent confined to the glass and the narrow shafts in the haze.
    // Keep the room, crowd, DJ lighting and strobe channels on the venue cues.
    void RollLamp(int32 Number, float& LevelNow, FLinearColor& Color, float Power = 1.f) const;
    virtual void Hang(); // once, at the start: puts the lamps of this club in the room
    void Arc(float Dt); // every picture, first: where are we in the song. Fills in Now, RoomColor and White, and
                        // sets the haze and the soft fill light
    virtual void MoveLamps(float Dt); // then this club's own lamps
    void ScatterAir();
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Motes;
    FVector AirOrigin = FVector::ZeroVector;
    uint32 AirSeed = 0, VisibleMotes = 0;
    void Tell(); // and last the light board, which the crowd, the panels and the signs read
    float PrevBeat = 0, Clock = 0, FogWas = -1, FogOwn = .75f, FillBase = .05f, HazeOwn = -1, HazeWhite = 1;
    TArray<int32> SpotOf;
    int32 Spots = 0, StageWas = -1;
    bool bCeil = false, bBars = false;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Beams;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Flares;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Bases;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Yokes;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Heads;
    UPROPERTY()
    TArray<TObjectPtr<USpotLightComponent>> Lights;
    UPROPERTY()
    TObjectPtr<USkyLightComponent> Fill;
    UPROPERTY()
    TObjectPtr<UMaterialParameterCollection> Board;
    TArray<FQuat> Aim;
    TArray<int32> LightOf, BeamOf;
    TArray<float> Level;
    UInstancedStaticMeshComponent* Make(const TCHAR* Name, const TCHAR* Mesh, const TCHAR* Mat, int32 Floats);
    void Fog(float Keep);
};
/** The sound of the jet: a valve thump, then a wall of hiss. Made from noise, no recording. */
UCLASS()
class UHissAudio : public USynthComponent
{
    GENERATED_BODY()
public:
    std::atomic<bool> bOpen{false};
    std::atomic<int32> Shots{0};
    std::atomic<float> Near{1.f};
    FVector3f Where[2] = {{330, -590, 420}, {330, 590, 420}}; // set before it starts
protected:
    virtual bool Init(int32& SampleRate) override;
    virtual int32 OnGenerateAudio(float* Out, int32 NumSamples) override;

private:
    FBoothWobble Tipsy;
    FBoothSpot Jet[2];
    int32 Rate = 48000, Seen = 0;
    float Env = 0, Thump = 0, ThumpPhase = 0, Lp[2] = {}, Hp[2] = {}, Body[2] = {}, Crackle = 0;
    uint32 Seed = 0x12345;

    float Noise()
    {
        Seed ^= Seed << 13;
        Seed ^= Seed >> 17;
        Seed ^= Seed << 5;
        return int32(Seed) / 2147483648.f;
    }
};

/** Space bar. A rising front bank meets the existing overhead jets above the dance floor. Never over the booth,
 * never over your view: see BoothSmoke.h. */
UCLASS()
class ASmokeCannon : public AActor
{
    GENERATED_BODY()
public:
    ASmokeCannon();
    virtual void BeginPlay() override;
    virtual void Tick(float Dt) override;
    UFUNCTION(BlueprintCallable, Category = "Booth")
    void Fire();
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    TArray<FVector> Nozzles;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Inward = .55f; // how far the columns lean to the middle of the floor: 0 straight down, 1 they meet
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float BlastSeconds = 1.8f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Thick = 1; // how solid all of it is, columns and cloud
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Fade = 2.4f; // seconds from thick column to cloud
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Body = .17f; // how solid one puff of the cloud over the floor is, after that: 0 gone, .3 a wall
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Stay = 1.2f; // how long it stays: 1 is 4.5 to 9 seconds a puff
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Lane = .7f; // how clear the middle of the floor stays, straight ahead of the decks: 0 not at all, 1 empty
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Apart =
        0; // cm. Pushes the columns away from each other: for a club whose jets hang close together in the middle
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Girth = 1; // how thick the columns are and how high the cloud stands: 1 in club one, .5 is half
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Bright = 1.5f; // the brightest it can get, whatever shines on it. It keeps the lamps' colour then and
                         // doesn't burn out to white
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Catch = 1.3f; // how strongly the beams light it up where they go through (first guess)
    UPROPERTY(BlueprintReadOnly, Category = "Booth")
    float SinceFired = 1000;

private:
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Cards;
    UPROPERTY()
    TObjectPtr<UHissAudio> Hiss;
    UPROPERTY(Transient)
    TArray<TObjectPtr<ULocalFogVolumeComponent>> Plume;
    void UpdatePlume(const FVector& Cam);
    FBoothSmoke Cloud;
    FBoothDropJet DropJet;
    bool bAutoJet = false, bHasPlume = false;
    void Blast(bool bDownbeat);
};
