// The BEAT FX of one deck, in time with its song. They come after the channel fader, so an echo rings on when you
// pull the fader down or stop the record. Nothing here touches Unreal, so tests/fx.cpp can run it on its own.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

struct FBoothBeatFx
{
    enum EKind
    {
        Echo,
        Reverb,
        Flanger,
        Trans,
        Kinds
    };

    // set from the game, read by the sound
    std::atomic<int> Kind{Echo};
    std::atomic<float> Beats{.5f},
        Depth{.5f}; // Beats: how long one echo, one sweep or one chop is. The reverb has none
    std::atomic<bool> bOn{false}, bCut{false}; // bCut: gone at once, without the tail

    /** Takes all the memory it will ever need. Not on the audio thread. */
    void Init(float InRate)
    {
        Rate = InRate;
        Line.assign(size_t(Rate * Longest) * 2, 0.f);
        Size = int(Line.size() / 2);
        Room.assign(size_t(Lines) * RoomSize, 0.f);
        Live = -1;
    }

    /** Once per block. Beat: where the song is. PerBeat: seconds a beat takes at the speed it plays now. */
    void Begin(double Beat, double PerBeat)
    {
        const int Next = std::clamp(Kind.load(), 0, int(Kinds) - 1);
        const bool bWant = bOn && Size > 0;
        if (Live < 0 && bWant)
            Start(Next);
        if (Live < 0)
            return; // off, or no memory yet
        Change = (bCut || (bWant && Next != Live));
        Send = bWant && !Change ? 1.f : 0.f;
        const float D = std::clamp(Depth.load(), 0.f, 1.f);
        Amount = D;
        Long = std::max(.0625, double(Beats.load()));
        Phase = Beat / Long;
        PerBeat = std::clamp(PerBeat, .1, 3.);
        Step = 1 / (Long * PerBeat * Rate);
        double Want = Long * PerBeat * Rate;
        while (Want > Size - 2)
            Want /= 2; // a slow song: half as long is still in time
        if (Fade <= 0 && std::abs(Want - Gap) > 1)
        {
            GapWas = Gap;
            Gap = Want;
            Fade = Filled ? 1.f : 0.f;
        }
    }

    bool Busy() const { return Live >= 0; }

    /** bMoving: the record turns, so the beat goes on. */
    void Run(float& L, float& R, bool bMoving)
    {
        if (Live < 0)
            return;
        const float Slew = 1 / (.005f * Rate);
        const bool bTail = Live == Echo || Live == Reverb, bLeave = Change || (Send <= 0 && !bTail);
        Wet = std::clamp(Wet + (bLeave ? -Slew : Slew), 0.f, 1.f);
        In = std::clamp(In + (Send > In ? Slew : -Slew), 0.f, 1.f);
        if (Send > 0 && In > 1 - Slew)
            In = 1;
        Mix += (Amount - Mix) * .001f;
        const float X[2] = {L * In, R * In};
        float Out[2] = {};
        if (Live == Echo)
            RunEcho(X, Out);
        else if (Live == Reverb)
            RunReverb(X, Out);
        else if (Live == Flanger)
            RunFlanger(X, Out);
        else
        {
            const float Open = Phase - std::floor(Phase) < .5 ? 1.f : 0.f;
            Gate += (Open - Gate) * (1 - std::exp(-1 / (.0015f * Rate)));
            for (int C = 0; C < 2; ++C)
                Out[C] = -X[C] * (1 - Gate) * Mix;
        }
        if (bMoving)
            Phase += Step;
        L += Out[0] * Wet;
        R += Out[1] * Wet;
        // Off, and nothing left to hear for as long as one echo can take: rest until it is switched on again.
        const float Level = std::abs(X[0]) + std::abs(X[1]) + std::abs(Out[0]) + std::abs(Out[1]);
        Quiet = Send > 0 || Level > 2e-5f ? 0 : Quiet + 1;
        if ((bLeave && Wet <= 0) || Quiet > (Live == Echo ? Size : int(Rate / 4)))
        {
            Live = -1;
            if (bCut)
                bCut = false;
        }
    }

private:
    static constexpr float Longest = 4.f; // seconds
    static constexpr int Lines = 4, RoomSize = 8192;
    std::vector<float> Line, Room;
    float Rate = 48000, Send = 0, In = 0, Wet = 0, Mix = 0, Amount = 0, Fade = 0, Gate = 1, Damp[Lines] = {};
    double Long = 1, Phase = 0, Step = 0, Gap = 0, GapWas = 0, Sweep = 0;
    int Size = 0, At = 0, Filled = 0, Quiet = 0, Live = -1;
    bool Change = false;

