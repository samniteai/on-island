#include "IslandCore.h"
#include "Modules/ModuleManager.h"
DEFINE_LOG_CATEGORY(LogBooth);

#if PLATFORM_MAC
#include "BoothMacGraphics.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "HAL/IConsoleManager.h"
#include "Mac/MacSystemIncludes.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"
#include "Mac/CocoaThread.h"
#include <atomic>

#if !UE_BUILD_SHIPPING
#include "DynamicResolutionState.h"
#include "DynamicRHI.h"
#include "GPUProfiler.h"
#include "RHIStats.h"
#include "RenderTimer.h"
#endif

namespace BoothMacGraphics
{
    static std::atomic<bool> Occluded{false};

    static void Set(const TCHAR* Key, float Value)
    {
        if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Key))
        {
            // Console variables files, command line, code and the live console
            // all take precedence. Don't trigger sinks on unchanged values.
            if ((Var->GetFlags() & ECVF_SetByMask) <= ECVF_SetByGameOverride &&
                !FMath::IsNearlyEqual(Var->GetFloat(), Value))
                Var->Set(Value, ECVF_SetByGameOverride);
        }
    }

    static float Read(const TCHAR* Key)
    {
        IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Key);
        return Var ? Var->GetFloat() : -1.f;
    }

#if !UE_BUILD_SHIPPING
    // Only opt-in review sessions collect game, render and GPU timing
    // samples. No render flushes, file writing or growing history.
    struct FWindow
    {
        double Last = 0., Start = 0.;
        TArray<float> Frames, Game, Render, GPU;
        FRHIGPUFrameTimeHistory::FState GPUTimings;
        int32 Hitches = 0, Disjoint = 0;

        void Frame(double Now)
        {
            if (!Last)
                Start = Last = Now;
            const float Ms = float((Now - Last) * 1000.);
            Last = Now;
            if (Ms <= 0)
                return;
            Hitches += Ms > 33.34f;
            Frames.Add(Ms);
            Game.Add(FPlatformTime::ToMilliseconds(GGameThreadTime));
            Render.Add(FPlatformTime::ToMilliseconds(GRenderThreadTime));
            // An independent read cursor on the same completed-frame history as
            // dynamic resolution. Polling the latest value would duplicate old
            // timings when no GPU frame has completed since the last game frame.
            uint64 Cycles = 0;
            using EResult = FRHIGPUFrameTimeHistory::EResult;
            for (auto R = GPUTimings.PopFrameCycles(Cycles); R != EResult::Empty;
                 R = GPUTimings.PopFrameCycles(Cycles))
            {
                Disjoint += R == EResult::Disjoint;
                if (Cycles)
                    GPU.Add(FPlatformTime::ToMilliseconds64(Cycles));
            }
            if (Now - Start < 5. && Frames.Num() < 4096)
                return;

            auto Summary = [](TArray<float>& Data) {
                if (Data.IsEmpty())
                    return FString(TEXT("n/a"));
                Data.Sort();
                auto P = [&Data](int Percent) {
                    return Data[(Data.Num() * Percent - 1) / 100];
                };
                return FString::Printf(TEXT("%.2f/%.2f/%.2f"), P(50), P(95), P(99));
            };
            const FPlatformMemoryStats Mem = FPlatformMemory::GetStats();
            FTextureMemoryStats Tex;
            RHIGetTextureMemoryStats(Tex);
            FDynamicResolutionStateInfos Dyn;
            GEngine->GetDynamicResolutionCurrentStateInfos(Dyn);
            const float Resolution =
                Dyn.Status == EDynamicResolutionStatus::Enabled
                    ? Dyn.ResolutionFractionApproximations[GDynamicPrimaryResolutionFraction] * 100.f
                    : -1.f;
            UE_LOG(
                LogBooth, Display,
                TEXT(
                    "MAC FRAMES n=%d fps=%.1f ms(p50/p95/p99) frame=%s game=%s render=%s gpu=%s gpuSamples=%d over33=%d primary=%.1f footprintMiB=%d streamingMiB=%d nonstreamingMiB=%d poolMiB=%d gpuDisjoint=%d"),
                Frames.Num(), Frames.Num() / (Now - Start), *Summary(Frames), *Summary(Game), *Summary(Render),
                *Summary(GPU), GPU.Num(), Hitches, Resolution, int32(Mem.UsedPhysical >> 20),
                int32(Tex.StreamingMemorySize >> 20), int32(Tex.NonStreamingMemorySize >> 20),
                int32(Tex.TexturePoolSize >> 20), Disjoint);
            Frames.Reset();
            Game.Reset();
            Render.Reset();
            GPU.Reset();
            Hitches = Disjoint = 0;
            Start = Now;
        }
    };
