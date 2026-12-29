#include "LoftRail.h"
#include "IslandCore.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Actor.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

namespace LoftRail
{
    static UStaticMeshComponent* Piece(AActor* Owner, UStaticMesh* Geo, UMaterialInterface* Finish,
                                       const FTransform& X)
    {
        UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(Owner);
        Part->SetMobility(EComponentMobility::Movable);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetGenerateOverlapEvents(false);
        Part->SetCanEverAffectNavigation(false);
        Part->SetStaticMesh(Geo);
        if (Finish)
            Part->SetMaterial(0, Finish);
        Part->SetupAttachment(Owner->GetRootComponent());
        Part->SetWorldTransform(X);
        Part->SetCastShadow(false);
        Part->bAffectDynamicIndirectLighting = false;
        Part->bAffectDistanceFieldLighting = false;
        Part->RegisterComponent();
        return Part;
    }

    // LoftAmplifiers bakes SIX into one red section. Match its original
    // J path and octagonal cross section, using the very same emissive
    // material as LOFT. The extra 0.5 mm keeps the red tube just inside.
    static void Initial(AActor* Owner)
    {
        UMaterialInterface* Warm =
            LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Mat/MI_LoftSconce.MI_LoftSconce"));
        if (!Warm)
            return;
        constexpr int32 Sides = 8;
        constexpr double Unit = 3.3, Radius = 1.73;
        constexpr int32 Stroke[][2] = {{1, 10}, {6, 10}, {6, 2}, {4, 0}, {2, 0}, {0, 2}, {0, 3}};
        constexpr int32 Rings = UE_ARRAY_COUNT(Stroke);
        const FVector Origin(-557., 173.25, 196.);
        FVector Path[Rings];
        for (int32 I = 0; I < Rings; ++I)
            Path[I] = FVector(0., -Stroke[I][0] * Unit, Stroke[I][1] * Unit);

        UStaticMesh* Mesh = NewObject<UStaticMesh>(Owner, NAME_None, RF_Transient);
        FMeshDescription Desc;
        FStaticMeshAttributes Attr(Desc);
        Attr.Register();
        auto UV = Attr.GetVertexInstanceUVs();
        UV.SetNumChannels(1);
        const FPolygonGroupID Group = Desc.CreatePolygonGroup();
        const FName Slot = Warm->GetFName();
        Attr.GetPolygonGroupMaterialSlotNames()[Group] = Slot;
        Mesh->GetStaticMaterials().Emplace(Warm, Slot);
        FVertexInstanceID Ring[Rings][Sides];
        const auto Triangle = [&](FVertexInstanceID A, FVertexInstanceID B, FVertexInstanceID C) {
            const FVertexInstanceID Corners[] = {A, B, C};
            Desc.CreateTriangle(Group, MakeArrayView(Corners));
        };
        for (int32 I = 0; I < Rings; ++I)
        {
            const FVector Along = (Path[FMath::Min(I + 1, Rings - 1)] - Path[FMath::Max(0, I - 1)]).GetSafeNormal();
            const FVector U(-1., 0., 0.), V = Along ^ U;
            for (int32 J = 0; J < Sides; ++J)
            {
                const double A = UE_TWO_PI * J / Sides;
                const FVector N = U * FMath::Cos(A) + V * FMath::Sin(A);
                const FVertexID P = Desc.CreateVertex();
                Attr.GetVertexPositions()[P] = FVector3f(Path[I] + Radius * N);
                const FVertexInstanceID Id = Desc.CreateVertexInstance(P);
                Ring[I][J] = Id;
                Attr.GetVertexInstanceNormals()[Id] = FVector3f(N);
                Attr.GetVertexInstanceTangents()[Id] = FVector3f(Along);
                Attr.GetVertexInstanceBinormalSigns()[Id] = 1.f;
                UV.Set(Id, 0, FVector2f(float(J) / Sides, float(I) / (Rings - 1)));
            }
            if (I == 0)
                continue;
            for (int32 J = 0; J < Sides; ++J)
            {
                const int32 K = (J + 1) % Sides;
                // Clockwise in Unreal, using the original bend diagonals.
                Triangle(Ring[I - 1][J], Ring[I][K], Ring[I - 1][K]);
                Triangle(Ring[I - 1][J], Ring[I][J], Ring[I][K]);
            }
        }
        // Close the ends so the red section cannot peek through from the sides.
        for (int32 J = 1; J < Sides - 1; ++J)
        {
            Triangle(Ring[0][0], Ring[0][J], Ring[0][J + 1]);
            Triangle(Ring[Rings - 1][0], Ring[Rings - 1][J + 1], Ring[Rings - 1][J]);
        }
        UStaticMesh::FBuildMeshDescriptionsParams Params;
        Params.bBuildSimpleCollision = false;
        Params.bFastBuild = true;
        Params.bCommitMeshDescription = false;
        if (Mesh->BuildFromMeshDescriptions({&Desc}, Params))
            Piece(Owner, Mesh, Warm, FTransform(Origin));
        else
            UE_LOG(LogBooth, Warning, TEXT("Loft sign tube could not be built"));
    }

    void FRow::Open(AActor* Owner)
    {
        Initial(Owner);
        UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
        UMaterialInterface* Deck =
            LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Mat/MI_LoftCharcoal.MI_LoftCharcoal"));
        if (Cube && Deck)
        {
            // The original seven guests still need the three step surfaces.
            // Extend the audience side 8 cm to support the shifted heels.
            Piece(Owner, Cube, Deck, FTransform(FQuat::Identity, FVector(140.5, 0, -42), FVector(.57, 2.50, .40)));
            for (int32 Side : {-1, 1})
                Piece(Owner, Cube, Deck,
                      FTransform(FQuat::Identity, FVector(140.5, Side * 152, -48), FVector(.57, .54, .28)));
        }
    }
}
