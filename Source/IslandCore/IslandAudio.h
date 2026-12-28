#pragma once

#include <cstdint>
#include <vector>

namespace IslandAudio
{
    // Local absolute path. Decode on a library worker before handing the
    // song to the audio thread. Both outputs are empty on failure.
    // Stereo is interleaved signed 16-bit PCM at 44100 Hz. Wave is a
    // sequence of low, mid, high bytes at 150 columns/sec for FBoothSong.
    bool Decode(const char* Utf8File, std::vector<int16_t>& Stereo, std::vector<uint8_t>& Wave);
}
