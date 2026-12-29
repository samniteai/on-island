// Test versions only: plays a list of console commands at set times and takes pictures, so the finished app can be
// checked without anyone at the keyboard. "On Island.app" -BoothScript=/path/list.txt     each line: <seconds after
// the start> <console command>, or "pic /path/picture.png", "look <yaw> <pitch>", "report", or "speed" (logs how
// fast it runs since the last time)
#include "CoreMinimal.h"
#if !UE_BUILD_SHIPPING
#include "BoothDeck.h"
#include "BoothIntro.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif
#include "BoothMidi.h"
#include "BoothMenu.h"
#include "BoothShots.h"
#include "BoothArrivalReview.h"
#include "IslandCore.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/App.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"
#include "Widgets/SViewport.h"
#if PLATFORM_MAC
#include "Mac/MacSystemIncludes.h"
#endif
// The computer's own pointer, moved and clicked for real, so the menus are tested the way a hand uses them. x and y
// are 0 to 1 across the game's picture Booth.Mouse at x y | click | down | up | wheel steps | say
static FAutoConsoleCommandWithWorldAndArgs GBoothMouse(
    TEXT("Booth.Mouse"), TEXT("Moves and clicks the real pointer"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
        FSlateApplication& App = FSlateApplication::Get();
        UGameViewportClient* V = W ? W->GetGameViewport() : nullptr;
        const TSharedPtr<SViewport> Pane = V ? V->GetGameViewportWidget() : nullptr;
        if (!Pane || !A.Num())
            return;
        const FGeometry& G = Pane->GetCachedGeometry();
#if PLATFORM_MAC
        // Dev-only cross-display check. Aim relative to the actual content view,
        // independent of the Slate coordinate transform that is under test.
        if ((A[0] == TEXT("display") && A.Num() == 2) || (A[0] == TEXT("local") && A.Num() == 3))
        {
            const int32 Index = A.Num() == 2 ? FCString::Atoi(*A[1]) : -1;
            const double X = FCString::Atod(*A[1]), Y = A.Num() > 2 ? FCString::Atod(*A[2]) : -1;
            dispatch_async(dispatch_get_main_queue(), ^{
              NSWindow* Win = [NSApp keyWindow];
              if (!Win || !Win.visible || !Win.contentView || !NSApp.active || !NSScreen.screens.count)
                  return;
              if (Index >= 0 && Index < int32(NSScreen.screens.count))
              {
                  const NSRect R = NSScreen.screens[Index].visibleFrame;
                  [Win setFrameOrigin:NSMakePoint(NSMidX(R) - NSWidth(Win.frame) / 2,
                                                  NSMidY(R) - NSHeight(Win.frame) / 2)];
              }
              else if (X > 0 && X < 1 && Y > 0 && Y < 1)
              {
                  NSView* View = Win.contentView;
                  const NSRect R = View.bounds;
                  const NSPoint P =
                      NSMakePoint(NSMinX(R) + X * NSWidth(R), NSMinY(R) + (View.flipped ? Y : 1 - Y) * NSHeight(R));
                  const NSPoint Desktop = [Win convertPointToScreen:[View convertPoint:P toView:nil]];
                  CGWarpMouseCursorPosition(
                      CGPointMake(Desktop.x, NSMaxY(NSScreen.screens.firstObject.frame) - Desktop.y));
              }
              UE_LOG(LogBooth, Display, TEXT("Test display %d scale %.1f window %.0f %.0f client %.0f %.0f"),
                     int32([NSScreen.screens indexOfObject:Win.screen]), Win.backingScaleFactor, NSMinX(Win.frame),
                     NSMinY(Win.frame), NSWidth(Win.contentView.bounds), NSHeight(Win.contentView.bounds));
            });
            return;
        }
#endif
        const auto Press = [](bool bDown) {
#if PLATFORM_MAC
            dispatch_async(dispatch_get_main_queue(), ^{
              NSWindow* Win = [NSApp keyWindow];
              if (!Win)
                  return;
              const NSPoint At = [Win convertPointFromScreen:[NSEvent mouseLocation]];
              NSEvent* E = [NSEvent mouseEventWithType:(bDown ? NSEventTypeLeftMouseDown : NSEventTypeLeftMouseUp)
                                              location:At
                                         modifierFlags:0
                                             timestamp:[[NSProcessInfo processInfo] systemUptime]
                                          windowNumber:[Win windowNumber]
                                               context:nil
                                           eventNumber:0
                                            clickCount:1
                                              pressure:1];
              [NSApp postEvent:E atStart:NO];
            });
#endif
        };
        if (A[0] == TEXT("at") && A.Num() > 2)
        {
            const FVector2D S(G.GetLocalSize()),
                To(G.LocalToAbsolute(FVector2D(S.X * FCString::Atof(*A[1]), S.Y * FCString::Atof(*A[2]))));
            App.GetPlatformCursor()->SetPosition(To.X, To.Y);
            App.OnMouseMove();
        }
        else if (A[0] == TEXT("click"))
        {
            Press(true);
            FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Press](float) {
                                                     Press(false);
                                                     return false;
                                                 }),
                                                 .08f);
        }
        else if (A[0] == TEXT("down"))
            Press(true);
        else if (A[0] == TEXT("up"))
            Press(false);
        else if (A[0] == TEXT("wheel") && A.Num() > 1)
            App.OnMouseWheel(FCString::Atof(*A[1]));
        APlayerController* C = W->GetFirstPlayerController();
        const FBoothMenu* M = ABoothHud::Menu(W);
        const FVector2D P = App.GetCursorPos(), O(G.AbsoluteToLocal(P)), S(G.GetLocalSize());
        int32 Vx = 0, Vy = 0;
        if (C)
            C->GetViewportSize(Vx, Vy);
        float Ex = -1, Ey = -1;
        const bool bE = C && C->GetMousePosition(Ex, Ey);
        const FRotator R = C ? C->GetControlRotation().GetNormalized() : FRotator::ZeroRotator;
        UE_LOG(
            LogBooth, Display,
            TEXT(
                "Mouse %s: pointer %.0f %.0f, on the picture %.3f %.3f, picture %d x %d, engine says %d %.0f %.0f | shown %d raw %d held %d capture mode %d active %d | look yaw %.1f pitch %.1f | %s"),
            *FString::Join(A, TEXT(" ")), P.X, P.Y, O.X / S.X, O.Y / S.Y, Vx, Vy, bE, Ex, Ey,
            C && C->ShouldShowMouseCursor(), App.IsUsingHighPrecisionMouseMovment(), Pane->HasMouseCapture(),
            int32(V->GetMouseCaptureMode()), App.IsActive(), R.Yaw, R.Pitch, M ? *M->State() : TEXT("-"));
    }));
