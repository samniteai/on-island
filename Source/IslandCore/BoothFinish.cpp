#include "BoothPlayer.h"
#include "BoothFx.h"
#include "BoothOptics.h"
#include "IslandCore.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PlanarReflectionComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"

static TAutoConsoleVariable<int32> BoothDeckMirror(
    TEXT("Booth.DeckReflection"), 1,
    TEXT("Planar fixture reflections over the decks on bright cues. 0 off, 1 automatic."));

namespace BoothOptics
{
    static const FProfile* ForVenue(const FString& Venue)
    {
        if (Venue == TEXT("IslandCore"))
            return &IslandCore;
        if (Venue == TEXT("Fugue"))
            return &Fugue;
        if (Venue == TEXT("Wyrd"))
            return &Wyrd;
        if (Venue == TEXT("Motley"))
            return &Motley;
        if (Venue == TEXT("Orrery"))
            return &Orrery;
        if (Venue == TEXT("Loft"))
            return &Loft;
        if (Venue == TEXT("Hillside"))
            return &Hillside;
        return nullptr;
    }

    static void ApplyBloom(FPostProcessSettings& P, const FProfile& Lens)
    {
        // At quality 4 the five native bands run from 2 (tight) to 6
        // (widest). Move light from the broad veil to the glass. Leave the
        // threshold untouched so the renderer can share its downsample chain.
        P.bOverride_BloomIntensity = P.bOverride_BloomSizeScale = true;
        P.bOverride_Bloom2Tint = P.bOverride_Bloom3Tint = P.bOverride_Bloom4Tint = true;
        P.bOverride_Bloom5Tint = P.bOverride_Bloom6Tint = true;
        P.BloomIntensity = Lens.Bloom;
        P.BloomSizeScale = Lens.Width;
        P.Bloom2Tint = FLinearColor(.173f, .173f, .173f);
        P.Bloom3Tint = FLinearColor(.121f, .121f, .121f);
        // Keep the source hue. Only the small outer fringe picks up the
        // room's warm or cool cast. All three multipliers sum to three.
        const float W = Lens.Warmth;
        P.Bloom4Tint = FLinearColor(Lens.Shoulder, Lens.Shoulder, Lens.Shoulder);
        P.Bloom5Tint = FLinearColor((1 + W) * Lens.Fringe, Lens.Fringe, (1 - W) * Lens.Fringe);
        P.Bloom6Tint = FLinearColor(.009f, .009f, .009f);
    }

    static void ApplyGrade(FPostProcessSettings& P, const FGrade& Grade)
    {
        // Use Unreal's existing combined colour transform once per venue.
        // Shadow gamma reveals detail on the black mixer without a grey
        // pedestal. Above middle grey, ease saturated washes into white.
        P.bOverride_ColorCorrectionShadowsMax = P.bOverride_ColorGammaShadows = true;
        P.ColorCorrectionShadowsMax = FGrade::ShadowEnd;
        P.ColorGammaShadows = FVector4(1, 1, 1, Grade.ShadowGamma);
        P.bOverride_ColorSaturationMidtones = true;
        P.ColorSaturationMidtones = FVector4(1, 1, 1, Grade.MidSaturation);
        P.bOverride_ColorCorrectionHighlightsMin = P.bOverride_ColorCorrectionHighlightsMax = true;
        P.ColorCorrectionHighlightsMin = FGrade::HighlightStart;
        P.ColorCorrectionHighlightsMax = FGrade::HighlightEnd;
        P.bOverride_ColorSaturationHighlights = P.bOverride_ColorContrastHighlights = true;
        P.ColorSaturationHighlights = FVector4(1, 1, 1, Grade.HighlightSaturation);
        P.ColorContrastHighlights = FVector4(1, 1, 1, Grade.HighlightContrast);
    }
}

