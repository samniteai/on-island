// The kick you feel in the booth. After the idea of a drum bus box, but far lighter and only below 180 Hz: it hears
// where a kick starts, so the limiter can leave its front alone, and it gives the bass a clean second and third
// harmonic, a few percent, so you still follow the bassline on headphones and small speakers. Nothing above that,
// so it never turns into crunch. Tried on real drops and left out: a boost on the kick's front before the limiter
// and a ringing low note under it. Both only fill the room the kick itself needs, and it came out flatter.
#pragma once
#include "CoreMinimal.h"

struct FBoothThump
{
    static constexpr float
        Second = .04f,
        Third = .02f, Damp = 480.f, From = 1.2f, To = 1.9f, Short = .012f, Rise = .040f,
        Fall = .120f; // how strong the two harmonics are, where they end (Hz), how much louder than just before the
                      // sound has to get to count as a hit, and how fast it listens (seconds)
    float Hit = 0; // 1 at the front of a kick, gone some 50 ms later

    void Init(float Rate)
    {
        auto Pole = [Rate](float Sec) {
            return FMath::Exp(-1 / (Sec * Rate));
        };
        auto Cut = [Rate](float Hz) {
            return 1 - FMath::Exp(-2 * PI * Hz / Rate);
        };
        Drop = Pole(Short);
        Up = 1 - Pole(Rise);
        Down = 1 - Pole(Fall);
        Quick = 1 - Pole(.0015f);
        Hold = Pole(.045f);
        Dull = Cut(Damp);
        Rumble = Cut(45);
        Hit = Now = Usual = Level = Dc = D1 = D2 = 0;
    }

    /** Takes the lows and the whole song, both sides together. Gives back the harmonics to add to each side. */
    FORCEINLINE float Run(float Low, float All)
    {
        Now = FMath::Max(FMath::Abs(All), Now * Drop);
        Usual += (Now - Usual) * (Now > Usual ? Up : Down);
        Hit += (FMath::Clamp((Now / (Usual + .05f) - From) / (To - From), 0.f, 1.f) - Hit) * Quick;
        Level = FMath::Max(FMath::Abs(Low), Level * Hold);
        const float U = Low / (Level + .02f),
                    E = Level *
                        (Second * (2 * U * U - 1) +
                         Third * U *
                             (3 -
                              4 * U * U)); // measured against its own level, so a quiet bassline gets its share
                                           // too. For one note these are exactly twice and three times its pitch
        Dc += (E - Dc) * Rumble;
        D1 += (E - Dc - D1) * Dull;
        D2 += (D1 - D2) * Dull;
        return D2;
    }

private:
    float Drop = 0, Up = 0, Down = 0, Quick = 0, Hold = 0, Dull = 0, Rumble = 0, Now = 0, Usual = 0, Level = 0,
          Dc = 0, D1 = 0, D2 = 0;
};
