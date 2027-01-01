// Portable real-time DJ DSP primitives:
// - Pre-allocated, zero-allocation Key Lock (Signalsmith Stretch) with double-precision fractional tempo accumulator,
//   latency compensation, and click-free loop boundary crossfading.
// - Crossfader curves (Linear, Constant Power, Scratch Cut).
// - Loop Roll / Slip timeline math.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wshadow"
#pragma clang diagnostic ignored "-Wsign-conversion"
#endif
#include "ThirdParty/signalsmith-stretch/signalsmith-stretch.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

namespace BoothDsp
{
    static constexpr float Pi = 3.14159265358979323846f;

    enum class ECrossfaderCurve : int32_t
    {
        ConstantPower = 0, // Club equal-power curve (cos/sin, A^2 + B^2 = 1)
        Linear = 1, // Linear crossfade (1-X / X)
        ScratchCut = 2, // Steep scratch cut at outer 12% edges, both full across middle
        Count = 3
    };

    inline const char* CrossfaderCurveLabel(int32_t Curve)
    {
        switch (static_cast<ECrossfaderCurve>(Curve))
        {
        case ECrossfaderCurve::Linear:
            return "LINEAR";
        case ECrossfaderCurve::ScratchCut:
            return "CUT";
        case ECrossfaderCurve::ConstantPower:
        default:
            return "CONST PWR";
        }
    }

    inline float SmoothStep01(float Edge0, float Edge1, float X)
    {
        const float T = std::max(0.f, std::min(1.f, (X - Edge0) / (Edge1 - Edge0)));
        return T * T * (3.f - 2.f * T);
    }

    inline void ComputeCrossfaderGains(float X, int32_t Curve, float& OutA, float& OutB)
    {
        X = std::max(0.f, std::min(1.f, X));
        switch (static_cast<ECrossfaderCurve>(Curve))
        {
        case ECrossfaderCurve::Linear:
            OutA = 1.f - X;
            OutB = X;
            break;
        case ECrossfaderCurve::ScratchCut:
            OutA = 1.f - SmoothStep01(0.88f, 1.0f, X);
            OutB = SmoothStep01(0.0f, 0.12f, X);
            break;
        case ECrossfaderCurve::ConstantPower:
        default:
            OutA = std::cos(X * (Pi * 0.5f));
            OutB = std::sin(X * (Pi * 0.5f));
            break;
        }
    }

    /** Wraps a frame index smoothly into [LoopIn, LoopOut) when a loop is active. */
    inline double WrapLoopFrame(double Frame, bool bLoop, double LoopIn, double LoopOut)
    {
        if (!bLoop || LoopOut <= LoopIn + 128.0)
            return Frame;
        const double Len = LoopOut - LoopIn;
        if (Frame >= LoopOut)
            Frame = LoopIn + std::fmod(Frame - LoopIn, Len);
        else if (Frame < LoopIn)
        {
            const double Rem = std::fmod(LoopIn - Frame, Len);
            Frame = Rem > 0.0 ? (LoopOut - Rem) : LoopIn;
        }
        return Frame;
    }

    /** Real-time Key Lock engine with zero audio-thread heap allocations after Init(). */
    struct FKeyLockEngine
    {
        static constexpr int32_t OutBlock = 128;
        static constexpr int32_t MaxInBlock = 1024;
        static constexpr int32_t LoopFadeSamples = 576; // 12 ms at 48 kHz

        signalsmith::stretch::SignalsmithStretch<float> Stretch;
        float ConfiguredRate = 0.f;
        bool bInitialized = false;
        bool bPrimed = false;

        int32_t InLatency = 0;
        int32_t OutLatency = 0;
        int32_t SeekLen = 0;

        double ReadCursor = 0.0;
        double InputFracAccum = 0.0;
        double LastSpeed = 1.0;
        double LastTranspose = 1.0;

        // Loop crossfade state for the read frontier fed into STFT
        double FadeOldCursor = 0.0;
        int32_t FadeRemain = 0;

        // Pre-allocated buffers (allocated only in Init(), never on the audio thread)
        float InBuf[2][MaxInBlock] = {};
        float OutBuf[2][OutBlock] = {};
        std::vector<float> PrimeBuf[2];
        std::vector<float> WarmupOut[2];
        int32_t ReadAt = OutBlock;

