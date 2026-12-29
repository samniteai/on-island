#pragma once
#include "BoothFx.h"
#include "LoftShow.generated.h"

/** ROOM SIX. The four banks of spots follow the notes. Eight low triangular
 *  diffusers carry colour, even when all the moving heads are still. */
UCLASS()
class ALoftShow : public ABoothShow
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float GlassPower = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float CrowdLight = .78f;

protected:
    virtual void Hang() override;
    virtual void MoveLamps(float Dt) override;

private:
    UPROPERTY()
    TObjectPtr<UMaterialParameterCollection> Rig;
    UPROPERTY()
    TArray<TObjectPtr<class UPointLightComponent>> House;
    TArray<float> HouseFull;
};
