#include "MotleyShow.h"
#include "BoothOptics.h"
#include "BoothCrowd.h"
#include "BoothDeck.h"
#include "BoothIntro.h"
#include "BoothLag.h"
#include "Camera/PlayerCameraManager.h"
#include "IslandCore.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/PointLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/Crc.h"

namespace MotleyLight
{
    FLinearColor Hex(uint8 R, uint8 G, uint8 B)
    {
        return FLinearColor::FromSRGBColor(FColor(R, G, B));
    }

    const FLinearColor Flood = Hex(0xFF, 0x2A, 0x1E), RedLine = Hex(0xFF, 0x2A, 0x1E),
                       Orange = Hex(0xFF, 0x5E, 0x12), Amber = Hex(0xFF, 0x86, 0x40), Core = Hex(0xFF, 0xF2, 0xE2),
                       Bulb = Hex(0xFF, 0xB0, 0x78),
                       Desk = Hex(
                           0xFF, 0x9A,
                           0x5C); // no yellow anywhere: red carries it, orange beside it, white only inside a lamp
#if !UE_BUILD_SHIPPING
    // Booth.Plane <seconds>: one comes into view for the DJ in this many seconds. 0: it is there now. Below 0: that
    // long after. "hold" keeps it still in the air for a photograph, "go" lets it fly on, "off" none at all, "on"
    // as usual
    struct FTryPlane
    {
        bool bAsk = false, bHold = false, bOff = false;
        double In = 0;
    } GPlane;

    FAutoConsoleCommand GPlaneCmd(
        TEXT("Booth.Plane"),
        TEXT("Booth.Plane <seconds until the DJ sees it, may be negative> [hold] | hold | go | off | on"),
        FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
            for (const FString& S : A)
            {
                if (S == TEXT("hold"))
                    GPlane.bHold = true;
                else if (S == TEXT("go"))
                    GPlane.bHold = false;
                else if (S == TEXT("off"))
                    GPlane.bOff = true;
                else if (S == TEXT("on"))
                    GPlane.bOff = false;
                else
                {
                    GPlane.bAsk = true;
                    GPlane.bHold = false;
                    GPlane.In = FCString::Atod(*S);
                }
            }
            if (A.Num() > 1 && A.Last() == TEXT("hold"))
                GPlane.bHold = true;
        }));
#endif
}

using namespace MotleyLight;

// ---- the sound of the plane
bool UJetAudio::Init(int32& SampleRate)
{
    NumChannels = 2;
    Rate = SampleRate;
    Ear.Rate = float(Rate);
    return true;
}

int32 UJetAudio::OnGenerateAudio(float* Out, int32 Num)
{
    FMemory::Memzero(Out, Num * sizeof(float));
    const FBooth8D::FHead Head;
    if (Ear.Run(Out, Num, Way, Gone, Flight, Rise, Head, Gain, Floor, FBooth8D::Mode != 0))
        Tipsy.Run(Out, Num, Rate);
    return Num;
}

AMotleyShow::AMotleyShow()
{
    bSmoke = false;
    Jet = CreateDefaultSubobject<UJetAudio>(TEXT("Jet"));
    Jet->SetupAttachment(RootComponent);
    Jet->bAllowSpatialization = false;
    Jet->bAutoActivate = false;
}

