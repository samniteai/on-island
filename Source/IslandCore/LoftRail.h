#pragma once
#include "CoreMinimal.h"

class UMaterialInterface;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;

namespace LoftRail
{
    struct FGrip
    {
        TWeakObjectPtr<UStaticMeshComponent> Part;
        int32 DancerIndex;
        bool bLeft;
        bool bPlanted = true;
        FVector Edge, Pivot;
        int32 Pad;
        FTransform Shadow[2];
        float Shade = 1.f;
    };

    struct FRow
    {
        UMaterialInterface* Dancer = nullptr;
        UMaterialInterface* Skin = nullptr;
        UMaterialInterface* Nail = nullptr;
        UMaterialInterface* Trim = nullptr;
        TArray<int32> Seats;
        TArray<FTransform> Bodies;
        TArray<float> Shades;
        TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> Poses;
        TArray<FGrip> Grips;
        TWeakObjectPtr<UInstancedStaticMeshComponent> Pads;
        float Drive = .65f;
        void Open(AActor* Owner);
        UMaterialInterface* Bind(AActor* Owner, int32 Seat, UMaterialInterface* Outfit, const FTransform& X,
                                 float Shade);
        void Make(AActor* Owner);
        void Move(float Beat, float Intensity, float Dt);
    };
}
