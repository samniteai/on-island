// ROOM FIVE only. A suspended performer in the opening between the two lighting trusses.
#include "OrreryShow.h"
#include "BoothIntro.h"
#include "IslandCore.h"
#include "Components/AudioComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Sound/SoundWave.h"

namespace HighWire
{
    enum EPart
    {
        Line,
        Suit,
        Head,
        Mouth,
        Sleeve,
        Wrist,
        Glove,
        Breeches,
        Sock,
        Boot,
        Stride = 6,
        Wince = Sleeve + 2 * Stride,
        Bulb,
        Pail,
        Bail,
        Water,
        Rod,
        Leader,
        Bobber,
        FirstFish
    };

    constexpr int32 Jolts = 5, Fish = Jolts * 2, FirstDrop = FirstFish + 2 * Fish, Count = FirstDrop + Jolts * 12;
    constexpr double CryAt = 6.68, Period = .627, First = CryAt - Period;

    double Throb(double T)
    {
        const double U = .5 + .5 * FMath::Cos((T - First) * 2. * UE_DOUBLE_PI / Period);
        return U * U * FMath::SmoothStep(First - .4, First - .1, T) *
               (1. - FMath::SmoothStep(First + 4 * Period + .22, First + 4 * Period + .56, T));
    }

    // Sample the same swinging rig at the current time and at the instant a
    // fish clears the lip. Once airborne nothing is attached to the hand.
    struct FPose
    {
        double L, Pain, Kick, Tip;
        FVector Junction, Hip, Hand, Hinge, Rim;
        FQuat HangQ, BodyQ, BailQ, CanQ;

        FPose(FVector Pin, double T)
        {
            L = FMath::Max(100., Pin.Z - 636.);
            Pain = Throb(T - .052);
            Kick = T * 11.7 + .78 * FMath::Sin(2.91 * T);
            const double Phase = T * FMath::Sqrt(981. / (L + 106.));
            const double Swing = .115 * FMath::Sin(Phase) + .018 * FMath::Sin(2.17 * Phase + .85);
            const double Arc = .026 * FMath::Cos(.84 * Phase);
            const FVector Down(FMath::Sin(Arc) * FMath::Cos(Swing), FMath::Sin(Swing),
                               -FMath::Cos(Arc) * FMath::Cos(Swing));
            HangQ = FQuat::FindBetweenNormals(-FVector::UpVector, Down);
            Junction = Pin + L * Down;
            BodyQ = HangQ * FRotator(-2. + 4. * FMath::Cos(Phase) - 9. * Pain,
                                     -7. + 12. * FMath::Sin(1.67 * Phase) + 12. * Pain,
                                     4. * FMath::Sin(T * 3.1) - 9. * Pain)
                                .Quaternion();
            Hip = Junction - BodyQ.RotateVector(FVector(-6, 0, 133));
            // The wrist snaps up first. The bail swings on the fist, then the
            // heavy pail swings about the two pins just under its rim.
            const double Tug = Throb(T - .093);
            Hand = FVector(23. + 6. * FMath::Cos(Kick), -55. - 7. * Tug, 43. + 30. * Tug + 6. * FMath::Cos(Kick));
            const double Lag = Throb(T - .205);
            BailQ = FQuat(FVector::ForwardVector, -.31 * Throb(T - .163) + .094 * FMath::Cos(6.1 * T));
            Hinge = At(Hand + FVector(0, 0, -7.)) - BailQ.RotateVector(FVector(0, 0, 18.4));
            Tip = .048 + .062 * FMath::Sin(5.8 * T) + .84 * Lag;
            CanQ = FQuat(FVector::ForwardVector, Tip);
            Rim = Hinge + CanQ.RotateVector(FVector(0, 0, 4));
        }

        FVector At(FVector P) const { return Hip + BodyQ.RotateVector(P); }

