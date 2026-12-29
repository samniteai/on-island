// The start screen. The club goes on behind it, muffled like you're still on the street. One click and a drone
// flies through the room and lands in your own eyes, just as the drop hits.
#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "BoothIntro.generated.h"

class UCameraComponent;
class UArcadeBeep;

UCLASS()
class ABoothIntro : public AActor
{
    GENERATED_BODY()
public:
    ABoothIntro();
    virtual void BeginPlay() override;
    virtual void Tick(float Dt) override;
    static ABoothIntro* Get(const UObject* World);
    UFUNCTION(BlueprintCallable, Category = "Intro")
    void Enter();
    UPROPERTY(BlueprintReadOnly, Category = "Intro")
    bool bShowing = false; // start screen or drone, you're not in yet
    UPROPERTY(BlueprintReadOnly, Category = "Intro")
    bool bFlying = false;
    UPROPERTY(BlueprintReadOnly, Category = "Intro")
    float Clock = 0; // seconds on the start screen, then seconds into the flight
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Intro")
    TArray<FVector> Path; // where the drone goes
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Intro")
    TArray<FVector> Aim; // what it looks at, one for each point
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Intro")
    TArray<float> At; // when it gets there, seconds
    UPROPERTY(VisibleAnywhere, Category = "Intro")
    TObjectPtr<UCameraComponent> Camera;
    UPROPERTY(VisibleAnywhere, Category = "Intro")
    TObjectPtr<UArcadeBeep> Beeper; // the menu's sounds
    FVector RoofEye(float T) const;

    float Length() const { return At.Num() ? At.Last() + ExtraSweep : 0; }

    // A fast-forward cuts the picture immediately. The room fades from
    // its position at the click over the first part of the landing.
    float SkipFrom = -1.f;
    float BeforeSkip() const;
    float LensStart = 0.f;

    float LensEnd() const { return Length() - .05f; } // same instant the pose reaches the pawn
private:
    FVector HoverOffset = FVector::ZeroVector;
    float ExtraSweep = 0.f;
    bool bFugue = false, bGarden = false;
    int32 GardenShot = 0;
    int32 Passes = 0;
    bool bLaserFan = false;
    float PathClock(float T) const;
    float CrowdTurn() const;
    float LensBlend() const;
    void Pose(float T, FVector& Where, FVector& Look) const;
    void Finish();
    float Bank = 0, LastYaw = 0;
    bool bAsked = false;
};
