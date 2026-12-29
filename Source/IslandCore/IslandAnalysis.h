#pragma once
#include "IslandApple.h"

// Foundation can shorten an existing home but keep /private on a missing
// track. Compare these macOS aliases consistently without rewriting file URLs.
inline NSString* IslandRelocationKey(NSString* path) {
    if ([path hasPrefix:@"/private/var/"] || [path hasPrefix:@"/private/tmp/"])
        return [path substringFromIndex:@"/private".length];
    return path;
}

// Synchronous, read-only. Run on a worker with an autorelease pool.
// Each row has file, dat, title, artist, bpm and seconds. When readMetadata
// is NO, title is from the filename and seconds is a beat-grid estimate.
NSArray<NSDictionary*>* IslandScanAnalysis(NSString* analysisRoot, NSString* musicRoot, BOOL readMetadata);
// Each event is @[beatWithinBar, seconds]. Invalid or empty grids return @[].
NSArray* IslandGrid(NSString* datPath);