        FVector Lip(double Across) const
        {
            return Rim + CanQ.RotateVector(FVector(Across, -FMath::Sqrt(256. - Across * Across), 1.5));
        }
    };

    // The elbow bends to the outside, with a small forward component on the upstroke.
    FVector Elbow(const FVector& A, const FVector& B, double Side)
    {
        const FVector D = B - A, U = D.GetSafeNormal();
        const double L = D.Size(), Along = (31. * 31. - 29. * 29. + L * L) / (2. * L);
        const FVector Pole(-.30, Side, -.24);
        const FVector Out = (Pole - U * (U | Pole)).GetSafeNormal();
        return A + U * Along + Out * FMath::Sqrt(FMath::Max(0., 31. * 31. - Along * Along));
    }
}

void AOrreryShow::HangWire()
{
    using namespace HighWire;
    const FOrreryPiece* Portal =
        Pieces.FindByPredicate([](const FOrreryPiece& P) { return P.Bank == FOrreryRig::Rings; });
    if (!Portal)
        return;
    WirePin = FVector(Portal->At.X + 21., Portal->At.Y, RoofZ);
    UMaterialInterface* Fabric =
        LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Orrery/HighWire/M_HighWire.M_HighWire"));
    if (!Fabric)
        return;
    WireDye = UMaterialInstanceDynamic::Create(Fabric, this);
    WireCry = LoadObject<USoundWave>(nullptr, TEXT("/Game/Orrery/HighWire/WireCry.WireCry"));
    const TCHAR* Names[] = {TEXT("Line"),  TEXT("Suit"),  TEXT("Head"),     TEXT("Mouth"), TEXT("Sleeve"),
                            TEXT("Wrist"), TEXT("Glove"), TEXT("Breeches"), TEXT("Sock"),  TEXT("Boot")};
    TArray<UStaticMesh*> Parts;
    auto LoadPiece = [&](const TCHAR* Folder, const TCHAR* Name) {
        const FString Path =
            FString::Printf(TEXT("/Game/Orrery/%s/Wire%s/StaticMeshes/Wire%s.Wire%s"), Folder, Name, Name, Name);
        UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path);
        Parts.Add(Mesh);
        return Mesh != nullptr;
    };
    for (const auto* Name : Names)
        if (!LoadPiece(TEXT("HighWire"), Name))
            return;
    for (int32 K = 0; K < Stride; ++K)
    {
        UStaticMesh* Copy = Parts[Sleeve + K];
        Parts.Add(Copy);
    }
    const TCHAR* Props[] = {TEXT("Wince"),  TEXT("Bulb"),  TEXT("Pail"),   TEXT("Bail"), TEXT("Water"), TEXT("Rod"),
                            TEXT("Leader"), TEXT("Float"), TEXT("Goldie"), TEXT("Fan"),  TEXT("Splash")};
    for (const auto* Name : Props)
        if (!LoadPiece(TEXT("Spill"), Name))
            return;
    UMaterialInterface* Steel = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Orrery/Spill/M_Pail.M_Pail"));
    if (!Steel)
        return;
    CanDye = UMaterialInstanceDynamic::Create(Steel, this);
    NoseDye = UMaterialInstanceDynamic::Create(Fabric, this);
    for (int32 I = 0; I < Count; ++I)
    {
        UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
        C->SetMobility(EComponentMobility::Movable);
        C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        C->SetGenerateOverlapEvents(false);
        C->SetCanEverAffectNavigation(false);
        C->SetCastShadow(false);
        const int32 Index = I < FirstFish ? I : (I < FirstDrop ? FirstFish + (I - FirstFish) % 2 : FirstFish + 2);
        C->SetStaticMesh(Parts[Index]);
        C->SetMaterial(0, I == Bulb ? NoseDye.Get() : (I == Pail || I == Bail ? CanDye.Get() : WireDye.Get()));
        C->RegisterComponent();
        WireParts.Add(C);
    }
    MoveWire(0.f, nullptr);
    UE_LOG(LogBooth, Display, TEXT("High wire in %s at %s, %d pieces, cry %d"),
           *UGameplayStatics::GetCurrentLevelName(this), *WirePin.ToString(), WireParts.Num(),
           int32(WireCry != nullptr));
}

