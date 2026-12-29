#include "IslandLibrary.h"
#include "IslandApple.h"
#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

static void IslandChoose(std::function<void(std::string)> completion, IslandLibrary::Source source, bool drive) {
    using IslandLibrary::Source;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (source != Source::Rekordbox && source != Source::Local) {
            completion({});
            return;
        }
        NSOpenPanel* panel = [NSOpenPanel openPanel];
        if (drive) {
            panel.title = @"Connect a rekordbox USB drive";
            panel.message =
                @"Select your exported drive or its PIONEER folder. For playlists, cancel and choose the collection XML instead.";
            panel.allowedContentTypes = @[ UTTypeFolder ];
        } else if (source == Source::Rekordbox) {
            panel.title = @"Choose your rekordbox XML";
            panel.message =
                @"Select the .xml file you saved in rekordbox using File → Export Collection in xml format. Keep your music drive connected.";
            panel.allowedContentTypes = @[ UTTypeXML ];
        } else {
            panel.title = @"Choose a music folder";
            panel.message =
                @"The game checks audio files in this folder and its subfolders. Choose a folder with downloaded songs. Music stays on this Mac.";
            panel.allowedContentTypes = @[ UTTypeFolder ];
        }
        panel.prompt = @"Connect";
        panel.canChooseDirectories = drive || source != Source::Rekordbox;
        panel.canChooseFiles = !drive && source == Source::Rekordbox;
        panel.canCreateDirectories = NO;
        panel.allowsMultipleSelection = NO;
        void (^finished)(NSModalResponse) = ^(NSModalResponse response) {
            const char* path = response == NSModalResponseOK ? panel.URL.path.UTF8String : nullptr;
            const std::string choice = path ? path : "";
            // Let AppKit detach the sheet before a worker can trigger the
            // first privacy dialog. Cancel always releases the menu gate too.
            dispatch_async(dispatch_get_main_queue(), ^{
                completion(choice);
            });
        };
        NSWindow* owner = NSApp.mainWindow;
        if (owner && owner.isVisible && !owner.attachedSheet)
            [panel beginSheetModalForWindow:owner completionHandler:finished];
        else
            [panel beginWithCompletionHandler:finished];
    });
}

void IslandLibrary::Choose(std::function<void(std::string)> completion, Source source) {
    IslandChoose(completion, source, false);
}

void IslandLibrary::ChooseDrive(std::function<void(std::string)> completion) {
    IslandChoose(completion, Source::Rekordbox, true);
}

#if defined(PLATFORM_MAC) && PLATFORM_MAC
#include "Mac/CocoaThread.h"
#include "IslandPointer.h"

// Unreal queues Mac clicks before dispatching them to Slate. The desktop pointer
// may already have moved when Slate asks where the button went down. Only keep
// the latest gesture for this menu window. All access is on the Cocoa main thread.
namespace {
id IslandPressMonitor = nil;
NSInteger IslandMenuWindow = -1;
NSPoint IslandPressPoint, IslandReleasePoint;
double IslandPressTime = -1, IslandReleaseTime = -1;
bool IslandDragged = false;
}

void IslandStopWindowPointer() {
    MainThreadCall(^{
        if (IslandPressMonitor)
            [NSEvent removeMonitor:IslandPressMonitor];
        IslandPressMonitor = nil;
        IslandMenuWindow = -1;
        IslandPressTime = IslandReleaseTime = -1;
    });
}

// Window-local points keep the mouse and the game surface in the same coordinate
// system as the window moves between Retina and external displays. No global origin,
// backing-scale conversion or frame/title bar offset enters the hit test.
bool IslandWindowPointer(void* Native, EIslandPointerSample Sample, double& X, double& Y) {
    if (!Native)
        return false;
    __block NSPoint UV = NSMakePoint(-1, -1);
    __block bool Valid = false;
    MainThreadCall(^{
        NSWindow* Window = (__bridge NSWindow*)Native;
        NSView* View = Window.contentView;
        if (!View || ![Window isVisible] || [Window isMiniaturized] || Window.attachedSheet)
            return;
        const NSRect Bounds = View.bounds;
        if (NSWidth(Bounds) <= 0 || NSHeight(Bounds) <= 0)
            return;
        if (Window.windowNumber != IslandMenuWindow) {
            IslandMenuWindow = Window.windowNumber;
            IslandPressTime = IslandReleaseTime = -1;
        }
        if (!IslandPressMonitor) {
            const NSEventMask Mask =
                NSEventMaskLeftMouseDown | NSEventMaskLeftMouseUp | NSEventMaskLeftMouseDragged;
            IslandPressMonitor = [NSEvent
                addLocalMonitorForEventsMatchingMask:Mask
                                             handler:^NSEvent*(NSEvent* Event) {
                                                 if (Event.windowNumber != IslandMenuWindow ||
                                                     Event.window.attachedSheet) {
                                                     IslandPressTime = IslandReleaseTime = -1;
                                                 } else if (Event.type == NSEventTypeLeftMouseDown) {
                                                     IslandPressPoint = Event.locationInWindow;
                                                     IslandPressTime = NSProcessInfo.processInfo.systemUptime;
                                                     IslandReleaseTime = -1;
                                                     IslandDragged = false;
                                                 } else {
                                                     NSPoint P = Event.locationInWindow;
                                                     if (IslandPressTime >= 0 &&
                                                         hypot(P.x - IslandPressPoint.x, P.y - IslandPressPoint.y) >
                                                             4.0)
                                                         IslandDragged = true;
                                                     if (Event.type == NSEventTypeLeftMouseUp) {
                                                         IslandReleasePoint = P;
                                                         IslandReleaseTime = NSProcessInfo.processInfo.systemUptime;
                                                     }
                                                 }
                                                 return Event;
                                             }];
        }
        NSPoint Location = Window.mouseLocationOutsideOfEventStream;
        if (Sample != EIslandPointerSample::Hover) {
            const double Now = NSProcessInfo.processInfo.systemUptime;
            const bool Down = IslandPressTime >= 0 && Now - IslandPressTime < .4;
            const bool Up = IslandReleaseTime >= 0 && Now - IslandReleaseTime < .4;
            IslandPressTime = -1;
            if (Sample != EIslandPointerSample::Press)
                IslandReleaseTime = -1;
            if (Sample == EIslandPointerSample::MissedClick && (!Down || !Up || IslandDragged))
                return;
            if (Sample == EIslandPointerSample::Release) {
                if (Up)
                    Location = IslandReleasePoint;
            } else if (Down)
                Location = IslandPressPoint;
        }
        const NSPoint P = [View convertPoint:Location fromView:nil];
        UV.x = (P.x - NSMinX(Bounds)) / NSWidth(Bounds);
        UV.y = (P.y - NSMinY(Bounds)) / NSHeight(Bounds);
        if (![View isFlipped])
            UV.y = 1.0 - UV.y;
        Valid = true;
    });
    X = UV.x;
    Y = UV.y;
    return Valid;
}
#endif
