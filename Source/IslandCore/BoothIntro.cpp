#include "BoothIntro.h"
#include "BoothCarry.h"
#include "BoothCrowd.h"
#include "BoothDeck.h"
#include "BoothMenu.h"
#include "BoothPlayer.h"
#include "BoothShots.h"
#include "BoothVenues.h"
#include "FugueSky.h"
#include "IslandCore.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"

static TAutoConsoleVariable<int32> ShowIntro(TEXT("Booth.Intro"), 1,
                                             TEXT("0 skips the start screen and the drone"));
static constexpr float SweepStart = 10.f; // after the high-wire glance and its light fade
static constexpr float LandingTime = 1.6f;

ABoothIntro::ABoothIntro()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostPhysics;
    Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
    RootComponent = Camera;
    Camera->SetFieldOfView(76);
    Camera->bConstrainAspectRatio = false;
    Beeper = CreateDefaultSubobject<UArcadeBeep>(TEXT("Beeper"));
    Beeper->SetupAttachment(Camera);
    Beeper->bAllowSpatialization = false;
    Beeper->bAutoActivate = false;
    // in from the far end, low over the hands, round the DJ's left side, over the guests and down into your eyes
    Path = {FVector(1290, 330, 345), FVector(1010, 420, 262), FVector(640, 300, 190),   FVector(300, 20, 232),
            FVector(215, -470, 262), FVector(-90, -690, 300), FVector(-390, -430, 318), FVector(-420, -40, 300),
            FVector(-215, 0, 262),   FVector(-52, 0, 168)};
    Aim = {FVector(40, -40, 175),  FVector(40, -20, 165), FVector(40, 0, 150),  FVector(10, -160, 150),
           FVector(-60, -90, 140), FVector(-40, 20, 130), FVector(20, 60, 125), FVector(60, 10, 120),
           FVector(160, 0, 118),   FVector(200, 0, 91)};
    At = {0.f, 1.9f, 3.7f, 5.4f, 7.0f, 8.6f, 10.2f, 11.6f, 12.8f, 14.0f};
}

ABoothIntro* ABoothIntro::Get(const UObject* Ctx)
{
    UWorld* W = Ctx ? Ctx->GetWorld() : nullptr;
    if (!W)
        return nullptr;
    TActorIterator<ABoothIntro> It(W);
    return It ? *It : nullptr;
}

void ABoothIntro::BeginPlay()
{
    Super::BeginPlay();
    bShowing = ShowIntro.GetValueOnGameThread() != 0 && Path.Num() > 2 && Path.Num() == Aim.Num() &&
               Path.Num() == At.Num();
    if (!bShowing)
    {
        FBoothVenues::Arriving = -1;
        return;
    }
    Beeper->Start();
    const FString Venue = UGameplayStatics::GetCurrentLevelName(this);
    bFugue = Venue == TEXT("Fugue");
    bGarden = Venue == TEXT("Motley");
    bLaserFan = Venue == TEXT("Loft") || Venue == TEXT("IslandCore");
    if (Venue == TEXT("Orrery"))
        ExtraSweep = FMath::Clamp(At.Last() - SweepStart - LandingTime, 0.f, 1.6f);
    LensStart = CrowdTurn();
    FVector P, L;
    Pose(0, P, L);
    Camera->SetWorldLocationAndRotation(P, (L - P).Rotation());
}

float ABoothIntro::PathClock(float T) const
{
    if (bFugue)
        return FFugueSky::PathTime(T);
    if (ExtraSweep > 0.f)
        T -= ExtraSweep * FMath::SmoothStep(SweepStart, Length() - LandingTime, T);
    return T;
}

float ABoothIntro::CrowdTurn() const
{
    // Find the last turn toward the dance floor (+X) on each authored spline.
    // Restrict the search to the final sweep, beyond the inserts and roof shots.
    // Sample ahead once so a skipped, stalled or previewed flight follows the same cue.
    float Early = FMath::Max(Length() - 4.25f, 0.f);
    float Late = FMath::Max(Length() - LandingTime, Early);
    for (int32 I = 0; I < 13; ++I)
    {
        const float T = (Early + Late) * .5f;
        FVector P, L;
        Pose(PathClock(T), P, L);
        if (FMath::Abs((L - P).Rotation().Yaw) <= 42.)
            Late = T;
        else
            Early = T;
    }
    return Late;
}

