#pragma once
#include <atomic>
#include <cstddef>

#include <cstdint>
#include <functional>
#include <mutex>
#include <utility>
#include <vector>

namespace IslandAudio
{
    // One worker per deck. A newer request replaces the waiting one and asks
    // the running load to stop. Submit returns true when the caller must start
    // a worker that calls Drain.
    class FLoadQueue
    {
        std::mutex Lock;
        std::function<void()> Pending;
        bool Busy = false;
        std::atomic<bool> Stale{false};
        inline static thread_local const FLoadQueue* Current = nullptr;

    public:
        bool Submit(std::function<void()> Work)
        {
            std::lock_guard Guard(Lock);
            Pending = std::move(Work);
            if (Busy)
            {
                Stale.store(true);
                return false;
            }
            Busy = true;
            return true;
        }
        void Cancel()
        {
            std::lock_guard Guard(Lock);
            Pending = {};
            Stale.store(true);
        }
        static bool Cancelled() { return Current && Current->Stale.load(); }
        void Drain()
        {
            struct FRestore
            {
                const FLoadQueue* Saved;
                ~FRestore() { Current = Saved; }
            } Restore{Current};
            Current = this;
            for (;;)
            {
                std::function<void()> Work;
                {
                    std::lock_guard Guard(Lock);
                    if (!Pending)
                    {
                        Busy = false;
                        return;
                    }
                    Work.swap(Pending);
                    Stale.store(false);
                }
                Work();
            }
        }
    };
    // Local absolute path. Decode on a library worker before handing the
    // song to the audio thread. Both outputs are empty on failure.
    // Stereo is interleaved signed 16-bit PCM at 44100 Hz. Wave is a
    // sequence of low, mid, high bytes at 150 columns/sec for FBoothSong.
    bool Decode(const char* Utf8File, std::vector<int16_t>& Stereo, std::vector<uint8_t>& Wave);
    // Same decode, written straight into the song through Append.
    using FAppendPCM = const int16_t* (*)(void* Song, const int16_t* Samples, std::size_t Count,
                                          std::size_t Reserve);
    bool DecodeInto(const char* Utf8File, void* Song, FAppendPCM Append, std::vector<uint8_t>& Wave);
}
