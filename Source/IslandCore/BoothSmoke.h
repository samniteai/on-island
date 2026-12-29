// ROOM FIVE has two ceiling jets above the dance floor. Other
// rooms retain the rolling front layer, lip jets and individual ceiling rigs.
#pragma once
#ifndef BOOTH_BENCH
#include "CoreMinimal.h"
#endif

// One pulse on entry to a drop, including a mixer bass return or a handoff.
// Keep the latch through pauses and ignore seeks into the middle of a drop.
struct FBoothDropJet
{
    bool bNear = false, bTracking = false;
    float LastBeat = 0;

    bool Seek(float Beat)
    {
        const float Jump = Beat - LastBeat;
        const bool bSkip = bTracking && (Jump < -.33f || Jump > 1.5f);
        LastBeat = Beat;
        bTracking = true;
        if (bSkip)
            bNear = false;
        return bSkip;
    }

    bool Step(bool bPlaying, bool bDrop, float Since)
    {
        if (!bPlaying)
            return false;
        const bool bStart = bDrop && Since >= 0.f && Since < 1.f;
        const bool bFire = bStart && !bNear;
        bNear = bStart;
        return bFire;
    }
};

struct FSmokePuff
{
    FVector At, Speed;
    float Age = 0, Life = 8, Size = 30, Grow = 400, Turn = 0, Spin = 0, Seed = 0, Thick = 1;
    bool bWisp = false, bDown = false, bFront = false, bBank = false;
    float Show = 0, Wide = 0, Height = 0;
}; // Show: how solid you see it now. Wide: how big it is now

// Each front nozzle has a true light-scattering volume along its axis,
// plus short-lived irregular wisps entrained by the column. Geometry in cm.
// Separate from the ceiling jets so their authored direction stays intact.
struct FBoothFrontBank
{
    enum
    {
        Jets = 4,
        Sections = 4,
        Shafts = Jets * Sections,
        Count = Shafts + 6
    };

    float Lip = 135, PortZ = 104, Rise = 318, Reach = 268, Pressure = 1;
    float Wing = 0; // nonzero only for the two downward jets in the hall

    // Mount just under the beam intersections in blender/orrery/map.json.
    // The signed rise ends above heads (floor Z = -120, head Z about 55).
    static FBoothFrontBank Hall() { return {1339, 1020, -945, 0, 1.f, 581}; }

    static constexpr int PairSections = 11, PairWisps = 20;
    static constexpr float Stagger = .035f, Descent = .49f, Disperse = 1.10f;

    int Cells() const { return Wing > 0 ? PairSections * 2 : int(Count); }

    struct FCell
    {
        FVector At = FVector(0, 0, 0);
        float Radius = 0, Density = 0;
    };

    static float Ramp(float T)
    {
        T = FMath::Clamp(T, 0.f, 1.f);
        return T * T * (3.f - 2.f * T);
    }

    static float Side(int I) { return I & 1 ? 1.f : -1.f; }

    static float Delay(int I) { return (I < 2 ? .095f : 0.f) + (I & 1 ? .013f : 0.f); }

    // Valve timing travels from the ceiling down. When the valves shut,
    // the upper shafts clear first, leaving two rolling caps over the crowd.
    FCell DownJet(int I, float U, float Time, float Blast, const FVector& Eye) const
    {
        FCell C;
        const float T = Time - Stagger * I - U * Descent;
        const float Tail = FMath::Max(0.f, T - Blast);
        const float Release = Ramp(Tail / FMath::Lerp(.19f, Disperse, U));
        if (T <= 0.f || Release >= 1.f)
            return C;
        const float Wave = 12.f * T - 6.f * U + 1.75f * I;
        const float Spread = Ramp((U - .65f) / .35f);
        C.At = FVector(Lip + U * 24.f * FMath::Sin(Wave) + Tail * 55.f,
                       Side(I) * (Wing + U * (17.f * FMath::Cos(Wave * .71f) - 42.f * U) + Tail * 72.f),
                       PortZ + Rise * U - Tail * (108.f - 83.f * Spread));
        C.Radius = (61.f + 48.f * U + 31.f * Spread) * (1.f + .07f * FMath::Cos(Wave) + .22f * Release);
        const FVector D = C.At - Eye;
        const float Dist = float(FMath::Sqrt(D.X * D.X + D.Y * D.Y + D.Z * D.Z));
        C.Density =
            (.68f - .37f * U) * Pressure * Ramp(T / .07f) * (1 - Release) * Ramp((Dist - C.Radius - 120.f) / 150.f);
        return C;
    }

