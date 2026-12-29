// A film camera inside the game. Give it a list of shots timed to the song; it saves every frame, however slow the
// computer is, and the game's own sound.
#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "BoothFilm.generated.h"

USTRUCT(BlueprintType)
struct FFilmShot
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Film")
    float Start = 0; // second in the song when this shot begins
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Film")
    FVector At = FVector::ZeroVector; // camera goes from At to AtEnd, looking from Look to LookEnd
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Film")
    FVector AtEnd = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Film")
    FVector Look = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Film")
    FVector LookEnd = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Film")
    float Fov = 75;
};

UCLASS()
class ABoothFilm : public AActor
{
    GENERATED_BODY()
public:
    ABoothFilm();
    virtual void Tick(float Dt) override;
    virtual void EndPlay(const EEndPlayReason::Type Why) override;
    /** bLive true: runs in real time and records the sound. False: saves the pictures, one song-frame at a time. */
    UFUNCTION(BlueprintCallable, Category = "Film")
    void Roll(bool bLive);
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Film")
    TArray<FFilmShot> Shots;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Film")
    TArray<float> Smoke;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Film")
    float From = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Film")
    float To = 10;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Film")
    int32 Fps = 30;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Film")
    FString Folder;
    UPROPERTY(BlueprintReadOnly, Category = "Film")
    int32 Frame = 0;
    UPROPERTY(BlueprintReadOnly, Category = "Film")
    bool bRolling = false;
    UPROPERTY(BlueprintReadOnly, Category = "Film")
    float SoundFrom = 0; // song second at which the recorded sound starts
private:
    void Cut();
    bool bSound = false;
    float Last = 0;
    int32 Shot = -1;
    UPROPERTY()
    TObjectPtr<class ACameraActor> Cam;
};
