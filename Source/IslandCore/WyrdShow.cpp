#include "WyrdShow.h"
#include "BoothOptics.h"
#include "BoothDeck.h"
#include "BoothLag.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/PointLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"

namespace WyrdLight
{
    const FLinearColor Dusk(.32f, .44f, .78f); // the last blue of the evening

    /** Pan: degrees to the DJ's right. Down: degrees below level. Everything here points out over the crowd */
    FVector Point(float Pan, float Down)
    {
        return FRotator(-FMath::Clamp(Down, -10.f, 80.f), FMath::Clamp(Pan, -85.f, 85.f), 0).Vector();
    }
}

using namespace WyrdLight;

void AWyrdShow::Hang()
{
    ABoothShow::Hang();
    const auto Quiet = LOAD_NoWarn | LOAD_Quiet;
    if (Beams)
        if (UMaterialInterface* Soft = LoadObject<UMaterialInterface>(
                nullptr, TEXT("/Game/Fugue/M_FugueBeam.M_FugueBeam"), nullptr, Quiet))
            Beams->SetMaterial(0, Soft);
    if (Flares)
        if (UMaterialInterface* Glow2 = LoadObject<UMaterialInterface>(
                nullptr, TEXT("/Game/Wyrd/Mat/M_WyrdFlare.M_WyrdFlare"), nullptr, Quiet))
            Flares->SetMaterial(0, Glow2); // the shared one only shows from behind
    if (UMaterialParameterCollection* Crowd = LoadObject<UMaterialParameterCollection>(
            nullptr, TEXT("/Game/Crowd/MPC_Crowd.MPC_Crowd"), nullptr, Quiet))
    {
        People = Crowd;
        UKismetMaterialLibrary::SetScalarParameterValue(this, Crowd, TEXT("Edge"), CrowdEdge);
        UKismetMaterialLibrary::SetScalarParameterValue(this, Crowd, TEXT("Guests"), GuestRim);
        UKismetMaterialLibrary::SetScalarParameterValue(this, Crowd, TEXT("Warm"), GuestWarm);
        UKismetMaterialLibrary::SetScalarParameterValue(this, Crowd, TEXT("Flash"), GuestFlash);
    } // only for this world, the other clubs keep their own
    Dials = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Wyrd/MPC_Wyrd.MPC_Wyrd"), nullptr, Quiet);
    Films.Reset();
    for (const TCHAR* N : {TEXT("Ripples"), TEXT("Embers"), TEXT("Nebula"), TEXT("Fire")})
        Films.Add(LoadObject<UTexture>(nullptr, *FString::Printf(TEXT("/Game/Wyrd/Tent/T_Tent%s.T_Tent%s"), N, N),
                                       nullptr, Quiet));
    Cloth.Reset();
    for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
        if (UStaticMeshComponent* C = It->GetStaticMeshComponent())
        {
            const int32 Slot = C->GetMaterialIndex(TEXT("TentScreen"));
            if (Slot >= 0)
                if (UMaterialInstanceDynamic* D = C->CreateDynamicMaterialInstance(Slot))
                {
                    Cloth.Add(D);
                    for (const TCHAR* P : {TEXT("FilmA"), TEXT("FilmB")})
                        if (Films[0])
                            D->SetTextureParameterValue(P, Films[0]);
                }
        }
    House.Reset();
    HouseFull.Reset();
    for (TActorIterator<APointLight> It(GetWorld()); It; ++It)
        if (It->ActorHasTag(TEXT("House")))
            if (UPointLightComponent* L = Cast<UPointLightComponent>(It->GetLightComponent()))
            {
                House.Add(L);
                HouseFull.Add(L->Intensity);
            }
    for (int32 I = 0; I < Fixtures.Num(); ++I)
    {
        const FBoothFixture& F = Fixtures[I];
        if (F.Kind == EBoothFixture::Beam)
        {
            int32& N = InRow[FMath::Clamp(F.Group / 100, 0, 3)];
            N = FMath::Max(N, F.Group % 100 + 1);
        }
        else if (F.Kind == EBoothFixture::Strobe)
        {
            int32& N = InSet[FMath::Clamp(F.Group / 100, 0, 3)];
            N = FMath::Max(N, F.Group % 100 + 1);
        }
        if (LightOf[I] < 0)
            continue;
        USpotLightComponent* L = Lights[LightOf[I]];
        const bool bWash = F.Kind == EBoothFixture::Wash, bStrobe = F.Kind == EBoothFixture::Strobe;
        L->SetCastShadows(false);
        L->SetAttenuationRadius(2800);
        L->SetVolumetricScatteringIntensity(bStrobe ? 0.f : bWash && !F.Group ? 1.2f : .3f);
        L->SetOuterConeAngle(bStrobe ? 72 : bWash ? (F.Group ? 60 : 44) : KeyCone);
        L->SetInnerConeAngle(bStrobe ? 30 : bWash ? 16 : KeyCone * .85f);
    }
}

