#pragma once
#include "BoothCrowd.h"

// Re-seat the anonymous public crowd before cast assignment. The old map's rear
// rows land inside the new stone tiers. The booth, named cast and hostesses
// keep their authored routes, props and marks.
namespace BoothHillside
{
    struct FMark
    {
        int16 X, Y, Z, Yaw;
    };

    inline constexpr FMark Marks[] = {
#include "BoothHillsidePlaces.inl"
    };

    inline void Fill(TArray<FCrowdSpot>& Spots)
    {
        Spots.RemoveAll([](const FCrowdSpot& S) { return !S.bGuest && S.Booth <= 0.f && S.Who.IsNone(); });
        // The generated marks clear each other by at least 43 cm. Check only
        // the retained cast here so adding a named guest in the level is safe.
        const int32 Existing = Spots.Num();
        Spots.Reserve(Existing + UE_ARRAY_COUNT(Marks));
        for (const FMark& Mark : Marks)
        {
            const FVector At(Mark.X, Mark.Y, Mark.Z);
            bool bTaken = false;
            for (int32 I = 0; I < Existing; ++I)
            {
                const FVector& Other = Spots[I].At;
                if (FMath::Abs(At.X - Other.X) < 43. && FMath::Abs(At.Z - Other.Z) < 248. &&
                    FVector::DistSquared2D(At, Other) < 43. * 43.)
                {
                    bTaken = true;
                    break;
                }
            }
            if (bTaken)
                continue;
            FCrowdSpot& S = Spots.AddDefaulted_GetRef();
            S.At = At;
            S.Yaw = Mark.Yaw;
            S.Women = .54f;
            S.bStays = true;
            // Keep the original hillside mesh distances and response to the DJ.
            const float D = FVector::Dist2D(At, FVector(-52, 0, 0));
            S.Detail = D < 420.f ? 0 : D < 900.f ? 1 : 2;
            S.Eager = FMath::Clamp(1.12f - D / 2030.f, .12f, 1.f);
        }
    }
}
