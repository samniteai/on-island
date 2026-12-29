// The fourth club's light show: a garden in the evening sun, with lamp heaps, neon and a wall of lamps, and landing
// planes over it. It never gets dark here, so the show is made by what people switched on: see MotleyCues.h. The
// plane is in MotleyPlane.h.

#pragma once
#include "BoothFx.h"
#include "MotleyCues.h"
#include "MotleyPlane.h"
#include "MotleyShow.generated.h"

/** One lamp you can see. The game draws its glow, the mesh only has the dark glass. */
USTRUCT(BlueprintType)
struct FMotleyBulb
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    FVector At = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    FVector Aim = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    int32 Heap = 0; // 0 the wall behind the DJ, 1 the heap by the stage, 2 the long heap in front, 3 the tree
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    int32 Group = 0; // the wall: column 0 to 39 from the DJ's left. A heap: 0 to 7
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    int32 Num = 0; // the wall: row 0 to 4 from below. A heap: which lamp
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Size = 14; // width of the glass, cm
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    bool bRed = false; // red ones never flash, they go with the red lines
};

/** One light on the plane. At and Face are in the plane's own directions. */
USTRUCT(BlueprintType)
struct FPlaneLamp
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    FVector At = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    FVector Face = FVector::ForwardVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    FLinearColor Color = FLinearColor::White;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Wide = 90; // seen up to this many degrees off Face
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Size = 60; // cm
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Every = 0; // seconds from one blink to the next, 0: always on
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float On = 0; // seconds it is lit
};

/** The sound of the plane. The game says where it is, the audio thread does the rest: see FPlaneSound. */
UCLASS()
class UJetAudio : public USynthComponent
{
    GENERATED_BODY()
public:
    FPlaneWay Way;
    float Floor = 0; // set before it starts
    std::atomic<double> Gone{-1};
    std::atomic<int32> Flight{0};
    std::atomic<float> Gain{0.f}, Rise{.25f}; // seconds since it set off (under 0: none), which plane, how loud (1
                                              // is as loud as the smoke), and how many seconds it takes to come up
protected:
    virtual bool Init(int32& SampleRate) override;
    virtual int32 OnGenerateAudio(float* Out, int32 NumSamples) override;

private:
    FPlaneEar Ear;
    FBoothWobble Tipsy;
    int32 Rate = 48000;
};

/** Fixtures here are only the nine real lamps. Wash: 0 gold from the lamp wall, 1 to 3 the light of the three
 * heaps, 4 the red floods on the white walls. Key: 0 amber on the DJ, 1 red. */
