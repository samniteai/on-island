#include "BoothCueAudio.h"

namespace BoothCueAudio
{
    namespace
    {
        FProducerGate GProducerGate;
        std::atomic<int32_t> GToneTarget{0};
        std::atomic<int32_t> GToneRemain{0};
        double GTonePhase = 0.0;
        int32_t GToneTotal = 72000;
    }

    void ClaimProducer(const void* Producer)
    {
        GProducerGate.Claim(Producer);
    }

    void ReleaseProducer(const void* Producer)
    {
        GProducerGate.Release(Producer);
    }

    bool IsProducer(const void* Producer)
    {
        return GProducerGate.IsOwner(Producer);
    }

    bool TryEnterProducer(const void* Producer)
    {
        return GProducerGate.TryEnter(Producer);
    }

    void LeaveProducer()
    {
        GProducerGate.Leave();
    }

    void TriggerTestTone(int32_t Target)
    {
        if (Target <= 0 || Target > 2)
        {
            GToneTarget.store(0, std::memory_order_release);
            GToneRemain.store(0, std::memory_order_release);
            return;
        }
        GToneTarget.store(Target, std::memory_order_release);
        GToneRemain.store(72000, std::memory_order_release); // ~1.5 s at 48 kHz
    }

    int32_t ActiveTestTone()
    {
        return GToneRemain.load(std::memory_order_acquire) > 0 ? GToneTarget.load(std::memory_order_acquire) : 0;
    }

