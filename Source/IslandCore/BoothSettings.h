// Persisted DJ & Console settings (opt-in Manual Mix, Dual Audio Output, DJ Preferences, Controls & MIDI).
// Default values preserve stock Auto-Mix (Mode == 0) and Game Default audio output identically.
#pragma once

#include <cmath>
#include <cstdint>
#include <string>

struct FBoothSettingsData
{
    // Mix mode: 0 = Auto-Mix (default, stock behavior), 1 = Manual Mix (interactive console + shortcuts + MIDI)
    int32_t MixMode = 0;

    // Audio output: 0 = Game Default (USynthComponent), 1 = Dual Output (Master + Headphones), 2 = 4-Ch Split (1-2 / 3-4)
    int32_t AudioOutputMode = 0;
    std::string MasterDeviceUid;
    std::string CueDeviceUid;
    float CueMix = 0.0f; // 0 = 100% PFL Cue, 1 = 100% Master
    float CueGain = 0.85f; // 0..1.5 headphone level
    bool bSplitCue = false; // Left = Cue mono, Right = Master mono
    int32_t AudioBufferFrames = 256; // 128, 256, 512, 1024

    // Console & DJ Preferences
    bool bKeyLockDefault = true;
    bool bQuantizeDefault = true;
    int32_t TempoRangeIndex = 0; // 0: +/-6%, 1: +/-10%, 2: +/-16%, 3: Wide (+/-100%)
    int32_t CrossfaderCurve = 0; // 0: Constant Power, 1: Linear, 2: Scratch Cut
    float WaveformZoom = 7.0f; // seconds across screen (stock default = 7)
    float BeatFxWetDry = 0.50f;
    bool bReducedFlashing = false;

    static float TempoRangeForIndex(int32_t Index)
    {
        switch (Index)
        {
        case 1:
            return 0.10f;
        case 2:
            return 0.16f;
        case 3:
            return 1.00f;
        default:
            return 0.06f;
        }
    }

    static const char* TempoRangeLabel(int32_t Index)
    {
        switch (Index)
        {
        case 1:
            return "±10%";
        case 2:
            return "±16%";
        case 3:
            return "WIDE";
        default:
            return "±6%";
        }
    }

    void Clamp()
    {
        MixMode = MixMode == 1 ? 1 : 0;
        AudioOutputMode = AudioOutputMode < 0 ? 0 : (AudioOutputMode > 2 ? 2 : AudioOutputMode);
        CueMix = CueMix < 0.0f ? 0.0f : (CueMix > 1.0f ? 1.0f : CueMix);
        CueGain = CueGain < 0.0f ? 0.0f : (CueGain > 1.5f ? 1.5f : CueGain);
        if (AudioBufferFrames != 128 && AudioBufferFrames != 256 && AudioBufferFrames != 512 &&
            AudioBufferFrames != 1024)
            AudioBufferFrames = 256;
        TempoRangeIndex = TempoRangeIndex < 0 ? 0 : (TempoRangeIndex > 3 ? 3 : TempoRangeIndex);
        CrossfaderCurve = CrossfaderCurve < 0 ? 0 : (CrossfaderCurve > 2 ? 2 : CrossfaderCurve);
        WaveformZoom = WaveformZoom < 2.5f ? 2.5f : (WaveformZoom > 60.0f ? 60.0f : WaveformZoom);
        BeatFxWetDry = BeatFxWetDry < 0.0f ? 0.0f : (BeatFxWetDry > 1.0f ? 1.0f : BeatFxWetDry);
    }

    // Minimal portable JSON serializer/deserializer (used in both UE and standalone C++17 tests).
    std::string ToJson() const
    {
        auto Esc = [](const std::string& S) {
            std::string Out;
            Out.reserve(S.size() + 4);
            for (char C : S)
            {
                if (C == '"' || C == '\\')
                    Out.push_back('\\');
                Out.push_back(C);
            }
            return Out;
        };
        char Buf[1024];
        std::snprintf(
            Buf, sizeof(Buf),
            "{\n"
            "  \"mix_mode\": %d,\n"
            "  \"audio_output_mode\": %d,\n"
            "  \"master_device_uid\": \"%s\",\n"
            "  \"cue_device_uid\": \"%s\",\n"
            "  \"cue_mix\": %.4f,\n"
            "  \"cue_gain\": %.4f,\n"
            "  \"split_cue\": %s,\n"
            "  \"audio_buffer_frames\": %d,\n"
            "  \"key_lock_default\": %s,\n"
            "  \"quantize_default\": %s,\n"
            "  \"tempo_range_index\": %d,\n"
            "  \"crossfader_curve\": %d,\n"
            "  \"waveform_zoom\": %.2f,\n"
            "  \"beat_fx_wet_dry\": %.4f,\n"
            "  \"reduced_flashing\": %s\n"
            "}\n",
            MixMode, AudioOutputMode, Esc(MasterDeviceUid).c_str(), Esc(CueDeviceUid).c_str(), CueMix, CueGain,
            bSplitCue ? "true" : "false", AudioBufferFrames, bKeyLockDefault ? "true" : "false",
            bQuantizeDefault ? "true" : "false", TempoRangeIndex, CrossfaderCurve, WaveformZoom, BeatFxWetDry,
            bReducedFlashing ? "true" : "false");
        return std::string(Buf);
    }