static TAutoConsoleVariable<float> GBoothReviewFlight(TEXT("Booth.ReviewFlight"), -1.f,
                                                      TEXT("Preview a specific active intro time, -1 to resume."));
static FDelayedAutoRegisterHelper GBoothScript(EDelayedRegisterRunPhase::EndOfEngineInit, [] {
    FString File;
    if (!FParse::Value(FCommandLine::Get(), TEXT("BoothScript="), File))
        return;
    TArray<FString> Lines;
    if (!FFileHelper::LoadFileToStringArray(Lines, *File))
    {
        UE_LOG(LogBooth, Warning, TEXT("No script at %s"), *File);
        return;
    }
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
        [Lines, At = 0, Start = 0.0, ReviewClock = 0.0, Frames = 0, Slow = 0.f, Mark = 0.0](float Dt) mutable {
            const double Now = FPlatformTime::Seconds();
            if (!GEngine || !GEngine->GameViewport || !GEngine->GameViewport->GetWorld())
                return true;
            if (Start == 0)
                Start = Mark = Now;
            ++Frames;
            Slow = FMath::Max(Slow, Dt);
            static const bool bReview = FParse::Param(FCommandLine::Get(), TEXT("BoothReview"));
#if WITH_EDITOR
            if (bReview && GShaderCompilingManager && GShaderCompilingManager->IsCompiling())
                return true;
#endif
            ReviewClock += FMath::Min(Dt, .045f);
            for (; At < Lines.Num(); ++At)
            {
                FString When, What;
                if (!Lines[At].TrimStartAndEnd().Split(TEXT(" "), &When, &What))
                    continue;
                if ((bReview ? ReviewClock : Now - Start) < FCString::Atod(*When))
                    return true;
                if (What.StartsWith(TEXT("pic ")))
                    FScreenshotRequest::RequestScreenshot(What.Mid(4), true, false);
                else if (What.StartsWith(TEXT("recordfly ")))
                {
                    // Silent, frame-accurate review of the actual intro; no alternate camera.
                    const FString Dir = What.Mid(10).TrimStartAndEnd();
                    ABoothIntro* In = ABoothIntro::Get(GEngine->GameViewport->GetWorld());
                    if (!In || !In->bShowing || Dir.IsEmpty() || In->bFlying)
                        continue;
                    IFileManager::Get().MakeDirectory(*Dir, true);
                    FApp::SetFixedDeltaTime(1. / 30.);
                    FApp::SetUseFixedTimeStep(true);
                    In->Enter();
                    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
                        [Dir, Flight = TWeakObjectPtr<ABoothIntro>(In), Frame = 0](float) mutable {
                            if (!Flight.IsValid() || !Flight->bFlying)
                            {
                                FApp::SetUseFixedTimeStep(false);
                                UE_LOG(LogBooth, Display, TEXT("Recorded arrival %s, %d frames"), *Dir, Frame);
                                return false;
                            }
                            FScreenshotRequest::RequestScreenshot(
                                Dir / FString::Printf(TEXT("f_%04d.png"), Frame++), false, false);
                            return true;
                        }));
                }
                else if (What == TEXT("fly"))
                {
                    if (ABoothIntro* Flight = ABoothIntro::Get(GEngine->GameViewport->GetWorld()))
                        Flight->Enter();
                }
                else if (What.StartsWith(TEXT("look ")))
                {
                    FString Yaw, Pitch;
                    What.Mid(5).Split(TEXT(" "), &Yaw, &Pitch);
                    if (APlayerController* C = GEngine->GameViewport->GetWorld()->GetFirstPlayerController())
                        C->SetControlRotation(FRotator(FCString::Atof(*Pitch), FCString::Atof(*Yaw), 0));
                }
                else if (What == TEXT("report"))
                {
                    UWorld* W = GEngine->GameViewport->GetWorld();
                    const ABoothDeck* D = ABoothDeck::Get(W);
                    const UBoothMidi* M = W->GetSubsystem<UBoothMidi>();
                    UE_LOG(LogBooth, Display, TEXT("Report %s: volume %.2f front %d | %s | midi %s heard %d"),
                           *When, FApp::GetVolumeMultiplier(), FApp::HasFocus() ? 1 : 0,
                           D ? *D->Report() : TEXT("-"), M ? *M->Found : TEXT("-"), M ? M->Heard : 0);
                }
                else if (What == TEXT("speed"))
                {
                    UE_LOG(LogBooth, Display, TEXT("Speed: %.1f pictures a second, slowest %.0f ms"),
                           Frames / (Now - Mark), Slow * 1000);
                    Frames = 0;
                    Slow = 0;
                    Mark = Now;
                }
                else
                {
                    UE_LOG(LogBooth, Display, TEXT("Script %s: %s"), *When, *What);
                    GEngine->Exec(GEngine->GameViewport->GetWorld(), *What);
                }
                if (What.StartsWith(TEXT("pic ")))
                {
                    ++At;
                    return true;
                } // one picture a frame
            }
            return false;
        }));
});
#endif
