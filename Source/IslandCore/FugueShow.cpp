#include "FugueShow.h"
#include "BoothOptics.h"
#include "FugueSky.h"
#include "BoothIntro.h"
#include "IslandCore.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "BoothDeck.h"
#include "BoothLag.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/PointLight.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialParameterCollection.h"

void AFugueShow::Hang()
{
    ABoothShow::Hang();
    if (Beams)
        if (UMaterialInterface* Soft = LoadObject<UMaterialInterface>(
                nullptr, TEXT("/Game/Fugue/M_FugueBeam.M_FugueBeam"), nullptr, LOAD_NoWarn | LOAD_Quiet))
            Beams->SetMaterial(0, Soft);
    HangSky();
    // this room is darker and redder than IslandCore: with IslandCore's edge every head gets a grey rim that hides
    // hair and faces. Only for this world, IslandCore keeps its own
    if (UMaterialParameterCollection* Dials = LoadObject<UMaterialParameterCollection>(
            nullptr, TEXT("/Game/Crowd/MPC_Crowd.MPC_Crowd"), nullptr, LOAD_NoWarn | LOAD_Quiet))
        People = Dials, UKismetMaterialLibrary::SetScalarParameterValue(this, Dials, TEXT("Edge"), CrowdEdge),
        UKismetMaterialLibrary::SetScalarParameterValue(this, Dials, TEXT("Guests"), GuestRim),
        UKismetMaterialLibrary::SetScalarParameterValue(this, Dials, TEXT("Warm"), GuestWarm);
    House.Reset();
    HouseFull.Reset();
    HouseSide.Reset();
    for (TActorIterator<APointLight> It(GetWorld()); It; ++It)
        if (It->ActorHasTag(TEXT("House")))
            if (UPointLightComponent* L = Cast<UPointLightComponent>(It->GetLightComponent()))
            {
                House.Add(L);
                HouseFull.Add(L->Intensity);
                HouseSide.Add(It->ActorHasTag(TEXT("Follow")));
            }
    for (int32 I = 0; I < Fixtures.Num(); ++I)
    {
        const FBoothFixture& F = Fixtures[I];
        if (F.Kind == EBoothFixture::Beam && F.Group < 100)
            Trusses = FMath::Max(Trusses, F.Group / 10 + 1);
        if (LightOf[I] < 0)
            continue;
        USpotLightComponent* L = Lights[LightOf[I]];
        const bool bWash = F.Kind == EBoothFixture::Wash, bStrobe = F.Kind == EBoothFixture::Strobe,
                   bKey = F.Kind == EBoothFixture::Key;
        L->SetCastShadows(false);
        L->SetAttenuationRadius(2800);
        L->SetVolumetricScatteringIntensity(bStrobe ? 0.f : bWash ? 1.6f : .5f);
        L->SetOuterConeAngle(bStrobe ? 72 : bWash ? 42 : bKey ? (F.Group ? 16 : 48) : 9);
        L->SetInnerConeAngle(bStrobe ? 30 : bWash ? 14 : bKey ? (F.Group ? 7 : 20) : 4);
    }
}

/** The song's arc (how far to the drop, black or not, calm or not) comes from the base class, in Now. What the room
 * does with it is this club's own: FugueCues.h. */