namespace
{
    // Original hardware is authored in the same centimetre coordinates as
    // each level. Keep one component per group and the existing collision
    // proxies, acoustic source positions, light channels and player paths.
    void FitVenueHardware(UWorld* World, const FString& Room)
    {
        if (!World)
            return;
        auto Mount = [World, &Room](const TCHAR* Part) {
            const FName Id(Part);
            const FString Path = FString::Printf(TEXT("/Game/%s/%s/StaticMeshes/%s.%s"), *Room, Part, Part, Part);
            UStaticMesh* Model = LoadObject<UStaticMesh>(nullptr, *Path);
            if (!Model)
            {
                UE_LOG(LogBooth, Warning, TEXT("Cannot mount %s in %s"), Part, *Room);
                return false;
            }
            for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
                if (It->ActorHasTag(Id))
                    return true;
            FActorSpawnParameters Options;
            Options.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            AStaticMeshActor* Stand =
                World->SpawnActor<AStaticMeshActor>(FVector::ZeroVector, FRotator::ZeroRotator, Options);
            if (!Stand)
                return false;
            UStaticMeshComponent* Mesh = Stand->GetStaticMeshComponent();
            Mesh->SetMobility(EComponentMobility::Movable);
            Mesh->SetCanEverAffectNavigation(false);
            Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Mesh->SetCastShadow(false);
            if (!Mesh->SetStaticMesh(Model))
            {
                Stand->Destroy();
                return false;
            }
            Stand->Tags.Add(Id);
            UE_LOG(LogBooth, Display, TEXT("Venue hardware %s mounted %s slots=%d"), *Room, Part,
                   Mesh->GetNumMaterials());
            return true;
        };
        bool bReplace = false;
        if (Room == TEXT("IslandCore"))
            Mount(TEXT("IslandCoreOutfills"));
        else if (Room == TEXT("Wyrd"))
            Mount(TEXT("WyrdArrayTrim"));
        else if (Room == TEXT("Orrery"))
        {
            Mount(TEXT("HallSideFills"));
            Mount(TEXT("HallDelayBays"));
        }
        else if (Room == TEXT("Fugue"))
        {
            Mount(TEXT("GalUpperFills"));
            Mount(TEXT("GalBarFills"));
        }
        else if (Room == TEXT("Motley"))
            bReplace = Mount(TEXT("GardenAudio"));
        else if (Room == TEXT("Loft"))
            bReplace = Mount(TEXT("TerraceStacks"));
        if (!bReplace)
            return;
        const bool bGarden = Room == TEXT("Motley");
        int32 Replaced = 0;
        for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
        {
            UStaticMeshComponent* Mesh = It->GetStaticMeshComponent();
            const UStaticMesh* Old = Mesh ? Mesh->GetStaticMesh() : nullptr;
            if (!Old)
                continue;
            const FName Name = Old->GetFName();
            if (bGarden ? (Name == TEXT("PaBox") || Name == TEXT("PaFrame"))
                        : (Name == TEXT("LoftRiggedPA") || Name == TEXT("BoothMonitor") ||
                           Name == TEXT("BoothMonitorBase")))
            {
                Mesh->SetHiddenInGame(true);
                ++Replaced;
            }
        }
        UE_LOG(LogBooth, Display, TEXT("Venue hardware %s replaced %d old cabinets"), *Room, Replaced);
    }
}