        /** Call once on init / game thread before real-time audio rendering begins. */
        void Init(float SampleRate)
        {
            const float SafeRate = SampleRate > 8000.f ? SampleRate : 48000.f;
            if (bInitialized && std::abs(ConfiguredRate - SafeRate) < 1.f)
                return;
            ConfiguredRate = SafeRate;
            Stretch.presetCheaper(2, SafeRate);
            Stretch.setTransposeFactor(1.f);
            LastTranspose = 1.0;
            InLatency = Stretch.inputLatency();
            OutLatency = Stretch.outputLatency();
            SeekLen = Stretch.seekLength();
            PrimeBuf[0].assign(static_cast<size_t>(std::max(SeekLen, OutBlock)), 0.f);
            PrimeBuf[1].assign(static_cast<size_t>(std::max(SeekLen, OutBlock)), 0.f);
            WarmupOut[0].assign(OutBlock, 0.f);
            WarmupOut[1].assign(OutBlock, 0.f);
            bInitialized = true;
            Reset();
        }

        void Reset()
        {
            if (bInitialized)
                Stretch.reset();
            bPrimed = false;
            ReadCursor = 0.0;
            InputFracAccum = 0.0;
            FadeRemain = 0;
            ReadAt = OutBlock;
        }

        double TotalLatencyInSourceFrames(double Speed) const
        {
            return static_cast<double>(InLatency) + Speed * static_cast<double>(OutLatency);
        }

        static inline void SamplePcm(const int16_t* Pcm, int32_t Ch, int64_t Frames, int64_t Idx, float& OutL,
                                     float& OutR)
        {
            if (!Pcm || Idx < 0 || Idx >= Frames)
            {
                OutL = 0.f;
                OutR = 0.f;
                return;
            }
            const int16_t* S = Pcm + Idx * Ch;
            OutL = static_cast<float>(S[0]);
            OutR = static_cast<float>(S[Ch > 1 ? 1 : 0]);
        }

        /** Fill InBuf with InCount stereo source samples advancing ReadCursor, with click-free loop wrap. */
        void FillInput(const int16_t* Pcm, int32_t Ch, int64_t Frames, int32_t InCount, bool bLoop, double LoopIn,
                       double LoopOut)
        {
            const bool bValidLoop = bLoop && (LoopOut > LoopIn + 128.0);
            for (int32_t K = 0; K < InCount; ++K)
            {
                if (bValidLoop && ReadCursor >= LoopOut)
                {
                    FadeOldCursor = ReadCursor;
                    FadeRemain = LoopFadeSamples;
                    ReadCursor = WrapLoopFrame(ReadCursor, true, LoopIn, LoopOut);
                }
                const int64_t Fi = static_cast<int64_t>(std::floor(ReadCursor));
                float L = 0.f, R = 0.f;
                SamplePcm(Pcm, Ch, Frames, Fi, L, R);
                if (FadeRemain > 0)
                {
                    float OldL = 0.f, OldR = 0.f;
                    SamplePcm(Pcm, Ch, Frames, static_cast<int64_t>(std::floor(FadeOldCursor)), OldL, OldR);
                    const float Alpha = static_cast<float>(FadeRemain) / static_cast<float>(LoopFadeSamples);
                    L = L + (OldL - L) * Alpha;
                    R = R + (OldR - R) * Alpha;
                    FadeOldCursor += 1.0;
                    --FadeRemain;
                }
                InBuf[0][K] = L;
                InBuf[1][K] = R;
                ReadCursor += 1.0;
            }
        }

        /** Latency-compensated prime at TargetFrame so the very next emitted sample aligns to TargetFrame.
            Performs zero heap allocations. */
        void Prime(const int16_t* Pcm, int32_t Ch, int64_t Frames, double TargetFrame, double Speed, bool bLoop,
                   double LoopIn, double LoopOut)
        {
            if (!bInitialized)
                return;
            Stretch.reset();
            const double SafeSpeed = std::max(0.2, std::min(3.0, Speed));
            const double AnalysisEnd = TargetFrame + static_cast<double>(InLatency);
            const double PreStart = AnalysisEnd - static_cast<double>(SeekLen);
            for (int32_t I = 0; I < SeekLen; ++I)
            {
                double SrcF = PreStart + static_cast<double>(I);
                if (bLoop && LoopOut > LoopIn + 128.0 && SrcF >= LoopIn)
                    SrcF = WrapLoopFrame(SrcF, true, LoopIn, LoopOut);
                float L = 0.f, R = 0.f;
                SamplePcm(Pcm, Ch, Frames, static_cast<int64_t>(std::floor(SrcF)), L, R);
                PrimeBuf[0][static_cast<size_t>(I)] = L;
                PrimeBuf[1][static_cast<size_t>(I)] = R;
            }
            float* PrimePtrs[2] = {PrimeBuf[0].data(), PrimeBuf[1].data()};
            Stretch.seek(PrimePtrs, SeekLen, SafeSpeed);

            ReadCursor = AnalysisEnd;
            if (bLoop && LoopOut > LoopIn + 128.0 && ReadCursor >= LoopOut)
                ReadCursor = WrapLoopFrame(ReadCursor, true, LoopIn, LoopOut);
            InputFracAccum = 0.0;
            FadeRemain = 0;

            // Flush OutLatency samples so the STFT synthesis queue aligns cleanly to TargetFrame
            int32_t FlushLeft = OutLatency;
            float* WarmPtrs[2] = {WarmupOut[0].data(), WarmupOut[1].data()};
            while (FlushLeft > 0)
            {
                const int32_t StepOut = std::min(OutBlock, FlushLeft);
                const double ExactIn = static_cast<double>(StepOut) * SafeSpeed + InputFracAccum;
                const int32_t StepIn =
                    std::max(1, std::min(MaxInBlock, static_cast<int32_t>(std::floor(ExactIn))));
                InputFracAccum = ExactIn - static_cast<double>(StepIn);
                FillInput(Pcm, Ch, Frames, StepIn, bLoop, LoopIn, LoopOut);
                float* InPtrs[2] = {InBuf[0], InBuf[1]};
                Stretch.process(InPtrs, StepIn, WarmPtrs, StepOut);
                FlushLeft -= StepOut;
            }

            LastSpeed = SafeSpeed;
            ReadAt = OutBlock;
            bPrimed = true;
        }

