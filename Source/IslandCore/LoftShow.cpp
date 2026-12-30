#include "LoftShow.h"
#include "BoothOptics.h"
#include "LoftFans.h"
#include "BoothLag.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/PointLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "IslandCore.h"

void ALoftShow::Hang()
{
    ABoothShow::Hang();
    bSmoke = false; // this room has no smoke jets
    int32 Jets = 0;
    for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
    {
        UStaticMeshComponent* C = It->GetStaticMeshComponent();
        if (C && C->GetStaticMesh() && C->GetStaticMesh()->GetFName() == TEXT("CO2Jet"))
        {
            C->SetHiddenInGame(true);
            ++Jets;
        }
    }
    UE_LOG(LogBooth, Display, TEXT("Loft without smoke: %d jets taken down"), Jets);
    Rig = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Loft/Light/MPC_Loft.MPC_Loft"));
    if (Beams)
        if (UMaterialInterface* Soft =
                LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Fugue/M_FugueBeam.M_FugueBeam")))
            if (UMaterialInstanceDynamic* HazeMat = Beams->CreateDynamicMaterialInstance(0, Soft))
            {
                HazeMat->SetScalarParameterValue(TEXT("Fall"), 1.9f);
                HazeMat->SetScalarParameterValue(TEXT("White"), .42f);
            }
    if (Flares)
        if (UMaterialInterface* Glow =
                LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Wyrd/Mat/M_WyrdFlare.M_WyrdFlare")))
            Flares->SetMaterial(0, Glow);
    if (UMaterialParameterCollection* People =
            LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Crowd/MPC_Crowd.MPC_Crowd")))
    {
        const auto Set = [this, People](const TCHAR* Name, float Value) {
            UKismetMaterialLibrary::SetScalarParameterValue(this, People, Name, Value);
        };
        Set(TEXT("Edge"), .033f);
        Set(TEXT("Flash"), .045f);
        Set(TEXT("Guests"), 1.03f);
        Set(TEXT("Warm"), .42f);
        Set(TEXT("Lamps"), .68f);
    }
    for (TActorIterator<APointLight> It(GetWorld()); It; ++It)
        if (It->ActorHasTag(TEXT("House")))
            if (UPointLightComponent* L = Cast<UPointLightComponent>(It->GetLightComponent()))
            {
                House.Add(L);
                HouseFull.Add(L->Intensity);
            }
    for (int32 I = 0; I < Fixtures.Num(); ++I)
        if (LightOf[I] >= 0)
        {
            const bool bKey = Fixtures[I].Kind == EBoothFixture::Key,
                       bWash = Fixtures[I].Kind == EBoothFixture::Wash;
            USpotLightComponent* L = Lights[LightOf[I]];
            L->SetCastShadows(false);
            L->SetAttenuationRadius(bKey ? 480 : bWash ? 1420 : 1120);
            L->SetVolumetricScatteringIntensity(bKey ? 0.f : bWash ? .55f : .18f);
            L->SetOuterConeAngle(bKey ? 13 : bWash ? 53 : 10);
            L->SetInnerConeAngle(bKey ? 9 : bWash ? 16 : 4);
        }
}

namespace LoftLight
{
    // The backlit frames cycle through the full spectrum, but hold a single colour
    // through each break. Pinspots stay close to white against the coloured air.
    struct FPaint
    {
        FLinearColor Air, Face;
    };

    static FPaint Pair(int32 K)
    {
        static const FPaint Bank[] = {{FLinearColor(.043f, .088f, .84f), FLinearColor(.55f, .82f, 1.f)},
                                      {FLinearColor(.95f, .26f, .047f), FLinearColor(1.f, .82f, .61f)},
                                      {FLinearColor(.33f, .055f, .91f), FLinearColor(.61f, .87f, 1.f)},
                                      {FLinearColor(.015f, .36f, .82f), FLinearColor(.83f, .96f, 1.f)},
                                      {FLinearColor(.93f, .054f, .32f), FLinearColor(.38f, .84f, 1.f)},
                                      {FLinearColor(.055f, .15f, .92f), FLinearColor(1.f, .63f, .31f)}};
        return Bank[FMath::Abs(K) % 6];
    }

    // First two rows go along the floor, last two go across its ends. White shafts
    // drop almost straight down in a groove. Take them across the centre in pairs
    // as a build rises, then split or interlace at the first bass note.
    static FVector Target(const FBoothFixture& F, const FSongMoment& M, FBoothLights::EStage Stage, int32 Scene,
                          float T, float Rise)
    {
        const int32 Bank = F.Group / 100, Id = F.Group % 100;
        constexpr float Axis = -170.f;
        const float Sign = F.At.Y < Axis ? -1.f : 1.f;
        const float Wave = FMath::Sin(T * PI / 8 + Id * .64f + Bank * .9f);
        const float X = F.At.X, Side = F.At.Y - Axis;
        const FVector Fall(X + 90 * Wave, Axis + Side * (.8f + .17f * Wave), -62);
        const FVector Centre(730.f + 211 * Wave, Axis - Side * .63f, 76 + 38 * Wave);
        if (Bank >= 2)
        {
            const float Along = Bank == 2 ? 1.f : -1.f;
            return FVector(X + Along * (611 + 108 * Wave),
                           Axis + Side * (.29f + .36f * Wave) * (Stage == FBoothLights::Drop ? -1.f : 1.f),
                           Stage == FBoothLights::Build ? 22 + 94 * Rise : 48 + 72 * Wave);
        }
        if (Stage == FBoothLights::Idle)
            return Bank == 0 ? Fall : FVector(X + 40, Axis - Side * .4f + 96 * Wave, 24);
        if (Stage == FBoothLights::Break)
            return Fall;
        if (Stage == FBoothLights::Build || Stage == FBoothLights::Black)
            return FMath::Lerp(Fall, Centre, Rise);
        if (Stage == FBoothLights::Groove)
            return ((M.Look + Bank) & 1) ? Fall : FVector(X + 160 * Wave, Axis - Side * .27f, 21);
        const int32 Turn = (Scene + M.DropNumber + FMath::FloorToInt(M.BeatsSinceDrop / 8)) & 3;
        switch (Turn)
        {
        case 0:
            return Centre;
        case 1:
            return FVector(X + (Id - 2.5f) * 151, Axis - Side * .71f, 85 + 50 * Wave);
        case 2:
            return FVector(X - 314, Axis + Sign * (46 + 351 * Wave), -40 + 163 * FMath::Abs(Wave));
        default:
            return Bank ? FVector(X + 25, Axis - Side, 95 + 52 * Wave) : Fall;
        }
    }

    // End the visible ray at the first room plane, including the raised booth.
    static float Reach(const FVector& Start, const FVector& D)
    {
        const auto Wall = [](double P, double V, double Lo, double Hi) {
            return FMath::Abs(V) < .0001 ? 3000. : ((V > 0 ? Hi : Lo) - P) / V;
        };
        double End = FMath::Min3(Wall(Start.X, D.X, -590, 1540), Wall(Start.Y, D.Y, -845, 490),
                                 Wall(Start.Z, D.Z, -62, 342));
        // A shallow recess extends the left wall behind the last strip of windows.
        if (D.Y < -.001)
        {
            const double Meet = (-845 - Start.Y) / D.Y;
            if (Start.X + Meet * D.X > 991.)
            {
                End = FMath::Min3(Wall(Start.X, D.X, 991, 1540), Wall(Start.Y, D.Y, -953, 490),
                                  Wall(Start.Z, D.Z, -62, 342));
            }
        }
        if (D.Z < -.001 && Start.X - Start.Z * D.X / D.Z < 110)
            End = FMath::Min(End, -Start.Z / D.Z);
        return float(FMath::Max(1., End));
    }
}

void ALoftShow::MoveLamps(float Dt)
{
    if (!Beams || !Flares)
        return;
    Rays.Reset();
    const FSongMoment& M = Now.M;
    const bool bIdle = Now.Stage == FBoothLights::Idle, bBreak = Now.Stage == FBoothLights::Break;
    const bool bBuild = Now.Stage == FBoothLights::Build, bDrop = Now.bDrop, bBlack = Now.bBlack, bCalm = Now.bCalm;
    const float T = bIdle ? Clock * .85f : M.Beat;
    const float Rise = bBlack   ? 1.f
                       : bBuild ? FMath::Max(M.Tension, 1.f - FMath::Clamp(Now.ToDrop / 32, 0.f, 1.f))
                                : 0.f;
    const float Accent = bIdle || bBlack || bBreak || bBuild ? 0.f : FMath::Clamp(Desk.Ceil.G, 0.f, 1.f);
    const float Wave = .5f + .5f * FMath::Sin(T * PI / (bDrop && !bCalm ? 4 : 8));
    const int32 Look = bIdle ? 0 : M.Look + Now.Pair + (bDrop ? Now.Scene + M.DropNumber : 0);
    const LoftLight::FPaint Paint = LoftLight::Pair(Look);
    const FLinearColor Air = Paint.Air, Face = Paint.Face;
    const float Spill = bBlack ? 0.f : bIdle ? .23f : FMath::Min(.82f, .85f * Now.Room);
    const float Hit = bBlack ? 0.f : Now.White * (bCalm ? .49f : .87f);
    White = Hit;
    Desk.White = Hit;
    Desk.Room = Spill;
    Desk.Tone = Air;
    FBoothLag::Seen[0] = Spill;
    FBoothLag::Seen[1] = Hit;
    RoomColor = Air * (Spill * CrowdLight) + Face * (.29f * Hit);
    if (Fill)
    {
        Fill->SetLightColor(FMath::Lerp(Air, Face, Hit));
        Fill->SetIntensity(FillBase * FillPower * (.075f + 1.62f * Spill + .8f * Hit));
        Fill->SetVolumetricScatteringIntensity(.6f * Hit);
    }
    for (int32 I = 0; I < House.Num(); ++I)
        if (House[I])
            House[I]->SetIntensity(HouseFull[I] * (bBlack ? .04f : 1.f));

    const float Strike =
        bCalm || bBlack ? 0.f : FMath::Max(Hit, Now.bHard ? Now.Flash * (.24f + .38f * Rise) : 0.f);
    const float Rate = bCalm ? .03125f : bDrop ? .125f : bBuild ? .09375f : .0625f;
    const float Phase = T * Rate + Accent * (bCalm ? .009f : .03f);
    if (Rig)
    {
        const auto Send = [this](const TCHAR* Name, const FLinearColor& V) {
            UKismetMaterialLibrary::SetVectorParameterValue(this, Rig, Name, V);
        };
        const float Power = bBlack   ? 0.f
                            : bIdle  ? .83f + .16f * Wave
                            : bBreak ? .22f + .11f * Wave
                            : bBuild ? .37f - Rise * .28f + .40f * Now.Flash
                                     : (bDrop ? .83f : .52f) + (.18f + .22f * Now.Heat) * Accent;
        const float Colour = bIdle    ? 1.f
                             : bBreak ? .10f
                             : bBuild ? .64f * (1 - Rise)
                             : bDrop  ? 1.f
                                      : ((Look & 3) == 1 ? .39f : .99f);
        Send(TEXT("Motion"), FLinearColor(Phase, GlassPower * Power, Colour, (Look & 1) ? 1.f : 0.f));
        Send(TEXT("Air"), FLinearColor(Air.R, Air.G, Air.B, Spill));
        Send(TEXT("Face"), FLinearColor(Face.R, Face.G, Face.B, Hit));
        Send(TEXT("Score"), FLinearColor(bBreak ? .82f : Rise, Accent * GlassPower, bBuild ? 1.f - Rise : Wave,
                                         (Look & 2) ? 1.f : 0.f));
        const float Bank = (FMath::FloorToInt(T / FMath::Max(.25f, Now.FlashEvery)) & 1) * .5f;
        Send(TEXT("Switch"), FLinearColor(Spill * .39f, Strike * 3.7f, Bank, 0));
    }
    if (Board)
        UKismetMaterialLibrary::SetVectorParameterValue(this, Board, TEXT("Calm"),
                                                        FLinearColor(bCalm ? 1.f : 0.f, 0, 0, 0));
    const APlayerCameraManager* Eye = UGameplayStatics::GetPlayerCameraManager(this, 0);
    const FVector Cam = Eye ? Eye->GetCameraLocation() : FVector(-62, 0, 168);
    for (int32 I = 0; I < Fixtures.Num(); ++I)
    {
        const FBoothFixture& F = Fixtures[I];
        const bool bSpot = F.Kind == EBoothFixture::Beam, bFlash = F.Kind == EBoothFixture::Strobe,
                   bFan = F.Kind == EBoothFixture::Laser;
        const bool bWash = F.Kind == EBoothFixture::Wash, bKey = F.Kind == EBoothFixture::Key;
        const FLampNow Cue = Desk.Lamp(I);
        FVector Target = F.Aim;
        float Bright = 0, Zoom = 1.f;
        FLinearColor C = Face;
        FLoftFan Fan;
        if (bSpot)
        {
            const int32 Bank = F.Group / 100, N = F.Group % 100;
            Target = LoftLight::Target(F, M, Now.Stage, Now.Scene, T, Rise);
            const float Swell = .5f + .5f * FMath::Cos(T * PI / 4 + N * 1.7f);
            Bright = bIdle ? (Bank == 0 || (N & 1) ? .14f + .41f * Swell : .025f) : Cue.Level;
            if (!bIdle && !bBreak && !bBuild && !bBlack && !Now.bHard && Bank == 1 && M.Play.Pluck.On())
                Bright = FMath::Max(Bright, .87f * FBoothPulse::Turn(M.Play.Pluck, bCalm, N % 3, 3));
            if (Bank == 0 && !Now.bHard && !bBuild && !bBreak)
                Bright = FMath::Max(Bright, (.10f + .17f * Swell) * (bDrop ? 1.f : .66f));
            C = FMath::Lerp(Face, Air, Bank == 1 ? .77f : Bank == 2 ? .34f : .03f);
            Zoom = Bank == 1 ? 1.44f : bBuild ? .75f : 1.f;
        }
        else if (bFlash)
        {
            Bright = Strike;
            C = FLinearColor(1.f, .91f, .76f);
        }
        else if (bFan)
        {
            Fan = FLoftFan::Read(F.At.Y > -170., Now.Stage, T, Look, Phase, Rise, bCalm);
            Bright = Fan.Level;
            Target.Y += Fan.Shift;
            Target.Z = Fan.Height;
            C = Fan.Tint(0.f);
        }
        else if (bKey)
        {
            Bright = Desk.KeyLight;
            C = FLinearColor(1.f, .78f, .55f);
        }
        else if (bWash)
        {
            Bright = Spill + Hit * .34f;
            C = FMath::Lerp(Air, Face, Hit);
        }
        // The pinspots live next to the lens plane. Maintain a downward
        // angle around the two near rows so beams always pass under the rim.
        if (bSpot)
        {
            const double Slope = F.Group < 100 ? .43 : F.Group < 200 ? .14 : .32;
            Target.Z = FMath::Min(Target.Z, F.At.Z - Slope * FVector::Dist2D(Target, F.At));
        }
        const FVector D0 = (Target - F.At).GetSafeNormal();
        const float Speed = bCalm ? 3.f : bDrop ? 9.f : bBuild ? 6.f : 3.7f;
        Aim[I] = FQuat::Slerp(Aim[I], D0.ToOrientationQuat(), FMath::Min(1.f, Dt * Speed));
        const FVector Dir = Aim[I].GetForwardVector();
        const bool bSnap = !bCalm && (Now.bHard || bFlash);
        // Clear strobes immediately on F. Calm fans stay low and smooth,
        // independent of the hard cuts in the overhead strobes.
        if (bBlack || (bCalm && bFlash) || (bIdle && bFan))
            Level[I] = 0.f;
        else if (bFan)
        {
            if (bCalm)
                Level[I] = FMath::Min(Level[I], .32f);
            Level[I] = FMath::Lerp(Level[I], Bright, FMath::Min(1.f, Dt * (bCalm ? 3.f : bDrop ? 13.f : 6.f)));
        }
        else
            Level[I] = bSnap || (!bCalm && Bright > Level[I])
                           ? Bright
                           : FMath::Lerp(Level[I], Bright, FMath::Min(1.f, Dt * (bCalm ? 5.f : 14.f)));
        float Lens = Level[I], Shaft = Level[I];
        FLinearColor Glass = C, Ray = C;
        if (bSpot && !bBlack)
            SongLamp(I, Lens, Glass, Shaft, Ray);
        if (bSpot && !bBlack)
        {
            RollLamp(SpotOf[I], Lens, Glass, .78f);
            RollLamp(SpotOf[I], Shaft, Ray, .17f);
        }
        if (Heads && Yokes && F.bHead)
        {
            Yokes->UpdateInstanceTransform(
                I, FTransform(FRotator(0, Dir.Rotation().Yaw, 0), F.At + FVector(0, 0, 28)), true, false, true);
            Heads->UpdateInstanceTransform(I, FTransform(Aim[I], F.At), true, false, true);
        }
        if (bSpot || bFan)
        {
            const FVector Start = F.At + Dir * (bSpot ? 25.f : 0.f);
            for (int32 K = 0; K < (bFan ? 14 : 1); ++K)
            {
                const float U = (K - 6.5f) / 6.5f;
                const FVector D =
                    bFan ? Aim[I].RotateVector(FRotator(Fan.Pitch(U), (K - 6.5f) * Fan.Spread, 0).Vector()) : Dir;
                if (bFan)
                    Ray = Fan.Tint(U);
                const float Run = LoftLight::Reach(Start, D), Width = bFan ? .74f : (5.6f + Run * .009f) * Zoom;
                const float P = Shaft * BeamPower * (bFan ? .78f : Zoom > 1 ? .27f : .54f);
                const int32 Slot = BeamOf[I] + K;
                Beams->UpdateInstanceTransform(Slot,
                                               FTransform(D.ToOrientationQuat(), Start,
                                                          P > .003f ? FVector(Run, Width, Width) : FVector(.001f)),
                                               true, false, true);
                const float Data[5] = {Ray.R * P, Ray.G * P, Ray.B * P, I * .631f + K, bFan ? 1.f : 0.f};
                Beams->SetCustomData(Slot, MakeArrayView(Data, 5), false);
                if (bSpot && P > .05f)
                    Rays.Add({Start, D, Run, Width, Ray * P});
            }
        }
        const auto Flare = [this, &Cam](int32 N, const FVector& At, float W, float H, const FLinearColor& Tint,
                                        float Power) {
            const FVector ToEye = (Cam - At).GetSafeNormal();
            Flares->UpdateInstanceTransform(N,
                                            FTransform(ToEye.ToOrientationQuat(), At + ToEye * 2,
                                                       Power > .003f ? FVector(1, W, H) : FVector(.001f)),
                                            true, false, true);
            const float Data[4] = {Tint.R * Power, Tint.G * Power, Tint.B * Power, 0.f};
            Flares->SetCustomData(N, MakeArrayView(Data, 4), false);
        };
        if (!bWash)
        {
            const float EyeLine =
                FMath::Pow(FMath::Max(0.f, float(Dir | (Cam - F.At).GetSafeNormal())), bSpot ? 24.f : 1.f);
            const float Size = (bSpot ? 46.f : 28.f) + 74 * FMath::Sqrt(Lens) * (.14f + EyeLine);
            const float LensOutput = Lens * (bKey ? .13f : bFan ? .8f + EyeLine * .8f : 2.8f + EyeLine * 3.f);
            Flare(I, F.At + Dir * (F.bHead ? 26.f : 1.f), Size, Size, Glass,
                  bSpot ? BoothOptics::Loft.Emit(LensOutput, bBlack, bCalm) : LensOutput);
        }
        if (bSpot)
        {
            const float Distance = Dir.Z < -.02 ? float((106 - F.At.Z) / Dir.Z) : 0.f;
            const FVector Pool = F.At + Dir * Distance;
            const bool bFloor = Distance > 0 && Pool.X > 170 && Pool.X < 1480 && Pool.Y > -782 && Pool.Y < 345;
            Flare(Fixtures.Num() + SpotOf[I], Pool, 73 * Zoom, 44 * Zoom, C,
                  bFloor ? Level[I] * .45f * CrowdLight : 0.f);
        }
        if (LightOf[I] >= 0)
        {
            USpotLightComponent* L = Lights[LightOf[I]];
            L->SetWorldRotation(Aim[I]);
            L->SetLightColor(C);
            L->SetIntensity(Level[I] * LightPower * (bKey ? 62.f : bWash ? (F.Group ? 103.f : 48.f) : 207.f));
        }
    }
    Beams->MarkRenderStateDirty();
    Flares->MarkRenderStateDirty();
    if (Heads && Yokes)
    {
        Heads->MarkRenderStateDirty();
        Yokes->MarkRenderStateDirty();
    }
}
