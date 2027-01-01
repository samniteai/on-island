#include "BoothPlayer.h"
#include "BoothHaptics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "BoothDeck.h"
#include "BoothFx.h"
#include "BoothIntro.h"
#include "BoothMenu.h"
#include "BoothScreens.h"
#include "BoothShots.h"
#include "IslandCore.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Kismet/GameplayStatics.h"

ABoothPlayer::ABoothPlayer()
{
    PrimaryActorTick.bCanEverTick = true;
    GetCapsuleComponent()->InitCapsuleSize(24, 90); // slim: the booth is tight
    bUseControllerRotationYaw = true;
    UCharacterMovementComponent* M = GetCharacterMovement();
    M->MaxWalkSpeed = 160;
    M->BrakingDecelerationWalking = 900;
    M->MaxAcceleration = 900;
    M->MaxStepHeight = 34; // the guests' deck is 30 cm above the booth floor
    Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
    Camera->SetupAttachment(RootComponent);
    Camera->SetUsingAbsoluteLocation(true);
    Camera->SetUsingAbsoluteRotation(true);
    Camera->SetFieldOfView(88);
    GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

ABoothGameMode::ABoothGameMode()
{
    DefaultPawnClass = ABoothPlayer::StaticClass();
    HUDClass = ABoothHud::StaticClass();
}

void ABoothPlayer::MakeInput()
{
    if (Map)
        return;
    auto Act = [this](EInputActionValueType T) {
        UInputAction* A = NewObject<UInputAction>(this);
        A->ValueType = T;
        return A;
    };
    Move = Act(EInputActionValueType::Axis2D);
    Look = Act(EInputActionValueType::Axis2D);
    StickLook = Act(EInputActionValueType::Axis2D);
    Skip = Act(EInputActionValueType::Axis1D);
    Swap = Act(EInputActionValueType::Axis1D);
    for (TObjectPtr<UInputAction>* A : {&Fast, &Smoke, &Play, &Click, &Use, &One, &Two})
        *A = Act(EInputActionValueType::Boolean);
    Map = NewObject<UInputMappingContext>(this);
    auto Key = [this](UInputAction* A, FKey K, bool bSwap, bool bNeg) {
        FEnhancedActionKeyMapping& E = Map->MapKey(A, K);
        if (bSwap)
            E.Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(Map));
        if (bNeg)
            E.Modifiers.Add(NewObject<UInputModifierNegate>(Map));
    };
    Key(Move, EKeys::W, true, false);
    Key(Move, EKeys::S, true, true);
    Key(Move, EKeys::D, false, false);
    Key(Move, EKeys::A, false, true);
    Key(Move, EKeys::Up, true, false);
    Key(Move, EKeys::Down, true, true);
    Key(Move, EKeys::Right, false, false);
    Key(Move, EKeys::Left, false, true);
    Key(Move, EKeys::Gamepad_Left2D, false, false);
    Key(StickLook, EKeys::Gamepad_Right2D, false, false);
    Key(Look, EKeys::Mouse2D, false, false);
    Key(Swap, EKeys::MouseWheelAxis, false, false);
    Key(Swap, EKeys::Q, false, false);
    Key(Fast, EKeys::LeftShift, false, false);
    Key(Smoke, EKeys::SpaceBar, false, false);
    Key(Smoke, EKeys::Gamepad_RightTrigger, false, false);
    Key(Play, EKeys::P, false, false);
    Key(Click, EKeys::LeftMouseButton, false, false);
    Key(Click, EKeys::Enter, false, false);
    Key(Use, EKeys::E, false, false);
    Key(Use, EKeys::Gamepad_FaceButton_Bottom, false, false);
    Key(One, EKeys::One, false, false);
    Key(Two, EKeys::Two, false, false);
    Key(One, EKeys::Gamepad_DPad_Left, false, false);
    Key(Two, EKeys::Gamepad_DPad_Right, false, false);
    Key(Skip, EKeys::RightBracket, false, false);
    Key(Skip, EKeys::LeftBracket, false, true);
}

