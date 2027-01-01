#include "BoothCueAudio.h"
#if PLATFORM_MAC
#include "IslandApple.h"
#import <AudioToolbox/AudioToolbox.h>
#import <CoreAudio/CoreAudio.h>
#import <CoreFoundation/CoreFoundation.h>
#include <mutex>

namespace BoothCueAudio
{
    namespace
    {
        std::mutex GStateMutex;
        AudioComponentInstance GCueUnit = nullptr;
        FCueRingBuffer GRing;
        std::atomic<bool> GRunning{false};
        int32_t GActiveMode = 0;
        std::string GActiveUid;
        int32_t GActiveRate = 48000;
        int32_t GActiveBuffer = 256;

        std::string CFStringToStd(CFStringRef Str)
        {
            if (!Str)
                return {};
            const CFIndex Len = CFStringGetLength(Str);
            const CFIndex MaxSize = CFStringGetMaximumSizeForEncoding(Len, kCFStringEncodingUTF8) + 1;
            std::string Out(static_cast<size_t>(MaxSize), '\0');
            if (CFStringGetCString(Str, Out.data(), MaxSize, kCFStringEncodingUTF8))
            {
                Out.resize(std::strlen(Out.c_str()));
                return Out;
            }
            return {};
        }

        int32_t CountOutputChannels(AudioDeviceID DevId)
        {
            AudioObjectPropertyAddress Addr = {
                kAudioDevicePropertyStreamConfiguration,
                kAudioDevicePropertyScopeOutput,
                kAudioObjectPropertyElementMain,
            };
            UInt32 Size = 0;
            if (AudioObjectGetPropertyDataSize(DevId, &Addr, 0, nullptr, &Size) != noErr || Size == 0)
                return 0;
            std::vector<uint8_t> Buf(Size);
            auto* List = reinterpret_cast<AudioBufferList*>(Buf.data());
            if (AudioObjectGetPropertyData(DevId, &Addr, 0, nullptr, &Size, List) != noErr)
                return 0;
            int32_t Total = 0;
            for (UInt32 I = 0; I < List->mNumberBuffers; ++I)
                Total += static_cast<int32_t>(List->mBuffers[I].mNumberChannels);
            return Total;
        }