void AFugueShow::MoveLamps(float Dt)
{
    if (!Beams || !Flares)
        return;
    Rays.Reset();
    const FSongMoment& M = Now.M;
    const float Since = M.BeatsSinceDrop;
    const bool bDrop = Now.bDrop, bBlack = Now.bBlack;
    const ABoothDeck* Deck = ABoothDeck::Get(this);
    FFugueCues::FAsk Ask;
    Ask.Stage = Now.Stage;
    Ask.To = Now.ToDrop;
    Ask.Bps = Now.Bps;
    Ask.Bass = Deck && !Deck->Audio->bMute ? Deck->Thump : 1.f;
    Ask.Clock = Clock;
    Ask.bCalm = Now.bCalm;
    Ask.Trusses = Trusses;
    Cue.Step(M, Ask, Dt); // muted: the song runs on, and so does the show
    Desk.Main = Now.Main = Cue.A;
    Desk.Warm = Now.Warm = Cue.B;
    Desk.Tone = Now.Tone = Cue.A;
    White = Cue.White;
    // the pulse goes into the air over the floor and onto the crowd. The guests round the booth and the stone
    // behind them get only what they got before there was one: their share goes down by as much as the pulse adds
    const FLinearColor& A = Cue.A;
    const FFugueCues& K = Cue;
    const float Even = FMath::Min(1.f, 1.5f / (A.R + A.G + A.B)), Air = K.Glow * CrowdLight * Even;
    const auto Lum = [](const FLinearColor& C) {
        return .2126f * C.R + .7152f * C.G + .0722f * C.B;
    };
    const FLinearColor Quiet = A * Air + FFugueCues::WarmWhite() * White * 1.5f;
    RoomColor = K.Room(Air, 1.5f);
    Desk.Room = Now.Room = FMath::Min(1.f, K.Glow + .5f * K.Flood);
    Desk.White = Now.White = White;
    FBoothLag::Seen[0] = K.Glow;
    FBoothLag::Seen[1] = FMath::Max(White, K.Flood);
    FBoothLag::Seen[2] = K.Punch;
    if (Fill)
    {
        Fill->SetLightColor(FMath::Lerp(A, FFugueCues::WarmWhite(), White));
        Fill->SetIntensity(FillBase * FillPower * FMath::Clamp(.04f + 1.5f * Air + HitSky * White, 0.f, 2.2f));
        Fill->SetVolumetricScatteringIntensity(3 * White);
    } // Even: ice and amber hold more light than red, the crowd stays as dim in them. This light reaches guests and
      // stone, so the pulse is not in it: the slope floods carry that into the haze over the floor
    const APlayerCameraManager* Eye = UGameplayStatics::GetPlayerCameraManager(this, 0);
    const FVector Cam = Eye ? Eye->GetCameraLocation() : FVector::ZeroVector;
    for (int32 I = 0; I < Fixtures.Num(); ++I)
    {
        const FBoothFixture& F = Fixtures[I];
        const bool bLeft = F.At.Y < 0;
        FFugueCues::FDo Do;
        switch (F.Kind)
        {
        case EBoothFixture::Beam:
            Do = F.Group < 100 ? K.Head(I, F.Group / 10, F.Group % 10) : K.Wall(F.Group % 50, bLeft);
            break;
        case EBoothFixture::Down:
            Do = K.Sheet(F.Group % 50, bLeft);
            break;
        case EBoothFixture::Strobe:
            Do = K.Frame(F.Group / 10);
            break;
        case EBoothFixture::Wash: {
            const FLinearColor Sum = K.Room(Air, 1);
            Do.Level = Air + White + K.Flood;
            Do.Color = Sum * (1 / FMath::Max(Do.Level, .001f));
            break;
        } // the slope floods: the colour of the room, white on a hit, gold with the bassline
        case EBoothFixture::Key:
            Do = K.Key(F.Group);
            break;
        default:
            Do.Level = bDrop && Since >= 16 && Since < 48 ? .7f : 0.f;
            Do.Color = A;
        }
        const FVector Way = Do.To.IsNearlyZero() ? (F.Aim - F.At).GetSafeNormal() : Do.To.GetSafeNormal();
        Aim[I] = FQuat::Slerp(Aim[I], Way.ToOrientationQuat(), FMath::Min(1.f, Dt * Do.Speed));
        const FVector Dir = Aim[I].GetForwardVector();
        const FLinearColor C = Do.Color;
        const float Lv = Level[I] = F.Kind == EBoothFixture::Wash ? Do.Level : K.Lag(Level[I], Do.Level, Dt);
        const bool bBeam = F.Kind == EBoothFixture::Beam, bCurtain = F.Kind == EBoothFixture::Down,
                   bKey = F.Kind == EBoothFixture::Key;
        float Lens = Lv, Shaft = Lv;
        FLinearColor Glass = C, RayTint = C;
        if (bBeam)
            SongLamp(I, Lens, Glass, Shaft, RayTint);
        if (!bBlack && SpotOf[I] >= 0 && PadLights.Peak > 0)
        {
            RollLamp(SpotOf[I], Lens, Glass, .84f);
            RollLamp(SpotOf[I], Shaft, RayTint, .18f);
        }
        if (BeamOf[I] >= 0)
        {
            float Long = 2400;
            if (Dir.Z < -.02f)
                Long = FMath::Min(Long, (F.At.Z - FloorZ) / -Dir.Z);
            if (bBeam && F.Group >= 100 && Dir.Z > -.1f)
                Long = FMath::Min(Long, 2 * FMath::Abs(F.At.Y) / FMath::Max(.3f, FMath::Abs(float(Dir.Y))));
            const float R = bKey ? Long * .12f : (bCurtain ? 12 + Long * .035f : 6 + Long * .0095f) * Do.Wide,
                        P = Shaft * BeamPower *
                            (bKey       ? (F.Group ? .05f : 0.f)
                             : bCurtain ? .14f
                                        : .46f);
            Beams->UpdateInstanceTransform(
                BeamOf[I], FTransform(Aim[I], F.At + Dir * 16, P > .004f ? FVector(Long, R, R) : FVector(.001f)),
                true, false, true);
            const float Q[5] = {RayTint.R * P, RayTint.G * P, RayTint.B * P, I * .959f, 0};
            Beams->SetCustomData(BeamOf[I], MakeArrayView(Q, 5), false);
            if (P > .05f && !bKey)
                Rays.Add({F.At, Dir, Long, R, RayTint * P});
        } // so the smoke catches them
        const FVector To = (Cam - F.At).GetSafeNormal();
        const bool bStrobe = F.Kind == EBoothFixture::Strobe;
        const float Face = FMath::Pow(FMath::Max(0.f, Dir | To), bStrobe ? 1.f : 24.f),
                    G = F.Kind == EBoothFixture::Wash ? Lens * (.5f + Face)
                                                      : Lens * ((bBeam     ? 1.f
                                                                 : bStrobe ? .6f
                                                                           : .35f) +
                                                                1.4f * Face),
                    Size = (bBeam     ? 78.f
                            : bStrobe ? 40.f
                                      : 14.f) +
                           110 * FMath::Sqrt(G) * (.12f + Face);
        // Same single-sided lens as IslandCore. Keep the long curtains soft
        // and the floor free of any new pools of light.
        const bool bLens = F.bHead && (bBeam || bCurtain);
        const float GlassPower = bLens ? BoothOptics::Fugue.Emit(G * 2.35f, bBlack, Now.bCalm) : G * 6.f;
        const float Diameter = bLens ? Size * .69f : Size;
        const FVector Centre = bLens ? F.At + Dir * 26 + To * 2 : F.At + Dir * 17;
        Flares->UpdateInstanceTransform(I,
                                        FTransform((bLens ? -To : To).ToOrientationQuat(), Centre,
                                                   G > .003f ? FVector(1, Diameter, Diameter) : FVector(.001f)),
                                        true, false, true);
        const float Q2[4] = {Glass.R * GlassPower, Glass.G * GlassPower, Glass.B * GlassPower, 0};
        Flares->SetCustomData(I, MakeArrayView(Q2, 4), false);
        if (SpotOf[I] >= 0)
        {
            const float Far = Dir.Z < -.05f ? (F.At.Z - FloorZ - 168) / -Dir.Z : 0;
            const FVector P = F.At + Dir * Far;
            const float S = Far > 0 && Far < 2200 && P.X > 150
                                ? Lv * CrowdLight * (.75f + .25f * FMath::Sin(P.X * .11f) * FMath::Sin(P.Y * .13f))
                                : 0;
            Flares->UpdateInstanceTransform(Fixtures.Num() + SpotOf[I],
                                            FTransform((Cam - P).GetSafeNormal().ToOrientationQuat(), P,
                                                       S > .003f ? FVector(1, 78, 52) : FVector(.001f)),
                                            true, false, true);
            const float Q3[4] = {C.R * S * 2.4f, C.G * S * 2.4f, C.B * S * 2.4f, 0};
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
            if (bKey && !F.Group)
                L->SetWorldLocation(KeyAt);
            else if (bStrobe)
                L->SetWorldLocation(FVector(HitFrom, F.At.Y, F.At.Z));
            L->SetLightColor(C);
            L->SetIntensity(Lv * LightPower *
                            (bKey                            ? (F.Group ? 90.f : 60.f)
                             : F.Kind == EBoothFixture::Wash ? 220.f
                             : bStrobe                       ? 600.f
                                                             : 1500.f));
        }
    }
    for (int32 I = 0; I < House.Num(); ++I)
        if (House[I])
            House[I]->SetIntensity(HouseFull[I] * (bBlack         ? .03f
                                                   : HouseSide[I] ? 1 - GuestFollow * (1 - FMath::Min(1.f, K.Glow))
                                                                  : 1.f));
    if (People)
        UKismetMaterialLibrary::SetScalarParameterValue(
            this, People, TEXT("Guests"),
            GuestRim * FMath::Lerp(1.f, GuestHit, FMath::Min(1.f, White)) *
                FMath::Min(1.f, Lum(Quiet) / FMath::Max(.0001f, Lum(RoomColor))));
    Beams->MarkRenderStateDirty();
    Flares->MarkRenderStateDirty();
    if (Heads && Yokes)
    {
        Yokes->MarkRenderStateDirty();
        Heads->MarkRenderStateDirty();
    }
    MoveSky(Dt);
    if (Board)
        UKismetMaterialLibrary::SetVectorParameterValue(this, Board, TEXT("Calm"),
                                                        FLinearColor(Now.bCalm ? 1.f : 0.f, 0, 0, 0));
}

