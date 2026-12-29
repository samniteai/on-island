#include "BoothHaptics.h"

#if PLATFORM_MAC
#include "BoothPadPulse.h"
#include "BoothSong.h"
#include "IslandCore.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace BoothPadLive
{
    static TAutoConsoleVariable<int32> Enabled(
        TEXT("Booth.Haptics"), 1, TEXT("DualSense controller feedback when available. Set to 0 to disable."));
    static FBoothPadPulse Clock;
    static double NextProbe = 0.;
    static bool bActive = false;
    static BoothPadDevice::EStatus Previous = BoothPadDevice::EStatus::Off;
}

void FBoothHaptics::Tick(const FSongMoment& Moment, bool bAudible)
{
    namespace Live = BoothPadLive;
    static const bool bDisabled = FParse::Param(FCommandLine::Get(), TEXT("NoBoothHaptics"));
    if (bDisabled || Live::Enabled.GetValueOnGameThread() <= 0 || !bAudible || !Moment.bPlaying ||
        !FApp::HasFocus())
    {
        Stop();
        return;
    }
    Live::bActive = true;
    const double Now = FPlatformTime::Seconds();
    const auto Cue = Live::Clock.Step(Moment, Now);
    const auto State = BoothPadDevice::Status();
    if (State != Live::Previous)
    {
        Live::Previous = State;
        static const TCHAR* const Names[] = {TEXT("off"),
                                             TEXT("no DualSense"),
                                             TEXT("controller has no compatible actuator"),
                                             TEXT("starting controller engine"),
                                             TEXT("controller engine ready"),
                                             TEXT("controller unavailable, retrying")};
        UE_LOG(LogBooth, Display, TEXT("Booth haptics: %s"), Names[static_cast<unsigned>(State)]);
    }
    // Heartbeat supports hot plugging with no notification observer lifetime
    // or per-frame Objective-C calls. No queued playback during startup.
    if (Now >= Live::NextProbe || (Cue != BoothPadDevice::ECue::None && State == BoothPadDevice::EStatus::Ready))
    {
        Live::NextProbe = Now + 1.;
        BoothPadDevice::Submit(Cue);
    }
}

void FBoothHaptics::Stop()
{
    if (!BoothPadLive::bActive)
        return;
    BoothPadLive::bActive = false;
    BoothPadLive::Clock = {};
    BoothPadLive::NextProbe = 0.;
    BoothPadLive::Previous = BoothPadDevice::EStatus::Off;
    BoothPadDevice::Stop();
}
#else
void FBoothHaptics::Tick(const FSongMoment&, bool)
{
}

void FBoothHaptics::Stop()
{
}
#endif
