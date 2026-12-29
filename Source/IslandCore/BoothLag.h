// How long the Mac takes to turn a piece of sound into something you hear: about 15 ms on its own speakers, 150 or
// more on Bluetooth headphones.
#pragma once
#include "CoreMinimal.h"
#include <atomic>

struct FBoothLag
{
    static inline std::atomic<double> Sound{.02};
    static void Look();
    static inline float Seen[3] = {};
}; // Seen: what the lamps are doing, for the test
