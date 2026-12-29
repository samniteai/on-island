#include "BoothLens.h"
#include "BoothPlayer.h"
#include "BoothIntro.h"
#include "BoothHaptics.h"
#include "BoothFx.h"
#include "IslandCore.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/IConsoleManager.h"
#include "PostProcess/LensDistortion.h"
#include "RenderGraphUtils.h"
#include "SceneView.h"
#include "SceneViewExtension.h"

// Session preference, read and changed on the game thread only.
static bool GBoothWideLens = true;

bool BoothLens::ToggleWide()
{
    GBoothWideLens = !GBoothWideLens;
    return GBoothWideLens;
}

#if !UE_BUILD_SHIPPING
static TAutoConsoleVariable<int32> BoothLensEnabled(TEXT("Booth.Lens"), 1,
                                                    TEXT("0 restores the original first-person view"));
#endif

// Carry the bend with the camera frame that supplied its projection. Reading a
// live scalar on the render thread could get one tick ahead during the landing.
struct FBoothLensFrame final : public ISceneViewFamilyExtentionData
{
    inline static const TCHAR* const GSubclassIdentifier = TEXT("FBoothLensFrame");

    virtual const TCHAR* GetSubclassIdentifier() const override { return GSubclassIdentifier; }

    uint32 PlayerID = 0, CameraID = 0;
    float Strength = 0.f;
};

// Use the engine lens pass before the HUD. Only the player's camera and the
// last shot of its own intro may supply a lens. No UObjects on the render thread.
class FBoothLensView final : public FWorldSceneViewExtension
{
public:
    FBoothLensView(const FAutoRegister& Reg, UWorld* InWorld, uint32 InOwner)
        : FWorldSceneViewExtension(Reg, InWorld), OwnerID(InOwner)
    {
    }

    // Game thread only.
    float Amount = 0.f, FlightAmount = 0.f;
    uint32 FlightID = 0;

    virtual void SetupView(FSceneViewFamily& Family, FSceneView& View) override
    {
        const uint32 ID = View.ViewActor.ActorUniqueId;
        if (!ID || (ID != OwnerID && ID != FlightID))
            return;
        const float Strength = ID == OwnerID ? Amount : FlightAmount;
        if (FMath::IsNearlyZero(Strength, 1.e-7f))
            return;
        FBoothLensFrame* Data = Family.GetOrCreateExtentionData<FBoothLensFrame>();
        Data->PlayerID = OwnerID;
        Data->CameraID = ID;
        Data->Strength = Strength;
    }

    virtual void PreRenderView_RenderThread(FRDGBuilder& Graph, FSceneView& View) override
    {
        if (!View.bIsViewInfo || View.bIsSceneCapture || View.bIsReflectionCapture || View.bIsPlanarReflection ||
            View.bIsVirtualTexture || !View.ViewMatrices.IsPerspectiveProjection() ||
            !View.Family->EngineShowFlags.LensDistortion)
            return;

        const FBoothLensFrame* Data = View.Family->GetExtentionData<FBoothLensFrame>();
        if (!Data || Data->PlayerID != OwnerID || Data->CameraID != View.ViewActor.ActorUniqueId)
            return;
        const float Strength = Data->Strength;
        const FIntPoint Size = View.UnscaledViewRect.Size();
        if (FMath::IsNearlyZero(Strength, 1.e-7f) || Size.X <= 0 || Size.Y <= 0)
            return;
        const float Ratio = float(Size.Y) / float(Size.X);
        if (Strength != CachedStrength || !FMath::IsNearlyEqual(Ratio, CachedRatio))
        {
            Warp = Map(Graph, Ratio, Strength, false, TEXT("Booth.Lens.Warp"));
            Unwarp = Map(Graph, Ratio, Strength, true, TEXT("Booth.Lens.Unwarp"));
            CachedStrength = Strength;
            CachedRatio = Ratio;
#if !UE_BUILD_SHIPPING
            if (FMath::IsNearlyEqual(Strength, BoothLens::Curvature) ||
                FMath::IsNearlyEqual(Strength, BoothLens::Classic))
                UE_LOG(LogBooth, Display, TEXT("Booth lens active %.3f at %dx%d"), Strength, Size.X, Size.Y);
#endif
        }
        FLensDistortionLUT LUT;
        LUT.DistortingDisplacementTexture = RegisterExternalTexture(Graph, Warp, TEXT("Booth.Lens.Warp"));
        LUT.UndistortingDisplacementTexture = RegisterExternalTexture(Graph, Unwarp, TEXT("Booth.Lens.Unwarp"));
        LUT.ResolutionFraction = 1.f + FMath::Abs(Strength);
        LUT.DistortionGridDimensions = FIntPoint(64, 40);
        LensDistortion::SetLUTUnsafe(View, LUT);
#if !UE_BUILD_SHIPPING
        static const bool bTrace = FParse::Param(FCommandLine::Get(), TEXT("FlightTrace"));
        if (bTrace)
            UE_LOG(LogBooth, Display, TEXT("Lens rendered phase=%s k=%.6f"),
                   Data->CameraID == OwnerID ? TEXT("pawn") : TEXT("flight"), Strength);
#endif
    }

private:
    const uint32 OwnerID;
    FTextureRHIRef Warp, Unwarp;
    float CachedStrength = 0.f, CachedRatio = 0.f;