// The existing roof wells have separate glazing. Replace that surface in this
// world only, keeping the original steel, frames, pipes and every occlusion.
void AFugueShow::HangSky()
{
    Flight = ABoothIntro::Get(this);
    UMaterialInterface* Sky = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Fugue/M_FugueSky.M_FugueSky"));
    if (!Sky)
        return;
    SkyGlass = UMaterialInstanceDynamic::Create(Sky, this);
    if (!SkyGlass)
        return;
    for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
    {
        UStaticMeshComponent* Mesh = It->GetStaticMeshComponent();
        if (!Mesh)
            continue;
        const int32 Slot = Mesh->GetMaterialIndex(TEXT("FugueGlaze"));
        if (Slot == INDEX_NONE)
            continue;
        Mesh->SetMaterial(Slot, SkyGlass);

        USpotLightComponent* Lamp = NewObject<USpotLightComponent>(this);
        Lamp->SetupAttachment(RootComponent);
        Lamp->SetMobility(EComponentMobility::Movable);
        Lamp->IntensityUnits = ELightUnits::Candelas;
        Lamp->SetIntensity(0);
        Lamp->SetCastShadows(false);
        Lamp->SetSourceRadius(85);
        Lamp->SetAttenuationRadius(2450);
        Lamp->SetOuterConeAngle(46);
        Lamp->SetInnerConeAngle(22);
        Lamp->SetVolumetricScatteringIntensity(.72f);
        Lamp->RegisterComponent();
        Lamp->SetWorldLocation(Mesh->Bounds.Origin - FVector(0, 0, 44));
        SunWells.Add(Lamp);
    }
    UE_LOG(LogBooth, Display, TEXT("RoomTwo skylights: %d"), SunWells.Num());
}