/** The tent and the lamps that are painted onto meshes. The picture on the cloth changes slowly, over about five
 * seconds, and at once on a drop. Every note throws it outward (Cue.Push). */
void AWyrdShow::Paint(float Dt)
{
    const bool bDrop = Cue.bDrop, bCalm = Cue.bCalm;
    if (Cue.Film != FilmB && Blend >= 1)
    {
        FilmA = FilmB;
        FilmB = Cue.Film;
        Blend = 0;
        for (UMaterialInstanceDynamic* D : Cloth)
            if (D)
            {
                if (Films[FilmA])
                    D->SetTextureParameterValue(TEXT("FilmA"), Films[FilmA]);
                if (Films[FilmB])
                    D->SetTextureParameterValue(TEXT("FilmB"), Films[FilmB]);
                D->SetVectorParameterValue(TEXT("Kinds"), FLinearColor(FilmA, FilmB, 0, 0));
            }
    }
    Blend = FMath::Min(1.f, Blend + Dt * (bDrop && Now.M.BeatsSinceDrop < 4 ? 6.f : .2f));
    FilmClock = FMath::Fmod(FilmClock + Dt * ((bCalm        ? .35f
                                               : bDrop      ? .9f
                                               : Cue.bBreak ? .7f
                                                            : .5f) +
                                              Cue.Push),
                            3600.f);
    if (!Dials)
        return;
    const auto Put = [this](const TCHAR* Name, const FLinearColor& V) {
        UKismetMaterialLibrary::SetVectorParameterValue(this, Dials, Name, V);
    };
    const FLinearColor Lamp = Cue.OnCloth();
    Put(TEXT("Film"),
        FLinearColor(FMath::SmoothStep(0.f, 1.f, Blend), Cue.FilmLevel * FilmPower, FilmClock, Cue.White));
    Put(TEXT("Lamp"), FLinearColor(Lamp.R, Lamp.G, Lamp.B, Cue.Kick));
    Put(TEXT("Rig"), FLinearColor(Cue.Ribs, Cue.Run, Cue.Sculpt, Cue.Poles));
    Put(TEXT("Tint"), FLinearColor(Cue.Tint.R, Cue.Tint.G, Cue.Tint.B, Cue.RunHard));
}

/** The song's arc (how far to the drop, black or not, calm or not) comes from the base class, in Now. What this
 * place does with it is in WyrdCues.h. */
