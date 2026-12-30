#pragma once
#include "CoreMinimal.h"

// A night sky painted once at load as a 360 degree texture: a soft gradient
// and a fixed set of stars. Compressed here, so no image ships.
namespace HillsideNight
{
    inline constexpr float Zenith[3] = {.0025f, .0038f, .0115f};
    inline constexpr float Horizon[3] = {.0080f, .0112f, .0240f};
    inline constexpr float Below[3] = {.0012f, .0017f, .0042f};
    inline constexpr float Fall = 1.9f;
    inline constexpr int32 Stars = 1150;
    inline constexpr float Faintest = .052f, Brightest = .55f;
    inline constexpr float Rare = .58f;
    inline constexpr float Point = .046f;
    inline constexpr float Steady = .50f;
    inline constexpr float Warmth = .11f;
    inline constexpr float Lowest = 3.f, Clear = 9.f;
    inline constexpr float Air = .05f;
    inline constexpr uint32 Seed = 57;
    inline constexpr float Ambient[3] = {.43f, .47f, .80f};
    inline constexpr float AmbientPower = .84f;
    inline constexpr float Hills[3] = {.014f, .0155f, .034f};
    inline constexpr int32 Wide = 8192, High = 4096, Across = Wide / 4, Down = High / 4;
    struct FDice
    {
        uint32 State;
        uint32 Next()
        {
            const uint32 Was = State;
            State = Was * 747796405u + 2891336453u;
            const uint32 Mixed = ((Was >> ((Was >> 28) + 4u)) ^ Was) * 277803737u;
            return (Mixed >> 22) ^ Mixed;
        }
        float Roll() { return float(Next() >> 8) * (1.f / 16777216.f); }
    };
    inline float Rung(float Light)
    {
        const float Half = float(FMath::AsUInt(FMath::Max(Light, .0001f)) - 0x38000000u) * (1.f / 8192.f);
        return FMath::Clamp((Half - 15.5f) * (1.f / 31.f), 1.f, 1000.f);
    }
    inline void Pack(uint8* Out, const uint32 (&First)[3], const uint32 (&Last)[3], uint8 (&Between)[16])
    {
        const bool Turn = Between[0] > 7;
        const uint32* A = Turn ? Last : First;
        const uint32* B = Turn ? First : Last;
        uint64 Low = 3ull | uint64(A[0]) << 5 | uint64(A[1]) << 15 | uint64(A[2]) << 25 | uint64(B[0]) << 35 |
                     uint64(B[1]) << 45 | uint64(B[2]) << 55;
        uint64 Top = B[2] >> 9;
        for (int32 I = 0; I < 16; ++I)
            Top |= uint64(Turn ? 15 - Between[I] : Between[I]) << (I ? 4 * I : 1);
        FMemory::Memcpy(Out, &Low, 8);
        FMemory::Memcpy(Out + 8, &Top, 8);
    }
    inline void Bare(float Height, float (&Light)[3])
    {
        const float Up = FMath::Sin(FMath::DegreesToRadians(FMath::Max(Height, 0.f)));
        const float Low = FMath::Pow(1.f - Up, Fall);
        const float Sea = FMath::SmoothStep(-1.1f, .1f, Height);
        for (int32 C = 0; C < 3; ++C)
            Light[C] = FMath::Lerp(Below[C], Zenith[C] * FMath::Pow(Horizon[C] / Zenith[C], Low), Sea);
    }
    struct FPatch
    {
        float Light[16][3] = {};
    };
    inline void Scatter(TMap<int32, FPatch>& Lit, float Size)
    {
        FDice Dice{Seed * 7919u + 1u};
        const float Dot = 180.f / High, Bottom = FMath::Sin(FMath::DegreesToRadians(Lowest));
        for (int32 I = 0; I < Stars; ++I)
        {
            const float X = Dice.Roll() * Wide;
            const float Up = FMath::Lerp(Bottom, .9999f, Dice.Roll());
            const float Height = FMath::RadiansToDegrees(FMath::Asin(Up));
            const float Y = (90.f - Height) / Dot;
            const float Rank = Dice.Roll(), Tone = (Dice.Roll() + Dice.Roll() - 1.f) * 2.f * Warmth;
            const float Power = FMath::Min(Brightest, Faintest * FMath::Pow(FMath::Max(Rank, .0005f), -Rare)) *
                                FMath::Exp(-Air * (1.f / (Up + .05f) - .95f)) *
                                FMath::SmoothStep(Lowest, Clear, Height);
            const float Colour[3] = {Power * (1.f + Tone), Power, Power * (1.f - 1.1f * Tone)};
            const float SY = Size / Dot, SX = SY / FMath::Max(.004f, FMath::Sqrt(1.f - Up * Up));
            for (int32 J = FMath::Max(0, FMath::FloorToInt(Y - 3.2f * SY));
                 J <= FMath::Min(High - 1, FMath::FloorToInt(Y + 3.2f * SY)); ++J)
                for (int32 K = FMath::FloorToInt(X - 3.2f * SX); K <= FMath::FloorToInt(X + 3.2f * SX); ++K)
                {
                    const float A = (J + .5f - Y) / SY, B = (K + .5f - X) / SX,
                                Here = FMath::Exp(-.5f * (A * A + B * B));
                    const int32 At = (K + 4 * Wide) % Wide;
                    float(&Spot)[3] = Lit.FindOrAdd((J / 4) * Across + At / 4).Light[(J % 4) * 4 + At % 4];
                    for (int32 C = 0; C < 3; ++C)
                        Spot[C] += Colour[C] * Here;
                }
        }
    }
    inline void Paint(uint8* Data, float Size)
    {
        for (int32 Row = 0; Row < Down; ++Row)
        {
            float Light[3], Level[3];
            Bare(90.f - (Row * 4 + 2) * (180.f / High), Light);
            for (int32 C = 0; C < 3; ++C)
                Level[C] = Rung(Light[C]);
            FDice Dice{uint32(Row) * 2654435761u + 77u};
            for (int32 Column = 0; Column < Across; ++Column)
            {
                uint32 Ends[2][3];
                uint8 Between[16];
                for (auto& End : Ends)
                    for (int32 C = 0; C < 3; ++C)
                        End[C] = uint32(Level[C] + Dice.Roll());
                const uint32 A = Dice.Next(), B = Dice.Next();
                for (int32 I = 0; I < 16; ++I)
                    Between[I] = ((I < 8 ? A : B) >> (I % 8 * 4)) & 15;
                Pack(Data + (int64(Row) * Across + Column) * 16, Ends[0], Ends[1], Between);
            }
        }
        TMap<int32, FPatch> Lit;
        Scatter(Lit, Size);
        for (const auto& Each : Lit)
        {
            const FPatch& Patch = Each.Value;
            float Light[3], Most[3] = {};
            Bare(90.f - (Each.Key / Across * 4 + 2) * (180.f / High), Light);
            uint32 First[3], Last[3];
            for (int32 C = 0; C < 3; ++C)
            {
                for (const auto& Spot : Patch.Light)
                    Most[C] = FMath::Max(Most[C], Spot[C]);
                First[C] = uint32(Rung(Light[C]) + .5f);
                Last[C] = uint32(Rung(Light[C] + Most[C]) + .5f);
            }
            static constexpr int32 Share[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
            uint8 Between[16];
            for (int32 I = 0; I < 16; ++I)
            {
                float Best = MAX_flt;
                for (int32 S = 0; S < 16; ++S)
                {
                    float Miss = 0.f;
                    for (int32 C = 0; C < 3; ++C)
                        Miss += FMath::Square(First[C] + (float(Last[C]) - First[C]) * Share[S] / 64.f -
                                              Rung(Light[C] + Patch.Light[I][C]));
                    if (Miss < Best)
                    {
                        Best = Miss;
                        Between[I] = uint8(S);
                    }
                }
            }
            Pack(Data + int64(Each.Key) * 16, First, Last, Between);
        }
    }
}
