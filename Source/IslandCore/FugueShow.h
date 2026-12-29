// The second club's light show: rows of trusses along the skylight with four moving heads each, light frames hung
// left and right, curtains of light down both sides. Reads the same song moment as the first club's. What each lamp
// does is decided in FugueCues.h; this class hangs it in the room.
#pragma once
#include "BoothFx.h"
#include "FugueCues.h"
#include "FugueShow.generated.h"
/** Groups. Beam: truss * 10 + head (0 to 3, the DJ's left to right), truss 0 nearest the DJ; 100 and up are the
 * lamps on the side walls (100 + number left, 150 + number right). Strobe: frame * 10 + strip, even frames on the
 * left. Down: 0 and up along the left wall, 50 and up along the right. */
UCLASS()
class AFugueShow : public ABoothShow
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float FloorZ = -70;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float CrowdLight = 1; // how much of the show lands on people
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float CrowdEdge = .02f; // the rim of light on heads and hands (IslandCore: .15)
    // the guests round the booth. In the real room you hardly see them: 10 % of the floor's light in the first row,
    // 1 to 3 % at the back
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    FVector KeyAt =
        FVector(22, 0, 262); // where the light on the gear really comes from: right over the players, not over the
                             // DJ like the lamp you see, or it lands on the heads of the first row
    // a drop's white hit comes from the floor: behind the DJ it only catches the front row
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float HitFrom = -40; // X where the light of the two flash lamps over the booth starts. They hang at -167, right
                         // over the guests; from here the guests stand outside their cone and the floor inside it
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float GuestHit = 1; // times this much of GuestRim during a hit
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float HitSky = 2.2f; // the soft light on everything during a hit, also on the stone wall and the ceiling
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float GuestRim = .15f; // the room's colour on them (the crowd's dial Guests, IslandCore 2.4)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float GuestWarm = .04f; // the glow of the decks and the shots table on them (dial Warm, IslandCore .35)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float GuestFollow =
        .65f; // how far the soft lamps beside the booth (actors tagged Follow) go down with the room
protected:
    virtual void Hang() override;
    virtual void MoveLamps(float Dt) override;

private:
    void HangSky();
    void MoveSky(float Dt);
    TWeakObjectPtr<class ABoothIntro> Flight;
    UPROPERTY(Transient)
    TObjectPtr<class UMaterialInstanceDynamic> SkyGlass;
    UPROPERTY(Transient)
    TArray<TObjectPtr<USpotLightComponent>> SunWells;
    bool bSkyFinished = false;
    UPROPERTY()
    TArray<TObjectPtr<class UPointLightComponent>> House;
    TArray<float> HouseFull;
    TArray<bool>
        HouseSide; // the lamps on the booth and beside it (actors tagged House): out in the black before a drop
    int32 Trusses = 1;
    FFugueCues Cue;
    UPROPERTY()
    TObjectPtr<class UMaterialParameterCollection> People; // the crowd's dials
};