void AMotleyShow::BeginPlay()
{
    Super::BeginPlay();
    bPath = Plane && PlaneSpeed > 1 && Way.Set(PlaneStart, PlaneEnd, PlaneSpeed);
    if (!bPath)
    {
        UE_LOG(LogBooth, Warning, TEXT("no planes: %s"),
               Plane ? TEXT("the level script gave no path") : TEXT("no actor tagged Show.Plane"));
        return;
    }
    const double Lead = Air.Lead = Way.Passes(DjEye, SeenYaw);
    Air.End = Way.Whole + 3;
    if (Lead < 1 || Lead > Way.Whole)
    {
        UE_LOG(LogBooth, Warning, TEXT("no planes: this path never comes by at %.0f degrees"), SeenYaw);
        bPath = false;
        return;
    }
    if (PlaneAt < Lead)
        Air.MeetAt = PlaneAt;
    else
    {
        UE_LOG(LogBooth, Warning, TEXT("no plane for the flight in: %.1f s along its path it has already passed"),
               PlaneAt);
    }
    Plan.Least = EveryLeast;
    Plan.Most = EveryMost;
    Plan.FirstLeast = FirstLeast;
    Plan.FirstMost = FirstMost;
    Jet->Way = Way;
    Jet->Floor = FloorZ;
    Jet->Start();
    UE_LOG(LogBooth, Display,
           TEXT("plane: %.1f s in all, nearest after %.2f s, comes into view after %.2f s. The flight in: %s"),
           Way.Whole, Way.Closest(DjEye), Lead,
           Air.MeetAt >= 0 ? *FString::Printf(TEXT("%.2f s along its path"), Air.MeetAt) : TEXT("none"));
}