#endif
}

class FIslandCoreGameModule final : public FDefaultGameModuleImpl
{
public:
    virtual void StartupModule() override
    {
        FCoreDelegates::OnFEngineLoopInitComplete.AddRaw(this, &FIslandCoreGameModule::Ready);
    }

    virtual void ShutdownModule() override
    {
        FCoreDelegates::OnFEngineLoopInitComplete.RemoveAll(this);
        FCoreDelegates::OnEndFrame.RemoveAll(this);
    }

private:
    int32 GiB = 0;
    FIntPoint Active = FIntPoint::ZeroValue, Pending = FIntPoint::ZeroValue;
    double NextCheck = 0.;
    float OriginalCap = 0.f;
    int32 ExplicitCap = -1;
    bool bOffscreen = false;
    int32 OriginalPool = 0, OriginalTargets = 0;
    BoothMacGraphics::FHold Heat, Pressure;
#if !UE_BUILD_SHIPPING
    bool bTrace = false, bBaseline = false;
    BoothMacGraphics::FWindow Metrics;
#endif

    void Ready()
    {
        if (!FApp::IsGame() || IsRunningDedicatedServer() || !GEngine || !GDynamicRHI)
            return;
        GiB = int32(FPlatformMemory::GetConstants().TotalPhysicalGB);
        OriginalCap = GEngine->GetMaxFPS();
        OriginalPool = int32(BoothMacGraphics::Read(TEXT("r.Streaming.PoolSize")));
        OriginalTargets = int32(BoothMacGraphics::Read(TEXT("r.RenderTargetPoolMin")));
        bOffscreen = FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"));
        FParse::Value(FCommandLine::Get(), TEXT("BoothMaxFPS="), ExplicitCap);
#if !UE_BUILD_SHIPPING
        int32 Simulated = 0;
        if (FParse::Value(FCommandLine::Get(), TEXT("BoothMemoryGB="), Simulated) && Simulated > 0)
            GiB = Simulated;
        bBaseline = FParse::Param(FCommandLine::Get(), TEXT("BoothDefaultGraphics"));
        bTrace = FParse::Param(FCommandLine::Get(), TEXT("BoothGraphicsTrace"));
#endif
        BoothMacGraphics::LowPower = BoothMacGraphics::DefaultLowPower(GiB, ExplicitCap);
        const double Now = FPlatformTime::Seconds();
        BoothMacGraphics::TitleRate.Input(Now);
        Check(Now);
        FCoreDelegates::OnEndFrame.AddRaw(this, &FIslandCoreGameModule::EndFrame);
    }

    void EndFrame()
    {
        if (!GEngine)
            return;
        const double Now = FPlatformTime::Seconds();
        if (Now >= NextCheck)
            Check(Now);
        // No render thread sync. Only an actual occlusion counts. A visible
        // booth on another display keeps its full cadence when focus moves.
        const float Limit =
            BoothMacGraphics::Presentation(OriginalCap, ExplicitCap, Heat.Level, BoothMacGraphics::Occluded.load(),
                                           BoothMacGraphics::LowPower || BoothMacGraphics::TitleRate.Idle(Now));
        BoothMacGraphics::TitleRate.Drawn = false;
        if (!FMath::IsNearlyEqual(GEngine->GetMaxFPS(), Limit))
            GEngine->SetMaxFPS(Limit);
#if !UE_BUILD_SHIPPING
        if (bTrace)
            Metrics.Frame(Now);
#endif
    }