        AudioDeviceID FindDeviceByUid(const std::string& Uid)
        {
            AudioObjectPropertyAddress Addr = {
                kAudioHardwarePropertyDevices,
                kAudioObjectPropertyScopeGlobal,
                kAudioObjectPropertyElementMain,
            };
            UInt32 Size = 0;
            if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &Addr, 0, nullptr, &Size) != noErr ||
                Size < sizeof(AudioDeviceID))
                return kAudioObjectUnknown;
            const size_t Count = Size / sizeof(AudioDeviceID);
            std::vector<AudioDeviceID> Devices(Count);
            if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &Addr, 0, nullptr, &Size, Devices.data()) !=
                noErr)
                return kAudioObjectUnknown;
            for (AudioDeviceID Id : Devices)
            {
                if (CountOutputChannels(Id) < 2)
                    continue;
                CFStringRef CfUid = nullptr;
                UInt32 UidSize = sizeof(CfUid);
                AudioObjectPropertyAddress UidAddr = {
                    kAudioDevicePropertyDeviceUID,
                    kAudioObjectPropertyScopeGlobal,
                    kAudioObjectPropertyElementMain,
                };
                if (AudioObjectGetPropertyData(Id, &UidAddr, 0, nullptr, &UidSize, &CfUid) == noErr && CfUid)
                {
                    const std::string ThisUid = CFStringToStd(CfUid);
                    CFRelease(CfUid);
                    if (ThisUid == Uid)
                        return Id;
                }
            }
            return kAudioObjectUnknown;
        }

        AudioDeviceID DefaultOutputDevice()
        {
            AudioDeviceID DevId = kAudioObjectUnknown;
            UInt32 Size = sizeof(DevId);
            AudioObjectPropertyAddress Addr = {
                kAudioHardwarePropertyDefaultOutputDevice,
                kAudioObjectPropertyScopeGlobal,
                kAudioObjectPropertyElementMain,
            };
            if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &Addr, 0, nullptr, &Size, &DevId) != noErr)
                return kAudioObjectUnknown;
            return DevId;
        }

        OSStatus CueRenderCallback(void*, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32,
                                   UInt32 InNumberFrames, AudioBufferList* IoData)
        {
            if (!IoData || IoData->mNumberBuffers == 0)
                return noErr;
            if (IoData->mNumberBuffers >= 2 && IoData->mBuffers[0].mData && IoData->mBuffers[1].mData)
            {
                GRing.Pop(static_cast<float*>(IoData->mBuffers[0].mData),
                          static_cast<float*>(IoData->mBuffers[1].mData), InNumberFrames);
            }
            else if (IoData->mBuffers[0].mData)
            {
                float* Out = static_cast<float*>(IoData->mBuffers[0].mData);
                const UInt32 Ch = IoData->mBuffers[0].mNumberChannels;
                if (Ch == 2)
                {
                    float TmpL[2048], TmpR[2048];
                    UInt32 Done = 0;
                    while (Done < InNumberFrames)
                    {
                        const UInt32 Step = (InNumberFrames - Done) < 2048 ? (InNumberFrames - Done) : 2048;
                        GRing.Pop(TmpL, TmpR, Step);
                        for (UInt32 I = 0; I < Step; ++I)
                        {
                            Out[(Done + I) * 2] = TmpL[I];
                            Out[(Done + I) * 2 + 1] = TmpR[I];
                        }
                        Done += Step;
                    }
                }
                else
                {
                    std::memset(Out, 0, IoData->mBuffers[0].mDataByteSize);
                }
            }
            return noErr;
        }

        void ShutdownLocked()
        {
            GRunning.store(false, std::memory_order_release);
            if (GCueUnit)
            {
                AudioOutputUnitStop(GCueUnit);
                AudioUnitUninitialize(GCueUnit);
                AudioComponentInstanceDispose(GCueUnit);
                GCueUnit = nullptr;
            }
            GRing.Clear();
            GActiveMode = 0;
            GActiveUid.clear();
        }
    }

    std::vector<FAudioDeviceDesc> ListOutputDevices()
    {
        std::vector<FAudioDeviceDesc> Result;
        AudioObjectPropertyAddress Addr = {
            kAudioHardwarePropertyDevices,
            kAudioObjectPropertyScopeGlobal,
            kAudioObjectPropertyElementMain,
        };
        UInt32 Size = 0;
        if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &Addr, 0, nullptr, &Size) != noErr ||
            Size < sizeof(AudioDeviceID))
            return Result;
        const size_t Count = Size / sizeof(AudioDeviceID);
        std::vector<AudioDeviceID> Devices(Count);
        if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &Addr, 0, nullptr, &Size, Devices.data()) != noErr)
            return Result;
        for (AudioDeviceID Id : Devices)
        {
            const int32_t OutCh = CountOutputChannels(Id);
            if (OutCh < 2)
                continue;
            FAudioDeviceDesc Desc;
            Desc.OutputChannels = OutCh;
            CFStringRef CfUid = nullptr;
            UInt32 PropSize = sizeof(CfUid);
            AudioObjectPropertyAddress UidAddr = {
                kAudioDevicePropertyDeviceUID,
                kAudioObjectPropertyScopeGlobal,
                kAudioObjectPropertyElementMain,
            };
            if (AudioObjectGetPropertyData(Id, &UidAddr, 0, nullptr, &PropSize, &CfUid) == noErr && CfUid)
            {
                Desc.Uid = CFStringToStd(CfUid);
                CFRelease(CfUid);
            }
            CFStringRef CfName = nullptr;
            PropSize = sizeof(CfName);
            AudioObjectPropertyAddress NameAddr = {
                kAudioObjectPropertyName,
                kAudioObjectPropertyScopeGlobal,
                kAudioObjectPropertyElementMain,
            };
            if (AudioObjectGetPropertyData(Id, &NameAddr, 0, nullptr, &PropSize, &CfName) == noErr && CfName)
            {
                Desc.Name = CFStringToStd(CfName);
                CFRelease(CfName);
            }
            if (!Desc.Uid.empty())
                Result.push_back(std::move(Desc));
        }
        return Result;
    }

    bool Configure(int32_t Mode, const std::string& DeviceUid, int32_t SampleRate, int32_t BufferFrames)
    {
        std::lock_guard<std::mutex> Lock(GStateMutex);
        if (Mode <= 0)
        {
            ShutdownLocked();
            return true;
        }
        if (GCueUnit && GActiveMode == Mode && GActiveUid == DeviceUid && GActiveRate == SampleRate &&
            GActiveBuffer == BufferFrames)
            return true;

        ShutdownLocked();

        AudioDeviceID DevId = DeviceUid.empty() ? DefaultOutputDevice() : FindDeviceByUid(DeviceUid);
        if (DevId == kAudioObjectUnknown)
            DevId = DefaultOutputDevice();
        if (DevId == kAudioObjectUnknown)
            return false;

        const int32_t OutCh = CountOutputChannels(DevId);
        if (Mode == 2 && OutCh < 4)
            return false;

        AudioComponentDescription Desc = {};
        Desc.componentType = kAudioUnitType_Output;
        Desc.componentSubType = kAudioUnitSubType_HALOutput;
        Desc.componentManufacturer = kAudioUnitManufacturer_Apple;

        AudioComponent Comp = AudioComponentFindNext(nullptr, &Desc);
        if (!Comp || AudioComponentInstanceNew(Comp, &GCueUnit) != noErr || !GCueUnit)
            return false;

        if (AudioUnitSetProperty(GCueUnit, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, &DevId,
                                 sizeof(DevId)) != noErr)
        {
            ShutdownLocked();
            return false;
        }

        // Request low-latency buffer frame size (best-effort)
        UInt32 ReqFrames = static_cast<UInt32>(BufferFrames > 64 ? BufferFrames : 256);
        AudioObjectPropertyAddress BufAddr = {
            kAudioDevicePropertyBufferFrameSize,
            kAudioDevicePropertyScopeOutput,
            kAudioObjectPropertyElementMain,
        };
        AudioObjectSetPropertyData(DevId, &BufAddr, 0, nullptr, sizeof(ReqFrames), &ReqFrames);

        // Non-interleaved float32 stereo input to AUHAL
        AudioStreamBasicDescription Asbd = {};
        Asbd.mSampleRate = SampleRate > 8000 ? static_cast<Float64>(SampleRate) : 48000.0;
        Asbd.mFormatID = kAudioFormatLinearPCM;
        Asbd.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved;
        Asbd.mFramesPerPacket = 1;
        Asbd.mChannelsPerFrame = 2;
        Asbd.mBitsPerChannel = 32;
        Asbd.mBytesPerPacket = 4;
        Asbd.mBytesPerFrame = 4;

        if (AudioUnitSetProperty(GCueUnit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &Asbd,
                                 sizeof(Asbd)) != noErr)
        {
            ShutdownLocked();
            return false;
        }

        // For 4-channel split (Mode == 2), route stereo cue to hardware channels 3 & 4 (indices 2 & 3)
        if (Mode == 2 && OutCh >= 4)
        {
            std::vector<SInt32> ChannelMap(static_cast<size_t>(OutCh), -1);
            ChannelMap[2] = 0; // Hardware Ch 3 <- Cue L
            ChannelMap[3] = 1; // Hardware Ch 4 <- Cue R
            AudioUnitSetProperty(GCueUnit, kAudioOutputUnitProperty_ChannelMap, kAudioUnitScope_Output, 0,
                                 ChannelMap.data(), static_cast<UInt32>(ChannelMap.size() * sizeof(SInt32)));
        }

        AURenderCallbackStruct Cb = {};
        Cb.inputProc = CueRenderCallback;
        Cb.inputProcRefCon = nullptr;
        if (AudioUnitSetProperty(GCueUnit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &Cb,
                                 sizeof(Cb)) != noErr)
        {
            ShutdownLocked();
            return false;
        }

        if (AudioUnitInitialize(GCueUnit) != noErr || AudioOutputUnitStart(GCueUnit) != noErr)
        {
            ShutdownLocked();
            return false;
        }

        GActiveMode = Mode;
        GActiveUid = DeviceUid;
        GActiveRate = SampleRate;
        GActiveBuffer = BufferFrames;
        GRunning.store(true, std::memory_order_release);
        return true;
    }

    void Shutdown()
    {
        std::lock_guard<std::mutex> Lock(GStateMutex);
        ShutdownLocked();
    }

    bool IsRunning()
    {
        return GRunning.load(std::memory_order_acquire);
    }

    void PushCueAudio(const float* InterleavedStereo, uint32_t Frames)
    {
        if (!GRunning.load(std::memory_order_acquire) || !InterleavedStereo || Frames == 0)
            return;
        GRing.Push(InterleavedStereo, Frames);
    }
}
#else
namespace BoothCueAudio
{
    std::vector<FAudioDeviceDesc> ListOutputDevices() { return {}; }
    bool Configure(int32_t, const std::string&, int32_t, int32_t) { return false; }
    void Shutdown() {}
    bool IsRunning() { return false; }
    void PushCueAudio(const float*, uint32_t) {}
}
#endif
