#include "IslandAudio.h"

#include "IslandApple.h"
#import <AudioToolbox/AudioToolbox.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <algorithm>
#include <cmath>

namespace IslandAudio {
namespace {
constexpr size_t Rate = 44100, FramesPerColumn = Rate / 150;
constexpr size_t MaxSeconds = 30 * 60, MaxSamples = MaxSeconds * Rate * 2;
constexpr UInt32 Chunk = 8192;

struct FAudioReader {
    ExtAudioFileRef File = nullptr;

    ~FAudioReader() {
        if (File)
            ExtAudioFileDispose(File);
    }

    FAudioReader() = default;
    FAudioReader(const FAudioReader&) = delete;
    FAudioReader& operator=(const FAudioReader&) = delete;
};

struct FSection {
    double B0, B1, B2, A1, A2, Z1 = 0, Z2 = 0;

    double Filter(double X) {
        const double Y = B0 * X + Z1;
        Z1 = B1 * X - A1 * Y + Z2;
        Z2 = B2 * X - A2 * Y;
        return Y;
    }
};

// Same third-order Butterworth filters and three peak scales as

void Columns(const int16_t* Stereo, size_t Samples, std::vector<uint8_t>& Wave) {
    FSection Low[] = {{2.8114883314746995e-6, 5.622976662949399e-6, 2.8114883314746995e-6, -.9719032383779096, 0},
                      {1, 1, 0, -1.9711083453750331, .97190886135457266}};
    FSection Mid[] = {
        {.0016574203282801485, .0033148406565602969, .0016574203282801485, -1.7272078352866298, .79448718721511469},
        {1, 0, -1, -1.7643528717858428, .7715800472108767},
        {1, -2, 1, -1.9744759653601931, .97533969123359421}};
    FSection High[] = {
        {.29451171721507524, .58902343443015048, .29451171721507524, .94281313488258411, .4850993361795245},
        {1, 0, -1, -.4115916540242549, -.21516392567316642},
        {1, -2, 1, -1.6953437284563657, .77068649836005376}};
    const size_t Count = std::max<size_t>(1, Samples / (2 * FramesPerColumn));
    Wave.resize(Count * 3);
    for (size_t C = 0, I = 0; C < Count; ++C) {
        if ((C & 63) == 0 && FLoadQueue::Cancelled()) {
            Wave.clear();
            return;
        }
        double Bass = 0, Body = 0, Air = 0;
        // Fold a partial final column into the preceding one as in reduceat.
        const size_t End = C + 1 == Count ? Samples : 2 * (C + 1) * FramesPerColumn;
        for (; I < End; I += 2) {
            const double Mono = (Stereo[I] + Stereo[I + 1]) / 65536.0;
            Bass = std::max(Bass, std::abs(Low[1].Filter(Low[0].Filter(Mono))));
            Body = std::max(Body, std::abs(Mid[2].Filter(Mid[1].Filter(Mid[0].Filter(Mono)))));
            Air = std::max(Air, std::abs(High[2].Filter(High[1].Filter(High[0].Filter(Mono)))));
        }
        Wave[3 * C] = uint8_t(std::min(125., 112 * Bass));
        Wave[3 * C + 1] = uint8_t(std::min(125., 169 * Body));
        Wave[3 * C + 2] = uint8_t(std::min(125., 113 * Air));
    }
}

bool Read(const char* Path, void* Song, FAppendPCM Append, std::vector<uint8_t>& Wave) {
    if (!Path || Path[0] != '/' || Path[1] == '/' || !Song || !Append)
        return false;
    NSString* Name = [NSString stringWithUTF8String:Path];
    if (!Name)
        return false;
    struct stat Info{};
    struct statfs Volume{};
    if (lstat(Path, &Info) || !S_ISREG(Info.st_mode) || Info.st_size <= 0 || (Info.st_flags & SF_DATALESS) ||
        statfs(Path, &Volume) || !(Volume.f_flags & MNT_LOCAL))
        return false;
    NSURL* URL = [NSURL fileURLWithPath:Name isDirectory:NO];
    FAudioReader Reader;
    if (ExtAudioFileOpenURL((__bridge CFURLRef)URL, &Reader.File) != noErr)
        return false;

    AudioStreamBasicDescription Source{};
    UInt32 Size = sizeof(Source);
    if (ExtAudioFileGetProperty(Reader.File, kExtAudioFileProperty_FileDataFormat, &Size, &Source) != noErr ||
        !(Source.mSampleRate >= 8000 && Source.mSampleRate <= 384000) || Source.mChannelsPerFrame == 0 ||
        Source.mChannelsPerFrame > 8)
        return false;
    SInt64 Frames = 0;
    size_t Capacity = 0, Used = 0;
    const int16_t* PCM = nullptr;
    Size = sizeof(Frames);
    if (ExtAudioFileGetProperty(Reader.File, kExtAudioFileProperty_FileLengthFrames, &Size, &Frames) == noErr &&
        Frames > 0) {
        const double Seconds = double(Frames) / Source.mSampleRate;
        if (Seconds > MaxSeconds + 1.)
            return false;
        Capacity = std::min(MaxSamples, (size_t(std::ceil(Seconds * Rate)) + Chunk) * 2);
    }
    AudioStreamBasicDescription Out{};
    Out.mFormatID = kAudioFormatLinearPCM;
    Out.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked | kAudioFormatFlagsNativeEndian;
    Out.mSampleRate = Rate;
    Out.mChannelsPerFrame = 2;
    Out.mFramesPerPacket = 1;
    Out.mBitsPerChannel = 16;
    Out.mBytesPerPacket = Out.mBytesPerFrame = 4;
    if (ExtAudioFileSetProperty(Reader.File, kExtAudioFileProperty_ClientDataFormat, sizeof(Out), &Out) != noErr)
        return false;

    int16_t Buffer[2 * Chunk];
    for (;;) {
        if (FLoadQueue::Cancelled())
            return false;
        UInt32 N = Chunk;
        AudioBufferList List{};
        List.mNumberBuffers = 1;
        List.mBuffers[0] = {2, sizeof(Buffer), Buffer};
        if (ExtAudioFileRead(Reader.File, &N, &List) != noErr || N > Chunk)
            return false;
        if (N == 0) {
            // A file can be moved, replaced or edited while the queue is
            // loading. Never publish a partial or mixed-version decode.
            struct stat End{};
            if (!Used || lstat(Path, &End) || End.st_dev != Info.st_dev || End.st_ino != Info.st_ino ||
                End.st_size != Info.st_size || End.st_mtimespec.tv_sec != Info.st_mtimespec.tv_sec ||
                End.st_mtimespec.tv_nsec != Info.st_mtimespec.tv_nsec)
                return false;
            Columns(PCM, Used, Wave);
            return !Wave.empty();
        }
        if (List.mBuffers[0].mDataByteSize < N * 4 || Used > MaxSamples - 2 * N)
            return false;
        // Some containers give no reliable frame count. Bound growth even
        // for those files and reject long songs instead of truncating them.
        Used += 2 * N;
        if (Used > Capacity)
            Capacity = std::min(MaxSamples, std::max(Used, Capacity * 2));
        PCM = Append(Song, Buffer, 2 * N, Capacity);
        if (!PCM)
            return false;
    }
}
}

bool DecodeInto(const char* Utf8File, void* Song, FAppendPCM Append, std::vector<uint8_t>& Wave) {
    Wave.clear();
    @autoreleasepool {
#if defined(__cpp_exceptions)
        try {
#endif
            return Read(Utf8File, Song, Append, Wave);
#if defined(__cpp_exceptions)
        } catch (...) {
            Wave.clear();
            return false;
        }
#endif
    }
}
bool Decode(const char* Utf8File, std::vector<int16_t>& Stereo, std::vector<uint8_t>& Wave) {
    Stereo.clear();
    const auto Append = [](void* Out, const int16_t* Samples, size_t Count, size_t Reserve) -> const int16_t* {
        auto& PCM = *static_cast<std::vector<int16_t>*>(Out);
        PCM.reserve(Reserve);
        PCM.insert(PCM.end(), Samples, Samples + Count);
        return PCM.data();
    };
    if (DecodeInto(Utf8File, &Stereo, Append, Wave))
        return true;
    Stereo.clear();
    return false;
}
}