void AWyrdShow::MoveLamps(float Dt)
{
    if (!Beams || !Flares)
        return;
    Rays.Reset();
    const FSongMoment& M = Now.M;
    const float T = M.bPlaying ? M.Beat : Clock * .6f;
    const bool bDrop = Now.bDrop, bBlack = Now.bBlack, bCalm = Now.bCalm;
    const int32 No = FMath::Max(0, M.DropNumber);
    // how much of the bass the mixer lets through, as the desk hears it. Muted, or with the lights held for a
    // photograph (Booth.Moment), the show runs on
    const ABoothDeck* Deck = ABoothDeck::Get(this);
    FWyrdCues::FAsk Ask;
    Ask.M = M;
    Ask.Stage = Now.Stage;
    Ask.To = Now.ToDrop;
    Ask.Bps = Now.Bps;
    Ask.Clock = Clock;
    Ask.bCalm = bCalm;
    Ask.Heard = !Deck || Deck->Audio->bMute || FMath::Abs(M.Beat - Deck->Now().Beat) > 1
                    ? 1.f
                    : FMath::SmoothStep(.1f, .4f, Deck->Thump);
    Cue.Step(Ask, Dt);
    Desk.Main = Now.Main = Cue.Air;
    Desk.Warm = Now.Warm = Cue.Ray;
    Desk.Tone = Now.Tone = Cue.Air;
    const float Glow = FMath::Min(1.f, Cue.Hold + Cue.Beat);
    White = Cue.White;
    Desk.Room = Now.Room = Glow;
    Desk.White = Now.White = White;
    FBoothLag::Seen[0] = Glow;
    FBoothLag::Seen[1] = White;
    FBoothLag::Seen[2] = Cue.Kick;
    const FLinearColor Air = Cue.InAir(CrowdLight);
    RoomColor = Air + Cue.Hit * White * .13f;
    if (Fill)
    {
        const FLinearColor Sum = Dusk * SkyLevel + Air * 1.4f + Cue.Hit * (.28f * White);
        const float Top = FMath::Max3(Sum.R, Sum.G, Sum.B);
        Fill->SetLightColor(Sum * (1 / FMath::Max(Top, .001f)));
        Fill->SetIntensity(FillBase * FillPower * FMath::Min(2.2f, Top));
        Fill->SetVolumetricScatteringIntensity(2 * White);
    }
    Paint(Dt);
    const APlayerCameraManager* Eye = UGameplayStatics::GetPlayerCameraManager(this, 0);
    const FVector Cam = Eye ? Eye->GetCameraLocation() : FVector::ZeroVector;
    for (int32 I = 0; I < Fixtures.Num(); ++I)
    {
        const FBoothFixture& F = Fixtures[I];
        const int32 Row = F.Group / 100, N = F.Group % 100;
        FVector Dir = (F.Aim - F.At).GetSafeNormal();
        FWyrdCues::FLamp Do;
        const bool bBeam = F.Kind == EBoothFixture::Beam, bWash = F.Kind == EBoothFixture::Wash,
                   bStrobe = F.Kind == EBoothFixture::Strobe, bKey = F.Kind == EBoothFixture::Key,
                   bLaser = F.Kind == EBoothFixture::Laser, bFilm = F.Kind == EBoothFixture::Down;
        if (bBeam)
        {
            Do = Cue.Head(Row, N, FMath::Max(2, InRow[FMath::Clamp(Row, 0, 3)]), I);
            Dir = Point(Do.Pan, Do.Down);
        }
        else if (bStrobe)
            Do = Cue.Fixed(Row, N, InSet[FMath::Clamp(Row, 0, 3)]);
        else if (bWash)
            Do = Cue.Wash(F.Group, CrowdLight, PlantGlow);
        else if (bKey)
        {
            Do.Level = Cue.bDark ? .42f : .6f;
            Do.Color = FLinearColor(1, .78f, .56f);
        }
        else if (bLaser)
        {
            Do.Level = bDrop && M.BeatsSinceDrop >= 16 && M.BeatsSinceDrop < 48 && No % 2 == 1 ? .8f : 0.f;
            Do.Color = FMath::Lerp(Cue.Ray, Cue.Note, .5f + .5f * FMath::Sin(T * PI / 8));
            Dir = FRotationMatrix(Dir.Rotation())
                      .TransformVector(FRotator((bCalm ? 2 : 5) * FMath::Sin(T * PI / 8), 0, 0).Vector());
        }
        else if (bFilm)
        {
            static const FLinearColor Tones[] = {FLinearColor(1, .12f, .06f), FLinearColor(1, .34f, .10f),
                                                 FLinearColor(.45f, .22f, 1), FLinearColor(1, .26f, .20f)};
            Do.Level = FMath::Min(1.2f, Cue.FilmLevel) * (.9f + .1f * FMath::Sin(FilmClock * 5));
            Do.Color = FMath::Lerp(Tones[FilmA], Tones[FilmB], Blend);
        }
        Aim[I] = FQuat::Slerp(Aim[I], Dir.ToOrientationQuat(), FMath::Min(1.f, Dt * Do.Speed));
        Dir = Aim[I].GetForwardVector();
        const float Lv = Level[I] = Cue.Glide(Level[I], bBlack ? 0.f : Do.Level, Dt);
        const FLinearColor C = Do.Color;
        float Lens = Lv, Shaft = Lv;
        FLinearColor Glass = C, RayTint = C;
        if (bBeam && !bBlack)
            SongLamp(I, Lens, Glass, Shaft, RayTint, Row != 1);
        if (!bBlack && SpotOf[I] >= 0 && PadLights.Peak > 0)
        {
            RollLamp(SpotOf[I], Lens, Glass, .84f);
            RollLamp(SpotOf[I], Shaft, RayTint, bBeam && Row == 1 ? 0.f : .18f);
        }
        if (BeamOf[I] >= 0)
            for (int32 K = 0, Rays0 = bLaser ? 14 : 1; K < Rays0; ++K)
            {
                const FVector D =
                    bLaser ? Aim[I].RotateVector(
                                 FRotator(0, (K - 6.5f) * 6 * (.75f + .25f * FMath::Sin(T * PI / 16)), 0).Vector())
                           : Dir;
                const bool bWide = bBeam && Row == 1;
                float Long = bFilm ? FVector::Dist(F.At, F.Aim) : 2600;
                if (D.Z < -.02f)
                    Long = FMath::Min(Long, (F.At.Z - FloorZ) / -D.Z);
                const float R = bLaser  ? .6f
                                : bFilm ? Long * .42f
                                : bWide ? 14 + Long * .055f
                                        : 6 + Long * .0095f,
                            P = Shaft * BeamPower *
                                (bLaser     ? .8f
                                 : bFilm    ? .05f
                                 : bKey     ? 0.f
                                 : bWide    ? .10f
                                 : Row == 3 ? .34f
                                            : .46f);
                Beams->UpdateInstanceTransform(BeamOf[I] + K,
                                               FTransform(D.ToOrientationQuat(), F.At + D * 16,
                                                          P > .004f ? FVector(Long, R, R) : FVector(.001f)),
                                               true, false, true);
                const float Q[5] = {RayTint.R * P, RayTint.G * P, RayTint.B * P, (I * 7 + K) * .137f,
                                    bLaser ? 1.f : 0.f};
                Beams->SetCustomData(BeamOf[I] + K, MakeArrayView(Q, 5), false);
                if (P > .05f && bBeam)
                    Rays.Add({F.At, D, Long, R, RayTint * P}); // so the smoke catches them
            }
        const FVector To = (Cam - F.At).GetSafeNormal();
        const float Face = FMath::Pow(FMath::Max(0.f, Dir | To), bStrobe ? 1.f
                                                                 : bFilm ? 3.f
                                                                         : 24.f),
                    G = bWash ? 0.f
                              : Lens * ((bBeam     ? 1.f
                                         : bStrobe ? .6f
                                         : bFilm   ? .5f
                                                   : .3f) +
                                        1.4f * Face),
                    Size = (bBeam     ? 70.f
                            : bStrobe ? (Row == 1 ? 60.f : 26.f)
                                      : 14.f) +
                           110 * FMath::Sqrt(G) *
                               (.12f + Face); // the washes are only the light, their lamps are the heads on arch 1
        const float GlassPower = bBeam ? BoothOptics::Wyrd.Emit(G * 6.f, bBlack, bCalm) : G * 6.f;
        const FVector Centre =
            bBeam && F.bHead ? F.At + Dir * 26 + To * 2 : F.At + Dir * 17 + To * (bBeam ? 20.f : 0.f);
        Flares->UpdateInstanceTransform(
            I, FTransform(To.ToOrientationQuat(), Centre, G > .003f ? FVector(1, Size, Size) : FVector(.001f)),
            true, false, true);
        const float Q2[4] = {Glass.R * GlassPower, Glass.G * GlassPower, Glass.B * GlassPower, 0};
        Flares->SetCustomData(I, MakeArrayView(Q2, 4), false);
        if (SpotOf[I] >= 0)
        {
            const float Far = Dir.Z < -.05f ? (F.At.Z - FloorZ - 168) / -Dir.Z : 0;
            const FVector P = F.At + Dir * Far;
            const float S = Row > 1 && Far > 0 && Far < 2600 && P.X > 150
                                ? Lv * CrowdLight * (.75f + .25f * FMath::Sin(P.X * .11f) * FMath::Sin(P.Y * .13f))
                                : 0;
            Flares->UpdateInstanceTransform(Fixtures.Num() + SpotOf[I],
                                            FTransform((Cam - P).GetSafeNormal().ToOrientationQuat(), P,
                                                       S > .003f ? FVector(1, 78, 52) : FVector(.001f)),
                                            true, false, true);
            const float Q3[4] = {C.R * S * .5f, C.G * S * .5f, C.B * S * .5f, 0};
            Flares->SetCustomData(Fixtures.Num() + SpotOf[I], MakeArrayView(Q3, 4), false);
        }
        if (Heads && Yokes && F.bHead)
        {
            Yokes->UpdateInstanceTransform(
                I, FTransform(FRotator(0, Dir.Rotation().Yaw, 0), F.At + FVector(0, 0, 28)), true, false, true);
            Heads->UpdateInstanceTransform(I, FTransform(Aim[I], F.At), true, false, true);
        }
        if (LightOf[I] >= 0)
        {
            USpotLightComponent* L = Lights[LightOf[I]];
            L->SetWorldRotation(Aim[I]);
            if (bKey)
                L->SetWorldLocationAndRotation(KeyAt, (F.Aim - KeyAt).ToOrientationQuat());
            else if (bStrobe)
                L->SetWorldLocation(FVector(FlashFrom, F.At.Y, F.At.Z));
            L->SetLightColor(C);
            L->SetIntensity(Lv * LightPower *
                            (bKey                 ? 60.f
                             : bWash              ? (F.Group == 2 ? 260.f
                                                     : F.Group    ? WallWash
                                                     : Cue.bHits  ? 60.f
                                                                  : 110.f)
                             : bStrobe            ? (Cue.bHits ? 60.f : 90.f)
                             : bBeam              ? (Cue.bHits ? 520.f : 1100.f)
                             : bFilm && Cue.bHits ? 900.f
                                                  : 1500.f));
        } // on a hit the beams stand in the air, the people stay dim
    }
    const bool bHits = Cue.bHits;
    for (int32 I = 0; I < House.Num(); ++I)
        if (House[I])
            House[I]->SetIntensity(HouseFull[I] * (bBlack ? .03f : 1.f));
    Beams->MarkRenderStateDirty();
    Flares->MarkRenderStateDirty();
    if (Heads && Yokes)
    {
        Yokes->MarkRenderStateDirty();
        Heads->MarkRenderStateDirty();
    }
    OnThem += ((bHits ? .42f : .80f) - OnThem) * FMath::Min(1.f, Dt * (bHits ? 40.f : 1.2f));
    if (People)
        UKismetMaterialLibrary::SetScalarParameterValue(
            this, People, TEXT("Lamps"),
            OnThem); // on the hits the light is in the air and on the tent, the people stay dim
    if (Board)
        UKismetMaterialLibrary::SetVectorParameterValue(this, Board, TEXT("Calm"),
                                                        FLinearColor(bCalm ? 1.f : 0.f, 0, 0, 0));
}
