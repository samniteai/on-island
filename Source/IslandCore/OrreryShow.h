// The fifth club's light show: three lamps over the floor, each two big planted rings on motors, two round trusses
// with moving heads over the DJ, ten light tubes in the hedge, one colour at a time. What they do is decided in
// OrreryCues.h, this hangs it all in the room and moves it.

#pragma once
#include "BoothFx.h"
#include "OrreryCues.h"
#include "OrreryShow.generated.h"

/** One ring or one round truss on its motors. Everything that says "On: this number" goes with it: rings up and
 * down, trusses tilt round their middle. */
USTRUCT(BlueprintType)
struct FOrreryPiece
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    FVector At = FVector::ZeroVector; // its middle, where it hangs in a groove. A ring: on its glowing lower face
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    int32 Bank =
        0; // 0 to 5: R large, R small, L large, L small, M large, M small. 6, 7: the outer and the inner truss
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Down = 200; // cm it may go below that, so that its ivy stays over the heads. A truss: degrees
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Up = 200; // cm it may go above, under the lamps
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    TArray<float> Poses; // 4, cm from home, a truss degrees: groove, end of the break, beat 0 of the drop, highest
                         // point about beat 24 (rings.poses in map.json)
};

/** One plant, or anything else that is there many times. The mesh hangs from its own zero point. */
USTRUCT(BlueprintType)
struct FOrreryHung
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    TObjectPtr<UStaticMesh> Mesh;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    FTransform Place; // in the room, with its ring at home
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    int32 On = -1; // which ring carries it, -1 none
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Long =
        0; // cm from the zero point to the lowest tip. 0: it doesn't swing (a bed of leaves on top of a ring)
};

/** Something strung between two points: a wire up to the roof, a garland between two rings. The mesh stands on its
 * zero point, along its own Z. */
USTRUCT(BlueprintType)
struct FOrreryStrand
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    TObjectPtr<UStaticMesh> Mesh;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    FVector A = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    FVector B = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    int32 OnA = -1; // which ring each end is tied to, -1 the building
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    int32 OnB = -1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float Long = 100; // length of the mesh, cm
};

/** Fixtures. Beam: 0 the heads on the round trusses, 1 the cage on the round truss over ring lamp M, 2 the lamps on
   the small trusses over R and L. Strobe: 0 strobe panels, white hits and else the flood's colour, 1 the small
   lamps that sit on a ring, 2 the round lamps on the terrace fronts. Wash: 0 the floods on the crowd, 1 white from
   the front on the plants, 2 the light of a ring on the people under it (needs FixtureOn). Key: 0 on the DJ, 1 the
   coloured lamps on the guests round the booth. Down: 0 soft columns in the room's colour, 1 the two warm lamps on
   the garlands, always on, also in the dark. Actors tagged Rig.<n> go with piece n. On them every slot that starts
   with OrreryRing glows as that ring does, and slots that start with OrreryLeaf get its light on the leaves. Actors
   tagged Show.Tube.<0 to 9> (the tubes in the hedge), Show.Tube, Show.Bar (the bars on the round trusses),
   Show.Sign, Show.House: slots that start with OrreryLit. Point lights tagged House go out in the black. */
