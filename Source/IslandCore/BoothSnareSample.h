#pragma once
#include <cstdint>

// Silent slot. Supply your own mono PCM with one guard before and two after.
namespace BoothSnareSample
{
    inline constexpr int Rate = 44100, Length = 10248;
    inline constexpr std::int16_t Wave[Length + 3] = {};
}