    // Two cached 128² RG32F maps. Rebuild only during landing, lens
    // transitions and changes in aspect ratio.
    static FTextureRHIRef Map(FRDGBuilder& Graph, float Ratio, float Strength, bool bInverse, const TCHAR* Name)
    {
        constexpr int32 N = BoothLens::MapSize;
        const FRHITextureCreateDesc Desc = FRHITextureCreateDesc::Create2D(Name, N, N, FLensDistortionLUT::kFormat)
                                               .SetFlags(ETextureCreateFlags::ShaderResource)
                                               .SetInitActionInitializer();
        FRHITextureInitializer Init = Graph.RHICmdList.CreateTextureInitializer(Desc);
        const auto Pixels = Init.GetTexture2DSubresource(0);
        for (int32 Y = 0; Y < N; ++Y)
        {
            auto* Row = reinterpret_cast<float*>(static_cast<uint8*>(Pixels.Data) + Y * Pixels.Stride);
            const float V = (Y + .5f) / N - .5f;
            for (int32 X = 0; X < N; ++X)
            {
                const float U = (X + .5f) / N - .5f;
                const float K = BoothLens::Delta(U, V, Ratio, Strength, bInverse);
                Row[X * 2] = U * K;
                Row[X * 2 + 1] = V * K;
            }
        }
        return Init.Finalize();
    }
};

void ABoothPlayer::BeginPlay()
{
    Super::BeginPlay();
    FinishVenue();
    const ABoothShow* Show = ABoothShow::Get(this);
    // Outdoor stages use a warm edge. ROOM SIX is indoors.
    const bool bDay = Show && Show->OpenAir > .5f;
    auto& PP = Camera->PostProcessSettings;
    PP.bOverride_VignetteIntensity = PP.bOverride_VignetteColor = PP.bOverride_VignetteType = true;
    PP.VignetteType = EVignetteType::CosineFourthLaw;
    PP.VignetteIntensity = BoothLens::EdgeFalloff;
    // UE multiplies linear scene light by the vignette mask. A tint above
    // one lifts edge exposure without turning true shadows into a white ring.
    PP.VignetteColor =
        bDay ? FLinearColor(BoothLens::DayRed, BoothLens::DayGreen, BoothLens::DayBlue) : FLinearColor::Black;
    Camera->SetPostProcessBlendWeight(0.f);
    WideTime = GBoothWideLens ? 1.f : 0.f;
    if (GetNetMode() != NM_DedicatedServer)
        LensView = FSceneViewExtensions::NewExtension<FBoothLensView>(GetWorld(), GetUniqueID());
    UE_LOG(LogBooth, Display, TEXT("Booth lens edge %s"), bDay ? TEXT("daylight") : TEXT("indoor"));
}

// Both cameras use the same angle, strength and vignette weight, including
// the final frame of the intro and the first frame with player control.
static float SetBoothProjection(UCameraComponent& Lens, const APlayerController* PC, float BaseFov, float Blend,
                                float Wide)
{
#if !UE_BUILD_SHIPPING
    if (BoothLensEnabled.GetValueOnGameThread() == 0)
        Blend = 0.f;
#endif
    Lens.SetPostProcessBlendWeight(Blend);
    if (Blend <= 0.f)
    {
        Lens.SetFieldOfView(BaseFov);
        return 0.f;
    }
    const float Strength = FMath::Lerp(BoothLens::Classic, BoothLens::Curvature, Wide) * Blend;
    int32 W = 0, H = 0;
    if (PC)
        PC->GetViewportSize(W, H);
    const float Ratio = W > 0 && H > 0 ? float(H) / float(W) : .625f;
    const float Reference = FMath::Lerp(BoothLens::Classic, BoothLens::PreviousWide, Wide) * Blend;
    const float Scale = BoothLens::CameraScale(Ratio, Strength, Reference);
    const float HalfAngle = FMath::DegreesToRadians(.5f * (BaseFov + BoothLens::CentreExpansion * Wide * Blend));
    Lens.SetFieldOfView(2.f * FMath::RadiansToDegrees(FMath::Atan(Scale * FMath::Tan(HalfAngle))));
    return Strength;
}