        /** Compensate pitch when source PCM sample rate differs from output sample rate (e.g., 44.1 kHz -> 48 kHz).
            Signalsmith maps normalized frequency by freqMultiplier, so output Hz = f0 * (Fs_out / Fs_src) * multiplier;
            setting multiplier = Fs_src / Fs_out restores exact original pitch independent of tempo. */
        inline void SetSourceRateRatio(double SourceToOutputRateRatio)
        {
            const double SafeRatio =
                std::max(0.25, std::min(4.0, SourceToOutputRateRatio > 0.0 ? SourceToOutputRateRatio : 1.0));
            if (std::abs(SafeRatio - LastTranspose) > 1e-6)
            {
                LastTranspose = SafeRatio;
                Stretch.setTransposeFactor(static_cast<float>(SafeRatio));
            }
        }

        /** Produce one latency-compensated stereo sample and advance PlayheadFrame smoothly by Speed.
            Strictly zero heap allocations. */
        inline void Step(const int16_t* Pcm, int32_t Ch, int64_t Frames, double& PlayheadFrame, double Speed,
                         bool bLoop, double LoopIn, double LoopOut, float& OutL, float& OutR,
                         double SourceToOutputRateRatio = 1.0)
        {
            if (!bInitialized)
            {
                OutL = 0.f;
                OutR = 0.f;
                return;
            }
            SetSourceRateRatio(SourceToOutputRateRatio);
            const double SafeSpeed = std::max(0.2, std::min(3.0, Speed));
            if (!bPrimed)
                Prime(Pcm, Ch, Frames, PlayheadFrame, SafeSpeed, bLoop, LoopIn, LoopOut);

            if (ReadAt >= OutBlock)
            {
                // Exact double-precision fractional frame accumulator: zero cumulative tempo drift.
                // Slew-limit latency compensation when Speed changes so InCount stays smooth even on rapid fader slams.
                const double MaxSpeedStep = 0.25 * static_cast<double>(OutBlock) /
                                            static_cast<double>(std::max(1, OutLatency));
                const double SpeedDiff =
                    std::max(-MaxSpeedStep, std::min(MaxSpeedStep, SafeSpeed - LastSpeed));
                const double LatencyDelta = SpeedDiff * static_cast<double>(OutLatency);
                LastSpeed += SpeedDiff;
                const double ExactIn = static_cast<double>(OutBlock) * SafeSpeed + LatencyDelta + InputFracAccum;
                const int32_t InCount =
                    std::max(1, std::min(MaxInBlock, static_cast<int32_t>(std::floor(ExactIn))));
                InputFracAccum = ExactIn - static_cast<double>(InCount);

                FillInput(Pcm, Ch, Frames, InCount, bLoop, LoopIn, LoopOut);
                float* InPtrs[2] = {InBuf[0], InBuf[1]};
                float* OutPtrs[2] = {OutBuf[0], OutBuf[1]};
                Stretch.process(InPtrs, InCount, OutPtrs, OutBlock);
                ReadAt = 0;
            }

            OutL = OutBuf[0][ReadAt];
            OutR = OutBuf[1][ReadAt];
            ++ReadAt;

            // Smooth per-sample audible playhead advancement (zero block staircase jitter)
            PlayheadFrame += SafeSpeed;
            if (bLoop && LoopOut > LoopIn + 128.0 && PlayheadFrame >= LoopOut)
                PlayheadFrame = WrapLoopFrame(PlayheadFrame, true, LoopIn, LoopOut);
        }
    };
}