float ABoothIntro::LensBlend() const
{
    if (SkipFrom < 0.f)
        return FMath::SmoothStep(LensStart, LensEnd(), Clock);
    // A skip cuts to the final approach. Keep the current bend across the cut
    // even if the turn already began, then spread what remains over that shot.
    const float Cut = Length() - LandingTime;
    const float K = FMath::Clamp((Clock - Cut) / (LensEnd() - Cut), 0.f, 1.f);
    return FMath::SmoothStep(LensStart, LensEnd(), FMath::Lerp(FMath::Max(LensStart, SkipFrom), LensEnd(), K));
}

float ABoothIntro::BeforeSkip() const
{
    if (SkipFrom < 0.f)
        return 0.f;
    const float Start = Length() - LandingTime;
    return 1.f - FMath::SmoothStep(Start, Start + .72f, Clock);
}

void ABoothIntro::Enter()
{
    if (!bShowing || FBoothCrate::Checking())
        return;
    if (bFlying)
    {
        if (Clock > 1.5f && Clock < Length() - LandingTime)
        {
            SkipFrom = Clock;
            Clock = Length() - LandingTime;
        }
        return;
    }
    if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
        PC->SetControlRotation(FRotator((UGameplayStatics::GetCurrentLevelName(this) == TEXT("Loft") ||
                                         UGameplayStatics::GetCurrentLevelName(this) == TEXT("Hillside"))
                                            ? -6.f
                                            : -16.f,
                                        0, 0)); // you land looking over the decks at the crowd
    HoverOffset = Camera->GetComponentLocation() - Path[0];
    bFlying = true;
    Clock = 0;
    LastYaw = Camera->GetComponentRotation().Yaw;
    if (AShotsTable* S = AShotsTable::Get(this))
        S->PlaySound(5);
    // An audible deck owns the cursor, including the carrier during travel.
    // Align a stopped record only, before the listener has heard it.
    if (ABoothDeck* D = ABoothDeck::Get(this); D && D->Song && !D->bOpening)
    {
        const bool bRunning = D->Audio->Running();
        const bool bHandoff = FBoothCarry::Busy();
        for (const auto& P : D->Song->Phrases)
        {
            if (P.Part != ESongPart::Drop || P.Start <= Length() + 1 || P.Start <= D->FirstSongStart)
                continue;
            if (!bRunning && !bHandoff)
                D->Seek(P.Start - Length() - .35f);
#if !UE_BUILD_SHIPPING
            if (FParse::Param(FCommandLine::Get(), TEXT("FlightTrace")))
                UE_LOG(LogBooth, Display, TEXT("Landing drop %.3f running %d carrier %d seek %d"), P.Start,
                       int32(bRunning), int32(bHandoff), int32(!bRunning && !bHandoff));
#endif
            break;
        }
    }
    UE_LOG(LogBooth, Display, TEXT("Entering the club"));
}

void ABoothIntro::Pose(float T, FVector& Where, FVector& Look) const
{
    const int32 N = At.Num();
    int32 I = 0;
    while (I + 2 < N && At[I + 1] <= T)
        ++I;
    const float H = At[I + 1] - At[I], K = FMath::Clamp((T - At[I]) / H, 0.f, 1.f);
    auto Run = [&](const TArray<FVector>& P) {
        auto Slope = [&](int32 J) {
            if (J == 0 && (bFugue || bGarden))
                return (P[1] - P[0]) / (At[1] - At[0]);
            return J <= 0 || J >= N - 1 ? FVector::ZeroVector : (P[J + 1] - P[J - 1]) / (At[J + 1] - At[J - 1]);
        };
        return FMath::CubicInterp(P[I], Slope(I) * H, P[I + 1], Slope(I + 1) * H, K);
    };
    Where = Run(Path);
    Look = Run(Aim);
}

