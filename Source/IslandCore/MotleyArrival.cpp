// The Garden flight. The cuts share one clock with the original flyover,
// so skipping to the landing still catches the plane and the song's drop.
#include "BoothCrowd.h"
#include "BoothFx.h"
#include "BoothGuardTrack.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SpotLightComponent.h"

int32 ABoothCrowd::GardenFlight(float T, float Beat, FVector& Lens, FVector& Aim, float& Fov)
{
    constexpr float Print = 4.05f, Again = 5.62f, Brim = 6.27f, Wide = 7.04f, Return = 9.55f;
    GardenHit = GardenWash = 0.f;
    if (FlyGuard == INDEX_NONE && T < Return)
    {
        // Look up actual instances. With older content, leave the original
        // flight alone rather than cutting to an empty place in the booth.
        FlyPrint =
            People.IndexOfByPredicate([this](const FPerson& P) { return Looks[P.Look].Face == TEXT("GuestC"); });
        FlyBrim = People.IndexOfByPredicate([](const FPerson& P) { return P.bGuestD; });
        if (FlyPrint == INDEX_NONE || FlyBrim == INDEX_NONE)
            return 0;
        for (int32 I : Guards)
            if (FVector::DistSquared(People[I].Home, FVector(667, 400, -80)) < 95. * 95.)
            {
                FlyGuard = I;
                break;
            }
        if (FlyGuard != INDEX_NONE)
        {
            // The shirt lettering lives in the colour and mask textures.
            // Ask for their fine mips four seconds before the hard cut.
            People[FlyPrint].Mesh->PrestreamTextures(16.f, false);
            People[FlyBrim].Mesh->PrestreamTextures(16.f, false);
            for (int32 I = 0; I < People.Num(); ++I)
            {
                const FVector Delta = People[I].Home - People[FlyPrint].Home;
                if (I != FlyPrint && FMath::Abs(Delta.Z) < 5. && Delta.Y > 0. && Delta.Y < 100. &&
                    FMath::Abs(Delta.X) < 52.)
                    FlyNeighbours.Add(I);
            }
        }
    }
    if (FlyGuard == INDEX_NONE)
        return T >= Return ? 4 : 0;
    FPerson& G = People[FlyGuard];
    const auto Ease = [T](float Start, float End) {
        return FMath::SmoothStep(Start, End, T);
    };
    const FVector Close = G.Home + FVector(108, -192, 268);
    const FVector Eyes = G.Home + FVector(0, 0, 194);
    // Head finds the arriving lens first. Body catches up, hand rises.
    // Drive the crossfade from film time, even if the music is paused.
    const float Notice = Ease(1.55f, 2.43f) * (1.f - Ease(7.16f, 8.18f));
    const float Body = Ease(1.95f, 3.19f) * (1.f - Ease(7.02f, 8.22f));
    const float TurnTo = FMath::FindDeltaAngleDegrees(G.Yaw, float((Close - Eyes).Rotation().Yaw));
    const float TurnBy = (TurnTo + 13.f) * Body;
    const float Raise =
        FMath::Clamp((T - 2.47f) / .83f, 0.f, 1.f) * (1.f - FMath::Clamp((T - 6.48f) / .86f, 0.f, 1.f));
    G.D[6] = float(G.Rest);
    G.D[7] = Raise > 0.f ? 23.f : float(G.Rest);
    G.D[8] = Raise > 0.f ? Beat - Raise * 1.5f : -10000.f;
    G.D[12] = FMath::DegreesToRadians(FMath::Clamp(TurnTo * Notice - TurnBy, -52.f, 52.f));
    const FTransform Turned(FRotator(0, G.Yaw + TurnBy - 90.f, 0), G.Home, FVector(1.32, 1.32, G.Scale));
    G.Mesh->UpdateInstanceTransform(G.At, Turned, true, false, false);
    G.Mesh->SetCustomData(G.At, MakeArrayView(G.D, Floats), true);
    const bool bInsert = T >= Print && T < Again;
    if (bInsert || bPrintInsert)
    {
        // Give the adjacent dancers room to swing their arms clear of the
        // frame. Only move the rendered instances, never their walk targets.
        for (int32 I : FlyNeighbours)
        {
            const FPerson& P = People[I];
            FVector Spot = P.Home + FVector(P.Off, 0.);
            if (bInsert)
                Spot.X += P.Home.X > People[FlyPrint].Home.X ? 40. : -40.;
            const FTransform X(FRotator(0, P.Yaw + P.Turn - 90.f, 0), Spot, FVector(P.Scale));
            Each(P, [&X](UInstancedStaticMeshComponent* C, int32 At) {
                C->UpdateInstanceTransform(At, X, true, true, true);
            });
        }
        bPrintInsert = bInsert;
        if (!bInsert && FlyLamp.IsValid())
            FlyLamp->DestroyComponent();
    }
    if (T >= Return)
    {
        PhoneBeam(FVector::ZeroVector, FVector::ZeroVector, 0.f);
        FlyGuard = INDEX_NONE;
        return 4;
    }
    int32 Shot = 0;
    if (T < Print)
    {
        // Peel off the original drone line and keep drifting across the
        // guard through the flash. The end tangent is still 96 cm/s.
        const float Left = 1.f - T / Print;
        const FVector Sweep = Close + FVector(360, -90, 108) * Left + FVector(215, -96, 26) * (Left * Left);
        Lens = FMath::Lerp(Lens, Sweep, Ease(.08f, 2.48f));
        Aim = FMath::Lerp(Aim, Eyes + FVector(-11, -9, -7), Ease(.16f, 2.96f));
        Fov = FMath::Lerp(Fov, 62.f, Ease(1.46f, 4.35f));
    }
    else if (T < Again)
    {
        // Truck past the lettering, then lift and open the frame so the
        // guest's hair, shoulders and print all stay in the shot together.
        Shot = 1;
        const FPerson& Guest = People[FlyPrint];
        const FVector Base = Guest.Home + FVector(Guest.Off, 0.);
        const float Slide = (T - Print) / (Again - Print), Rise = Ease(4.57f, 5.35f);
        Lens = FVector(-79, 12, 134) + FVector(35, -21, 9) * Slide + FVector(0, 23, 22) * Rise;
        Aim = Base + FVector(3, 9, 131.f + 19.f * Rise + 3.f * Slide);
        Fov = 49.f - 4.f * Slide + 17.f * Rise;
        // Soft light from the booth. Confine it to this close-up.
        if (!FlyLamp.IsValid())
        {
            USpotLightComponent* Lamp = NewObject<USpotLightComponent>(this);
            Lamp->SetupAttachment(GetRootComponent());
            Lamp->SetMobility(EComponentMobility::Movable);
            Lamp->SetCastShadows(false);
            Lamp->SetIntensityUnits(ELightUnits::Candelas);
            Lamp->SetIntensity(.48f);
            Lamp->SetAttenuationRadius(132.f);
            Lamp->SetInnerConeAngle(20.f);
            Lamp->SetOuterConeAngle(34.f);
            Lamp->SetSourceRadius(9.f);
            Lamp->SetLightColor(FLinearColor(1.f, .77f, .61f));
            Lamp->SetVolumetricScatteringIntensity(0.f);
            Lamp->RegisterComponent();
            FlyLamp = Lamp;
        }
        const FVector Source = Base + FVector(26, 75, 179);
        FlyLamp->SetWorldLocationAndRotation(Source, (Base + FVector(1, 11, 147) - Source).Rotation());
    }
    else if (T < Brim)
    {
        Shot = 2;
        const float Slide = (T - Again) / (Brim - Again);
        Lens = G.Home + FVector(127, -192, 281) + FVector(-69, 4, -20) * Slide;
        Aim = Eyes + FVector(-14, -8, -7);
        Fov = 61.f + 7.f * Slide;
    }
    else if (T < Wide)
    {
        Shot = 3;
        const FPerson& Guest = People[FlyBrim];
        const float Slide = (T - Brim) / (Wide - Brim);
        Lens = FVector(-76, 3, 151) + FVector(36, -19, 17) * Slide;
        Aim = Guest.Home + FVector(Guest.Off, 154. + 4. * Slide) + FVector(1, -8, 0);
        Fov = 60.f + 4.f * Slide;
    }
    else
    {
        Shot = 4;
        // Start in motion, guard on the edge of frame. Shed a curved
        // offset from the moving drone, with zero residual velocity at
        // the handoff. Its original turn follows the plane from there.
        const float Slide = (T - Wide) / (Return - Wide), Left = 1.f - Slide;
        const FVector Drone = Lens;
        const FVector Offset = G.Home + FVector(136, -238, 306) - FVector(280, 40, 216);
        Lens += (Offset * (1.f + 2.f * Slide) + FVector(-275, -158, 101) * Slide) * (Left * Left);
        const FVector Corner = (G.Home + FVector(-89, -48, 203) - Lens).GetSafeNormal();
        const FVector Stage = (FVector(-460, 32, 188) - Lens).GetSafeNormal();
        const FVector Aisle = FMath::Lerp(Corner, Stage, Ease(Wide - .31f, 7.94f));
        Aim = Lens + FMath::Lerp(Aisle, (Aim - Drone).GetSafeNormal(), Ease(8.08f, Return)) * 800.;
        Fov = FMath::Lerp(76.f, Fov, Ease(Wide - .2f, 8.32f));
    }
    // Feed the exact beam tip to the camera wash, including calm mode.
    const ABoothShow* Show = ABoothShow::Get(this);
    const bool bCalm = !ABoothShow::Flashing() || (Show && Show->bReduceFlashing);
    const auto WashAt = [&](float Cut) {
        return Ease(Cut - .245f, Cut - .045f) * (1.f - Ease(Cut + .055f, Cut + .355f));
    };
    // Hold through the cut on both sides, even after the emitter has left the frame.
    GardenWash = FMath::Max(WashAt(Print), WashAt(Again)) * (bCalm ? .045f : 1.f);
    const bool bFirst = T > 3.23f && T < Print;
    if (bFirst || Shot == 2)
    {
        const float Slide = bFirst ? Ease(3.3f, 3.97f) : 1.f - Ease(Again, 6.15f);
        const float Pulse = bFirst ? Ease(3.23f, 3.58f) : 1.f - Ease(6.08f, Brim);
        const FVector From = Turned.TransformPosition(BoothGuardPalm(Beat + G.D[9]));
        const FVector Along = (Aim - Lens).GetSafeNormal();
        const FVector Right = FVector::CrossProduct(FVector::UpVector, Along).GetSafeNormal();
        const FVector To = Lens + Along * 36. + Right * (Slide * 31.f - 14.f) + FVector(0, 0, 4.f - 8.f * Slide);
        GardenGlint = To;
        GardenHit = Pulse * (bCalm ? .08f : 1.f);
        const TGuardValue<int32> ThisPost(Guard, FlyGuard);
        PhoneBeam(From, To, Pulse * (bCalm ? .19f : 1.f));
    }
    else if (PhoneLine)
        PhoneBeam(FVector::ZeroVector, FVector::ZeroVector, 0.f);
    return Shot;
}
