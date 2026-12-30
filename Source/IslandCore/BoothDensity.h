#pragma once
#include "BoothCrowd.h"
#include "Algo/BinarySearch.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"

// Append after the authored places so all existing guests retain their casting order.
// Coordinates use the same centimetres as the level builders. No per-frame placement work.
namespace BoothDensity
{
    struct FPlace
    {
        int16 X, Y, Z, Yaw;
    };

    // Moves one authored mark a few centimetres to make room.
    struct FNudge
    {
        int16 X, Y;
        int8 DX, DY;
    };
    using FLoftNudge = FNudge;
#include "BoothDensityData.inl"

#include "LoftFloor.inl"

    inline void PackLoftFloor(TArray<FCrowdSpot>& Spots)
    {
        // Match only anonymous floor marks. The six guard posts, two bar
        // conversations and guests on the raised DJ stage stay where they were.
        Spots.Reserve(Spots.Num() + UE_ARRAY_COUNT(LoftDancers));
        for (FCrowdSpot& Q : Spots)
        {
            if (Q.bGuest || !Q.Who.IsNone() || Q.At.Z != -62)
                continue;
            for (const FLoftNudge& N : LoftNudges)
            {
                if (Q.At.X != N.X || Q.At.Y != N.Y)
                    continue;
                Q.At.X += N.DX;
                Q.At.Y += N.DY;
                break;
            }
        }

        // Retain the room's three distance bands and music response. All
        // additions join the normal per-person reach and gesture checks.
        for (const FPlace& P : LoftDancers)
        {
            const FVector At(P.X, P.Y, P.Z);
            if (Spots.ContainsByPredicate([&](const FCrowdSpot& Q) {
                    return FMath::Abs(Q.At.Z - At.Z) < 80 && FVector::DistSquared2D(At, Q.At) < 45. * 45.;
                }))
                continue;
            const float D = FVector::Dist2D(At, FVector(-52, 0, 0));
            FCrowdSpot& Q = Spots.AddDefaulted_GetRef();
            Q.At = At;
            Q.Yaw = P.Yaw;
            Q.Detail = D < 420.f ? 0 : D < 890.f ? 1 : 2;
            Q.Women = .4f;
            Q.Eager = FMath::Clamp(1.17f - D / 1560.f, .05f, 1.f);
            Q.bStays = true;
        }
    }