    void Check(double Now)
    {
        using namespace BoothMacGraphics;
        NextCheck = Now + 1.;
        if (!bOffscreen)
            dispatch_async(dispatch_get_main_queue(), ^{
              Occluded.store(NSApp && !(NSApp.occlusionState & NSApplicationOcclusionStateVisible));
            });
        if (!GEngine->GameViewport || !GEngine->GameViewport->Viewport)
            return;
        const FIntPoint Size = GEngine->GameViewport->Viewport->GetSizeXY();
        if (Size.X <= 0 || Size.Y <= 0)
            return;
        // Avoid reallocating scene buffers for every pixel of a resize drag.
        const bool Resize = Size != Active && (!Active.X || Size == Pending);
        Pending = Size;
        int32 Thermal = 0;
#if defined(__OBJC__)
        Thermal = int32([[NSProcessInfo processInfo] thermalState]);
#endif
        const int32 PreviousHeat = Heat.Level, PreviousPressure = Pressure.Level;
        Heat.Update(Now, FMath::Max(0, Thermal - 1), 30.);
        // UE already registers the Mac memory pressure dispatch sources.
        using EPressure = FGenericPlatformMemoryStats::EMemoryPressureStatus;
        const auto Signal = FPlatformMemory::MemoryPressureStatus;
        Pressure.Update(Now, Signal == EPressure::Critical ? 2 : Signal == EPressure::Warning ? 1 : 0, 60.);
        if (!Resize && Heat.Level == PreviousHeat && Pressure.Level == PreviousPressure)
            return;
        if (Resize)
            Active = Size;
        FProfile Plan = Profile(GiB, Active.X, Active.Y);
        AdjustCaches(Plan, OriginalPool, OriginalTargets, Pressure.Level);
#if !UE_BUILD_SHIPPING
        if (!bBaseline)
#endif
        {
            if (Resize)
            {
                // Update in a safe order even when going from 1080p to 6K.
                if (Plan.Floor < Read(TEXT("r.DynamicRes.MinScreenPercentage")))
                    Set(TEXT("r.DynamicRes.MinScreenPercentage"), Plan.Floor);
                Set(TEXT("r.DynamicRes.MaxScreenPercentage"), Plan.Ceiling);
                Set(TEXT("r.DynamicRes.MinScreenPercentage"), Plan.Floor);
                Set(TEXT("r.ScreenPercentage"), FMath::Min(80.f, Plan.Ceiling));
            }
            if (Resize || Pressure.Level != PreviousPressure)
            {
                Set(TEXT("r.Streaming.PoolSize"), Plan.PoolMB);
                Set(TEXT("r.RenderTargetPoolMin"), Plan.TargetsMB);
            }
            GEngine->SetMaxFPS(Presentation(OriginalCap, ExplicitCap, Heat.Level, Occluded.load(),
                                            LowPower || TitleRate.Idle(Now)));
        }
        UE_LOG(
            LogBooth, Display,
            TEXT(
                "MAC GRAPHICS memoryGiB=%d viewport=%dx%d primary=%.1f..%.1f poolMiB=%d targetCacheMiB=%d maxFPS=%.1f thermal=%d pressure=%d"),
            GiB, Active.X, Active.Y, Read(TEXT("r.DynamicRes.MinScreenPercentage")),
            Read(TEXT("r.DynamicRes.MaxScreenPercentage")), int32(Read(TEXT("r.Streaming.PoolSize"))),
            int32(Read(TEXT("r.RenderTargetPoolMin"))), Read(TEXT("t.MaxFPS")), Thermal, Pressure.Level);
    }
};

IMPLEMENT_PRIMARY_GAME_MODULE(FIslandCoreGameModule, IslandCore, "IslandCore");
#else
IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, IslandCore, "IslandCore");
#endif