    FVector At(int I, float U, float Time) const
    {
        // A traveling eddy on each jet. The near pair flares outward while
        // the outside pair leans further into the room.
        const float X = Lip + Reach * U * (I < 2 ? 1.f : .89f);
        const float SideSlope = I < 2 ? .445f + U * .053f : .775f + U * .016f;
        const float Curl = Time * 9.2f - U * 4.8f + 1.97f * I;
        const float Y = (X + 52.f) * SideSlope + U * (11.f * FMath::Sin(Curl) + 6.f * FMath::Cos(Curl * 1.9f));
        return FVector(X + 11.f * U * FMath::Sin(Curl * .79f), Side(I) * Y,
                       PortZ + Rise * U * (1.2f - .2f * U) * (I < 2 ? 1.f : .81f) + U * 13.f * FMath::Cos(Curl));
    }

    FCell Sample(int Index, float Since, float Blast, const FVector& Eye) const
    {
        if (Wing > 0)
            return Index < Cells() ? DownJet(Index / PairSections, (Index % PairSections + .5f) / PairSections,
                                             Since, Blast, Eye)
                                   : FCell{};
        if (Index >= Shafts)
        {
            // A ribbon of cooler vapour carried sideways at first-row height.
            // It settles as it rolls away from the gear after the valve shuts.
            const float N = Index - Shafts - 2.5f, Edge = FMath::Abs(N) * .4f;
            const float T = Since - .07f - .14f * (1 - Edge);
            const float Tail = FMath::Max(0.f, T - Blast);
            const float E = Ramp(T / .21f) * (1 - Ramp(Tail / .99f));
            FCell C;
            if (E <= 0)
                return C;
            const float A = Since * 4.f - N * 1.8f;
            C.At = FVector(159.f + 12.f * FMath::Sin(A) + 89.f * Tail, 53.f * N + 12.f * FMath::Cos(A * .79f),
                           144.f + Edge * 11.f + 12.f * FMath::Sin(A * .87f) - 23.f * Tail);
            C.Radius = 66.f + 8.f * FMath::Cos(A) + 18.f * Tail;
            const FVector D = C.At - Eye;
            const float Clear =
                Ramp((float(FMath::Sqrt(D.X * D.X + D.Y * D.Y + D.Z * D.Z)) - C.Radius - 67.f) / 77.f);
            C.Density = E * Clear * (.26f + .15f * Edge) * Pressure;
            return C;
        }
        const int I = Index / Sections, J = Index % Sections;
        const float U = .09f + .232f * J;
        // Movement of the front is delayed along the jet. After cutoff
        // the base disappears first and the crown rolls out above heads.
        const float T = Since - Delay(I) - U * .31f;
        const float Release = FMath::Max(0.f, T - Blast);
        const float RampOut = Ramp(Release / (.18f + .81f * U));
        FCell C;
        if (T < 0 || RampOut >= 1.f)
            return C;
        C.At = At(I, U, Since) + FVector(123, Side(I) * 61, 28.f - 58.f * U) * double(Release);
        const float Size = (Lip + 52.f) / 235.f;
        C.Radius =
            (56.f + 68.f * U) * (.38f + .62f * Size) * (1.f + .46f * RampOut + .08f * FMath::Sin(T * 16 + I * 5));
        const FVector D = C.At - Eye;
        const float Dist = float(FMath::Sqrt(D.X * D.X + D.Y * D.Y + D.Z * D.Z));
        const float Clear = Ramp((Dist - C.Radius - 105.f) / 99.f);
        const float Across = (FMath::Abs(float(D.Y)) - C.Radius * .55f) / FMath::Max(150.f, float(D.X));
        const float Lane = Ramp((Across - .055f) / .20f);
        C.Density = (.85f - .57f * U) * Pressure * Ramp(T / .085f) * (1 - RampOut) * Clear * Lane;
        return C;
    }
};

