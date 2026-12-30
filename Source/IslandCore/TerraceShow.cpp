#include "TerraceShow.h"
#include "BoothOptics.h"
#include "Camera/PlayerCameraManager.h"
#include "IslandCore.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "HillsideNight.h"
namespace
{
    FLinearColor Shade(const float (&C)[3])
    {
        return FLinearColor(C[0], C[1], C[2]);
    }
    UTexture2D* PaintNight(float Size)
    {
        if (!GPixelFormats[PF_BC6H].Supported)
            return nullptr;
        UTexture2D* T = UTexture2D::CreateTransient(HillsideNight::Wide, HillsideNight::High, PF_BC6H);
        if (!T)
            return nullptr;
        T->SRGB = false;
        T->Filter = TF_Bilinear;
        T->AddressX = TA_Wrap;
        T->AddressY = TA_Clamp;
        T->NeverStream = true;
        FByteBulkData& Bulk = T->GetPlatformData()->Mips[0].BulkData;
        HillsideNight::Paint(static_cast<uint8*>(Bulk.Lock(LOCK_READ_WRITE)), Size);
        Bulk.Unlock();
        T->UpdateResource();
        return T;
    }
    void Nightfall(UWorld* World)
    {
        const double Began = FPlatformTime::Seconds();
        FVector2D Window(0., 0.);
        if (const UGameViewportClient* View = World->GetGameViewport())
            View->GetViewportSize(Window);
        const float Size = Window.X > 1. ? FMath::Clamp(HillsideNight::Steady * 88.f / (.6f * float(Window.X)),
                                                        HillsideNight::Point, .07f)
                                         : HillsideNight::Point;
        UTexture2D* Night = nullptr;
        int32 Domes = 0, Hills = 0;
        for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
        {
            UStaticMeshComponent* Mesh = It->GetStaticMeshComponent();
            if (!Mesh)
                continue;
            const int32 Sky = Mesh->GetMaterialIndex(TEXT("WyrdSky"));
            const int32 Far = Mesh->GetMaterialIndex(TEXT("HillsideHills"));
            if (UMaterialInstanceDynamic* Dome =
                    Sky != INDEX_NONE ? Mesh->CreateDynamicMaterialInstance(Sky) : nullptr)
            {
                if (!Night)
                    Night = PaintNight(Size);
                if (Night)
                    Dome->SetTextureParameterValue(TEXT("Sky"), Night);
                Dome->SetVectorParameterValue(TEXT("Tint"),
                                              Night ? FLinearColor::White : FLinearColor(.36f, .38f, .44f));
                Dome->SetScalarParameterValue(TEXT("Brightness"), 1.f);
                Dome->SetScalarParameterValue(TEXT("Turn"), 0.f);
                ++Domes;
            }
            if (UMaterialInstanceDynamic* Slope =
                    Far != INDEX_NONE ? Mesh->CreateDynamicMaterialInstance(Far) : nullptr)
            {
                Slope->SetVectorParameterValue(TEXT("Color"), Shade(HillsideNight::Hills));
                Slope->SetVectorParameterValue(TEXT("Glow"), FLinearColor::Black);
                ++Hills;
            }
        }
        UE_LOG(LogBooth, Display,
               TEXT("Hillside night: domes=%d hills=%d painted=%d stars=%d size=%.3f window=%.0f ms=%.0f"), Domes,
               Hills, Night ? 1 : 0, HillsideNight::Stars, Size, Window.X,
               1000. * (FPlatformTime::Seconds() - Began));
    }
}