void AOrreryShow::MoveWire(float Dt, const ABoothIntro* In)
{
    using namespace HighWire;
    if (WireParts.Num() != Count)
        return;
    const bool Flying = In && In->bShowing && In->bFlying;
    const float Fly = Flying ? In->Clock : 0.f;
    // In a quiet groove the crossbars otherwise hide the hat from the drone.
    // Use the same tilt for the truss, its cables and lights. A higher show cue still wins.
    const float TargetAngle =
        36.f * FMath::SmoothStep(0.f, 6.4f, Fly) * (1.f - FMath::SmoothStep(8.65f, 14.8f, Fly));
    FlyTilt = FMath::FInterpConstantTo(FlyTilt, TargetAngle, Dt, 10.f);
    const float Lit = FMath::SmoothStep(3.65f, 5.7f, Fly) * (1.f - FMath::SmoothStep(8.35f, 10.f, Fly));
    if (Lit != WireLight)
    {
        WireLight = Lit;
        CanDye->SetScalarParameterValue(TEXT("Approach"), Lit);
        WireDye->SetScalarParameterValue(TEXT("Approach"), Lit);
    }
    // Play once as the drone approaches. Skipping the shot must not carry a shout into the mix.
    if (!bCried && Fly >= CryAt && Fly < CryAt + .45f)
    {
        bCried = true;
        if (WireCry)
            CryPlaying = UGameplayStatics::SpawnSound2D(this, WireCry, .092f, 1.f, Fly - CryAt);
        UE_LOG(LogBooth, Display, TEXT("High wire flyby at %.2f"), Fly);
    }
    if ((!Flying || Fly > 9.f) && CryPlaying)
    {
        if (IsValid(CryPlaying) && CryPlaying->IsPlaying())
            CryPlaying->FadeOut(.10f, 0.f);
        CryPlaying = nullptr;
    }
    const bool Change = Flying != bWireFlying || WireLight < 0.f;
    if (Change)
    {
        bWireFlying = Flying;
        WireParts[Head]->SetVisibility(!Flying);
        for (int32 Id = Wince; Id < Count; ++Id)
            WireParts[Id]->SetVisibility(Flying && Id < FirstFish);
        UE_LOG(LogBooth, Display, TEXT("Fishing props active %d at %.2f"), int32(Flying), Fly);
    }
    if (!Flying && !Change)
        return;
    // Only a dim, still silhouette remains above the decks outside the fly-in.
    const double T = Fly;
    const FPose Rig(WirePin, T);
    const double Burst = Flying ? .48 + .52 * Rig.Pain : 0.;
    const double Kick = Rig.Kick;
    const FQuat& BodyQ = Rig.BodyQ;
    auto At = [&](FVector V) {
        return Rig.At(V);
    };
    auto Put = [this](int32 Id, const FVector& P, const FQuat& Q, const FVector& Scale = FVector::OneVector) {
        WireParts[Id]->SetWorldTransform(FTransform(Q, P, Scale));
    };
    Put(Line, Rig.Junction, Rig.HangQ, FVector(1, 1, Rig.L / 100.));
    Put(Suit, Rig.Hip, BodyQ);
    const double Flash = Throb(T);
    const double Flinch = Rig.Pain;
    const FQuat Face =
        BodyQ * FRotator(-17. + 32. * Flinch + 7. * FMath::Sin(Kick), 13. * FMath::Sin(T * 3.7) + 6. * Flinch,
                         11. * FMath::Cos(5.61 * T) - 17. * Flinch)
                    .Quaternion();
    const FVector Chin = At(FVector(0, 0, 64));
    Put(Flying ? Wince : Head, Chin, Face);
    const double Open = .19 + .17 * Burst + .76 * Flinch;
    Put(Mouth, Chin + Face.RotateVector(FVector(11.54, 0, 5.18 - 1.3 * Flinch)), Face, FVector(1, 1, Open));
    if (Flying)
    {
        NoseDye->SetScalarParameterValue(TEXT("Approach"),
                                         Lit * (.16f + (ABoothShow::Flashing() ? 3.45f : .72f) * float(Flash)));
        Put(Bulb, Chin + Face.RotateVector(FVector(15. + 1.9 * Flash, 0, 10.6 + 2.45 * Flash)), Face,
            FVector(1. + .46 * Flash));
        Put(Bail, Rig.Hinge, Rig.BailQ);
        Put(Pail, Rig.Rim, Rig.CanQ);
        const double Tilt = FMath::Abs(Rig.Tip);
        const double Depth = FMath::Max(6.2, 15.4 * FMath::Sin(Tilt));
        Put(Water, Rig.Rim - FVector(0, 0, Depth), FQuat::Identity, FVector(1, 1. / FMath::Cos(Tilt), 1));
    }
    for (int32 I = 0; I < 2; ++I)
    {
        const double S = I ? 1. : -1.;
        const int32 J = I * Stride;
        // Pump each knee forward before snapping the corresponding lower leg out.
        const double Step = Kick + I * UE_DOUBLE_PI + .19 * FMath::Sin(T * (I ? 2.1 : 2.6));
        const double KneeUp = Flying ? 34. + 10. * Burst + (13. + 24. * Burst) * FMath::Sin(Step) : 12.;
        const double Curl = Flying ? 56. + (16. + 30. * Burst) * FMath::Cos(Step + .07) : 23.;
        const FQuat Thigh = FRotator(KneeUp, S * 10., -S * (8. + 6. * FMath::Cos(Step))).Quaternion();
        const FQuat Calf = Thigh * FRotator(-Curl, 0., 0.).Quaternion();
        const FVector Leg(0., 10. * S, -2.), Knee = Leg + Thigh.RotateVector(FVector(0, 0, -43)),
                                             Ankle = Knee + Calf.RotateVector(FVector(0, 0, -40));
        Put(Breeches + J, At(Leg), BodyQ * Thigh);
        Put(Sock + J, At(Knee), BodyQ * Calf);
        Put(Boot + J, At(Ankle),
            BodyQ * Calf * FRotator(-10. + 15. * FMath::Sin(Step - .5), S * 9., S * 4.).Quaternion());

        const FVector Shoulder(0., 19. * S, 49.);
        const FVector Hand = !Flying  ? FVector(8., S * 32., 6.)
                             : I == 0 ? Rig.Hand
                                      : FVector(21. + 6. * FMath::Sin(Kick), 51. + 6. * Flinch,
                                                60. + 15. * FMath::Sin(Step) - 14. * Flinch);
        const FVector Bend = HighWire::Elbow(Shoulder, Hand, S);
        auto Arm = [&](int32 Id, FVector A, FVector B, double Long) {
            const FVector D = B - A;
            const FQuat Rot = FQuat::FindBetweenNormals(-FVector::UpVector, D.GetSafeNormal());
            Put(Id, At(A), BodyQ * Rot, FVector(1, 1, D.Size() / Long));
        };
        Arm(Sleeve + J, Shoulder, Bend, 31.);
        Arm(Wrist + J, Bend, Hand, 29.);
        const FQuat Grip = I ? FRotator(0, 75, 0).Quaternion() : FRotator(0, 90, 0).Quaternion();
        Put(Glove + J, At(Hand), BodyQ * Grip);
        if (I && Flying)
        {
            const FVector Handle = At(Hand + FVector(0, 0, -7.));
            const FQuat Cane = BodyQ * FRotator(-4. + 12. * FMath::Sin(Kick), 0,
                                                23. + 23. * Throb(T - .105) + 5. * FMath::Sin(T * 7.))
                                           .Quaternion();
            Put(Rod, Handle, Cane);
            const FVector Tip = Handle + Cane.RotateVector(FVector(0, 18, 103));
            const FQuat FloatSway =
                FRotator(6. * FMath::Sin(T * 6.), 0, 16. * FMath::Sin(T * 5.6) - 12.).Quaternion();
            Put(Leader, Tip, FloatSway, FVector(1, 1, .69));
            Put(Bobber, Tip + FloatSway.RotateVector(FVector(0, 0, -69)), FloatSway);
        }
    }
    if (!Flying)
        return;
    // Two fish and twelve little sprays per tip. Evaluate the hinge at the
    // moment of release, not at the current hand position. Time is in seconds
    // and world units are centimetres. Skips cannot leave particles behind.
    for (int32 I = 0; I < Fish + 12 * Jolts; ++I)
    {
        const bool bFish = I < Fish;
        const int32 K = bFish ? I : I - Fish;
        const int32 Wave = K / (bFish ? 2 : 12);
        const int32 Id = bFish ? FirstFish + 2 * K : FirstDrop + K;
        const double Seed = I * 2.399963;
        const double Start =
            First + Wave * Period + .201 + (bFish ? ((K & 1) ? .037 : -.033) : (K % 12 - 5.5) * .011);
        const double Age = T - Start;
        const double Life = bFish ? .97 : .68 + .16 * FMath::Sin(Seed);
        const bool bFree = Age >= 0. && Age < Life;
        auto Show = [&](int32 Part, bool bOn) {
            if (WireParts[Part]->IsVisible() != bOn)
                WireParts[Part]->SetVisibility(bOn);
        };
        if (!bFree)
        {
            Show(Id, false);
            if (bFish)
                Show(Id + 1, false);
            continue;
        }
        const FPose Source(WirePin, Start);
        const bool bSpilled = Source.Tip > .40;
        Show(Id, bSpilled);
        if (bFish)
            Show(Id + 1, bSpilled);
        if (!bSpilled)
            continue;
        const double Side = 7. * FMath::Sin(Seed);
        const FVector Lip = Source.Lip(Side);
        const FVector Inherit = (Lip - FPose(WirePin, Start - .012).Lip(Side)) / .012;
        const FVector Speed =
            Inherit.GetClampedToMaxSize(160.) * .46 +
            FVector(Side * 6., -76. - 42. * FMath::Cos(Seed), 42. + 38. * FMath::Sin(Seed * 1.77));
        const FVector Pos = Lip + Age * Speed - FVector(0, 0, 490.5 * Age * Age);
        const double Size = (1. - FMath::SmoothStep(.79 * Life, Life, Age)) * FMath::SmoothStep(-.012, .048, Age);
        if (bFish)
        {
            const FQuat FishQ = FRotator(22. * FMath::Sin(Seed + Age * 12), 18. * FMath::Cos(Age * 14. + Seed),
                                         135. + 40. * FMath::Cos(Seed) + Age * (K & 1 ? 315. : -287.))
                                    .Quaternion();
            const double Scale = Size * (.99 + .15 * FMath::Sin(Seed));
            Put(Id, Pos, FishQ, FVector(Scale));
            Put(Id + 1, Pos + FishQ.RotateVector(FVector(0, -6.6 * Scale, 0)),
                FishQ * FRotator(0, 39. * FMath::Sin(Age * 29. + Seed), 0).Quaternion(), FVector(Scale));
        }
        else
        {
            const FVector Travel = Speed - FVector(0, 0, 981. * Age);
            Put(Id, Pos, FQuat::FindBetweenNormals(FVector::UpVector, Travel.GetSafeNormal()),
                FVector(Size, Size, Size * (.85 + .0023 * Travel.Size())));
        }
    }
}