struct FBoothSmoke
{
    FBoothFrontBank Front;

    // Integrate the flight of a turbulent front on a fixed grid. A free
    // particle can move its own diameter in one frame on the tallest stage.
    // Stratification keeps the flow connected at any frame rate.
    void FrontMist(float Gone, float Blast, const FVector& Cam)
    {
        if (Gone > Blast + 1.75f)
            return;
        auto Add = [&](FSmokePuff& P) {
            const FVector D = P.At - Cam;
            const float Far = float(FMath::Sqrt(D.X * D.X + D.Y * D.Y + D.Z * D.Z));
            P.Show *= Ease(76.f, 134.f, Far);
            if (P.Show > .002f)
                Puffs.Add(P);
        };
        for (int I = 0; I < FBoothFrontBank::Jets; ++I)
        {
            for (int J = 0; J < 11; ++J)
            {
                const float A = (J + .5f) / 11.f;
                const float Wave = 18.f * Gone - 14.f * A + I * 2.8f;
                const float U = A + .018f * FMath::Sin(Wave);
                const float Age = Gone - Front.Delay(I) - .38f * U;
                const float Tail = FMath::Max(0.f, Age - Blast);
                const float On = Ease(0, .092f, Age) * (1 - Ease(.0f, .42f + U * .84f, Tail));
                if (On <= 0.f)
                    continue;
                const float RollPhase = U * 31.f - Gone * 11.5f + I * 1.78f;
                const float Span = 6.f + U * 28.f;
                FSmokePuff P;
                P.bFront = true;
                P.Speed = FVector(0, 0, 0);
                P.At = Front.At(I, U, Gone) + FVector(161.f * Tail + Span * .46f * FMath::Cos(Wave),
                                                      Span * FMath::Sin(RollPhase) + Front.Side(I) * 68.f * Tail,
                                                      Span * .5f * FMath::Cos(RollPhase) - 65.f * Tail * Tail);
                P.Seed = FMath::Frac(J * .321f + I * .813f);
                P.Age = .34f + U * .3f + Gone * .17f;
                P.Life = 1.f;
                P.Turn = 11.f * FMath::Sin(Wave * .66f) + Front.Side(I) * (-6.f + 23.f * U * FMath::Cos(RollPhase));
                P.Wide = (73.f + 120.f * U) * (1.f + .18f * FMath::Sin(RollPhase * 1.24f) + Tail * .47f);
                // Stretch along the outflow with a softened texture. The
                // projected gaps between consecutive stations close even at
                // the lip and while the hot centre rises above the audience.
                P.Height = (70.f + .26f * Front.Rise + U * 96.f) * (1.f + .1f * FMath::Cos(Wave));
                P.Show = (.315f - .113f * U) * On * Front.Pressure * (.86f + .14f * FMath::Cos(RollPhase));
                Add(P);
            }
        }
        // Two horizontal layers of cold spill. Their overlap bridges the
        // centre of the booth, with the thickest curls below the four jets.
        for (int Layer = 0; Layer < 2; ++Layer)
            for (int J = -4; J <= 4; ++J)
            {
                const float V = J + Layer * .46f - .23f, Edge = FMath::Min(1.f, FMath::Abs(V) * .29f);
                const float T = Gone - .045f - .12f * (1 - Edge) - .075f * Layer;
                const float Tail = FMath::Max(0.f, T - Blast);
                const float On = Ease(0, .24f, T) * (1 - Ease(.028f, 1.18f + .20f * Layer, Tail));
                if (On <= 0.f)
                    continue;
                const float A = Gone * (4.6f + 1.7f * Layer) - V * 1.76f;
                FSmokePuff P;
                P.bFront = P.bBank = true;
                P.Speed = FVector(0, 0, 0);
                P.At = FVector(92.f + 43.f * Layer + 83.f * Tail + 10.f * FMath::Cos(A),
                               V * (33.f + 11.f * Layer) + 14.f * FMath::Sin(.83f * A),
                               141.f + Layer * 14.f + 8.f * Edge + 9.f * FMath::Sin(A) +
                                   4.f * FMath::Sin(2.51f * A) - 19.f * Tail);
                P.Turn = 11.f * FMath::Sin(.73f * A) + 7.f * FMath::Cos(1.8f * A);
                P.Wide = (130.f + 22.f * Layer + 21.f * FMath::Sin(A * 1.4f)) * (1.f + .32f * Tail);
                P.Height = 60.f + 15.f * Layer + 16.f * Edge + 14.f * FMath::Cos(A * .77f) + 19.f * Tail;
                P.Seed = FMath::Frac((J + 5) * .419f + .516f * Layer);
                P.Age = .49f + Layer * .077f + Gone * .132f;
                P.Life = 1.f;
                P.Show = (.178f + .071f * Edge) * On * Front.Pressure * (.9f + .1f * FMath::Sin(1.31f * A));
                Add(P);
            }
    }