void AFugueShow::MoveSky(float Dt)
{
    if (bSkyFinished || !SkyGlass)
        return;
    // Lights tick before the camera. On a skipped flight, settle directly back
    // into night and leave no light running over the regular music cues.
    const ABoothIntro* Intro = Flight.Get();
    const bool bFlying = Intro && Intro->bFlying;
    if (!bFlying && Intro && Intro->bShowing)
        return;
    bSkyFinished = !bFlying || Intro->Clock + Dt >= FFugueSky::End;
    const float T = bSkyFinished ? FFugueSky::End : Intro->Clock + Dt;
    const FVector Eye = bFlying ? Intro->RoofEye(T) : FVector(1600, 75, 300);
    const FFugueSky Sky(T, Eye);
    const float Title = FMath::Clamp((T - 2.18f) / 2.20f, 0.f, 1.f);
    const float Jet = FMath::Clamp((T - 3.22f) / 1.70f, 0.f, 1.f);
    SkyGlass->SetVectorParameterValue(TEXT("SkyTravel"), FLinearColor(Title, Jet, T));
    SkyGlass->SetVectorParameterValue(TEXT("SkyAxis"), FLinearColor(Sky.Axis.X, Sky.Axis.Y, Sky.Axis.Z));
    const float Gain = Now.bCalm ? .43f : 1.f;
    SkyGlass->SetVectorParameterValue(TEXT("Cycle"), FLinearColor(Sky.Day, Sky.Spin, Gain));
    SkyGlass->SetVectorParameterValue(TEXT("Moon"), FLinearColor(Sky.Moon.X, Sky.Moon.Y, Sky.Moon.Z));
    SkyGlass->SetVectorParameterValue(TEXT("Sun"), FLinearColor(Sky.Sun.X, Sky.Sun.Y, Sky.Sun.Z));

    const float Light = Sky.Day * Gain;
    const FLinearColor SunColor =
        FMath::Lerp(FLinearColor(1.f, .38f, .12f), FLinearColor(1.f, .87f, .65f), Sky.Day);
    for (USpotLightComponent* Lamp : SunWells)
    {
        if (Light > 0)
        {
            Lamp->SetWorldRotation((-Sky.Sun).Rotation());
            Lamp->SetLightColor(SunColor);
        }
        Lamp->SetIntensity(Light * 205.f);
    }
    if (Light <= 0)
        return;
    RoomColor = FMath::Lerp(RoomColor, SunColor * 1.15f, Light);
    if (Fill)
    {
        Fill->SetLightColor(FMath::Lerp(Fill->GetLightColor(), SunColor, Light));
        Fill->SetIntensity(Fill->Intensity + .62f * Light);
        Fill->SetVolumetricScatteringIntensity(FMath::Lerp(3.f * White, .82f, Light));
    }
}
