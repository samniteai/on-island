// Test versions only: records what the game plays, and what each part of the sound does before it is mixed.
// Booth.Hear seconds name. The console commands are in BoothHear.cpp
#pragma once
#include "CoreMinimal.h"
#include <atomic>
#if !UE_BUILD_SHIPPING
struct FBoothHear
{
    enum
    {
        Music,
        Crowd,
        Voice,
        Echo,
        Parts
    };

    static inline std::atomic<bool> bOn{false};
    static inline FCriticalSection Lock;
    static inline TArray<float> Part[Parts];

    static void Put(int32 P, const float* D, int32 N)
    {
        if (!bOn)
            return;
        FScopeLock L(&Lock);
        Part[P].Append(D, N);
    }
};
#endif