    inline void FillLoft(TArray<FCrowdSpot>& Spots, ABoothCrowd* Crowd)
    {
        // The indoor stage is level with the DJ. Keep the front row behind the
        // cabinets (their back edge is X -65), with the centre free to walk out.
        if (Crowd)
        {
            Crowd->DeckFront = -116.f;
            Crowd->SideFrom = 224.f;
            Crowd->SideFront = -155.f;
            Crowd->MostMovers = 68;
        }
        const FVector Front(-124, -122, 0);
        const auto Clear = [&](const FVector& At, const FCrowdSpot* Self, double Radius) {
            for (const FCrowdSpot& Q : Spots)
            {
                if (&Q == Self || FMath::Abs(Q.At.Z) > 160)
                    continue;
                if (FVector::DistSquared2D(At, Q.At) < Radius * Radius)
                    return false;
            }
            return true;
        };
        int32 Mobile[2] = {};
        for (FCrowdSpot& Q : Spots)
        {
            if (!Q.bGuest || Q.bStays || FMath::Abs(Q.At.Z) > 1.)
                continue;
            ++Mobile[Q.At.Y > 0];
            if (Q.Who.IsNone() && FMath::Abs(Q.At.Y) < 60)
            {
                FVector To = Q.At;
                To.Y = Q.At.Y < 0 ? -60. : 60.;
                if (Clear(To, &Q, 42.))
                    Q.At = To;
            }
        }
        const auto Seat = [&](const FVector& At, bool bFixed, int32 Variation) {
            FCrowdSpot& Q = Spots.AddDefaulted_GetRef();
            Q.At = At;
            Q.bGuest = true;
            Q.bStays = bFixed;
            Q.Booth = 1.f;
            Q.Women = .53f;
            const float D = FVector::Dist2D(At, FVector(-52, 0, 0));
            Q.Detail = D < 335 ? 0 : 1;
            Q.Eager = .6f * FMath::Clamp(1.17f - D / 1560.f, .05f, 1.f);
            const FVector Target = Variation % 4 == 0 ? FVector(535, 0, 0) : FVector(-52, 0, 0);
            Q.Yaw = (Target - At).Rotation().Yaw + Variation % 45 - 22;
            if (!bFixed)
                ++Mobile[At.Y > 0];
        };
        if (Clear(Front, nullptr, 45.))
        {
            Seat(Front, false, 22);
            Spots.Last().Women = 0.f;
        }
        for (int32 Side : {-1, 1})
        {
            // Stagger the new groups between the original rows. Keep the
            // central lane, shots table, hostesses and all floor posts free.
            for (int32 Row = 0; Row < 4; ++Row)
                for (int32 Offset : {0, 4, -4, 8, -8})
                    for (int32 Y = 64; Y <= 339; Y += 3)
                    {
                        if (Mobile[Side > 0] >= 34)
                            break;
                        const int32 V = (Row * 59 + Y * 13 + Side * 7) % 149;
                        const FVector At(-133 - Row * 77 + Offset + V % 5 - 2, Side * Y, 0);
                        if (Row == 0 && Y > 175 && Y < 241)
                            continue;
                        if (Row == 0 && At.X < -138. && Y > 226)
                            continue;
                        if (Row == 3 && Y < 235)
                            continue;
                        if (FVector::DistSquared2D(At, Front) >= 62. * 62. && Clear(At, nullptr, 44.))
                            Seat(At, false, V);
                    }
            // Beyond the player bounds. Two more ranks along the rails and
            // guests against the back wall, with space for the cable ladders.
            for (int32 Row = 0; Row < 2; ++Row)
                for (int32 X = -531; X <= 61; X += 8)
                {
                    const int32 V = (Row * 37 + (X + 553) * 11 + Side * 3) % 151;
                    const FVector At(X, Side * (390 + Row * 38 + V % 8 - 4), 0);
                    if (Clear(At, nullptr, 45.))
                        Seat(At, true, V);
                }
            for (int32 Y = 200; Y <= 340; Y += 8)
            {
                const FVector At(-535, Side * Y, 0);
                if (Clear(At, nullptr, 46.))
                    Seat(At, true, Y);
            }
        }
    }
    constexpr int32 Behind = 3;
    template <int32 N> bool IsBehind(const int16 (&List)[N], int32 I)
    {
        return Algo::BinarySearch(MakeArrayView(List), int16(I)) != INDEX_NONE;
    }
    class FBehind
    {
        TArray<TWeakObjectPtr<UInstancedStaticMeshComponent>> Parts;
        bool bShown = true;

