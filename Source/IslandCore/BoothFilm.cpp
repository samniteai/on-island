#include "BoothFilm.h"
#include "BoothDeck.h"
#include "BoothFx.h"
#include "BoothPlayer.h"
#include "IslandCore.h"
#include "AudioMixerBlueprintLibrary.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "UnrealClient.h"

ABoothFilm::ABoothFilm()
{
    PrimaryActorTick.bCanEverTick = true;
}

void ABoothFilm::Roll(bool bLive)
{
    ABoothDeck* D = ABoothDeck::Get(this);
    APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
    if (!D || !PC || !Shots.Num())
        return;
    if (!Cam)
        Cam = GetWorld()->SpawnActor<ACameraActor>();
    Cam->GetCameraComponent()->bConstrainAspectRatio = false;
    PC->SetViewTarget(Cam);
    D->AddTickPrerequisiteActor(this);
    bSound = bLive;
    Frame = 0;
    Shot = -1;
    Last = From - 1;
    bRolling = true;
    D->Audio->Deck[D->Audio->Lead].bRun = true;
    D->Seek(From);
    D->FilmClock = bLive ? -1 : From;
    FApp::SetUseFixedTimeStep(false);
    if (bLive)
    {
        SoundFrom = From;
        UAudioMixerBlueprintLibrary::StartRecordingOutput(this, 0);
    }
    else
    {
        FApp::SetFixedDeltaTime(1.0 / Fps);
        FApp::SetUseFixedTimeStep(true);
    }
    UE_LOG(LogBooth, Display, TEXT("Filming %.1f to %.1f s, %s"), From, To,
           bLive ? TEXT("sound") : TEXT("pictures"));
}

void ABoothFilm::Cut()
{
    bRolling = false;
    if (ABoothDeck* D = ABoothDeck::Get(this))
        D->FilmClock = -1;
    if (bSound)
        UAudioMixerBlueprintLibrary::StopRecordingOutput(this, EAudioRecordingExportType::WavFile, TEXT("film"),
                                                         TEXT(""));
    FApp::SetUseFixedTimeStep(
        false); // always: left on, the game runs at double speed and the lights drift off the beat
    if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
        PC->SetViewTarget(PC->GetPawn());
    UE_LOG(LogBooth, Display, TEXT("Film done, %d frames"), Frame);
}

void ABoothFilm::EndPlay(const EEndPlayReason::Type Why)
{
    if (bRolling)
        Cut();
    Super::EndPlay(Why);
}

void ABoothFilm::Tick(float Dt)
{
    Super::Tick(Dt);
    if (!bRolling)
        return;
    ABoothDeck* D = ABoothDeck::Get(this);
    if (!D)
        return;
    const float T = bSound ? float(D->Audio->Position()) : From + float(Frame) / Fps;
    if (T >= To)
    {
        Cut();
        return;
    }
    if (!bSound)
        D->FilmClock = T;
    int32 I = 0;
    while (I + 1 < Shots.Num() && Shots[I + 1].Start <= T)
        ++I;
    const FFilmShot& S = Shots[I];
    const float End = I + 1 < Shots.Num() ? Shots[I + 1].Start : To;
    const float K = FMath::Clamp((T - S.Start) / FMath::Max(End - S.Start, .01f), 0.f, 1.f);
    const FVector A = FMath::Lerp(S.At, S.AtEnd, K), B = FMath::Lerp(S.Look, S.LookEnd, K);
    if (I != Shot)
    {
        Shot = I;
        if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
            if (PC->PlayerCameraManager)
                PC->PlayerCameraManager->SetGameCameraCutThisFrame();
    } // no smear across a cut
    Cam->SetActorLocationAndRotation(A, (B - A).Rotation());
    Cam->GetCameraComponent()->SetFieldOfView(S.Fov);
    for (float X : Smoke)
        if (Last < X && T >= X)
            for (TActorIterator<ASmokeCannon> C(GetWorld()); C; ++C)
                C->Fire();
    Last = T;
    if (!bSound)
        FScreenshotRequest::RequestScreenshot(Folder / FString::Printf(TEXT("f_%05d.png"), Frame), false, false);
    ++Frame;
}
