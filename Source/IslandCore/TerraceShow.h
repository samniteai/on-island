#pragma once
#include "BoothFx.h"
#include "TerraceShow.generated.h"

// A tiered garden and a much larger pool court. Each show has its own
// physical rig, pan envelope, colour families, decay and daylight.
UCLASS()
class ATerraceShow : public ABoothShow
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, Category = "Terrace")
    bool bPoolCourt = false;

protected:
    virtual void Hang() override;
    virtual void MoveLamps(float Dt) override;

private:
    UPROPERTY()
    TObjectPtr<UMaterialParameterCollection> CrowdDials;
    float Sweep = 0.f;
};