    static constexpr int32 Most = 380; // puffs at once
    TArray<FSmokePuff> Puffs;
    float Thick = 1, Fade = 2.4f, Body = .17f, Stay = 1.2f, Lane = .7f, Apart = 0, Girth = 1, Owed = 0;
    uint32 Dice = 0x7a31c5; // Thick to Girth: what they do is written at ASmokeCannon in BoothFx.h, which hands
                            // them over every picture

    // Apply once to the authored tuning. The hall uses its own paired jets.
    void Thicken(bool bHall, bool bIslandCore)
    {
        if (bHall)
            return;
        Thick *= 1.21f;
        Girth *= 1.10f;
        Fade *= 1.10f;
        Body *= 1.1f;
        // The near columns in ISLANDCORE already cover most of the front row.
        // Part them slightly so the larger puffs stay clear of the decks.
        if (bIslandCore)
            Lane = FMath::Min(1.f, Lane + .1f);
    }

    float Roll(float A = 0, float B = 1)
    {
        Dice ^= Dice << 13;
        Dice ^= Dice >> 17;
        Dice ^= Dice << 5;
        return A + (B - A) * float(Dice & 0xffffff) / float(0xffffff);
    }

    static float Ease(float A, float B, float X)
    {
        const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f);
        return T * T * (3 - 2 * T);
    }

    /** Gone: seconds since the button. Blast: how long the valves stay open. Inward: how far the columns lean to
     * the middle, 0 straight down, 1 all the way. */
    void Step(float Dt, float Gone, float Blast, const TArray<FVector>& Nozzles, float Inward, const FVector& Cam)
    {
        if (Front.Wing > 0)
        {
            // Follow the same descending flow as the lit fog. Skip the
            // normal front bank to leave the booth and center lane clear.
            int Live = 0;
            if (Gone >= Blast + Front.Stagger + Front.Descent + Front.Disperse)
            {
                while (Puffs.Num())
                    Puffs.Pop();
                return;
            }
            for (int I = 0; I < 2; ++I)
                for (int J = 0; J < Front.PairWisps; ++J)
                {
                    const float U = (J + .5f) / Front.PairWisps;
                    const FBoothFrontBank::FCell C = Front.DownJet(I, U, Gone, Blast, Cam);
                    if (C.Density <= .003f)
                        continue;
                    FSmokePuff P;
                    const float A = Gone * 14.f - U * 32.f + I * 4.f;
                    P.bFront = true;
                    P.At = C.At +
                           FVector(U * 19.f * FMath::Sin(A), U * 26.f * FMath::Cos(A), 7.f * FMath::Cos(1.33f * A));
                    P.Speed = FVector(0, 0, 0);
                    P.Seed = FMath::Frac(.419f * J + .67f * I);
                    P.Age = .25f + U * .35f + Gone * .14f;
                    P.Life = 1.f;
                    P.Turn = (9.f + 16.f * U) * FMath::Sin(.73f * A);
                    P.Wide = C.Radius * (1.46f + .71f * U + .19f * FMath::Cos(A));
                    P.Height = 148.f + 66.f * U + 15.f * FMath::Cos(A);
                    P.Show = (.56f + .09f * FMath::Sin(A)) * C.Density;
                    if (Live < Puffs.Num())
                        Puffs[Live] = P;
                    else
                        Puffs.Add(P);
                    ++Live;
                }
            while (Puffs.Num() > Live)
                Puffs.Pop();
            return;
        }
        // Rebuild the flow field from its clock. Keep ceiling particles.
        for (int32 I = Puffs.Num() - 1; I >= 0; --I)
            if (Puffs[I].bFront)
            {
                Puffs[I] = Puffs[Puffs.Num() - 1];
                Puffs.Pop();
            }
        const int32 Num = Nozzles.Num();
        const float Rate = Num ? FMath::Min(54.f, 134.f / Num) : 0.f;
        double Mid = 0;
        for (int32 J = 0; J < Num; ++J)
            Mid += Nozzles[J].Y / Num; // a club with one jet blows a little harder
        if (Gone < Blast)
            for (Owed += Dt * Rate; Owed >= 1; Owed -= 1)
                for (int32 J = 0; J < Num; ++J)
                {
                    if (Num > 2 && J < 2 && Gone < .32f)
                        continue; // keep a lead pair open on the downbeat, even with only two nozzles
                    const FVector& N = Nozzles[J];
                    const FVector To(N.X + 30, N.Y * (1 - Inward) + (N.Y < Mid ? -Apart : Apart), -48), D = To - N;
                    const double L = FMath::Sqrt(D.X * D.X + D.Y * D.Y + D.Z * D.Z), Fast = Roll(1300, 1850) / L;
                    FSmokePuff P;
                    P.At = N;
                    P.Speed =
                        FVector(D.X + Roll(-.11f, .11f) * L * Girth, D.Y + Roll(-.11f, .11f) * L * Girth, D.Z) *
                        Fast;
                    P.At = P.At + P.Speed * double((Owed - 1) / Rate);
                    P.Life = Roll(4.5f, 9.f) * Stay;
                    P.Size = Roll(70, 112) * Girth;
                    P.Grow = Roll(180, 420) * Girth;
                    P.Turn = Roll(0, 360);
                    P.Spin = Roll(-16, 16);
                    P.Seed = Roll();
                    P.Thick = Roll(.6f, 1.15f);
                    P.bWisp = J < 2 && Roll() < .07f;
                    Puffs.Add(P);
                }
        for (int32 I = Puffs.Num() - 1; I >= 0; --I)
        {
            FSmokePuff& P = Puffs[I];
            P.Age += Dt;
            if (P.Age > P.Life)
            {
                Puffs[I] = Puffs[Puffs.Num() - 1];
                Puffs.Pop();
                continue;
            }
            const double Fast = FMath::Sqrt(P.Speed.X * P.Speed.X + P.Speed.Y * P.Speed.Y + P.Speed.Z * P.Speed.Z);
            P.Speed = P.Speed * double(FMath::Exp(-Dt * (Fast > 300 ? 1.3f : .8f)));
            const float W = P.Age * 1.7f + P.Seed * 40;
            P.Speed = P.Speed + FVector(FMath::Sin(W), FMath::Sin(W * 1.3f + 2), .5f * FMath::Sin(W * .9f + 4)) *
                                    double(55 * Dt);
            P.At = P.At + P.Speed * double(Dt);
            P.Turn += P.Spin * Dt;
            if (P.At.Z < 60 && !P.bDown)
            {
                const float A = Roll(0, 2 * PI), Out = FMath::Max(120.f, float(-P.Speed.Z) * Roll(.20f, .62f));
                P.bDown = true;
                P.At.Z = 60;
                P.Speed = FVector(P.Speed.X * .4 + FMath::Cos(A) * Out, P.Speed.Y * .4 + FMath::Sin(A) * Out,
                                  Roll(10, 60) * Girth);
                if (Roll() < .4f)
                    P.Life = FMath::Min(P.Life, P.Age + Roll(.7f, 1.4f));
            } // hits the people and rolls out over their heads. Four in ten end there: the cloud is made of fewer,
              // thicker cards, that looks fuller and costs less
            if (P.At.Z < 50)
                P.At.Z = 50;
            if (P.At.Z > 230 && P.bDown)
                P.Speed.Z -= 90 * Dt; // cold and heavy: it stays low, so the lights above it stay in view
            const float Off = (FMath::Abs(float(P.At.Y)) - P.Wide * .25f) / FMath::Max(150.f, float(P.At.X) + 52),
                        Beside = Ease(.10f, .40f, Off); // how far beside your straight view over the crowd, seen
                                                        // from the decks: 0 in the middle, 1 past it
            if (P.bWisp && P.bDown)
            {
                P.Speed.X -= 85 * Dt;
                P.Speed.Y += (P.At.Y < 0 ? -40 : 40) * Dt;
            }
            else
            {
                if (P.At.X < 420)
                    P.Speed.X += 260 * Dt;
                if (P.bDown)
                    P.Speed.Y += (P.At.Y < 0 ? -1 : 1) * 150 * Lane * (1 - Beside) * Dt;
            } // away from the booth, except for the few wisps that slip past at the sides. And out of the middle:
              // the cloud parts into two banks
            // how solid it is
            P.Wide = P.Size + P.Grow * FMath::Pow(1 - FMath::Exp(-P.Age * 1.7f), 1.15f);
            const float X = float(P.At.X), Side = Ease(400, 600, FMath::Abs(float(P.At.Y))),
                        Floor = Ease(170, 430, X - P.Wide * .15f);
            const FVector C = P.At - Cam;
            const float Clear =
                Ease(.10f, .40f,
                     (FMath::Abs(float(C.Y)) - P.Wide * .25f) /
                         FMath::Max(150.f, float(C.X))); // the same middle, but from where you stand
            float S = FMath::Min(.97f, Thick * P.Thick * FMath::Lerp(.97f, Body, FMath::Min(1.f, P.Age / Fade))) *
                      FMath::Min(1.f, P.Age * 14) * (1 - Ease(.4f, 1, P.Age / P.Life));
            S *= FMath::Max(Floor, Side * .16f * Ease(-500, -150, X)) *
                 (1 - Lane * (1 - Clear)); // it stays full and then goes, it doesn't hang around as a thin veil
            const float Far = FMath::Sqrt(float(C.X * C.X + C.Y * C.Y + C.Z * C.Z));
            S *= 1 - Ease(.85f, 1.5f, P.Wide / FMath::Max(1.f, Far));
            // Keep the accumulated opacity of ceiling jets under control where
            // the two banks overlap in perspective. Include the puff radius,
            // rather than testing just its centre.
            const float Rim = (FMath::Abs(float(C.Y)) - .37f * P.Wide) / FMath::Max(150.f, float(C.X));
            const float Window = Ease(.11f, .38f, Rim);
            P.Show = S * Ease(110, 420, Far - P.Wide * .25f) *
                     FMath::Lerp(.18f, 1.f, Window); // nothing big may come close to your eyes, wherever you stand
        }
        FrontMist(Gone, Blast, Cam);
        while (Puffs.Num() > Most)
        {
            int32 Old = 0;
            for (int32 I = 1; I < Puffs.Num(); ++I)
                if (!Puffs[I].bFront &&
                    (Puffs[Old].bFront || Puffs[I].Age / Puffs[I].Life > Puffs[Old].Age / Puffs[Old].Life))
                    Old = I;
            Puffs[Old] = Puffs[Puffs.Num() - 1];
            Puffs.Pop();
        } // the oldest go first
    }
};
