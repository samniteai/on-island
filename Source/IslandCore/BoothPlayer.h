// You. First person only: you never see who you are. WASD to walk, mouse to look, Space fires the smoke, E takes a
// shot.
#pragma once
#include "BoothShake.h"
#include "BoothGait.h"
#include "BoothConsoleMath.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameModeBase.h"
#include "InputActionValue.h"
#include "BoothPlayer.generated.h"

class UCameraComponent;
class UInputAction;
class UInputMappingContext;
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FBoothSmokePressed);

UCLASS()
class ABoothPlayer : public ACharacter
{
    GENERATED_BODY()
public:
    ABoothPlayer();
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void SetupPlayerInputComponent(UInputComponent* Input) override;
    virtual void PawnClientRestart() override;
    virtual void Tick(float Dt) override;
    FVector LensPoint(FVector Point, float Width, float Height) const;
    void LandingLens(class ABoothIntro& Intro, float Blend, bool bHandoff = false);
    UPROPERTY(BlueprintAssignable, Category = "Booth")
    FBoothSmokePressed OnSmoke;
    UPROPERTY(EditAnywhere, Category = "Booth")
    float EyeHeight = 168; // cm above the floor
    UPROPERTY(VisibleAnywhere, Category = "Booth")
    TObjectPtr<UCameraComponent> Camera;
    static constexpr float StartPitch = -17;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Booth")
    float BassShake = 1; // the decks and the crowd both in view. BassShake: how much the bass moves your view, 0
                         // not at all. Also Booth.Shake
    bool IsBentIn() const { return bBentIn; }
    float GetBendAlpha() const { return BendAlpha; }
    void SetBentIn(bool bOn);
    void ToggleBentIn();
    BoothConsoleMath::EConsoleFocus GetConsoleFocus() const { return ConsoleFocus; }
    void SetConsoleFocus(BoothConsoleMath::EConsoleFocus Focus);
    void CycleConsoleFocus(int32 Delta = 1);
    void AddFocusPan(FVector2D DeltaNorm);
    void ResetFocusPan() { FocusPan = FVector2D::ZeroVector; }
private:
    UPROPERTY()
    TObjectPtr<UInputMappingContext> Map;
    UPROPERTY()
    TObjectPtr<UInputAction> Move;
    UPROPERTY()
    TObjectPtr<UInputAction> Look;
    UPROPERTY()
    TObjectPtr<UInputAction> StickLook;
    UPROPERTY()
    TObjectPtr<UInputAction> Fast;
    UPROPERTY()
    TObjectPtr<UInputAction> Smoke;
    UPROPERTY()
    TObjectPtr<UInputAction> Play;
    UPROPERTY()
    TObjectPtr<UInputAction> Skip;
    UPROPERTY()
    TObjectPtr<UInputAction> Click;
    UPROPERTY()
    TObjectPtr<UInputAction> Use;
    UPROPERTY()
    TObjectPtr<UInputAction> One;
    UPROPERTY()
    TObjectPtr<UInputAction> Two;
    UPROPERTY()
    TObjectPtr<UInputAction> Swap;
    void MakeInput();
#if !UE_BUILD_SHIPPING
    void Try(float Dt, const FVector& P);
    float TryT = 0, TryTurn = 0;
    FBox Been = FBox(ForceInit);
    int32 Net = 0; // test: walks into everything
public:
    float TryFor = 0;

private:
#endif
    void DoMove(const FInputActionValue& V);
    void DoLook(const FInputActionValue& V);
    void DoStickLook(const FInputActionValue& V);
    void DoSkip(const FInputActionValue& V);
    void FastOn();
    void FastOff();
    void DoSmoke();
    void DoPlay();
    void DoClick();
    void DoUse();
    void DoOne();
    void DoTwo();
    void DoSwap();
    bool Waiting() const; // the start screen or the fly-in is still running
    FBoothGait Footsteps;
    TSharedPtr<class FBoothLensView, ESPMode::ThreadSafe> LensView;
    float WideTime = 1.f;
#if !UE_BUILD_SHIPPING
    bool bTracedBooth = false;
#endif
    void FinishVenue();
    void FlashReflection(float Dt, bool bAtBooth);
    TWeakObjectPtr<class UMaterialInstanceDynamic> MirrorLight;
    float MirrorFor = 0.f;
    TWeakObjectPtr<class UPlanarReflectionComponent> Mirror;
    void ApplyLens(float Dt, float BaseFov, bool bInBooth);
    float Sway = 0;
    FBoothShake Shake;
    FVector Safe = FVector::ZeroVector;
    bool bBentIn = false;
    float BendAlpha = 0.f;
    BoothConsoleMath::EConsoleFocus ConsoleFocus = BoothConsoleMath::EConsoleFocus::FullConsole;
    FVector2D FocusPan = FVector2D::ZeroVector;
    FVector FocusCamLoc = FVector::ZeroVector;
    FQuat FocusCamRot = FQuat::Identity;
    float FocusCamFov = 76.f;
    bool bFocusCamPrimed = false;
};

UCLASS()
class ABoothGameMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    ABoothGameMode();
};
