#include "BoothPadDevice.h"

#if PLATFORM_MAC || defined(BOOTH_PAD_BENCH)
#if PLATFORM_MAC
#include "Mac/MacSystemIncludes.h"
#else
#import <AppKit/AppKit.h>
#endif
#import <GameController/GameController.h>
#import <CoreHaptics/CoreHaptics.h>
#include <atomic>
#include <chrono>

namespace BoothPadDevice
{
    using FClock = std::chrono::steady_clock;
    static std::atomic<EStatus> State(EStatus::Off);
    static std::atomic<unsigned> Session(0);
    static std::atomic<bool> Pending(false);

    // Main queue only below. Never retain a game object in an Apple callback.
    static unsigned Generation = 0;
    static GCController* Pad = nil;
    static CHHapticEngine* Motor = nil;
    static id<CHHapticPatternPlayer> Players[3] = {};
    static FClock::time_point RetryAt, StartDeadline;

    // The Unreal module uses manual Objective-C reference counting.
    template <typename T> static T Keep(T Value)
    {
#if !__has_feature(objc_arc)
        [Value retain];
#endif
        return Value;
    }
    template <typename T> static void Drop(T& Value)
    {
#if !__has_feature(objc_arc)
        [Value release];
#endif
        Value = nil;
    }

    static void Close(EStatus Reason)
    {
        ++Generation;
        Motor.stoppedHandler = ^(CHHapticEngineStoppedReason) {};
        Motor.resetHandler = ^{};
        for (auto& Player : Players)
        {
            [Player stopAtTime:CHHapticTimeImmediate error:nullptr];
            Drop(Player);
        }
        [Motor stopWithCompletionHandler:nil];
        Drop(Motor);
        Drop(Pad);
        RetryAt = Reason == EStatus::Retry ? FClock::now() + std::chrono::seconds(5) : FClock::time_point{};
        State.store(Reason);
    }

    static id<CHHapticPatternPlayer> MakePlayer(float Strength, float Edge, double Seconds)
    {
        CHHapticEventParameter* Level = [[CHHapticEventParameter alloc]
            initWithParameterID:CHHapticEventParameterIDHapticIntensity value:Strength];
        CHHapticEventParameter* Sharp = [[CHHapticEventParameter alloc]
            initWithParameterID:CHHapticEventParameterIDHapticSharpness value:Edge];
        CHHapticEvent* Event = [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous
            parameters:@[Level, Sharp] relativeTime:0. duration:Seconds];
        NSError* Issue = nil;
        CHHapticPattern* Pattern = [[CHHapticPattern alloc] initWithEvents:@[Event] parameters:@[] error:&Issue];
        id<CHHapticPatternPlayer> Result = Pattern ? Keep([Motor createPlayerWithPattern:Pattern error:&Issue]) : nil;
        Drop(Pattern);
        Drop(Event);
        Drop(Sharp);
        Drop(Level);
        return Result;
    }

    static void Interrupt(unsigned Ticket)
    {
        dispatch_async(dispatch_get_main_queue(), ^{
            if (Ticket == Generation) Close(EStatus::Retry);
        });
    }

    static void Begin(GCController* Device, GCHapticsLocality Where)
    {
        Pad = Keep(Device);
        Motor = Keep([Device.haptics createEngineWithLocality:Where]);
        if (!Motor) { Close(EStatus::Retry); return; }
        State.store(EStatus::Starting);
        StartDeadline = FClock::now() + std::chrono::seconds(4);
        const unsigned Ticket = ++Generation;
        Motor.playsHapticsOnly = YES;
        Motor.autoShutdownEnabled = NO;
        Motor.stoppedHandler = ^(CHHapticEngineStoppedReason) { Interrupt(Ticket); };
        Motor.resetHandler = ^{ Interrupt(Ticket); };
        [Motor startWithCompletionHandler:^(NSError* Issue) {
            const bool bStarted = Issue == nil;
            dispatch_async(dispatch_get_main_queue(), ^{
                if (Ticket != Generation) return;
                if (!bStarted) { Close(EStatus::Retry); return; }
                Players[0] = MakePlayer(.20f, .18f, .033);
                Players[1] = MakePlayer(.33f, .24f, .045);
                Players[2] = MakePlayer(.53f, .15f, .079);
                if (!Players[0] || !Players[1] || !Players[2]) { Close(EStatus::Retry); return; }
                State.store(EStatus::Ready);
            });
        }];
    }

    static void Update(ECue Cue, FClock::time_point Sent)
    {
        if (![NSApp isActive]) { Close(EStatus::Off); return; }
        if (FClock::now() < RetryAt) return;
        // A wired and a wireless controller can both be present. Prefer the
        // most recently used DualSense. Leave unrelated controllers untouched.
        GCController* Choice = nil;
        GCHapticsLocality Where = nil;
        bool bFound = false;
        for (GCController* Candidate in [GCController controllers])
        {
            if (![Candidate.extendedGamepad isKindOfClass:[GCDualSenseGamepad class]]) continue;
            bFound = true;
            NSSet<GCHapticsLocality>* Locations = Candidate.haptics.supportedLocalities;
            if ([Locations containsObject:GCHapticsLocalityDefault]) Where = GCHapticsLocalityDefault;
            else if ([Locations containsObject:GCHapticsLocalityHandles]) Where = GCHapticsLocalityHandles;
            else continue;
            Choice = Candidate;
            if (Choice == GCController.current) break;
        }
        if (!Choice)
        {
            const EStatus Reason = bFound ? EStatus::Unsupported : EStatus::Absent;
            if (State.load() != Reason) Close(Reason);
            return;
        }
        if (Choice != Pad)
        {
            if (Pad) Close(EStatus::Off);
            Begin(Choice, Where);
            return;
        }
        if (State.load() == EStatus::Starting)
        {
            if (FClock::now() > StartDeadline) Close(EStatus::Retry);
            return;
        }
        if (Cue == ECue::None || State.load() != EStatus::Ready ||
            FClock::now() - Sent > std::chrono::milliseconds(65)) return;
        NSError* Issue = nil;
        id<CHHapticPatternPlayer> Player = Players[static_cast<unsigned>(Cue) - 1];
        if (![Player startAtTime:CHHapticTimeImmediate error:&Issue]) Close(EStatus::Retry);
    }

    EStatus Status() { return State.load(); }

    void Submit(ECue Cue)
    {
        if (Pending.exchange(true)) return;
        const unsigned Token = Session.load();
        const auto Sent = FClock::now();
        dispatch_async(dispatch_get_main_queue(), ^{
            @autoreleasepool
            {
                Pending.store(false);
                if (Token == Session.load()) Update(Cue, Sent);
            }
        });
    }

    void Stop()
    {
        ++Session;
        dispatch_async(dispatch_get_main_queue(), ^{ Close(EStatus::Off); });
    }
}
#endif