FVector ABoothIntro::RoofEye(float T) const
{
    FVector P, L;
    Pose(FFugueSky::PathTime(T), P, L);
    return P + FFugueSky::Drift(T);
}

void ABoothIntro::Finish()
{
    // The pawn ticks before this post-physics shot. Prime its projection here
    // so even the handoff frame itself is already at the full setting.
    if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
    {
        if (ABoothPlayer* You = Cast<ABoothPlayer>(PC->GetPawn()))
            You->LandingLens(*this, 1.f, true);
        if (PC->GetPawn())
            PC->SetViewTarget(PC->GetPawn());
    }
    bShowing = bFlying = false;
    SetActorTickEnabled(false);
    UE_LOG(LogBooth, Display, TEXT("You're in"));
}

void ABoothIntro::Tick(float Dt)
{
    Super::Tick(Dt);
    ABoothDeck* D = ABoothDeck::Get(this);
    ABoothCrowd* C = Cast<ABoothCrowd>(UGameplayStatics::GetActorOfClass(this, ABoothCrowd::StaticClass()));
    if (!bShowing)
    {
        SetActorTickEnabled(false);
        return;
    }
    APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
    if (!PC || !PC->GetPawn())
        return;
    if (PC->GetViewTarget() != this)
        PC->SetViewTarget(this);
    // A blocking map load must not eat the camera warm-up frame.
    Clock += (!bFlying && FBoothVenues::Arriving >= 0) ? FMath::Min(Dt, .05f) : Dt;
#if !UE_BUILD_SHIPPING
    if (bFlying)
    {
        if (const IConsoleVariable* Time = IConsoleManager::Get().FindConsoleVariable(TEXT("Booth.ReviewFlight")))
            if (Time->GetFloat() >= 0.f)
                Clock = Time->GetFloat();
    }
#endif
    const auto Outside = [](float Time) {
        return 1.f - FMath::SmoothStep(.1f, 3.2f, Time);
    };
    const float Out = bFlying ? FMath::Lerp(Outside(Clock), Outside(SkipFrom), BeforeSkip()) : 1.f;
    if (D)
        D->Audio->Outside = Out;
    if (C)
        C->Voice->Outside = Out;
    FVector P, L;
    float Fov = 76, Roll = 0;
    if (!bFlying)
    {
        Pose(0, P, L);
        const float S = Clock * .16f;
        P += FVector(24 * FMath::Sin(S * 1.3f), -95 * FMath::Sin(S), 14 * FMath::Sin(S * .8f));
    } // hovering
    else
    {
        if (Clock >= Length())
        {
            if (bGarden && C)
                C->GardenFlight(Clock, 0, P, L, Fov);
            Finish();
            return;
        }
        // The sweep starts quietly, with the audible attack about 0.27 s
        // in. Don't queue missed one-shots on a skip or a long frame.
        if (bGarden || bLaserFan)
        {
            while (Passes < (bGarden ? 2 : 1))
            {
                const float Due = bGarden ? (Passes ? 5.62f : 4.05f) - .40f : 2.30f;
                if (Clock < Due)
                    break;
                if (Clock < Due + .24f)
                {
                    if (AShotsTable* S = AShotsTable::Get(this))
                    {
                        S->Sweep(Passes != 0);
#if !UE_BUILD_SHIPPING
                        UE_LOG(LogBooth, Display, TEXT("Scanner pass %d at %.4f"), Passes + 1, Clock);
#endif
                    }
                }
                ++Passes;
            }
        }
        // Spend the extra time circling the booth. The original spline and landing speed stay intact.
        Pose(PathClock(Clock), P, L);
        if (bFugue)
            P += FFugueSky::Drift(Clock);
        Fov = FMath::Lerp(76.f, 96.f, FMath::SmoothStep(0.f, 3.f, Clock));
        // Finish the drone's existing 96 -> 88 framing ease on the turn.
        // Otherwise it would cancel the pullback over the decks. Keep the
        // Garden inserts and the bespoke roof views clear of the transition.
        const float FrameStart = FMath::Max(LensStart - 2.4f, bGarden ? 9.55f : 0.f);
        Fov = FMath::Lerp(Fov, 88.f, FMath::SmoothStep(FrameStart, LensStart, Clock));
        if (bGarden && C)
        {
            const int32 Shot = C->GardenFlight(Clock, D ? D->Now().Beat : 0.f, P, L, Fov);
            if (Shot != GardenShot)
            {
                GardenShot = Shot;
                Bank = 0;
                LastYaw = (L - P).Rotation().Yaw;
                if (PC->PlayerCameraManager)
                    PC->PlayerCameraManager->SetGameCameraCutThisFrame();
            }
        }
    }
    // ease out of the hover: the first second blends from wherever the camera was
    if (bFlying && (bFugue || bGarden))
        P += HoverOffset * (1.f - FMath::SmoothStep(0.f, 1.25f, Clock));
    else if (bFlying)
    {
        const float K = FMath::SmoothStep(0.f, 1.2f, Clock);
        if (K < 1)
            P = FMath::Lerp(Camera->GetComponentLocation(), P, FMath::Min(1.f, K + Dt * 2));
    }
    FRotator Face = (L - P).Rotation();
    // A short upward glance on the way out from under the centre ring.
    // Keep the authored flight path, landing, horizon bank and all other club shots.
    if (bFlying && Clock > 5.35f && Clock < 10.55f && UGameplayStatics::GetCurrentLevelName(this) == TEXT("Orrery"))
    {
        const float Glance =
            FMath::SmoothStep(5.35f, 7.22f, Clock) * (1.f - FMath::SmoothStep(8.45f, 10.55f, Clock));
        // Aim at the middle of the hanging rig as the camera passes underneath.
        const FRotator LookUp = (FVector(-14, 0, 530) - P).Rotation();
        Face.Pitch = FMath::Lerp(Face.Pitch, LookUp.Pitch, Glance);
        Face.Yaw += .66f * Glance * FMath::FindDeltaAngleDegrees(Face.Yaw, LookUp.Yaw);
        // Bring the small props into view at the existing glance, then ease out.
        Fov -= 27.f * Glance;
    }
    if (bFlying && bFugue)
        FFugueSky::Fly(Clock, P, Face, Fov);
    const float Rate = FMath::FindDeltaAngleDegrees(LastYaw, Face.Yaw) / FMath::Max(Dt, .001f);
    LastYaw = Face.Yaw;
    Bank += (FMath::Clamp(Rate * .22f, -20.f, 20.f) *
                 (bFlying ? 1 - FMath::SmoothStep(Length() - 2.6f, Length() - .4f, Clock) : 0) -
             Bank) *
            FMath::Min(1.f, Dt * 2.5f);
    Roll = Bank;
    FQuat Q(FRotator(Face.Pitch, Face.Yaw, Roll));
    ABoothPlayer* You = bFlying ? Cast<ABoothPlayer>(PC->GetPawn()) : nullptr;
    if (You)
    {
        const float K = FMath::SmoothStep(Length() - 1.5f, LensEnd(), Clock);
        Q = FQuat::Slerp(Q, You->Camera->GetComponentQuat(), K);
        P = FMath::Lerp(P, You->Camera->GetComponentLocation(), K);
    }
    Camera->SetWorldLocationAndRotation(P, Q);
    Camera->SetFieldOfView(Fov);
    if (You)
        You->LandingLens(*this, LensBlend());
#if !UE_BUILD_SHIPPING
    static const bool bTrace = FParse::Param(FCommandLine::Get(), TEXT("FlightTrace"));
    if (bTrace && bFlying)
        UE_LOG(LogBooth, Display, TEXT("Flight %.4f %d %.3f %.3f %.3f %.3f %.3f %.3f %.2f"), Clock, GardenShot, P.X,
               P.Y, P.Z, Face.Pitch, Face.Yaw, Roll, Camera->FieldOfView);
#endif
}