    void Start(int Which)
    {
        Live = Which;
        At = Filled = Quiet = 0; // what was written before counts as silence
        Gap = GapWas = Fade = Wet = In = 0;
        Gate = 1;
        Mix = std::clamp(Depth.load(), 0.f, 1.f);
        if (Which == Reverb)
            std::fill(Room.begin(), Room.end(), 0.f);
        std::memset(Damp, 0, sizeof(Damp));
        bCut = false;
    }

    float Read(int C, double Ago) const
    {
        const int I = int(Ago);
        const float T = float(Ago - I);
        const auto One = [&](int Back) {
            return Back > Filled || Back < 1 ? 0.f : Line[size_t((At - Back + Size) % Size) * 2 + C];
        };
        return One(I) + (One(I + 1) - One(I)) * T;
    }

    void Write(float L, float R)
    {
        Line[size_t(At) * 2] = L;
        Line[size_t(At) * 2 + 1] = R;
        At = (At + 1) % Size;
        Filled = std::min(Filled + 1, Size);
    }

    void RunEcho(const float (&X)[2], float (&Out)[2])
    {
        float Y[2];
        for (int C = 0; C < 2; ++C)
        {
            Y[C] = Read(C, Gap);
            if (Fade > 0)
                Y[C] += (Read(C, GapWas) - Y[C]) * Fade; // a new length fades in, so it never bends the pitch
            Out[C] = Y[C] * Mix;
        }
        Fade = std::max(0.f, Fade - 1 / (.02f * Rate));
        const float Again = .35f + .4f * Mix;
        Write(X[0] + Y[0] * Again, X[1] + Y[1] * Again);
    }

    void RunFlanger(const float (&X)[2], float (&Out)[2])
    {
        const double Swing = .5 - .5 * std::cos(2 * 3.14159265358979 * Phase),
                     Want = (.0006 + .0060 * Swing) * Rate;
        Sweep =
            Filled ? Sweep + (Want - Sweep) * .002 : Want; // glides when the length or the place in the song jumps
        float Y[2];
        for (int C = 0; C < 2; ++C)
        {
            Y[C] = Read(C, Sweep);
            Out[C] = (Y[C] - X[C] * .3f) * Mix * .7f;
        }
        Write(X[0] + Y[0] * .55f * Mix, X[1] + Y[1] * .55f * Mix);
    }

    void RunReverb(const float (&X)[2], float (&Out)[2])
    {
        static constexpr float Times[Lines] = {.0297f, .0371f, .0411f, .0437f}; // seconds, no common factor
        float Y[Lines], Sum = 0;
        for (int N = 0; N < Lines; ++N)
        {
            const int Back = std::min(RoomSize - 1, int(Times[N] * Rate));
            Damp[N] += (Room[size_t(N) * RoomSize + ((At - Back) & (RoomSize - 1))] - Damp[N]) * .45f;
            Y[N] = Damp[N];
            Sum += Y[N];
        }
        const float Again = .72f + .22f * Mix;
        for (int N = 0; N < Lines; ++N) // each line hears all the others, and no energy is added
            Room[size_t(N) * RoomSize + (At & (RoomSize - 1))] = X[N & 1] * .5f + (Y[N] - Sum * .5f) * Again;
        At = (At + 1) & (RoomSize - 1);
        Out[0] = (Y[0] + Y[2]) * Mix;
        Out[1] = (Y[1] + Y[3]) * Mix;
    }
};
