#pragma once
#include "IslandApple.h"

// Synchronous, read-only. Run on a worker with an autorelease pool.
// Each row has file, dat, title, artist, bpm and seconds. When readMetadata
// is NO, title is from the filename and seconds is a beat-grid estimate.
NSArray<NSDictionary*>* IslandScanAnalysis(NSString* analysisRoot, NSString* musicRoot, BOOL readMetadata);
// Each event is @[beatWithinBar, seconds]. Invalid or empty grids return @[].
NSArray* IslandGrid(NSString* datPath);