UCLASS()
class AOrreryShow : public ABoothShow
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rig")
    TArray<FOrreryPiece> Pieces;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rig")
    TArray<int32> FixtureOn; // one for each fixture: which ring carries it, -1 none. May be shorter than Fixtures
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rig")
    TArray<FOrreryHung> Hung;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rig")
    TArray<FOrreryStrand> Strands;
    // ---- the numbers of the ride. What they mean and what they are without the level script: FOrreryRig in
    // OrreryCues.h. 0 or empty: leave as it is there
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rig")
    int32 RigOrder = 2; // who goes first: 0 together, 1 from the middle, 2 from the booth, 3 left to right, 4 mixed
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rig")
    TArray<float> RigClimb; // 8: beats before the drop each of them sets off
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rig")
    float RigFast = 0; // cm a second at most
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rig")
    float RigSoft = 0; // cm a second squared at most
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rig")
    float RigWave = -1; // times the slow up and down of a groove, 0 none. Below 0: as it is there
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rig")
    float Sway = 1.2f; // degrees the ivy swings in still air, about twice that while its ring moves
    // ---- how strong. All first guesses until someone stands in the booth
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float FloorZ = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float StageX = 215; // up to here beams end on the DJ's floor, at height 0
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float RoofZ = 1014; // beams that point up end at the ceiling
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float GlareSize = .5f; // the glare round the strobe panels and terrace lamps: how large
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float GlareLight = 2.6f; // and how bright (the moving heads have 6)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float CrowdLight = 1; // how much of the show lands on people
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float RingPower = 1; // times the Power of the rings' own material
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float LeafLight = .5f; // how much of a ring's glow lands on the plants it carries
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float HitSky = .8f; // the soft light on everything during the white hit
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float JetEvery = 60; // legacy layout field, ignored since ASmokeCannon follows every drop
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float HitCrowd = .5f; // how much of a white hit lands on people, terraces and walls. The beams and the red have
                          // nothing to do with it
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float ShelfDark = .33f; // what the bar shelves keep in the dark before a drop
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    int32 MostLamps = 10; // real lamps in all, the point lights tagged House counted
    // ---- the crowd's dials, for this world only (/Game/Crowd/MPC_Crowd)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    float CrowdEdge = .02f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    float CrowdFlash = .05f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    float CrowdGuests = .20f; // in the pictures the guests round the DJ stand in bright red while the floor is dark
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    float CrowdWarm = .04f;
    /** How much white light the plants get on the start screen and in the flight, 0 to 1. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Show")
    float GreenIn = .5f;

protected:
    virtual void Hang() override;
    virtual void MoveLamps(float Dt) override;

private:
    enum ELit
    {
        LitRing,
        LitLeaf,
        LitTube,
        LitBar,
        LitSign,
        LitHouse
    };

    struct FLit
    {
        int32 Kind = LitTube, On = -1;
        float Full = 1, Level = -1;
        FLinearColor Own = FLinearColor::White;
    }; // a glowing material. On: its ring, or which tube

    struct FSet
    {
        TArray<int32> Who;
        TArray<FTransform> Places;
    }; // the copies of one mesh

    struct FRider
    {
        int32 On = 0;
        FTransform Home;
    };

    float FlyTilt = 0.f;

    float Off(int32 On) const
    {
        if (!Cue.Rig.Pieces.IsValidIndex(On))
            return 0.f;
        const float Value = Cue.Rig.Pieces[On].Off;
        return Tilts(On) ? FMath::Max(Value, FlyTilt) : Value;
    }

    bool Tilts(int32 On) const
    {
        return Cue.Rig.Pieces.IsValidIndex(On) && Cue.Rig.Pieces[On].Bank >= FOrreryRig::Rings;
    }

    FQuat Lean(int32 On) const { return Tilts(On) ? FRotator(Off(On), 0, 0).Quaternion() : FQuat::Identity; }

    FVector Moved(const FVector& P, int32 On) const
    {
        return Tilts(On) ? Pieces[On].At + Lean(On).RotateVector(P - Pieces[On].At) : P + FVector(0, 0, Off(On));
    }

    int32 RingOf(int32 Fixture) const { return FixtureOn.IsValidIndex(Fixture) ? FixtureOn[Fixture] : -1; }

    void HangWire();
    void MoveWire(float Dt, const class ABoothIntro* In);
    UPROPERTY()
    TArray<TObjectPtr<class UStaticMeshComponent>> WireParts;
    UPROPERTY()
    TObjectPtr<UMaterialInstanceDynamic> WireDye;
    UPROPERTY()
    TObjectPtr<class USoundWave> WireCry;
    UPROPERTY()
    TObjectPtr<class UAudioComponent> CryPlaying;
    FVector WirePin = FVector::ZeroVector;
    UPROPERTY()
    TObjectPtr<UMaterialInstanceDynamic> CanDye;
    UPROPERTY()
    TObjectPtr<UMaterialInstanceDynamic> NoseDye;
    bool bWireFlying = true;
    float WireLight = -1.f;
    bool bCried = false;
    void HangRig();
    void HangPlants();
    void FindActors();
    void MovePlants();
    FOrreryCues Cue;
    FLinearColor Air = FLinearColor(1, .042f, .013f), Beam = FLinearColor(.72f, .90f, 1);
    TArray<float> TurnOf;
    TArray<int32> NumOf;
    TArray<FSet> Beds, Ropes;
    TArray<FLit> LitOf;
    TArray<FRider> RiderOf;
    TArray<float> HouseFull, ShelfFull, ShelfPower;
    UPROPERTY()
    TArray<TObjectPtr<UInstancedStaticMeshComponent>> BedMesh; // one for each kind of plant
    UPROPERTY()
    TArray<TObjectPtr<UInstancedStaticMeshComponent>> RopeMesh; // one for each kind of wire or garland
    UPROPERTY()
    TArray<TObjectPtr<UMaterialInstanceDynamic>> Lits;
    UPROPERTY()
    TArray<TObjectPtr<AActor>> Riders;
    UPROPERTY()
    TArray<TObjectPtr<class UPointLightComponent>> House;
    UPROPERTY()
    TArray<TObjectPtr<class UPointLightComponent>>
        ShelfLamps; // the warm light in front of the bar shelves (tag Shelf), and the shelves' own material
    UPROPERTY()
    TArray<TObjectPtr<UMaterialInstanceDynamic>> Shelves;
    UPROPERTY()
    TObjectPtr<UMaterialParameterCollection> People;
    UPROPERTY()
    TObjectPtr<UMaterialParameterCollection>
        Leaves; // /Game/Orrery/Mat/MPC_Orrery, what our own materials read: Green (white light on the plants, 0 to
                // 1), Plants, Air (rgb the colour, a how light the room is), Beam
    float Arrive = 0, Green = 0; // the light on the plants: while you come in, and altogether (0 to 1)
};