UCLASS()
class AMotleyShow : public ABoothShow
{
    GENERATED_BODY()
public:
    AMotleyShow();
    virtual void BeginPlay() override;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    TArray<FMotleyBulb> Bulbs;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float FloorZ = 0;
    // ---- how strong, against the evening sky. All first guesses until someone stands in the booth. If a break
    // doesn't look cool against a drop: lower the sky light first, then raise FloodPower
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float FloodPower = 1250; // the red on the people, candela
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float WallRed =
        .21f; // the same on the white neon walls, as a share. More than half and the neon drowns in its own wall
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float GoldPower = 150; // the lamp wall on the backs and the floor, when all of it is on
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float HeapPower = 55; // a whole heap on the crowd, as long as nothing in the song is known to repeat
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float NotePower =
        1400; // the bassline, the roll and the drop: gold on the crowd from the heaps. 420 candela is about as much
              // light on the people in the middle as the whole evening gives them (worked out, not seen)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float KeyPower = 9; // on the DJ and the gear
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float DeskPower = 45; // the amber one of the two, while it plays the bassline
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float BulbPower = 1; // how bright the lamps themselves look
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float NeonPower = 1; // times the Power of the neon materials
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float RedBack =
        .06f; // how much soft red the walls throw back at everything. The sky light itself never changes
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float GoldBack = .06f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float AirDay = .16f; // daylight in the smoke and round the heads
    // ---- what is left of the evening in each part of a song, 1 is all of it. The painted sky itself never
    // changes. Defaults and why: FMotleyCues::FEvening
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float SkyGroove = FMotleyCues::FEvening().Groove;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float SkyQuiet = FMotleyCues::FEvening().Quiet;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float SkyBreak = FMotleyCues::FEvening().Break;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float SkyBuild = FMotleyCues::FEvening().Build; // at the end of a build
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float SkyDark = FMotleyCues::FEvening().Dark; // the dark before a drop
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float SkyDrop = FMotleyCues::FEvening().Drop; // less than all of it: only then is a white wall red and not pink
    // ---- the crowd in daylight, for this world only (MPC_Crowd). In brackets: what the other clubs use
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    float CrowdEdge = .04f; // rim of light (.15, club three .02)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    float CrowdFlash = .06f; // white hits (.24, .10)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    float CrowdLamps = .80f; // how much real light they take (.85)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    float CrowdFill = .30f; // club light from nowhere: in daylight it looks like glowing people (.80)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    float CrowdSoft = .10f; // melts far people into one mass (.50)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    float CrowdWhites = .30f; // white shirts (.46)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    float CrowdGuests = .25f; // the same club light on the guests behind the DJ (2.4, club two .15)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    float CrowdWarm = .06f; // the glow of the decks and the shots table on them (.35, club two .04)
    // ---- the plane: an actor tagged Show.Plane, movable. Path, lights and times from layout_plane.json and
    // map.json
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plane")
    FVector PlaneStart = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plane")
    FVector PlaneEnd = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plane")
    float PlaneSpeed = 0; // cm a second. 0: no planes here
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plane")
    FRotator PlaneTurn = FRotator::ZeroRotator;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plane")
    TArray<FPlaneLamp> PlaneLamps;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plane")
    float PlaneLampPower = 2;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plane")
    FVector DjEye = FVector(-52, 0, 170); // where you start in every club
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plane")
    float SeenYaw =
        41; // degrees to the DJ's right where it comes out over the wall. This moment is the one put on a drop
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plane")
    float PlaneAt =
        -1; // one more plane, for the flight in: this many seconds along its path when that flight begins. Below 0:
            // none. The first of the usual ones then comes 60 s after you arrive or later
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plane")
    float DropChance = .35f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plane")
    float DropFrom = .6f; // only drops at least this big
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plane")
    float EveryLeast = 120; // seconds
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plane")
    float EveryMost = 300;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plane")
    float FirstLeast = 40; // after you arrive
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plane")
    float FirstMost = 70;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plane")
    float PlaneUnder = 9; // dB under the music at its loudest
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plane")
    float PlaneQuiet = 4; // the same in a break
    UPROPERTY(BlueprintReadOnly, Category = "Plane")
    float PlaneGone = -1; // seconds since it set off, under 0: none
    /** Where the plane is, if there is one to look at. For the crowd. */
    UFUNCTION(BlueprintPure, Category = "Plane")
    bool SeePlane(FVector& Where) const;

protected:
    virtual void Hang() override;
    virtual void MoveLamps(float Dt) override;

private:
    void Fly(float Dt);

    enum ETube
    {
        Zig,
        Drop,
        Orange,
        Word,
        Letter,
        Line,
        House
    };

    struct FTube
    {
        int32 Kind = Zig, Num = 0;
        float Full = 1, Level = -1;
    }; // one entry for each material in Tubes

    FMotleyCues Cue;
    TArray<FTube> TubeOf;
    TArray<float> BulbLevel, FarOut, Along;
    TArray<FTransform> Places;
    float HeapSum[4] = {}, HeapNum[4] = {};
    FLinearColor Sky = FLinearColor::White;
    float SkyAir = 1;
    FPlaneWay Way;
    FPlanePlan Plan;
    FPlaneFlight Air;
    FPlaneLevel Loud;
    FString PlanFor;
    FString KnownFor;
    bool bPath = false, bKnown = false;
    UPROPERTY()
    TArray<TObjectPtr<class ULightComponent>>
        Evening; // lamps tagged Evening: the open sky, everywhere but in the box
    TArray<float> EveningFull;
    UPROPERTY()
    TArray<TObjectPtr<UMaterialInstanceDynamic>> Tubes;
    UPROPERTY()
    TArray<TObjectPtr<class UPointLightComponent>> HouseLamps;
    TArray<float> HouseFull; // point lights tagged House: out in the dark before a drop
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> Glows;
    UPROPERTY()
    TObjectPtr<UInstancedStaticMeshComponent> PlaneGlows;
    UPROPERTY()
    TObjectPtr<AActor> Plane;
    UPROPERTY()
    TObjectPtr<UJetAudio> Jet;
};
