#include "BoothLag.h"
#include "IslandCore.h"
#if PLATFORM_MAC
THIRD_PARTY_INCLUDES_START
#include <CoreAudio/CoreAudio.h>
THIRD_PARTY_INCLUDES_END

static UInt32 Ask(AudioObjectID Of, AudioObjectPropertySelector What, AudioObjectPropertyScope Side)
{
    const AudioObjectPropertyAddress A = {What, Side, kAudioObjectPropertyElementMain};
    UInt32 V = 0, Size = sizeof(V);
    return AudioObjectGetPropertyData(Of, &A, 0, nullptr, &Size, &V) == 0 ? V : 0;
}

void FBoothLag::Look()
{
    const AudioDeviceID D =
        Ask(kAudioObjectSystemObject, kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal);
    if (!D)
        return;
    const AudioObjectPropertyAddress R = {kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal,
                                          kAudioObjectPropertyElementMain},
                                     T = {kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput,
                                          kAudioObjectPropertyElementMain};
    Float64 Hz = 0;
    UInt32 Size = sizeof(Hz);
    if (AudioObjectGetPropertyData(D, &R, 0, nullptr, &Size, &Hz) || Hz < 8000)
        Hz = 48000;
    AudioStreamID S[8] = {};
    Size = sizeof(S);
    const UInt32 Stream = AudioObjectGetPropertyData(D, &T, 0, nullptr, &Size, S) == 0 && Size
                              ? Ask(S[0], kAudioStreamPropertyLatency, kAudioObjectPropertyScopeGlobal)
                              : 0;
    const double All = (Ask(D, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeOutput) +
                        Ask(D, kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeOutput) +
                        Ask(D, kAudioDevicePropertyBufferFrameSize, kAudioObjectPropertyScopeOutput) + Stream) /
                       Hz;
    if (FMath::Abs(All - Sound) > .004)
        UE_LOG(LogBooth, Display, TEXT("Sound output: %.0f ms behind"), All * 1000);
    Sound = FMath::Clamp(All, 0.0, .5);
}
#else
void FBoothLag::Look()
{
}
#endif
