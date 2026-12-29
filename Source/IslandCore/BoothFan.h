#pragma once
#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace BoothFan
{
    // Hand is the origin. Paper is printed on the front, kraft on the back.
    // The camera sees a real prop, including when it goes behind a person.
    inline USceneComponent* Make(AActor* Owner)
    {
        UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
        UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
        auto* Print = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Fugue/Fan/M_FanPrint.M_FanPrint"));
        auto* Wood = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Mat/MI_Cork.MI_Cork"));
        if (!Plane || !Cube || !Print || !Wood)
            return nullptr;
        auto* Grip = NewObject<USceneComponent>(Owner);
        Grip->SetMobility(EComponentMobility::Movable);
        Grip->SetupAttachment(Owner->GetRootComponent());
        Grip->RegisterComponent();
        const auto Part = [Grip, Owner](UStaticMesh* Mesh, UMaterialInterface* Surface, const FVector& Centre,
                                        const FRotator& Angle, const FVector& Scale) {
            auto* Piece = NewObject<UStaticMeshComponent>(Owner);
            Piece->SetMobility(EComponentMobility::Movable);
            Piece->SetupAttachment(Grip);
            Piece->SetStaticMesh(Mesh);
            Piece->SetMaterial(0, Surface);
            Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Piece->SetGenerateOverlapEvents(false);
            Piece->SetCastShadow(false);
            Piece->SetRelativeTransform(FTransform(Angle, Centre, Scale));
            Piece->RegisterComponent();
        };
        // A small cardboard print at shoulder level, lit by the booth.
        // The stick extends 5 cm below the palm and 4.5 cm under the card.
        auto* Ink = UMaterialInstanceDynamic::Create(Print, Grip);
        Ink->SetScalarParameterValue(TEXT("Bounce"), .04f);
        Part(Cube, Wood, FVector(0, 0, 3), FRotator::ZeroRotator, FVector(.009, .017, .16));
        // Engine plane faces +Z. Send its local X toward -Y and its Y down.
        Part(Plane, Ink, FVector(.5, 0, 17.),
             FRotationMatrix::MakeFromZX(FVector::ForwardVector, -FVector::RightVector).Rotator(),
             FVector(.21 * 1099. / 1431., .21, 1.));
        return Grip;
    }
}