void AMotleyShow::Hang()
{
    ABoothShow::Hang();
    const auto Quiet = LOAD_NoWarn | LOAD_Quiet;
    // A rose horizon fading into lavender above. The existing painted sun, clouds and hills keep their positions.
    const FName SkySlot(TEXT("MotleySky"));
    for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
    {
        UStaticMeshComponent* Mesh = It->GetStaticMeshComponent();
        const int32 Slot = Mesh ? Mesh->GetMaterialIndex(SkySlot) : INDEX_NONE;
        if (Slot == INDEX_NONE)
            continue;
        if (UMaterialInstanceDynamic* Dome = Mesh->CreateDynamicMaterialInstance(Slot))
        {
            Dome->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.09f, .60f, .89f));
            UE_LOG(LogBooth, Display, TEXT("garden sky: rose dusk on %s"), *It->GetName());
        }
    }
    if (Fill)
    {
        Sky = Fill->GetLightColor() * FLinearColor(1.04f, .94f, 1.f);
        SkyAir = Fill->VolumetricScatteringIntensity;
    }
    const TCHAR* Card = TEXT("/Game/Fx/Card/StaticMeshes/Card.Card");
    const TCHAR* Shine =
        LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Wyrd/Mat/M_WyrdFlare.M_WyrdFlare"), nullptr, Quiet)
            ? TEXT("/Game/Wyrd/Mat/M_WyrdFlare.M_WyrdFlare")
            : TEXT("/Game/Fx/M_Flare.M_Flare"); // the shared one only shows from behind
    Glows = Make(TEXT("Glows"), Card, Shine, 4);
    PlaneGlows = Make(TEXT("PlaneGlows"), Card, Shine, 4);
    // ---- the lamps you can see
    FVector Mid[4];
    int32 Many[4] = {};
    for (FVector& V : Mid)
        V = FVector::ZeroVector;
    for (FMotleyBulb& B : Bulbs)
    {
        B.Heap = FMath::Clamp(B.Heap, 0, 3);
        Mid[B.Heap] += B.At;
        ++Many[B.Heap];
    }
    float Far[4] = {1, 1, 1, 1};
    for (const FMotleyBulb& B : Bulbs)
        Far[B.Heap] = FMath::Max(Far[B.Heap], float(FVector::Dist(B.At, Mid[B.Heap] / Many[B.Heap])));
    TArray<TPair<double, int32>> Order[4];
    for (int32 I = 0; I < Bulbs.Num(); ++I)
    {
        const FMotleyBulb& B = Bulbs[I];
        Order[B.Heap].Add({B.Heap == 1   ? B.At.Y
                           : B.Heap == 2 ? FMath::Atan2(B.At.Y - DjEye.Y, B.At.X - DjEye.X)
                                         : B.At.Z,
                           I});
    }
    Along.Init(0,
               Bulbs.Num()); // where each lamp hangs in its heap, 0 to 1, for the notes: from the DJ's left to the
                             // right, the tree from below. By rank, so every note gets the same number of lamps
    for (auto& L : Order)
    {
        L.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key < B.Key; });
        for (int32 K = 0; K < L.Num(); ++K)
            Along[L[K].Value] = float(K) / L.Num();
    }
    Places.Reset();
    FarOut.Reset();
    BulbLevel.Init(0, Bulbs.Num());
    for (const FMotleyBulb& B : Bulbs)
    {
        FarOut.Add(float(FVector::Dist(B.At, Mid[B.Heap] / Many[B.Heap])) / Far[B.Heap]);
        Places.Add(FTransform(FQuat::Identity, B.At, FVector(.001f)));
    }
    if (Glows && Places.Num())
        Glows->AddInstances(Places, false, true);
    if (PlaneGlows)
        for (int32 I = 0; I < PlaneLamps.Num(); ++I)
            PlaneGlows->AddInstance(FTransform(FQuat::Identity, FVector::ZeroVector, FVector(.001f)));
    // ---- neon, lines and signs: every material with a glow on an actor tagged Show.<id>
    Tubes.Reset();
    TubeOf.Reset();
    Plane = nullptr;
    for (TActorIterator<AActor> It(GetWorld()); It; ++It)
        for (const FName& Tag : It->Tags)
        {
            FString Id = Tag.ToString(), Num;
            if (!Id.RemoveFromStart(TEXT("Show.")))
                continue;
            if (Id == TEXT("Plane"))
            {
                Plane = *It;
                continue;
            }
            FString Name = Id;
            Id.Split(TEXT("."), &Name, &Num);
            FTube T;
            T.Num = FCString::Atoi(*Num);
            if (Name == TEXT("B"))
                T.Kind = Zig;
            else if (Name == TEXT("D1"))
                T.Kind = Drop;
            else if (Name == TEXT("D2"))
                T.Kind = Orange;
            else if (Name == TEXT("E1"))
                T.Kind = Word;
            else if (Name == TEXT("E2"))
                T.Kind = Letter;
            else if (Name == TEXT("House"))
                T.Kind = House;
            else if (Name == TEXT("G1") || Name == TEXT("G2") || Name == TEXT("C1") || Name == TEXT("C2") ||
                     Name == TEXT("C3"))
                T.Kind = Line;
            else
            {
                UE_LOG(LogBooth, Warning, TEXT("lights: nobody knows the tag %s"), *Tag.ToString());
                continue;
            }
            TArray<UStaticMeshComponent*> Parts;
            It->GetComponents(Parts);
            int32 Found = 0;
            for (UStaticMeshComponent* C : Parts)
                for (const FName& Slot : C->GetMaterialSlotNames())
                {
                    const FString S = Slot.ToString();
                    if (!S.StartsWith(TEXT("MotleyNeon")) && !S.StartsWith(TEXT("MotleyLine")) &&
                        !S.StartsWith(TEXT("MotleyLit")) && S != TEXT("MotleyBolt"))
                        continue; // wire, frames and housings stay as they are
                    UMaterialInstanceDynamic* D = C->CreateDynamicMaterialInstance(C->GetMaterialIndex(Slot));
                    if (!D || !D->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Power")), T.Full))
                        continue;
                    for (const TCHAR* Own : {TEXT("Breath"), TEXT("Kick"), TEXT("Dim"), TEXT("Flash")})
                        D->SetScalarParameterValue(Own, 0); // or the neon would pump with the song by itself
                    FTube& Mine = TubeOf.Add_GetRef(T);
                    if (S.StartsWith(TEXT("MotleyLit")))
                        Mine.Kind = House;
                    Tubes.Add(D);
                    ++Found; // a lit window on the same mesh as a red line stays on until the dark before a drop
                }
            if (!Found)
                UE_LOG(LogBooth, Warning, TEXT("lights: %s (%s) has nothing that can glow"), *It->GetName(),
                       *Tag.ToString());
        }
    if (Plane)
    {
        if (Plane->GetRootComponent() && Plane->GetRootComponent()->Mobility != EComponentMobility::Movable)
        {
            UE_LOG(LogBooth, Warning, TEXT("no planes: the plane has to be movable"));
            Plane = nullptr;
        }
        else
        {
            TArray<UPrimitiveComponent*> Parts;
            Plane->GetComponents(Parts);
            for (UPrimitiveComponent* C : Parts)
            {
                C->SetCastShadow(false);
                C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            }
            Plane->SetActorHiddenInGame(true);
        }
    }
    HouseLamps.Reset();
    HouseFull.Reset();
    for (TActorIterator<APointLight> It(GetWorld()); It; ++It)
        if (It->ActorHasTag(TEXT("House")))
            if (UPointLightComponent* L = Cast<UPointLightComponent>(It->GetLightComponent()))
            {
                HouseLamps.Add(L);
                HouseFull.Add(L->Intensity);
            }
    Evening.Reset();
    EveningFull.Reset();
    for (TActorIterator<ALight> It(GetWorld()); It; ++It)
        if (It->ActorHasTag(TEXT("Evening")))
            if (ULightComponent* L = It->GetLightComponent())
            {
                Evening.Add(L);
                EveningFull.Add(L->Intensity);
            }
    // ---- the real lamps. None of them throws a shadow
    for (int32 I = 0; I < Fixtures.Num(); ++I)
        if (LightOf[I] >= 0)
        {
            USpotLightComponent* L = Lights[LightOf[I]];
            const bool bKey = Fixtures[I].Kind == EBoothFixture::Key, bRed = !bKey && Fixtures[I].Group == 4;
            L->SetCastShadows(false);
            L->SetAttenuationRadius(bKey ? 700 : 3400);
            L->SetVolumetricScatteringIntensity(bKey ? 0.f : bRed ? .5f : .3f);
            const bool bWall = !bKey && Fixtures[I].Group == 0;
            L->SetOuterConeAngle(bKey ? 26 : bRed ? 58 : bWall ? 44 : 66);
            L->SetInnerConeAngle(bKey ? 14 : bRed ? 26 : bWall ? 12 : 24); // the wall lamps stay under the ceiling
        }
    // ---- the crowd in daylight, only in this world: the other clubs keep their own
    if (UMaterialParameterCollection* Crowd = LoadObject<UMaterialParameterCollection>(
            nullptr, TEXT("/Game/Crowd/MPC_Crowd.MPC_Crowd"), nullptr, Quiet))
        for (const TPair<const TCHAR*, float>& P : {TPair<const TCHAR*, float>(TEXT("Edge"), CrowdEdge),
                                                    TPair<const TCHAR*, float>(TEXT("Flash"), CrowdFlash),
                                                    TPair<const TCHAR*, float>(TEXT("Lamps"), CrowdLamps),
                                                    TPair<const TCHAR*, float>(TEXT("Fill"), CrowdFill),
                                                    TPair<const TCHAR*, float>(TEXT("Soft"), CrowdSoft),
                                                    TPair<const TCHAR*, float>(TEXT("Whites"), CrowdWhites),
                                                    TPair<const TCHAR*, float>(TEXT("Guests"), CrowdGuests),
                                                    TPair<const TCHAR*, float>(TEXT("Warm"), CrowdWarm)})
            UKismetMaterialLibrary::SetScalarParameterValue(this, Crowd, P.Key, P.Value);
    int32 Seen[4] = {};
    for (const FMotleyBulb& B : Bulbs)
        ++Seen[B.Heap];
    UE_LOG(
        LogBooth, Display,
        TEXT(
            "garden lights: %d on the wall, heaps %d %d %d, %d real lamps, %d glowing materials, %d house lamps%s"),
        Seen[0], Seen[1], Seen[2], Seen[3], Lights.Num(), Tubes.Num(), HouseLamps.Num(),
        Plane ? TEXT(", a plane") : TEXT(""));
}