void ATerraceShow::Hang()
{
    if (!bPoolCourt)
    {
        // Mount before the common show allocates moving yokes, lights and flare instances.
        // The hardware and the GLB checks use this same list of local tilt axes.
        Fixtures.Reset();
        const auto Place = [&](EBoothFixture Kind, FVector At, FVector Target, int32 Group, bool Real, bool Head) {
            FBoothFixture& F = Fixtures.AddDefaulted_GetRef();
            F.Kind = Kind;
            F.At = At;
            F.Aim = Target;
            F.Group = Group;
            F.bRealLight = Real;
            F.bHead = Head;
        };
#include "BoothHillsideRig.inl"
    }
    ABoothShow::Hang();
    if (!bPoolCourt)
        Nightfall(GetWorld());
    if (Beams)
        if (auto* Soft = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Fugue/M_FugueBeam.M_FugueBeam")))
            Beams->SetMaterial(0, Soft);
    if (Flares)
        if (auto* Glass = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Wyrd/Mat/M_WyrdFlare.M_WyrdFlare")))
            Flares->SetMaterial(0, Glass);

    CrowdDials = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Crowd/MPC_Crowd.MPC_Crowd"));
    if (CrowdDials)
    {
        const auto Set = [&](FName Property, float Value) {
            UKismetMaterialLibrary::SetScalarParameterValue(this, CrowdDials, Property, Value);
        };
        Set(TEXT("Edge"), bPoolCourt ? .047f : .033f);
        Set(TEXT("Guests"), .68f);
        Set(TEXT("Warm"), .10f);
        Set(TEXT("Flash"), .035f);
        Set(TEXT("Lamps"), .66f);
    }
    for (int32 I = 0; I < Fixtures.Num(); ++I)
    {
        if (LightOf[I] < 0)
            continue;
        USpotLightComponent* L = Lights[LightOf[I]];
        const auto Kind = Fixtures[I].Kind;
        const bool Key = Kind == EBoothFixture::Key;
        const bool Wash = Kind == EBoothFixture::Wash;
        L->SetCastShadows(false);
        L->SetAttenuationRadius(Key ? 790.f : bPoolCourt ? 4250.f : 2450.f);
        L->SetVolumetricScatteringIntensity(Key ? 0.f : Wash ? .52f : .26f);
        L->SetOuterConeAngle(Key ? (bPoolCourt ? 16.f : 25.f) : Wash ? 48.f : 7.f);
        L->SetInnerConeAngle(Key ? (bPoolCourt ? 11.f : 18.f) : Wash ? 21.f : 3.f);
    }
}

void ATerraceShow::MoveLamps(float Dt)
{
    if (!Beams || !Flares)
        return;
    const bool Pool = bPoolCourt, Calm = Now.bCalm, Dark = Now.bBlack;
    const bool Live = Now.M.bPlaying;
    const float Beat = Live ? Now.M.Beat : Clock * .78f;
    const float Accent = Dark || Calm ? 0.f : FMath::Clamp(Now.Punch, 0.f, 1.f);
    const float Energy = Dark ? 0.f : Live ? FMath::Clamp(Now.Room, .05f, 1.f) : .34f;
    // Continuous movement survives a skip and a tempo change. The crest of
    // the fan comes up as the build progresses, then folds onto the crowd.
    Sweep = FMath::Fmod(Sweep + Dt * Now.Bps * (Calm ? .19f : Now.bDrop ? .63f : .30f), 2.f * PI);
    const FLinearColor Gold(1.f, .40f, .105f), Lagoon(.034f, .65f, 1.f);
    const FLinearColor Coral(1.f, .035f, .13f), Lilac(.43f, .09f, 1.f);
    const float Drift = .5f + .5f * FMath::Sin(Beat * PI / 32.f);
    const FLinearColor A = Pool ? FMath::Lerp(Coral, Gold, Drift) : FMath::Lerp(Gold, Coral, .5f * Drift);
    const FLinearColor B = Pool ? FMath::Lerp(Lagoon, Lilac, Drift) : FMath::Lerp(Lilac, Lagoon, Drift);
    const FLinearColor Air = FMath::Lerp(A, B, Pool ? .72f : .48f);
    Desk.Main = Now.Main = Air;
    Desk.Tone = Now.Tone = FMath::Lerp(B, A, .4f + .25f * FMath::Cos(Sweep));
    RoomColor = Air * (Energy * .56f) + FLinearColor(1, .89f, .76f) * (.19f * White);
    if (Fill)
    {
        const FLinearColor Day = Pool ? FLinearColor(.59f, .67f, 1.f) : Shade(HillsideNight::Ambient);
        Fill->SetLightColor(FMath::Lerp(Day, Air, .18f * Energy));
        Fill->SetIntensity(FillBase * FillPower * (.85f + .34f * Energy + .26f * White) *
                           (Pool ? 1.f : HillsideNight::AmbientPower));
        Fill->SetVolumetricScatteringIntensity(.10f);
    }
    if (Board)
        UKismetMaterialLibrary::SetVectorParameterValue(this, Board, TEXT("Calm"),
                                                        FLinearColor(Calm ? 1.f : 0.f, 0, 0, 0));
    auto* Manager = UGameplayStatics::GetPlayerCameraManager(this, 0);
    const FVector Eye = Manager ? Manager->GetCameraLocation() : FVector(-52, 0, 168);
    Rays.Reset();
    for (int32 I = 0; I < Fixtures.Num(); ++I)
    {
        const FBoothFixture& F = Fixtures[I];
        const bool Key = F.Kind == EBoothFixture::Key, Beam = F.Kind == EBoothFixture::Beam;
        // Negative and positive groups are the two wings of the truss.
        const float Wing = F.Group < 0 ? -1.f : 1.f;
        const float U = FMath::Abs(F.Group) * .01f;
        const bool Tables = !Pool && F.Kind == EBoothFixture::Wash && F.At.X > 1200. && F.Aim.X > F.At.X;
        FLinearColor Color = Key      ? FLinearColor(1, .77f, .58f)
                             : Tables ? FLinearColor(1, .47f, .23f)
                                      : ((I % 3 == 0) ? A : B);
        Color = FMath::Lerp(Color, FLinearColor(1, .95f, .88f), Key ? 0.f : .56f * White);
        FVector Dir = (F.Aim - F.At).GetSafeNormal();
        float LevelNow = Energy;
        const bool Across = !Pool && F.At.X > 1000.;
        if (Beam)
        {
            const float Phase = Sweep + U * (Pool ? 2.8f : 1.8f);
            // The two silver bridges face back across the floor. The low front truss
            // sweeps out from the booth, leaving the centre gap clear on the approach.
            const float Fan = Pool     ? Wing * (47.f * U + 24.f * FMath::Sin(Phase))
                              : Across ? 180.f + Wing * (4.f + U * 24.f + 15.f * FMath::Sin(Phase))
                                       : Wing * (U * 17.f - 12.f + 19.f * FMath::Sin(Phase));
            const float Down = (Pool     ? 19.f
                                : Across ? 28.f
                                         : 22.f) +
                               11.f * FMath::Cos(Phase) - (Pool ? 23.f : 8.f) * Now.Tension;
            const FQuat Target = FRotator(-Down, Fan, 0).Quaternion();
            Aim[I] = FQuat::Slerp(Aim[I], Target, FMath::Min(1.f, Dt * (Calm ? 2.f : 6.f)));
            Dir = Aim[I].GetForwardVector();
            const float Chase = .64f + .36f * FMath::Cos(Sweep * 2.f - U * 5.f);
            LevelNow = Energy * Chase + .16f * Accent + .32f * White;
        }
        else if (Key)
            LevelNow = Dark ? .26f : .85f;
        else
            LevelNow = .12f + .79f * Energy + .20f * White;
        if (Dark && !Key)
            LevelNow = 0;
        Level[I] = FMath::Lerp(Level[I], LevelNow, Dark ? 1.f : FMath::Min(1.f, Dt * (Calm ? 5.f : 21.f)));
        if (Beam)
        {
            float Lens = Level[I], Power = Lens;
            FLinearColor Glass = Color, Tint = Color;
            if (!Dark)
                SongLamp(I, Lens, Glass, Power, Tint);
            if (!Dark && !Calm && PadLights.Peak > 0)
            {
                RollLamp(I, Lens, Glass, .64f);
                RollLamp(I, Power, Tint, .16f);
            }
            const float Floor = Pool ? -180.f : -85.f;
            const float Reach = Pool ? 5000.f : Across ? 1100.f / FMath::Max(.5f, float(-Dir.X)) : 1410.f;
            const float Length = Dir.Z < -.02 ? FMath::Min(Reach, float((F.At.Z - Floor) / -Dir.Z)) : Reach;
            const float Radius = 7.f + Length * (Pool ? .0105f : .014f);
            const float P = BeamPower * Power * (Pool ? .47f : .31f);
            Beams->UpdateInstanceTransform(
                BeamOf[I],
                FTransform(Aim[I], F.At + Dir * 16, P > .003f ? FVector(Length, Radius, Radius) : FVector(.001f)),
                true, false, true);
            const float Data[5] = {Tint.R * P, Tint.G * P, Tint.B * P, I * .951f, 0};
            Beams->SetCustomData(BeamOf[I], MakeArrayView(Data, 5), false);
            if (P > .045f)
                Rays.Add({F.At, Dir, Length, Radius, Tint * P});
            const FVector To = (Eye - F.At).GetSafeNormal();
            const float Glint = FMath::Pow(FMath::Max(0.f, float(Dir | To)), 24.f);
            const float Size = 48.f + 84.f * Glint;
            const FVector Centre = F.bHead ? F.At + Dir * 26 + To * 2 : F.At + Dir * 19 + To * 9;
            Flares->UpdateInstanceTransform(I, FTransform(To.ToOrientationQuat(), Centre, FVector(1, Size, Size)),
                                            true, false, true);
            const float Halo = BoothOptics::Hillside.Emit(Lens * (3.f + 5.f * Glint), Dark, Calm);
            const float Data2[4] = {Glass.R * Halo, Glass.G * Halo, Glass.B * Halo, 0};
            Flares->SetCustomData(I, MakeArrayView(Data2, 4), false);
            if (Heads && Yokes && F.bHead)
            {
                Yokes->UpdateInstanceTransform(
                    I, FTransform(FRotator(0, Dir.Rotation().Yaw, 0), F.At + FVector(0, 0, 28)), true, false, true);
                Heads->UpdateInstanceTransform(I, FTransform(Aim[I], F.At), true, false, true);
            }
        }
        if (LightOf[I] >= 0)
        {
            USpotLightComponent* L = Lights[LightOf[I]];
            L->SetWorldRotation(Aim[I]);
            L->SetLightColor(Color);
            const float Cd = Key      ? (Pool ? 49.f : 20.f)
                             : Beam   ? (Pool ? 1380.f : 665.f)
                             : Tables ? 638.f
                                      : (Pool ? 410.f : 148.f);
            L->SetIntensity(Cd * LightPower * Level[I]);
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