void ABoothPlayer::FinishVenue()
{
    if (GetNetMode() == NM_DedicatedServer)
        return;
    const FString Venue = UGameplayStatics::GetCurrentLevelName(this);
    FitVenueHardware(GetWorld(), Venue);
    const bool bGarden = Venue == TEXT("Motley");
    const BoothOptics::FProfile* Optics = BoothOptics::ForVenue(Venue);
    int32 Count = 0;
    for (TActorIterator<APostProcessVolume> It(GetWorld()); It; ++It)
    {
        if (!It->bEnabled || !It->bUnbound)
            continue;
        // Work in centimetres. Keep faces soft while grounding props and the rig.
        FPostProcessSettings& P = It->Settings;
        if (Optics)
        {
            BoothOptics::ApplyBloom(P, *Optics);
            BoothOptics::ApplyGrade(P, Optics->Grade);
            UE_LOG(LogBooth, Display,
                   TEXT("Venue optics %s bloom %.2f width %.2f lens %.2f shadow %.3f highlight %.3f"), *Venue,
                   P.BloomIntensity, P.BloomSizeScale, Optics->Core, Optics->Grade.ShadowGamma,
                   Optics->Grade.HighlightContrast);
        }
        P.bOverride_AmbientOcclusionIntensity = P.bOverride_AmbientOcclusionQuality = true;
        P.bOverride_AmbientOcclusionRadiusInWS = P.bOverride_AmbientOcclusionRadius = true;
        P.bOverride_AmbientOcclusionPower = P.bOverride_AmbientOcclusionBias = true;
        P.AmbientOcclusionIntensity = bGarden ? .78f : .64f;
        P.AmbientOcclusionQuality = 58.f;
        P.AmbientOcclusionRadiusInWS = true;
        P.AmbientOcclusionRadius = Optics ? Optics->Grade.ContactRadiusCm : 34.f;
        P.AmbientOcclusionPower = 1.24f;
        P.AmbientOcclusionBias = 2.1f;
        P.bOverride_ScreenSpaceReflectionMaxRoughness = P.bOverride_ScreenSpaceReflectionQuality = true;
        P.ScreenSpaceReflectionMaxRoughness = .51f;
        P.ScreenSpaceReflectionQuality = 54.f;
        ++Count;
    }
    int32 SunCount = 0;
    if (bGarden)
        for (TActorIterator<ADirectionalLight> It(GetWorld()); It; ++It)
        {
            // Keep the channel-restricted rim light and the authored roof mask intact.
            if (!It->ActorHasTag(TEXT("Evening")))
                continue;
            UDirectionalLightComponent* Sky = It->FindComponentByClass<UDirectionalLightComponent>();
            if (!Sky)
                continue;
            Sky->SetLightSourceAngle(3.6f);
            Sky->SetShadowAmount(.43f);
            Sky->SetDynamicShadowDistanceMovableLight(2380.f);
            Sky->SetDynamicShadowCascades(2);
            Sky->SetCascadeDistributionExponent(1.6f);
            Sky->SetCascadeTransitionFraction(.22f);
            Sky->SetShadowDistanceFadeoutFraction(.26f);
            Sky->SetShadowBias(.56f);
            Sky->SetCastShadows(true);
            ++SunCount;
        }
    UE_LOG(LogBooth, Display, TEXT("Venue finish %s AO volumes=%d Garden shadows=%d"), *Venue, Count, SunCount);
}