/** The song's arc comes from the base class, in Now. MotleyCues.h says how bright each group is, this puts it on
 * the lamps. */
void AMotleyShow::MoveLamps(float Dt)
{
    Rays.Reset();
    const FSongMoment& M = Now.M;
    FMotleyCues::FAsk Q;
    Q.Stage = Now.Stage;
    Q.Beat = M.Beat;
    Q.To = Now.ToDrop;
    Q.Since = M.Part == ESongPart::Drop ? M.BeatsSinceDrop : 1000;
    Q.Size = FMath::Clamp(Now.Size + .10f * (FMath::Max(1, M.DropNumber) - 1), 0.f, 1.f);
    Q.Bps = Now.Bps;
    Q.Clock = Clock;
    Q.bCalm = Now.bCalm;
    const ABoothDeck* Deck = ABoothDeck::Get(this);
    const FBoothSong* Song = Deck ? Deck->Song.Get() : nullptr;
    Q.Play = M.Play;
    Q.Heard = !Deck || Deck->Audio->bMute ? 1.f : FMath::SmoothStep(.1f, .4f, Deck->Thump);
    Q.bDrums = M.bKick;
    Q.bLow = M.bBass;
    Q.Evening = {SkyGroove, SkyQuiet, SkyBreak, SkyBuild, SkyDark, SkyDrop};
    if (Song && Song->Id != KnownFor)
    {
        KnownFor = Song->Id;
        bKnown = false;
        for (double T = 0; T < Song->Seconds && !bKnown; T += 4)
        {
            const FSongPattern P = Song->At(T).Play;
            bKnown = P.Kick.On() || P.Bass.On();
        }
    }
    Q.bKnown =
        (Song && bKnown) || M.Play.Kick.On() ||
        M.Play.Bass
            .On(); // looked up once a song: does anything in it repeat? If not, the show is the one from before
    Cue.Step(Q, Dt);
    const APlayerCameraManager* Eye = UGameplayStatics::GetPlayerCameraManager(this, 0);
    const FVector Cam = Eye ? Eye->GetCameraLocation() : DjEye;
    // ---- the lamps you can see. A card that always faces you, a little in front of the glass
    for (float& S : HeapSum)
        S = 0;
    for (float& N : HeapNum)
        N = 0;
    const bool bGlows = Glows && Glows->GetInstanceCount() == Bulbs.Num();
    for (int32 I = 0; I < Bulbs.Num(); ++I)
    {
        const FMotleyBulb& B = Bulbs[I];
        float& Lv = BulbLevel[I];
        Lv = Cue.Glow(Lv,
                      B.bRed   ? Cue.Line
                      : B.Heap ? Cue.Bulb(B.Heap, B.Group, B.Num, FarOut[I], Along[I])
                               : Cue.Lamp(B.Group, B.Num),
                      Dt);
        if (!B.bRed)
        {
            HeapSum[B.Heap] += Lv;
            ++HeapNum[B.Heap];
        }
        float Lens = Lv;
        FLinearColor Glass = B.bRed ? RedLine : FMath::Lerp(B.Heap ? Bulb : Amber, Core, .75f * Lv * Lv);
        if (!B.bRed && !Cue.bBlack)
            SongBulb(FMath::Clamp(int32(Along[I] * 8.f), 0, 7), Lens, Glass);
        if (!B.bRed && !Cue.bBlack && PadLights.Peak > 0)
            RollLamp(FMath::Clamp(int32(Along[I] * 8.f), 0, 7), Lens, Glass, 1.15f);
        const FVector Off = Cam - B.At;
        const float Away = FMath::Max(1.f, float(Off.Size()));
        const FVector To = Off / Away;
        const float Face = B.Aim.IsNearlyZero() ? 1.f : FMath::Max(0.f, float((B.Aim - B.At).GetSafeNormal() | To)),
                    G = Lens * (.30f + .70f * Face),
                    Size =
                        B.Size * (1.1f + 1.3f * FMath::Sqrt(G)) + Away * .004f * G; // far lamps stay at least a dot
        const FLinearColor C = Glass;
        const float P = BoothOptics::Motley.Emit(G * 6.f * BulbPower, Cue.bBlack || Now.bBlack, Now.bCalm);
        if (!bGlows)
            continue;
        Places[I] = FTransform(To.ToOrientationQuat(), B.At + To * FMath::Min(B.Size * .6f, Away * .5f),
                               G > .004f ? FVector(1, Size, Size) : FVector(.001f));
        const float D[4] = {C.R * P, C.G * P, C.B * P, 0};
        Glows->SetCustomData(I, MakeArrayView(D, 4), false);
    }
    if (bGlows && Places.Num())
    {
        Glows->BatchUpdateInstancesTransforms(0, Places, true, false, true);
        Glows->MarkRenderStateDirty();
    }
    const auto Heap = [this](int32 H) {
        return HeapNum[H] > 0 ? HeapSum[H] / HeapNum[H] : 0.f;
    };
    const float Gold = FMath::Max(Heap(0), Cue.Gold[0]);
    // ---- neon, lines, signs
    for (int32 I = 0; I < Tubes.Num(); ++I)
    {
        FTube& T = TubeOf[I];
        const float Lv = T.Kind == Zig      ? Cue.Zig
                         : T.Kind == Drop   ? Cue.Drop(T.Num)
                         : T.Kind == Orange ? Cue.Orange
                         : T.Kind == Word   ? Cue.Word
                         : T.Kind == Letter ? Cue.Letter(T.Num)
                         : T.Kind == Line   ? Cue.Line
                                            : Cue.Rest();
        if (FMath::Abs(Lv - T.Level) < .002f && (Lv > 0 || T.Level == 0))
            continue;
        T.Level = Lv;
        if (Tubes[I])
            Tubes[I]->SetScalarParameterValue(TEXT("Power"), T.Full * Lv * NeonPower);
    }
    for (int32 I = 0; I < HouseLamps.Num(); ++I)
        if (HouseLamps[I])
            HouseLamps[I]->SetIntensity(HouseFull[I] * FMath::Max(.03f, Cue.Rest()));
    // ---- the real lamps
    for (int32 I = 0; I < Fixtures.Num(); ++I)
        if (LightOf[I] >= 0)
        {
            const FBoothFixture& F = Fixtures[I];
            USpotLightComponent* L = Lights[LightOf[I]];
            const int32 G = F.Group;
            if (F.Kind == EBoothFixture::Key)
            {
                L->SetLightColor(G ? RedLine : MotleyLight::Desk);
                L->SetIntensity(
                    (G ? Cue.Key * KeyPower * .6f : FMath::Max(Cue.Key * KeyPower, Cue.Desk * DeskPower)) *
                    LightPower);
                continue;
            }
            if (G == 4)
            {
                L->SetLightColor(MotleyLight::Flood);
                L->SetIntensity(Cue.Flood * FloodPower * LightPower * (F.Aim.Y > 200 ? WallRed : 1.f));
            }
            else
            {
                const int32 H = FMath::Clamp(G, 0, 3);
                L->SetLightColor(H ? MotleyLight::Orange : FMath::Lerp(Amber, Core, .25f * Gold));
                L->SetIntensity((H ? FMath::Max(Heap(H) * HeapPower, Cue.Gold[H] * NotePower) : Gold * GoldPower) *
                                LightPower);
            }
        }
    // ---- the soft light: the evening sky, a step back while the red is full, and what the walls throw back
    const float SkyNow =
        Cue.Sky * .85f; // only the daylight recedes. Keep the red and gold bounced light at full strength.
    for (int32 I = 0; I < Evening.Num(); ++I)
        if (Evening[I])
            Evening[I]->SetIntensity(EveningFull[I] * FillPower * SkyNow);
    const FLinearColor RedNow = MotleyLight::Flood * Cue.Flood, GoldNow = Amber * Gold;
    if (Fill)
    {
        const float Own = 1 / FMath::Max(FillBase, .001f);
        const FLinearColor Sum = Sky * SkyNow + RedNow * (RedBack * Own) + GoldNow * (GoldBack * Own);
        const float Top = FMath::Max(FMath::Max3(Sum.R, Sum.G, Sum.B), .001f);
        Fill->SetLightColor(Sum * (1 / Top));
        Fill->SetIntensity(FillBase * FillPower * Top);
        Fill->SetVolumetricScatteringIntensity(SkyAir);
    }
    RoomColor = Sky * AirDay + RedNow * .30f + GoldNow * .22f;
    White = FMath::SmoothStep(.35f, .95f, Gold);
    ABoothShow::Desk.Room = Now.Room = Cue.Flood;
    ABoothShow::Desk.White = Now.White = White;
    ABoothShow::Desk.Main = Now.Main = MotleyLight::Flood;
    ABoothShow::Desk.Warm = Now.Warm = Bulb;
    ABoothShow::Desk.Tone = Now.Tone = RedLine; // the light board: smoke, crowd and players read it
    FBoothLag::Seen[0] = Cue.Flood;
    FBoothLag::Seen[1] = White;
    FBoothLag::Seen[2] = Now.Punch;
    if (Board)
        UKismetMaterialLibrary::SetVectorParameterValue(this, Board, TEXT("Calm"),
                                                        FLinearColor(Now.bCalm ? 1.f : 0.f, 0, 0, 0));
    Fly(Dt);
}

