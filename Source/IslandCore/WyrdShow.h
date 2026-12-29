#pragma once // The third club's light show: a planted half-dome with rows of heads on its arches, and a stretch
             // tent over the crowd that two projectors paint with moving pictures. What each lamp does is decided
             // in WyrdCues.h; this class hangs it all in the place.
#include "WyrdCues.h"
#include "BoothFx.h"
#include "WyrdShow.generated.h"

/** Groups. Beam: arch * 100 + number, the DJ's left to right: arch 1 (front) wide soft heads, 2 the main beams, 3
 * the small heads. Strobe: 0 and up the warm pairs along arch 2, 100 and up the flat panels on arch 1, 200 and up
 * the low bars beside the white wall. Wash: 0 crowd, 1 white wall, 2 plants. Down: the two projectors, pointing up
 * at the tent. */
UCLASS()
class AWyrdShow : public ABoothShow
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float FloorZ = -67;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float CrowdLight = 1; // how much of the show lands on people
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float CrowdEdge = .02f; // the rim of light on heads and hands
    // the guests round the booth: dark shapes with a rim, about 40 % of the front rows' light in a groove
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float GuestRim = .6f; // the room's colour on them (the crowd's dial Guests, IslandCore 2.4)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float GuestWarm = .05f; // the glow of the decks and the shots table on them (dial Warm, IslandCore .35)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float GuestFlash = .02f; // the white hits on them (dial Flash, IslandCore .10)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float FlashFrom = 120; // X where the light of the arch's flash lamps starts: past the DJ, so it lands on the
                           // floor and not on the guests. The lamps you see stay on the arch
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    FVector KeyAt =
        FVector(-230, 0, 560); // where the light on the gear comes from. Over the table it would glare in the mixer
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float KeyCone = 13.5f; // narrow: only the players and the mixer, nothing on the heads of the first row
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float WallWash = 24; // the coloured lamp on the white wall behind them
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float PlantGlow = .15f; // the warm light the plants always keep
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float SkyLevel =
        .22f; // the last daylight. It stays when every lamp is out: this place is never as black as a room
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float FilmPower = 1; // the moving pictures on the tent
protected:
    virtual void Hang() override;
    virtual void MoveLamps(float Dt) override;

private:
    void Paint(float Dt); // the tent, the bars on the ribs, the sculptures and the poles: they are materials, this
                          // sends them their numbers (MPC_Wyrd)
    UPROPERTY()
    TArray<TObjectPtr<class UPointLightComponent>> House;
    TArray<float> HouseFull; // the lamps at the booth (actors tagged House): out in the black before a drop. The
                             // terrace's own lamps stay on
    UPROPERTY()
    TArray<TObjectPtr<class UMaterialInstanceDynamic>> Cloth;
    UPROPERTY()
    TArray<TObjectPtr<class UTexture>> Films;
    UPROPERTY()
    TObjectPtr<UMaterialParameterCollection> Dials;
    UPROPERTY()
    TObjectPtr<UMaterialParameterCollection> People;
    float OnThem = .8f; // how strongly the lamps light the crowd
    FWyrdCues Cue;
    int32 InRow[4] = {}, InSet[4] = {}, FilmA = 0, FilmB = 0;
    float Blend = 1, FilmClock = 0; // InRow: heads on each arch, InSet: the lamps that don't move
};