#if !UE_BUILD_SHIPPING
static void TraceLandingLens(const ABoothIntro& Intro, const TCHAR* Phase, float Blend, float Amount, float Fov)
{
    static const bool bTrace = FParse::Param(FCommandLine::Get(), TEXT("FlightTrace"));
    if (bTrace)
        UE_LOG(LogBooth, Display,
               TEXT("Lens landing %s phase=%s clock=%.4f start=%.4f end=%.4f blend=%.6f k=%.6f camera=%.4f"),
               *Intro.GetWorld()->GetMapName(), Phase, Intro.Clock, Intro.LensStart, Intro.LensEnd(), Blend, Amount,
               Fov);
}
#endif

void ABoothPlayer::LandingLens(ABoothIntro& Intro, float Blend, bool bHandoff)
{
    if (!LensView)
        return;
    if (bHandoff)
    {
        LensView->Amount =
            SetBoothProjection(*Camera, Cast<APlayerController>(GetController()), 88.f, 1.f, WideTime);
        LensView->FlightAmount = 0.f;
#if !UE_BUILD_SHIPPING
        TraceLandingLens(Intro, TEXT("handoff"), 1.f, LensView->Amount, Camera->FieldOfView);
#endif
        return;
    }
    UCameraComponent& Drone = *Intro.Camera;
    if (Blend > 0.f && LensView->FlightID != Intro.GetUniqueID())
    {
        // Match just the vignette. Leave authored scene and post effects alone.
        LensView->FlightID = Intro.GetUniqueID();
        auto& PP = Drone.PostProcessSettings;
        const auto& PlayerPP = Camera->PostProcessSettings;
        PP.bOverride_VignetteIntensity = PP.bOverride_VignetteColor = PP.bOverride_VignetteType = true;
        PP.VignetteType = PlayerPP.VignetteType;
        PP.VignetteIntensity = PlayerPP.VignetteIntensity;
        PP.VignetteColor = PlayerPP.VignetteColor;
    }
    LensView->FlightAmount =
        SetBoothProjection(Drone, Cast<APlayerController>(GetController()), Drone.FieldOfView, Blend, WideTime);
#if !UE_BUILD_SHIPPING
    TraceLandingLens(Intro, TEXT("flight"), Blend, LensView->FlightAmount, Drone.FieldOfView);
#endif
}

void ABoothPlayer::ApplyLens(float Dt, float BaseFov, bool bInBooth)
{
    const float Goal = GBoothWideLens ? 1.f : 0.f;
    WideTime = bInBooth ? FMath::FInterpConstantTo(WideTime, Goal, Dt, 2.5f) : Goal;
    const float Wide = FMath::SmoothStep(0.f, 1.f, WideTime);
    const float Strength = SetBoothProjection(*Camera, Cast<APlayerController>(GetController()), BaseFov,
                                              bInBooth && LensView ? 1.f : 0.f, Wide);
    if (LensView)
        LensView->Amount = Strength;
#if !UE_BUILD_SHIPPING
    if (bInBooth && !bTracedBooth)
    {
        bTracedBooth = true;
        if (const ABoothIntro* Intro = ABoothIntro::Get(this))
            TraceLandingLens(*Intro, TEXT("pawn"), 1.f, Strength, Camera->FieldOfView);
    }
#endif
}

FVector ABoothPlayer::LensPoint(FVector Point, float Width, float Height) const
{
    if (!LensView || Point.Z <= 0 || Width <= 0 || Height <= 0 || Point.X < 0 || Point.X > Width || Point.Y < 0 ||
        Point.Y > Height)
        return Point;
    const float U = Point.X / Width - .5f, V = Point.Y / Height - .5f;
    const float K = BoothLens::Delta(U, V, Height / Width, LensView->Amount, false);
    Point.X += Width * U * K;
    Point.Y += Height * V * K;
    return Point;
}

void ABoothPlayer::EndPlay(const EEndPlayReason::Type Reason)
{
    FBoothHaptics::Stop();
    LensView.Reset();
    Super::EndPlay(Reason);
}