    bool FromJson(const std::string& Json)
    {
        if (Json.find('{') == std::string::npos)
            return false;
        auto FindVal = [&](const char* Key, std::string& Out) -> bool {
            const std::string Needle = std::string("\"") + Key + "\"";
            const size_t Pos = Json.find(Needle);
            if (Pos == std::string::npos)
                return false;
            size_t Colon = Json.find(':', Pos + Needle.size());
            if (Colon == std::string::npos)
                return false;
            size_t I = Colon + 1;
            while (I < Json.size() && (Json[I] == ' ' || Json[I] == '\t' || Json[I] == '\n' || Json[I] == '\r'))
                ++I;
            if (I >= Json.size())
                return false;
            if (Json[I] == '"')
            {
                ++I;
                Out.clear();
                while (I < Json.size() && Json[I] != '"')
                {
                    if (Json[I] == '\\' && I + 1 < Json.size())
                        ++I;
                    Out.push_back(Json[I++]);
                }
                return true;
            }
            size_t End = I;
            while (End < Json.size() && Json[End] != ',' && Json[End] != '}' && Json[End] != '\n' &&
                   Json[End] != '\r')
                ++End;
            Out = Json.substr(I, End - I);
            while (!Out.empty() && (Out.back() == ' ' || Out.back() == '\t'))
                Out.pop_back();
            return !Out.empty();
        };
        std::string V;
        if (FindVal("mix_mode", V))
            MixMode = std::atoi(V.c_str());
        if (FindVal("audio_output_mode", V))
            AudioOutputMode = std::atoi(V.c_str());
        if (FindVal("master_device_uid", V))
            MasterDeviceUid = V;
        if (FindVal("cue_device_uid", V))
            CueDeviceUid = V;
        if (FindVal("cue_mix", V))
            CueMix = static_cast<float>(std::atof(V.c_str()));
        if (FindVal("cue_gain", V))
            CueGain = static_cast<float>(std::atof(V.c_str()));
        if (FindVal("split_cue", V))
            bSplitCue = (V == "true" || V == "1");
        if (FindVal("audio_buffer_frames", V))
            AudioBufferFrames = std::atoi(V.c_str());
        if (FindVal("key_lock_default", V))
            bKeyLockDefault = (V == "true" || V == "1");
        if (FindVal("quantize_default", V))
            bQuantizeDefault = (V == "true" || V == "1");
        if (FindVal("tempo_range_index", V))
            TempoRangeIndex = std::atoi(V.c_str());
        if (FindVal("crossfader_curve", V))
            CrossfaderCurve = std::atoi(V.c_str());
        if (FindVal("waveform_zoom", V))
            WaveformZoom = static_cast<float>(std::atof(V.c_str()));
        if (FindVal("beat_fx_wet_dry", V))
            BeatFxWetDry = static_cast<float>(std::atof(V.c_str()));
        if (FindVal("reduced_flashing", V))
            bReducedFlashing = (V == "true" || V == "1");
        Clamp();
        return true;
    }
};

#if defined(__UNREAL__) || defined(UE_GAME) || defined(UE_EDITOR)
#include "CoreMinimal.h"
#include "InputCoreTypes.h"

class ABoothHud;
class UObject;

class FBoothSettings
{
public:
    static FBoothSettings& Get();
    void Load();
    void Save() const;
    void Apply(const UObject* World);
    FString FilePath() const;

    FBoothSettingsData Data;
    bool bLoaded = false;
};

/** Interactive 4-tab Settings screen rendered on ABoothHud::Canvas. */
class FBoothSettingsUI
{
public:
    bool bOpen = false;
    int32 Tab = 0; // 0: Mix Mode, 1: Audio Output, 2: DJ Preferences, 3: Controls & MIDI

    void Open(const UObject* World);
    void Close(const UObject* World);
    void Draw(ABoothHud* Hud, float W, float H, float Dt, FVector2D Mouse);
    bool HandleKeyDown(const UObject* World, const FKey& Key, bool bShift);
    bool HandleMouseDown(const UObject* World, FVector2D Mouse);
    bool HandleMouseMove(const UObject* World, FVector2D Mouse);
    bool HandleMouseUp(const UObject* World);

private:
    struct FHit
    {
        FBox2D Box;
        int32 Action = 0;
        int32 Arg = 0;
    };
    TArray<FHit> Hits;
    int32 DragAction = 0;
    FBox2D DragBox;
    int32 DeviceRefreshTick = 0;
    void RefreshDevices();
    struct FAudioDevEntry
    {
        FString Uid;
        FString Name;
        int32 OutChannels = 0;
    };
    TArray<FAudioDevEntry> AudioDevices;
    void ApplyDrag(const UObject* World, FVector2D Mouse);
};
#endif
