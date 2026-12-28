#pragma once
#include "IslandApple.h"

// Reads a rekordbox DJ_PLAYLISTS export. Never opens a track or updates the export.
// Returns an autoreleased { tracks, nodes, skipped } dictionary or nil on parse failure.
NSDictionary * _Nullable IslandReadXML(NSString * _Nonnull file);