    void MixTestTone(float* MasterInterleaved, float* CueInterleaved, uint32_t Frames, int32_t SampleRate)
    {
        int32_t Rem = GToneRemain.load(std::memory_order_acquire);
        if (Rem <= 0 || Frames == 0)
            return;
        const int32_t Target = GToneTarget.load(std::memory_order_acquire);
        if (Target != 1 && Target != 2)
            return;
        float* Dest = (Target == 1) ? MasterInterleaved : CueInterleaved;
        const double Rate = SampleRate > 8000 ? static_cast<double>(SampleRate) : 48000.0;
        const double Freq = (Target == 1) ? 440.0 : 660.0; // A4 on Master, E5 on Headphones/Cue
        const double Inc = 2.0 * 3.14159265358979323846 * Freq / Rate;
        const int32_t Step = static_cast<int32_t>(Frames) < Rem ? static_cast<int32_t>(Frames) : Rem;
        for (int32_t I = 0; I < Step; ++I)
        {
            const int32_t Pos = GToneTotal - (Rem - I);
            const float FadeIn = Pos < 960 ? (static_cast<float>(Pos) / 960.f) : 1.f;
            const float FadeOut = (Rem - I) < 2400 ? (static_cast<float>(Rem - I) / 2400.f) : 1.f;
            const float S = 0.22f * FadeIn * FadeOut * static_cast<float>(std::sin(GTonePhase));
            GTonePhase += Inc;
            if (GTonePhase > 6.28318530717958647692)
                GTonePhase -= 6.28318530717958647692;
            if (Dest)
            {
                Dest[I * 2] = std::max(-1.f, std::min(1.f, Dest[I * 2] + S));
                Dest[I * 2 + 1] = std::max(-1.f, std::min(1.f, Dest[I * 2 + 1] + S));
            }
        }
        const int32_t NextRem = Rem - Step;
        GToneRemain.store(NextRem > 0 ? NextRem : 0, std::memory_order_release);
        if (NextRem <= 0)
            GToneTarget.store(0, std::memory_order_release);
    }
}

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
        AudioComponentInstance GMasterUnit = nullptr;
        AudioComponentInstance GSplitUnit = nullptr;
        FCueRingBuffer GCueRing;
        FCueRingBuffer GMasterRing;
        FQuadRingBuffer GSplitRing;
        std::atomic<bool> GCueRunning{false};
        std::atomic<bool> GMasterExternal{false};
        std::atomic<bool> GSplitActive{false};
        int32_t GActiveMode = 0;
        std::string GActiveMasterUid;
        std::string GActiveCueUid;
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

        AudioDeviceID FindDeviceByUid(const std::string& Uid, int32_t MinChannels = 2)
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
                if (CountOutputChannels(Id) < MinChannels)
                    continue;
                if (Uid.empty())
                    return Id;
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

        OSStatus StereoRenderCallback(void* RefCon, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32,
                                      UInt32 InNumberFrames, AudioBufferList* IoData)
        {
            auto* Ring = static_cast<FCueRingBuffer*>(RefCon);
            if (!Ring || !IoData || IoData->mNumberBuffers == 0)
                return noErr;
            if (IoData->mNumberBuffers >= 2 && IoData->mBuffers[0].mData && IoData->mBuffers[1].mData)
            {
                Ring->Pop(static_cast<float*>(IoData->mBuffers[0].mData),
                          static_cast<float*>(IoData->mBuffers[1].mData), InNumberFrames);
            }
            else if (IoData->mBuffers[0].mData)
            {
                float* Out = static_cast<float*>(IoData->mBuffers[0].mData);
                if (IoData->mBuffers[0].mNumberChannels == 2)
                {
                    float TmpL[2048], TmpR[2048];
                    UInt32 Done = 0;
                    while (Done < InNumberFrames)
                    {
                        const UInt32 Step = (InNumberFrames - Done) < 2048 ? (InNumberFrames - Done) : 2048;
                        Ring->Pop(TmpL, TmpR, Step);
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

        OSStatus SplitRenderCallback(void*, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32,
                                     UInt32 InNumberFrames, AudioBufferList* IoData)
        {
            if (!IoData || IoData->mNumberBuffers < 4)
                return noErr;
            auto* MstL = static_cast<float*>(IoData->mBuffers[0].mData);
            auto* MstR = static_cast<float*>(IoData->mBuffers[1].mData);
            auto* CueL = static_cast<float*>(IoData->mBuffers[2].mData);
            auto* CueR = static_cast<float*>(IoData->mBuffers[3].mData);
            if (MstL && MstR && CueL && CueR)
                GSplitRing.Pop(MstL, MstR, CueL, CueR, InNumberFrames);
            return noErr;
        }

        void DisposeUnit(AudioComponentInstance& Unit)
        {
            if (Unit)
            {
                AudioOutputUnitStop(Unit);
                AudioUnitUninitialize(Unit);
                AudioComponentInstanceDispose(Unit);
                Unit = nullptr;
            }
        }

        void ShutdownLocked(bool bPreserveProducer)
        {
            GCueRunning.store(false, std::memory_order_seq_cst);
            GMasterExternal.store(false, std::memory_order_seq_cst);
            GSplitActive.store(false, std::memory_order_seq_cst);
            const void* SavedProducer = GProducerGate.Pause();
            DisposeUnit(GCueUnit);
            DisposeUnit(GMasterUnit);
            DisposeUnit(GSplitUnit);
            GCueRing.Clear();
            GMasterRing.Clear();
            GSplitRing.Clear();
            GActiveMode = 0;
            GActiveMasterUid.clear();
            GActiveCueUid.clear();
            if (bPreserveProducer)
                GProducerGate.Resume(SavedProducer);
        }

        AudioComponentInstance StartHalUnit(AudioDeviceID DevId, int32_t Channels, int32_t SampleRate,
                                            int32_t BufferFrames, AURenderCallback Callback, void* RefCon)
        {
            AudioComponentDescription Desc = {};
            Desc.componentType = kAudioUnitType_Output;
            Desc.componentSubType = kAudioUnitSubType_HALOutput;
            Desc.componentManufacturer = kAudioUnitManufacturer_Apple;
            AudioComponent Comp = AudioComponentFindNext(nullptr, &Desc);
            AudioComponentInstance Unit = nullptr;
            if (!Comp || AudioComponentInstanceNew(Comp, &Unit) != noErr || !Unit)
                return nullptr;

            if (AudioUnitSetProperty(Unit, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, &DevId,
                                     sizeof(DevId)) != noErr)
            {
                DisposeUnit(Unit);
                return nullptr;
            }

            UInt32 ReqFrames = static_cast<UInt32>(BufferFrames > 64 ? BufferFrames : 256);
            AudioObjectPropertyAddress BufAddr = {
                kAudioDevicePropertyBufferFrameSize,
                kAudioDevicePropertyScopeOutput,
                kAudioObjectPropertyElementMain,
            };
            AudioObjectSetPropertyData(DevId, &BufAddr, 0, nullptr, sizeof(ReqFrames), &ReqFrames);

            AudioStreamBasicDescription Asbd = {};
            Asbd.mSampleRate = SampleRate > 8000 ? static_cast<Float64>(SampleRate) : 48000.0;
            Asbd.mFormatID = kAudioFormatLinearPCM;
            Asbd.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved;
            Asbd.mFramesPerPacket = 1;
            Asbd.mChannelsPerFrame = static_cast<UInt32>(Channels);
            Asbd.mBitsPerChannel = 32;
            Asbd.mBytesPerPacket = 4;
            Asbd.mBytesPerFrame = 4;

            if (AudioUnitSetProperty(Unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &Asbd,
                                     sizeof(Asbd)) != noErr)
            {
                DisposeUnit(Unit);
                return nullptr;
            }

            const int32_t OutCh = CountOutputChannels(DevId);
            if (Channels == 4 && OutCh >= 4)
            {
                std::vector<SInt32> Map(static_cast<size_t>(OutCh), -1);
                Map[0] = 0; // Hardware Ch 1 <- Master L
                Map[1] = 1; // Hardware Ch 2 <- Master R
                Map[2] = 2; // Hardware Ch 3 <- Cue L
                Map[3] = 3; // Hardware Ch 4 <- Cue R
                AudioUnitSetProperty(Unit, kAudioOutputUnitProperty_ChannelMap, kAudioUnitScope_Output, 0, Map.data(),
                                     static_cast<UInt32>(Map.size() * sizeof(SInt32)));
            }

            AURenderCallbackStruct Cb = {};
            Cb.inputProc = Callback;
            Cb.inputProcRefCon = RefCon;
            if (AudioUnitSetProperty(Unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &Cb,
                                     sizeof(Cb)) != noErr)
            {
                DisposeUnit(Unit);
                return nullptr;
            }

            if (AudioUnitInitialize(Unit) != noErr || AudioOutputUnitStart(Unit) != noErr)
            {
                DisposeUnit(Unit);
                return nullptr;
            }
            return Unit;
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

    bool Configure(int32_t Mode, const std::string& MasterDeviceUid, const std::string& CueDeviceUid,
                   int32_t SampleRate, int32_t BufferFrames)
    {
        std::lock_guard<std::mutex> Lock(GStateMutex);
        if (Mode <= 0)
        {
            ShutdownLocked(true);
            return true;
        }
        if (GActiveMode == Mode && GActiveMasterUid == MasterDeviceUid && GActiveCueUid == CueDeviceUid &&
            GActiveRate == SampleRate && GActiveBuffer == BufferFrames && (GCueUnit || GSplitUnit))
            return true;

        ShutdownLocked(true);

        if (Mode == 2)
        {
            // Single-clock 4-channel split: Ch 1-2 Master, Ch 3-4 Cue on the same hardware device
            AudioDeviceID DevId = !MasterDeviceUid.empty() ? FindDeviceByUid(MasterDeviceUid, 4) : kAudioObjectUnknown;
            if (DevId == kAudioObjectUnknown && !CueDeviceUid.empty())
                DevId = FindDeviceByUid(CueDeviceUid, 4);
            if (DevId == kAudioObjectUnknown)
                DevId = FindDeviceByUid("", 4);
            if (DevId == kAudioObjectUnknown)
                return false;

            GSplitUnit = StartHalUnit(DevId, 4, SampleRate, BufferFrames, SplitRenderCallback, nullptr);
            if (!GSplitUnit)
                return false;

            GActiveMode = Mode;
            GActiveMasterUid = MasterDeviceUid;
            GActiveCueUid = CueDeviceUid;
            GActiveRate = SampleRate;
            GActiveBuffer = BufferFrames;
            GSplitActive.store(true, std::memory_order_seq_cst);
            GMasterExternal.store(true, std::memory_order_seq_cst);
            GCueRunning.store(true, std::memory_order_seq_cst);
            return true;
        }

        if (Mode != 1)
            return false;

        // Mode 1: Dual Device (Headphone Cue AUHAL + optional dedicated Master AUHAL if non-default Master selected)
        const AudioDeviceID OsDefault = DefaultOutputDevice();
        const AudioDeviceID CueDev = !CueDeviceUid.empty() ? FindDeviceByUid(CueDeviceUid, 2) : kAudioObjectUnknown;
        const AudioDeviceID MasterDev =
            !MasterDeviceUid.empty() ? FindDeviceByUid(MasterDeviceUid, 2) : kAudioObjectUnknown;
        const FDualRoutingDecision Routing = ResolveDualDeviceRouting(
            kAudioObjectUnknown, OsDefault, CueDeviceUid, CueDev, MasterDeviceUid, MasterDev);
        if (!Routing.bValid)
            return false;

        GCueUnit = StartHalUnit(CueDev, 2, SampleRate, BufferFrames, StereoRenderCallback, &GCueRing);
        if (!GCueUnit)
            return false;

        if (Routing.bNeedsExternalMaster)
        {
            GMasterUnit = StartHalUnit(MasterDev, 2, SampleRate, BufferFrames, StereoRenderCallback, &GMasterRing);
            if (!GMasterUnit)
            {
                ShutdownLocked(true);
                return false;
            }
        }

        GActiveMode = Mode;
        GActiveMasterUid = MasterDeviceUid;
        GActiveCueUid = CueDeviceUid;
        GActiveRate = SampleRate;
        GActiveBuffer = BufferFrames;
        GSplitActive.store(false, std::memory_order_seq_cst);
        GMasterExternal.store(Routing.bNeedsExternalMaster, std::memory_order_seq_cst);
        GCueRunning.store(true, std::memory_order_seq_cst);
        return true;
    }

    void Shutdown()
    {
        std::lock_guard<std::mutex> Lock(GStateMutex);
        ShutdownLocked(false);
    }

    bool IsRunning()
    {
        return GCueRunning.load(std::memory_order_acquire);
    }

    bool IsMasterRoutedExternally()
    {
        return GMasterExternal.load(std::memory_order_acquire);
    }

    bool IsSplitMode()
    {
        return GSplitActive.load(std::memory_order_acquire);
    }

    void PushCueAudio(const float* InterleavedStereo, uint32_t Frames)
    {
        if (!GCueRunning.load(std::memory_order_acquire) || GSplitActive.load(std::memory_order_acquire) ||
            !InterleavedStereo || Frames == 0)
            return;
        GCueRing.Push(InterleavedStereo, Frames);
    }

    void PushMasterAudio(const float* InterleavedStereo, uint32_t Frames)
    {
        if (!GMasterExternal.load(std::memory_order_acquire) || GSplitActive.load(std::memory_order_acquire) ||
            !InterleavedStereo || Frames == 0)
            return;
        GMasterRing.Push(InterleavedStereo, Frames);
    }

    void PushSplitAudio(const float* MasterInterleaved, const float* CueInterleaved, uint32_t Frames)
    {
        if (!GSplitActive.load(std::memory_order_acquire) || Frames == 0)
            return;
        GSplitRing.Push(MasterInterleaved, CueInterleaved, Frames);
    }
}
#else
namespace BoothCueAudio
{
    std::vector<FAudioDeviceDesc> ListOutputDevices() { return {}; }
    bool Configure(int32_t, const std::string&, const std::string&, int32_t, int32_t) { return false; }
    void Shutdown() {}
    bool IsRunning() { return false; }
    bool IsMasterRoutedExternally() { return false; }
    bool IsSplitMode() { return false; }
    void PushCueAudio(const float*, uint32_t) {}
    void PushMasterAudio(const float*, uint32_t) {}
    void PushSplitAudio(const float*, const float*, uint32_t) {}
}
#endif
