#pragma once
#if !UE_BUILD_SHIPPING
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

// Only for the offscreen dance study. Keep the normal player input and
// player camera in all other runs, including the packaged game.
static FAutoConsoleCommandWithWorldAndArgs GTidesView(
    TEXT("Booth.Riser"), TEXT("x y z yaw pitch fov, or no arguments to return to the booth"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W) {
        if (!W || !FParse::Param(FCommandLine::Get(), TEXT("DanceReview")))
            return;
        APlayerController* PC = W->GetFirstPlayerController();
        if (!PC)
            return;
        static TWeakObjectPtr<ACameraActor> Camera;
        if (!Args.Num())
        {
            if (PC->GetPawn())
                PC->SetViewTarget(PC->GetPawn());
            return;
        }
        if (Args.Num() != 6)
            return;
        if (!Camera.IsValid() || Camera->GetWorld() != W)
            Camera = W->SpawnActor<ACameraActor>();
        if (!Camera.IsValid())
            return;
        auto Num = [&Args](int32 K) {
            return FCString::Atof(*Args[K]);
        };
        Camera->SetActorLocationAndRotation(FVector(Num(0), Num(1), Num(2)), FRotator(Num(4), Num(3), 0));
        Camera->GetCameraComponent()->bConstrainAspectRatio = false;
        Camera->GetCameraComponent()->SetFieldOfView(Num(5));
        PC->SetViewTarget(Camera.Get());
        if (PC->PlayerCameraManager)
            PC->PlayerCameraManager->SetGameCameraCutThisFrame();
    }));
#endif
