#pragma once

// Only these small messages cross from Unreal to the macOS main queue.
namespace BoothPadDevice
{
    enum class ECue : unsigned char
    {
        None,
        Beat,
        Accent,
        Drop
    };
    enum class EStatus : unsigned char
    {
        Off,
        Absent,
        Unsupported,
        Starting,
        Ready,
        Retry
    };

    EStatus Status();
    void Submit(ECue Cue);
    void Stop();
}