void ABoothPlayer::PawnClientRestart()
{
    Super::PawnClientRestart();
    MakeInput();
    if (APlayerController* PC = Cast<APlayerController>(GetController()))
        if (auto* Sub = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
        {
            Sub->ClearAllMappings();
            Sub->AddMappingContext(Map, 0);
        }
    if (AController* C = GetController())
        C->SetControlRotation(
            FRotator(UGameplayStatics::GetCurrentLevelName(this) == TEXT("Loft") ? -6.f : StartPitch, 0, 0));
}

void ABoothPlayer::SetupPlayerInputComponent(UInputComponent* Input)
{
    Super::SetupPlayerInputComponent(Input);
    MakeInput();
    UEnhancedInputComponent* E = CastChecked<UEnhancedInputComponent>(Input);
    E->BindAction(Move, ETriggerEvent::Triggered, this, &ABoothPlayer::DoMove);
    E->BindAction(Look, ETriggerEvent::Triggered, this, &ABoothPlayer::DoLook);
    E->BindAction(StickLook, ETriggerEvent::Triggered, this, &ABoothPlayer::DoStickLook);
    E->BindAction(Skip, ETriggerEvent::Started, this, &ABoothPlayer::DoSkip);
    E->BindAction(Fast, ETriggerEvent::Started, this, &ABoothPlayer::FastOn);
    E->BindAction(Fast, ETriggerEvent::Completed, this, &ABoothPlayer::FastOff);
    E->BindAction(Smoke, ETriggerEvent::Started, this, &ABoothPlayer::DoSmoke);
    E->BindAction(Play, ETriggerEvent::Started, this, &ABoothPlayer::DoPlay);
    E->BindAction(Click, ETriggerEvent::Started, this, &ABoothPlayer::DoClick);
    E->BindAction(Use, ETriggerEvent::Started, this, &ABoothPlayer::DoUse);
    E->BindAction(One, ETriggerEvent::Started, this, &ABoothPlayer::DoOne);
    E->BindAction(Two, ETriggerEvent::Started, this, &ABoothPlayer::DoTwo);
    E->BindAction(Swap, ETriggerEvent::Started, this, &ABoothPlayer::DoSwap);
}

bool ABoothPlayer::Waiting() const
{
    const ABoothIntro* I = ABoothIntro::Get(this);
    return I && I->bShowing;
}

void ABoothPlayer::SetBentIn(bool bOn)
{
    if (bOn)
    {
        const ABoothDeck* D = ABoothDeck::Get(this);
        if (!D || D->Mode != 1)
            return;
        if (!D->NearBooth())
        {
            ABoothHud::Tell(TEXT("Step closer to the DJ booth to use the console."), 3.f);
            return;
        }
        if (UCharacterMovementComponent* M = GetCharacterMovement())
            M->StopMovementImmediately();
        if (!bBentIn)
        {
            ConsoleFocus = BoothConsoleMath::EConsoleFocus::FullConsole;
            FocusPan = FVector2D::ZeroVector;
            bFocusCamPrimed = false;
        }
    }
    else if (bBentIn)
    {
        if (FBoothMenu* Menu = ABoothHud::Menu(this))
            Menu->CancelAllHolds();
    }
    bBentIn = bOn;
}

void ABoothPlayer::ToggleBentIn()
{
    SetBentIn(!bBentIn);
}

void ABoothPlayer::SetConsoleFocus(BoothConsoleMath::EConsoleFocus Focus)
{
    ConsoleFocus = Focus;
    FocusPan = FVector2D::ZeroVector;
    ABoothHud::Tell(FString::Printf(TEXT("View: %s"), UTF8_TO_TCHAR(BoothConsoleMath::ConsoleFocusLabel(Focus))),
                    1.5f);
}

void ABoothPlayer::CycleConsoleFocus(int32 Delta)
{
    const int32 Count = static_cast<int32>(BoothConsoleMath::EConsoleFocus::Count);
    int32 Next = (static_cast<int32>(ConsoleFocus) + Delta) % Count;
    if (Next < 0)
        Next += Count;
    // Skip RMX-1000 preset when a venue has no BostromFX mesh captured
    if (Next == static_cast<int32>(BoothConsoleMath::EConsoleFocus::RmxFx))
    {
        const ABoothScreens* Sc = ABoothScreens::Get(this);
        if (!Sc || !Sc->GetUnitSurface(BoothConsoleMath::EHardwareUnit::RmxFx))
        {
            Next = (Next + (Delta >= 0 ? 1 : Count - 1)) % Count;
        }
    }
    SetConsoleFocus(static_cast<BoothConsoleMath::EConsoleFocus>(Next));
}

void ABoothPlayer::AddFocusPan(FVector2D DeltaNorm)
{
    FocusPan.X = FMath::Clamp(FocusPan.X - DeltaNorm.X * 1.15, -0.35, 0.35);
    FocusPan.Y = FMath::Clamp(FocusPan.Y - DeltaNorm.Y * 1.15, -0.35, 0.35);
}

void ABoothPlayer::DoMove(const FInputActionValue& V)
{
    if (Waiting() || bBentIn || BendAlpha > 0.05f)
        return;
    if (const FBoothMenu* Menu = ABoothHud::Menu(this); Menu && Menu->IsConfirming())
        return;
    const FVector2D A = V.Get<FVector2D>();
    const FRotationMatrix R(FRotator(0, GetControlRotation().Yaw, 0));
    AddMovementInput(R.GetUnitAxis(EAxis::X), A.Y);
    AddMovementInput(R.GetUnitAxis(EAxis::Y), A.X);
}

void ABoothPlayer::DoLook(const FInputActionValue& V)
{
    if (bBentIn || BendAlpha > 0.02f)
        return;
    if (const FBoothMenu* M = ABoothHud::Menu(this))
        if (M->HoldView())
            return;
    if (Waiting())
        return;
    const FVector2D A = V.Get<FVector2D>().ClampAxes(-12, 12);
    AddControllerYawInput(A.X);
    AddControllerPitchInput(-A.Y);
}

void ABoothPlayer::DoStickLook(const FInputActionValue& V)
{
    // Mouse input is already a delta. Only the analog stick needs time scaling.
    if (bBentIn || BendAlpha > 0.02f || Waiting() || !FSlateApplication::IsInitialized() ||
        !FSlateApplication::Get().IsActive())
        return;
    if (const FBoothMenu* M = ABoothHud::Menu(this); M && M->HoldView())
        return;
    const FVector2D A = V.Get<FVector2D>();
    const float Gain = FBoothGait::StickGain(float(A.Size()), GetWorld()->GetDeltaSeconds());
    if (Gain <= 0.f)
        return;
    AddControllerYawInput(68.f * float(A.X) * Gain);
    AddControllerPitchInput(-43.2f * float(A.Y) * Gain);
}

void ABoothPlayer::DoSkip(const FInputActionValue& V)
{
    if (Waiting())
        return;
    if (ABoothDeck* D = ABoothDeck::Get(this))
    {
        if (D->Mode == 0)
        {
            const int32 F = D->Front();
            if (D->On[F])
                D->Scrub(FMath::Max(0.0, D->Heard(F)) + V.Get<float>() * 32 * 60 / FMath::Max(60.f, D->On[F]->Bpm));
        }
        else
            D->Seek(FMath::Max(0.f, D->Now().Seconds + V.Get<float>() * 15));
    }
}

void ABoothPlayer::FastOn()
{
    GetCharacterMovement()->MaxWalkSpeed = 230;
}

void ABoothPlayer::FastOff()
{
    GetCharacterMovement()->MaxWalkSpeed = 160;
}

void ABoothPlayer::DoSmoke()
{
    if (bBentIn || BendAlpha > 0.05f)
        return;
    if (Waiting())
    {
        DoClick();
        return;
    }
    const ABoothShow* Show = ABoothShow::Get(this);
    if (!OnSmoke.IsBound() || (Show && !Show->bSmoke))
        return; // a club without smoke: nothing happens at all
    OnSmoke.Broadcast();
    UE_LOG(LogBooth, Display, TEXT("Smoke"));
}

void ABoothPlayer::DoPlay()
{
    if (Waiting() || bBentIn)
        return;
    if (ABoothDeck* D = ABoothDeck::Get(this))
    {
        if (D->Mode == 0)
            D->Mute();
        else
            D->PlayPause();
    }
} // with your own songs the music never stops, you can only mute it

void ABoothPlayer::DoClick()
{
    if (bBentIn || BendAlpha > 0.05f)
        return;
    if (Waiting())
    {
        if (ABoothIntro* I = ABoothIntro::Get(this))
            I->Enter();
    }
    else
        DoUse();
}

void ABoothPlayer::DoUse()
{
    if (bBentIn || BendAlpha > 0.05f)
        return;
    if (Waiting())
    {
        DoClick();
        return;
    }
    if (AShotsTable* T = AShotsTable::Get(this))
        T->Drink();
}

void ABoothPlayer::DoOne()
{
    if (bBentIn || BendAlpha > 0.05f)
        return;
    if (AShotsTable* T = AShotsTable::Get(this))
        T->Choose(AShotsTable::DrinkForCard(0));
}

void ABoothPlayer::DoTwo()
{
    if (bBentIn || BendAlpha > 0.05f)
        return;
    if (AShotsTable* T = AShotsTable::Get(this))
        T->Choose(AShotsTable::DrinkForCard(1));
}

void ABoothPlayer::DoSwap()
{
    if (bBentIn || BendAlpha > 0.05f)
        return;
    if (AShotsTable* T = AShotsTable::Get(this))
        T->Choose(1 - T->Pick);
}

void ABoothPlayer::Tick(float Dt)
{
    Super::Tick(Dt);
    FVector P = GetActorLocation();
    const FVector Previous = Safe;
    if (P.X > -482 && P.X < 104 && FMath::Abs(P.Y) < 338 && P.Z > 60 && P.Z < 160)
        Safe = P;
    else if (!Safe.IsZero())
    {
        SetActorLocation(Safe, false, nullptr, ETeleportType::TeleportPhysics);
        GetCharacterMovement()->StopMovementImmediately();
        P = Safe;
    } // the booth, the guests' deck and the shots table, nowhere else. The walls already stop you; this is the net
      // behind them
#if !UE_BUILD_SHIPPING
    Try(Dt, P);
#endif
    const APlayerController* PC = Cast<APlayerController>(GetController());
    const bool bInPlayerView = PC && PC->GetViewTarget() == this && !Waiting();
    const FVector Right = FRotationMatrix(FRotator(0, GetControlRotation().Yaw, 0)).GetUnitAxis(EAxis::Y);
    const bool bDisableSway = bBentIn || BendAlpha > 0.01f;
    Footsteps.Step(bDisableSway ? 0.f : float(P.X - Previous.X), bDisableSway ? 0.f : float(P.Y - Previous.Y),
                   float(P.Z), float(Right.X), float(Right.Y), GetCharacterMovement()->IsMovingOnGround(),
                   !bDisableSway && bInPlayerView && !Previous.IsZero(), ABoothShow::Flashing(), Dt);
    const AShotsTable* T = AShotsTable::Get(this);
    const float SwayScale = FMath::Clamp(1.f - BendAlpha, 0.f, 1.f);
    const float Dr = (T ? T->Drunk : 0.f) * SwayScale, Back = (T ? T->HeadTilt : 0.f) * SwayScale;
    // drunk: the room leans and drifts, slowly, more with every shot (disabled while bent into console)
    Sway += Dt * (.55f + .25f * Dr);
    const float S1 = FMath::Sin(Sway * 1.0f), S2 = FMath::Sin(Sway * 1.73f + 1.1f),
                S3 = FMath::Sin(Sway * .61f + 2.3f), L = Dr * (.35f + .65f * Dr);
    // the bass, felt more than seen: a dip with every kick, a soft lean on the notes of the bassline, most in the
    // first bars of a drop (BoothShake.h)
    if (const ABoothDeck* D = ABoothDeck::Get(this))
    {
        FBoothHaptics::Tick(D->Now(), PC && PC->GetViewTarget() == this && !D->Audio->bMute.load() &&
                                          D->Audio->Volume.load() > 0.f && D->Audio->Master.load() > 0.f &&
                                          D->Thump > .02f);
        const int32 F = D->Audio->Lead;
        const float Bps = D->On[F] && D->On[F]->Bpm > 0
                              ? D->On[F]->Bpm / 60 * FMath::Max(.5f, D->Audio->Deck[F].Tempo.load())
                              : 2.1f;
#if !UE_BUILD_SHIPPING
        // In a silent empty-deck test only, feed the camera the same simulated
        // beat used by Booth.Moment. The packaged game always reads the deck.
        static const bool bProbe = FParse::Param(FCommandLine::Get(), TEXT("BoothPadProbe"));
        const ABoothShow* Preview = bProbe && !D->On[F] ? ABoothShow::Get(this) : nullptr;
        if (Preview && Preview->SongMoment().bPlaying)
        {
            const auto& M = Preview->SongMoment();
            Shake.Step(M, Bps, 1.f, BassShake, Dt);
            UE_LOG(LogBooth, Display, TEXT("ShakeProbe %.5f %.6f %.6f %.2f"), M.BeatsSinceDrop, Shake.Tilt,
                   FBoothShake::DropPulse(M.BeatsSinceDrop, Bps), BassShake);
        }
        else
#endif
        {
            Shake.Step(D->Now(), Bps, D->Thump, BassShake, Dt);
        }
    }
    else
        FBoothHaptics::Stop();
    const FVector StandLoc = FVector(P.X + Footsteps.DriftX, P.Y + Footsteps.DriftY,
                                     Footsteps.Z.Value + EyeHeight - 90 - Shake.Down + Footsteps.Up - Back * 3) +
                             Right * (Footsteps.Side + L * S3 * 5);
    const FQuat StandRot =
        (GetControlRotation() +
         FRotator(L * 2.2f * S2 + Back * 24 - Shake.Tilt + Footsteps.Pitch, L * 2.6f * S3, 0))
            .Quaternion() *
        FQuat(FRotator(0, 0, L * (5.5f * S1 + 1.5f * S2) + Footsteps.Roll + Shake.Tilt * .1f));

    if (bBentIn && Waiting())
        SetBentIn(false);
    BendAlpha = FMath::FInterpTo(BendAlpha, bBentIn ? 1.f : 0.f, Dt, 10.f);
    if (BendAlpha > 0.001f)
    {
        double Aspect = 16.0 / 9.0;
        if (UGameViewportClient* V = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
        {
            FVector2D ViewSize;
            V->GetViewportSize(ViewSize);
            if (ViewSize.X > 1.0 && ViewSize.Y > 1.0)
                Aspect = ViewSize.X / ViewSize.Y;
        }

        FVector GoalLoc = StandLoc;
        FQuat GoalRot = StandRot;
        float GoalFov = 76.f;
        if (const ABoothScreens* Sc = ABoothScreens::Get(this))
        {
            const FBox FocusBox = Sc->GetFocusBounds(ConsoleFocus);
            if (FocusBox.IsValid)
            {
                BoothConsoleMath::FBox3 MathBox;
                MathBox.Expand({FocusBox.Min.X, FocusBox.Min.Y, FocusBox.Min.Z});
                MathBox.Expand({FocusBox.Max.X, FocusBox.Max.Y, FocusBox.Max.Z});
                const BoothConsoleMath::FCameraPreset Preset = BoothConsoleMath::ComputeCameraPreset(
                    MathBox, Sc->ConsoleFrame, ConsoleFocus, 76.0, Aspect, FocusPan.X, FocusPan.Y);
                if (Preset.bValid)
                {
                    GoalLoc = FVector(Preset.Location.X, Preset.Location.Y, Preset.Location.Z);
                    const FVector Target(Preset.Target.X, Preset.Target.Y, Preset.Target.Z);
                    GoalRot = (Target - GoalLoc).ToOrientationQuat();
                    GoalFov = float(Preset.FovDeg);
                }
            }
            else
            {
                FVector Focus = !Sc->MixerTop.IsZero()
                                    ? Sc->MixerTop
                                    : (Sc->PlayerAnchor[0].IsSet() && Sc->PlayerAnchor[1].IsSet()
                                           ? (*Sc->PlayerAnchor[0] + *Sc->PlayerAnchor[1]) * 0.5
                                           : (Sc->MixerEdge.IsSet() ? *Sc->MixerEdge
                                                                    : (GetActorLocation() + GetActorForwardVector() * 45.0)));
                const FVector Front(Sc->ConsoleFrame.Front.X, Sc->ConsoleFrame.Front.Y, Sc->ConsoleFrame.Front.Z);
                const FVector Up(Sc->ConsoleFrame.Up.X, Sc->ConsoleFrame.Up.Y, Sc->ConsoleFrame.Up.Z);
                GoalLoc = Focus + Front * 46.0 + Up * 56.0;
                GoalRot = (Focus - GoalLoc).ToOrientationQuat();
            }
        }

        if (!bFocusCamPrimed)
        {
            FocusCamLoc = GoalLoc;
            FocusCamRot = GoalRot;
            FocusCamFov = GoalFov;
            bFocusCamPrimed = true;
        }
        else
        {
            FocusCamLoc = FMath::VInterpTo(FocusCamLoc, GoalLoc, Dt, 10.f);
            FocusCamRot = FMath::QInterpTo(FocusCamRot, GoalRot, Dt, 10.f);
            FocusCamFov = FMath::FInterpTo(FocusCamFov, GoalFov, Dt, 10.f);
        }

        const float Smooth = BendAlpha * BendAlpha * (3.f - 2.f * BendAlpha);
        Camera->SetWorldLocation(FMath::Lerp(StandLoc, FocusCamLoc, Smooth));
        Camera->SetWorldRotation(FQuat::Slerp(StandRot, FocusCamRot, Smooth));
    }
    else
    {
        bFocusCamPrimed = false;
        FocusCamFov = 76.f;
        Camera->SetWorldLocation(StandLoc);
        Camera->SetWorldRotation(StandRot);
    }
    FlashReflection(Dt, PC && PC->GetViewTarget() == this);
    ApplyLens(Dt, FMath::Lerp(88.f + L * 5.f * S3, FocusCamFov, BendAlpha), bInPlayerView);
    if (ABoothDeck* D = ABoothDeck::Get(this)) // louder, drier monitors when you stand at the decks
        D->Audio->Monitor = FMath::GetMappedRangeValueClamped(FVector2D(90, 420), FVector2D(1, 0.12),
                                                              FVector::Dist2D(P, D->GetActorLocation()));
}

static FAutoConsoleCommandWithWorldAndArgs GShake(
    TEXT("Booth.Shake"),
    TEXT(
        "Booth.Shake <x>: how much the bass moves your view. 0 not at all, 1 as built. Above 1.5 only the smaller hits still grow, the tilt stays within 0.30 degrees"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
        if (ABoothPlayer* P = Cast<ABoothPlayer>(UGameplayStatics::GetPlayerPawn(W, 0)))
        {
            if (A.Num())
                P->BassShake = FMath::Clamp(FCString::Atof(*A[0]), 0.f, 10.f);
            UE_LOG(LogBooth, Display, TEXT("Booth.Shake %.2f"), P->BassShake);
        }
    }));

#if !UE_BUILD_SHIPPING
void ABoothPlayer::Try(float Dt, const FVector& P)
{
    if (TryFor <= 0)
        return;
    const float Was = TryFor;
    TryFor -= Dt;
    Been += P;
    TryT -= Dt;
    if (TryT <= 0)
    {
        TryT = FMath::FRandRange(.4f, 3.f);
        TryTurn = FMath::FRandRange(0.f, 360.f);
    }
    GetCharacterMovement()->MaxWalkSpeed = 230;
    AddMovementInput(FRotator(0, TryTurn + 20 * FMath::Sin(TryT * 9), 0).Vector(), 1);
    if (FMath::FloorToInt(Was / 30) != FMath::FloorToInt(TryFor / 30) || TryFor <= 0)
        UE_LOG(LogBooth, Display, TEXT("Walk test, %.0f s left: been from %s to %s, mode %d"), TryFor,
               *Been.Min.ToString(), *Been.Max.ToString(), int32(GetCharacterMovement()->MovementMode));
    if (TryFor <= 0)
    {
        GetCharacterMovement()->MaxWalkSpeed = 160;
        Been = FBox(ForceInit);
    }
}

static FAutoConsoleCommandWithWorldAndArgs GTry(
    TEXT("Booth.WalkTest"), TEXT("Booth.WalkTest seconds"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
        if (ABoothPlayer* P = Cast<ABoothPlayer>(UGameplayStatics::GetPlayerPawn(W, 0)))
            P->TryFor = A.Num() ? FCString::Atof(*A[0]) : 60;
    }));
#endif