void ABoothPlayer::FlashReflection(float Dt, bool bAtBooth)
{
    const int32 Mode = BoothDeckMirror.GetValueOnGameThread();
    const FVector Here = GetActorLocation();
    const bool bNear = bAtBooth && Mode > 0 && Here.X > -222 && FMath::Abs(Here.Y) < 248;
    ABoothShow* Show = bNear ? ABoothShow::Get(this) : nullptr;
    const bool bAllowed = Show && !Show->bReduceFlashing && ABoothShow::Flashing();
    // A short hold keeps a train of strobes on one render target. The moving
    // lights themselves are reflected in real time, never a frozen frame.
    MirrorFor = bAllowed ? FMath::Max(0.f, MirrorFor - Dt) : 0.f;
    if (bAllowed && (Show->DeckFlash() >= .48f
#if !UE_BUILD_SHIPPING
                     || Mode == 2
#endif
                     ))
        MirrorFor = .60f;
    UPlanarReflectionComponent* Glass = Mirror.Get();
    if (!Glass && MirrorFor > 0.f)
    {
        TInlineComponentArray<UInstancedStaticMeshComponent*> Meshes(Show);
        TArray<UPrimitiveComponent*, TInlineAllocator<4>> Sources;
        for (UInstancedStaticMeshComponent* Mesh : Meshes)
        {
            const FString Name = Mesh->GetName();
            if (Name.StartsWith(TEXT("Flares")) || Name.StartsWith(TEXT("Beams")) ||
                Name.StartsWith(TEXT("Heads")) || Name.StartsWith(TEXT("Yokes")))
                Sources.Add(Mesh);
        }
        if (!Sources.Num())
            return;
        Glass = NewObject<UPlanarReflectionComponent>(this, TEXT("DeckGlass"));
        Glass->SetMobility(EComponentMobility::Movable);
        // The rail height and recess differ between venues. Use the mixer face,
        // nine centimetres above its feet, and cover the players on either side.
        FVector Face(31, 0, 107);
        for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
        {
            const UStaticMeshComponent* Gear = It->GetStaticMeshComponent();
            if (!Gear || !Gear->GetStaticMesh() || Gear->GetStaticMesh()->GetFName() != TEXT("BostromMixer"))
                continue;
            const FBox Box = Gear->Bounds.GetBox();
            Face = FVector(Box.GetCenter().X, Box.GetCenter().Y, Box.Max.Z);
            break;
        }
        // A planar pass needs opaque depth behind additive beams. These small
        // emitter cores share the venue rig's actual sockets, capture only.
        UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
        UMaterialInterface* Lamp = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Mat/M_Plain.M_Plain"));
        if (Cube && Lamp)
        {
            UInstancedStaticMeshComponent* Clips =
                NewObject<UInstancedStaticMeshComponent>(this, TEXT("Reflectors"));
            Clips->SetMobility(EComponentMobility::Movable);
            Clips->SetStaticMesh(Cube);
            Clips->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Clips->SetCastShadow(false);
            Clips->SetVisibleInSceneCaptureOnly(true);
            Clips->SetCanEverAffectNavigation(false);
            UMaterialInstanceDynamic* Tint = UMaterialInstanceDynamic::Create(Lamp, Clips);
            Tint->SetVectorParameterValue(TEXT("Color"), FLinearColor::Black);
            Tint->SetVectorParameterValue(TEXT("Glow"), FLinearColor(.86f, .94f, 1.f));
            Tint->SetScalarParameterValue(TEXT("GlowPower"), 0.f);
            Clips->SetMaterial(0, Tint);
            MirrorLight = Tint;
            for (const FBoothFixture& F : Show->Fixtures)
            {
                if (F.At.Z < Face.Z + 60 || F.At.X < -100 || F.Kind == EBoothFixture::Laser ||
                    F.Kind == EBoothFixture::Key)
                    continue;
                const bool bBar = F.Kind == EBoothFixture::Strobe;
                Clips->AddInstance(
                    FTransform(FQuat::Identity, F.At, bBar ? FVector(.12, .57, .15) : FVector(.19, .19, .14)));
            }
            Clips->RegisterComponent();
            Sources.Add(Clips);
            UE_LOG(LogBooth, Display, TEXT("Reflector plane height %.1f, %d emitter cores"), Face.Z,
                   Clips->GetInstanceCount());
        }
        Glass->SetWorldTransform(FTransform(FQuat::Identity, Face, FVector(.019, .052, 1)));
        Glass->bShowPreviewPlane = false;
        Glass->ScreenPercentage = 25;
        Glass->DistanceFromPlaneFadeoutStart = 1.7f;
        Glass->DistanceFromPlaneFadeoutEnd = 7.2f;
        Glass->AngleFromPlaneFadeStart = 10.f;
        Glass->AngleFromPlaneFadeEnd = 32.f;
        Glass->NormalDistortionStrength = 175.f;
        Glass->PrefilterRoughness = .018f;
        Glass->PrefilterRoughnessDistance = 420.f;
        Glass->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
        for (UPrimitiveComponent* Source : Sources)
            Glass->ShowOnlyComponent(Source);
        Glass->ShowFlags.SetDynamicShadows(false);
        Glass->ShowFlags.SetFog(false);
        Glass->ShowFlags.SetVolumetricFog(false);
        Glass->ShowFlags.SetAmbientOcclusion(false);
        Glass->ShowFlags.SetAtmosphere(false);
        Glass->RegisterComponent();
        Mirror = Glass;
        UE_LOG(LogBooth, Display, TEXT("Deck planar active, %d fixture banks, 25 percent"), Sources.Num());
    }
    if (Glass && Glass->IsVisible() != (MirrorFor > 0.f))
        Glass->SetVisibility(MirrorFor > 0.f);
    if (MirrorLight.IsValid() && MirrorFor > 0.f && Show)
    {
        const float Power = FMath::Clamp(Show->DeckFlash(), 0.f, 1.f);
        MirrorLight->SetScalarParameterValue(TEXT("GlowPower"), Power * 7.5f);
    }
}