    public:
        template <class FParts> void Start(const FParts& Have)
        {
            Parts.Reset();
            bShown = true;
            for (const auto& Part : Have)
                Parts.Add(Part.Value);
        }
        void Watch(const APlayerCameraManager* Eye)
        {
            if (!Parts.Num() || !Eye || !Eye->PCOwner)
                return;
            const APawn* You = Eye->PCOwner->GetPawn();
            const FVector Cam = Eye->GetCameraLocation();
            const bool bShow = !You || Eye->PCOwner->GetViewTarget() != You || Cam.X < -490 || Cam.X > 112 ||
                               FMath::Abs(Cam.Y) > 346 || Cam.Z < 150 || Cam.Z > 205;
            if (bShow == bShown)
                return;
            bShown = bShow;
            for (const auto& Part : Parts)
                if (Part.IsValid())
                    Part->SetVisibility(bShow);
        }
    };
    inline FBehind OrreryBehind;
    inline void Lighten(UInstancedStaticMeshComponent* C, const UStaticMesh* Mesh)
    {
        if (Mesh->GetName().EndsWith(TEXT("_L2")) && UGameplayStatics::GetCurrentLevelName(C) == TEXT("Orrery"))
            C->bWorldPositionOffsetWritesVelocity = false;
    }
    inline void PackOrrery(TArray<FCrowdSpot>& Spots)
    {
        Spots.Reserve(Spots.Num() + UE_ARRAY_COUNT(OrreryDancers));
        for (FCrowdSpot& Q : Spots)
        {
            if (Q.bGuest || !Q.Who.IsNone() || Q.At.Z != -120)
                continue;
            for (int32 I = 0; I < UE_ARRAY_COUNT(OrreryNudges); ++I)
            {
                const FNudge& N = OrreryNudges[I];
                if (FMath::Abs(Q.At.X - N.X) > .8 || FMath::Abs(Q.At.Y - N.Y) > .8)
                    continue;
                Q.At.X += N.DX;
                Q.At.Y += N.DY;
                if (Q.Detail == 2 && IsBehind(OrreryNudgesBehind, I))
                    Q.Detail = Behind;
                break;
            }
        }
        for (int32 I = 0; I < UE_ARRAY_COUNT(OrreryDancers); ++I)
        {
            const FPlace& P = OrreryDancers[I];
            const FVector At(P.X, P.Y, P.Z);
            if (Spots.ContainsByPredicate([&](const FCrowdSpot& Q) {
                    return FMath::Abs(Q.At.Z - At.Z) < 100 && FVector::DistSquared2D(At, Q.At) < 42. * 42.;
                }))
                continue;
            const float D = FVector::Dist2D(At, FVector(-62, 0, 0));
            FCrowdSpot& Q = Spots.AddDefaulted_GetRef();
            Q.At = At;
            Q.Yaw = P.Yaw;
            Q.Detail = D < 340 ? 0 : D < 715 ? 1 : IsBehind(OrreryDancersBehind, I) ? Behind : 2;
            Q.Women = .42f;
            Q.Eager = FMath::Clamp(1.1f - D / 1350.f, .04f, 1.f);
            Q.bStays = true;
        }
    }

    inline void Fill(const FString& Venue, TArray<FCrowdSpot>& Spots, ABoothCrowd* Crowd = nullptr)
    {
        if (Venue == TEXT("Loft"))
        {
            FillLoft(Spots, Crowd);
            PackLoftFloor(Spots);
            return;
        }
        const bool bBooth = Venue == TEXT("Orrery");
        if (!bBooth && Venue != TEXT("Fugue"))
            return;
        const FPlace* Add = bBooth ? Orrery : Fugue;
        const int32 Count = bBooth ? UE_ARRAY_COUNT(Orrery) : UE_ARRAY_COUNT(Fugue);
        Spots.Reserve(Spots.Num() + Count);
        for (int32 I = 0; I < Count; ++I)
        {
            const FPlace& Q = Add[I];
            const FVector At(Q.X, Q.Y, Q.Z);
            // Avoid collisions if a new version of the level adds or relocates guests.
            if (Spots.ContainsByPredicate([&](const FCrowdSpot& S) {
                    return FMath::Abs(S.At.Z - At.Z) < 160 && FVector::DistSquared2D(S.At, At) < 42. * 42.;
                }))
                continue;
            FCrowdSpot& S = Spots.AddDefaulted_GetRef();
            S.At = At;
            S.Yaw = Q.Yaw;
            const float D = FVector::Dist2D(At, FVector(-62, 0, 0));
            S.Eager = FMath::Clamp(1.15f - D / 1300.f, 0.f, 1.f) * (bBooth ? .5f : 1.f);
            S.Women = .5f;
            S.bGuest = bBooth;
            S.Booth = bBooth ? 1.f : 0.f;
            S.bStays = !bBooth || Q.Z != 0 || FMath::Abs(int32(Q.Y)) > 338;
            // The side decks and the rear floor can use lighter versions of the same meshes.
            S.Detail = D < 340 ? 0 : D < 715 ? 1 : 2;
        }
        if (bBooth)
            PackOrrery(Spots);
    }
}