bool AMotleyShow::SeePlane(FVector& Where) const
{
    if (Air.Gone < Air.Lead - 3 || Air.Gone > Air.Lead + 5 || !bPath)
        return false;
    Where = Way.At(Air.Gone);
    return true;
}

/** The plane. When one comes is worked out from the song's number, so the same song has them at the same places.
 * Once it flies nothing changes it: a skip, a pause, a cancelled drop, it just flies on. */
void AMotleyShow::Fly(float Dt)
{
    if (!bPath)
        return;
    const ABoothDeck* Deck = ABoothDeck::Get(this);
    const FBoothSong* Song = Deck ? Deck->Song.Get() : nullptr;
    if (Song && Song->Id != PlanFor)
    {
        PlanFor = Song->Id;
        TArray<FPlanePlan::FDropAt> Drops;
        for (const auto& D : Song->Drops)
            Drops.Add({D.Start, float(D.Size)});
        Plan.Make(FCrc::StrCrc32(*Song->Id), Song->Seconds, Drops, DropChance, DropFrom);
    }
    const ABoothIntro* Intro = ABoothIntro::Get(this);
    FPlaneFlight::FAsk Q;
    Q.Dt = Dt;
    Q.SongAt = Now.M.Seconds;
    Q.Speed = Deck && Now.M.bPlaying ? Deck->Audio->Deck[Deck->Audio->Lead].Speed.load() : 0.f;
    Q.bArrived = !Intro || !Intro->bShowing;
    Q.bFlyIn = Intro && Intro->bFlying;
    Q.FlyIn = Intro ? Intro->Clock : 0.f;
#if !UE_BUILD_SHIPPING
    Q.bNone = GPlane.bOff;
    Q.bStill = GPlane.bHold;
#endif
    Q.bWait = Now.M.BeatsToDrop < 10;
    Air.Step(Q, Plan); // before a drop the room holds its breath, so then they look up on the drop itself
    if (Air.bNear)
        for (TActorIterator<ABoothCrowd> It(GetWorld()); It; ++It)
            It->LookUp(Way.At(Air.Gone + .7),
                       Now.M.Part == ESongPart::Breakdown || Now.M.BeatsSinceDrop < 8 ? .24f : .12f, 2.5f);
#if !UE_BUILD_SHIPPING
    if (GPlane.bAsk)
    {
        GPlane.bAsk = false;
        Air.Ask(GPlane.In);
        if (GPlane.In > Air.Lead)
            UE_LOG(LogBooth, Display, TEXT("plane: %.1f s is the longest it can take"), Air.Lead);
    }
#endif
    const double Gone = Air.Gone;
    if (Air.bStarts)
    {
        Jet->Rise = Q.bArrived ? .25f : 2.5f;
        ++Jet->Flight;
        UE_LOG(LogBooth, Display, TEXT("plane: %s, the DJ sees it in %.2f s, at %.2f s of the song"),
               Q.bArrived ? TEXT("sets off") : TEXT("meets the flight in"), Air.In, Q.SongAt + Air.In * Q.Speed);
    } // on the flight in it is already close, so its sound comes up while you leave the street
    const float Music = Deck ? FMath::Sqrt((FMath::Square(Deck->Audio->LoudL.load()) +
                                            FMath::Square(Deck->Audio->LoudR.load())) /
                                           2)
                             : 0.f,
                Pw = Loud.Step(Music, Dt, PlaneUnder, PlaneQuiet);
    Jet->Gain = Q.bStill ? 0.f : Pw * FMath::Pow(10.f, (11 - PlaneUnder) / 20);
    Jet->Gone = Gone;
    PlaneGone = float(Gone);
    const bool bThere = Gone >= 0 && Gone <= Way.Whole;
    if (Plane->IsHidden() == bThere)
        Plane->SetActorHiddenInGame(!bThere);
    const FVector At = Way.At(FMath::Max(0., Gone));
    if (bThere)
        Plane->SetActorLocationAndRotation(At, PlaneTurn, false, nullptr, ETeleportType::TeleportPhysics);
    if (!PlaneGlows || (!bThere && Gone < 0))
        return;
    const APlayerCameraManager* Eye = UGameplayStatics::GetPlayerCameraManager(this, 0);
    const FVector Cam = Eye ? Eye->GetCameraLocation() : DjEye;
    for (int32 I = 0; I < PlaneLamps.Num(); ++I)
    {
        const FPlaneLamp& L = PlaneLamps[I];
        const FVector P = At + PlaneTurn.RotateVector(L.At), Off = Cam - P;
        const float Away = FMath::Max(1.f, float(Off.Size()));
        const FVector To = Off / Away;
        const float Edge = FMath::Cos(FMath::DegreesToRadians(L.Wide)),
                    See = FMath::SmoothStep(Edge, FMath::Min(1.f, Edge + .12f),
                                            float(PlaneTurn.RotateVector(L.Face).GetSafeNormal() | To));
        const float G = !bThere || (L.Every > 0 && FMath::Fmod(float(Gone), L.Every) > L.On) ? 0.f
                                                                                             : See * PlaneLampPower,
                    Size = FMath::Max(
                        L.Size,
                        Away * .0022f); // far away it is only a point, but never less than one dot of the screen
        PlaneGlows->UpdateInstanceTransform(
            I, FTransform(To.ToOrientationQuat(), P + To * 50, G > .004f ? FVector(1, Size, Size) : FVector(.001f)),
            true, false, true);
        const float D[4] = {L.Color.R * G * 6, L.Color.G * G * 6, L.Color.B * G * 6, 0};
        PlaneGlows->SetCustomData(I, MakeArrayView(D, 4), false);
    }
    PlaneGlows->MarkRenderStateDirty();
}
