#pragma once

// View-local fractions. The hardware cursor remains authoritative for hover.
// MissedClick requires both ends of an unconsumed click in this window.
enum class EIslandPointerSample
{
    Hover,
    Press,
    Release,
    MissedClick
};
bool IslandWindowPointer(void* Native, EIslandPointerSample Sample, double& X, double& Y);
void IslandStopWindowPointer();
