#include "OrreryShow.h"
#include "BoothOptics.h"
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

namespace OrreryLight
{
    const FLinearColor HitWhite(1, .90f, .76f), Warm(1, .78f, .56f);
#if !UE_BUILD_SHIPPING
    // Booth.Rig rest|break|burst|play: the rings go there and stay, for photographs and for finding the heights.
    // "auto": back to the song
    int32 GPose = -1;
    FAutoConsoleCommand GRigCmd(TEXT("Booth.Rig"), TEXT("Booth.Rig rest|break|burst|play|auto"),
                                FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
                                    static const TCHAR* Names[] = {TEXT("rest"), TEXT("break"), TEXT("burst"),
                                                                   TEXT("play")};
                                    GPose = -1;
                                    if (A.Num())
                                        for (int32 I = 0; I < 4; ++I)
                                            if (A[0] == Names[I])
                                                GPose = I;
                                }));
#endif
}

void AOrreryShow::Hang()
{
    using namespace OrreryLight;
    const auto Quiet = LOAD_NoWarn | LOAD_Quiet;
    House.Reset();
    HouseFull.Reset();
    for (TActorIterator<APointLight> It(GetWorld()); It; ++It)
        if (It->ActorHasTag(TEXT("House")))
            if (UPointLightComponent* L = Cast<UPointLightComponent>(It->GetLightComponent()))
            {
                House.Add(L);
                HouseFull.Add(L->Intensity);
            }
    ShelfLamps.Reset();
    ShelfFull.Reset();
    for (TActorIterator<APointLight> It(GetWorld()); It; ++It)
        if (It->ActorHasTag(TEXT("Shelf")))
            if (UPointLightComponent* L = Cast<UPointLightComponent>(It->GetLightComponent()))
            {
                ShelfLamps.Add(L);
                ShelfFull.Add(L->Intensity);
            }
    int32 Real = House.Num(), Cut = 0;
    for (FBoothFixture& F : Fixtures)
        if (F.bRealLight && ++Real > MostLamps)
        {
            F.bRealLight = false;
            ++Cut;
        }
    if (Cut)
        UE_LOG(LogBooth, Warning, TEXT("lights: %d real lamps too many, they only glow now. %d is the limit"), Cut,
               MostLamps);
    ABoothShow::Hang();
    if (UMaterialInterface* Soft = Beams ? LoadObject<UMaterialInterface>(
                                               nullptr, TEXT("/Game/Fugue/M_FugueBeam.M_FugueBeam"), nullptr, Quiet)
                                         : nullptr)
        if (UMaterialInstanceDynamic* Air5 = Beams->CreateDynamicMaterialInstance(0, Soft))
        {
            Air5->SetScalarParameterValue(TEXT("Fall"), 2.7f);
            Air5->SetScalarParameterValue(TEXT("White"), .5f);
        } // at the crowd a beam looks about a third as bright as at its lamp
    if (UMaterialInterface* Both =
            Flares ? LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Wyrd/Mat/M_WyrdFlare.M_WyrdFlare"),
                                                    nullptr, Quiet)
                   : nullptr)
        Flares->SetMaterial(0, Both); // the shared one only shows from behind
    People =
        LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Crowd/MPC_Crowd.MPC_Crowd"), nullptr, Quiet);
    if (People)
        for (const TPair<const TCHAR*, float>& P : {TPair<const TCHAR*, float>(TEXT("Edge"), CrowdEdge),
                                                    TPair<const TCHAR*, float>(TEXT("Flash"), CrowdFlash),
                                                    TPair<const TCHAR*, float>(TEXT("Guests"), CrowdGuests),
                                                    TPair<const TCHAR*, float>(TEXT("Warm"), CrowdWarm)})
            UKismetMaterialLibrary::SetScalarParameterValue(
                this, People, P.Key, P.Value); // only in this world, the other clubs keep their own
    Leaves = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Orrery/Mat/MPC_Orrery.MPC_Orrery"),
                                                      nullptr, Quiet);
    if (!Leaves)
        UE_LOG(LogBooth, Warning, TEXT("lights: no MPC_Orrery, the plants won't turn green"));
    HangRig();
    HangPlants();
    FindActors();
    HangWire();
    // ---- the heads on the round trusses: which number, and where round the circle. 0 is behind the DJ
    FVector Middle[3] = {FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector};
    int32 N[3] = {0, 0, 0};
    for (const FBoothFixture& F : Fixtures)
        if (F.Kind == EBoothFixture::Beam)
        {
            const int32 G = FMath::Clamp(F.Group, 0, 2);
            Middle[G] += F.At;
            ++N[G];
        }
    const int32 Many[3] = {N[0], N[1], N[2]};
    for (int32 G = 0; G < 3; ++G)
    {
        Middle[G] /= FMath::Max(1, N[G]);
        N[G] = 0;
    }
    TurnOf.Reset();
    NumOf.Reset();
    for (int32 I = 0; I < Fixtures.Num(); ++I)
    {
        const FBoothFixture& F = Fixtures[I];
        const bool bHead = F.Kind == EBoothFixture::Beam;
        const int32 G = FMath::Clamp(F.Group, 0, 2);
        FVector C = Pieces.IsValidIndex(RingOf(I)) ? Pieces[RingOf(I)].At : Middle[G];
        if (bHead && G == 2)
        {
            float Least = 1e9f;
            for (const FOrreryPiece& P : Pieces)
                if (P.Bank < FOrreryRig::Rings && FVector::Dist2D(P.At, F.At) < Least)
                {
                    Least = FVector::Dist2D(P.At, F.At);
                    C = P.At;
                }
        }
        const FVector D = F.At - C;
        TurnOf.Add(FMath::Frac(float(FMath::Atan2(D.Y, -D.X)) / (2 * PI) + 1));
        NumOf.Add(bHead ? N[G]++ : 0);
    }
    for (int32 I = 0; I < Fixtures.Num(); ++I)
        if (LightOf[I] >= 0)
        {
            const FBoothFixture& F = Fixtures[I];
            USpotLightComponent* L = Lights[LightOf[I]];
            const bool bWash = F.Kind == EBoothFixture::Wash, bStrobe = F.Kind == EBoothFixture::Strobe,
                       bKey = F.Kind == EBoothFixture::Key;
            L->SetCastShadows(false);
            L->SetLightingChannels(
                true, bWash && F.Group > 0,
                false); // the plants only take the white from the front and the glow of their ring: a room flood
                        // beside a ring turned its nearest leaves into white cards
            L->SetAttenuationRadius(2800);
            L->SetVolumetricScatteringIntensity(bStrobe ? 0.f : bWash ? (F.Group ? .4f : 1.6f) : bKey ? .1f : .5f);
            L->SetOuterConeAngle(bStrobe ? 72 : bWash ? (F.Group == 2 ? 60 : 42) : bKey ? 34 : 9);
            L->SetInnerConeAngle(bStrobe ? 30 : bWash ? 14 : bKey ? 14 : 4);
        }
    UE_LOG(
        LogBooth, Display,
        TEXT(
            "rig: %d pieces, %d plants of %d kinds, %d strands, %d actors on rings, %d glowing materials, %d heads, %d beams in the cage, %d over the side lamps, %d real lamps"),
        Pieces.Num(), Hung.Num(), BedMesh.Num(), Strands.Num(), Riders.Num(), Lits.Num(), Many[0], Many[1], Many[2],
        Lights.Num() + House.Num());
}

/** Hands the rings and the level script's numbers to the cue table. */
void AOrreryShow::HangRig()
{
    FOrreryRig& R = Cue.Rig;
    R.Order = RigOrder;
    if (RigFast > 0)
        R.Fast = RigFast;
    if (RigSoft > 0)
        R.Soft = RigSoft;
    if (RigWave >= 0)
        R.WaveHigh *= RigWave;
    if (RigClimb.Num() == FOrreryRig::Banks)
        for (int32 I = 0; I < RigClimb.Num(); ++I)
            R.ClimbBeats[I] = RigClimb[I];
    FBox Box(ForceInit);
    for (const FOrreryPiece& P : Pieces)
        if (P.Bank < FOrreryRig::Rings)
            Box += P.At;
    const FVector C = Box.IsValid ? Box.GetCenter() : FVector::ZeroVector,
                  E = Box.IsValid ? Box.GetExtent() : FVector::OneVector;
    R.Pieces.Reset();
    for (const FOrreryPiece& P : Pieces)
    {
        float High[FOrreryRig::Poses] = {};
        for (int32 K = 0; K < FOrreryRig::Poses && P.Poses.Num() == FOrreryRig::Poses; ++K)
            High[K] = P.Poses[K];
        const bool bRing = P.Bank < FOrreryRig::Rings;
        R.Add(bRing ? float((P.At.Y - C.Y) / FMath::Max(1., E.Y)) : 0.f,
              bRing ? float((P.At.X - C.X) / FMath::Max(1., E.X)) : 0.f, P.Bank, P.Down, P.Up, High);
    }
    R.Sort();
}

/** One instanced mesh for each kind of plant and each kind of wire. */
void AOrreryShow::HangPlants()
{
    Beds.Reset();
    Ropes.Reset();
    BedMesh.Reset();
    RopeMesh.Reset();
    TMap<UStaticMesh*, int32> Kind;
    const auto Start = [this](TArray<FSet>& Sets, TArray<TObjectPtr<UInstancedStaticMeshComponent>>& Made,
                              UStaticMesh* Mesh, const TCHAR* Name) {
        UInstancedStaticMeshComponent* C =
            Make(*FString::Printf(TEXT("%s%d"), Name, Made.Num()), *Mesh->GetPathName(), nullptr, 4);
        Made.Add(C);
        return Sets.AddDefaulted();
    };
    for (int32 I = 0; I < Hung.Num(); ++I)
    {
        UStaticMesh* M = Hung[I].Mesh;
        if (!M)
            continue;
        int32* K = Kind.Find(M);
        const int32 N = K ? *K : Kind.Add(M, Start(Beds, BedMesh, M, TEXT("Plants")));
        Beds[N].Who.Add(I);
        Beds[N].Places.Add(Hung[I].Place);
    }
    Kind.Reset();
    for (int32 I = 0; I < Strands.Num(); ++I)
    {
        UStaticMesh* M = Strands[I].Mesh;
        if (!M)
            continue;
        int32* K = Kind.Find(M);
        const int32 N = K ? *K : Kind.Add(M, Start(Ropes, RopeMesh, M, TEXT("Strands")));
        Ropes[N].Who.Add(I);
        Ropes[N].Places.Add(FTransform(Strands[I].A));
    }
    for (int32 N = 0; N < Beds.Num(); ++N)
        BedMesh[N]->AddInstances(Beds[N].Places, false, true);
    for (int32 N = 0; N < Ropes.Num(); ++N)
        RopeMesh[N]->AddInstances(Ropes[N].Places, false, true);
}

/** Actors that ride on a ring (Rig.<n>) and materials that glow with the show (Show.<what>). */
void AOrreryShow::FindActors()
{
    Riders.Reset();
    RiderOf.Reset();
    Lits.Reset();
    LitOf.Reset();
    Shelves.Reset();
    ShelfPower.Reset();
    for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
        if (UStaticMeshComponent* C = It->GetStaticMeshComponent())
        {
            const int32 N = C->GetMaterialIndex(TEXT("OrreryHallShelf"));
            float P = 0;
            if (UMaterialInstanceDynamic* D = N == INDEX_NONE ? nullptr : C->CreateDynamicMaterialInstance(N))
                if (D->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Power")), P))
                {
                    Shelves.Add(D);
                    ShelfPower.Add(P);
                }
        } // the lit bottles behind the bars
    for (TActorIterator<AActor> It(GetWorld()); It; ++It)
        for (const FName& Tag : It->Tags)
        {
            FString Id = Tag.ToString();
            FLit T;
            if (Id.RemoveFromStart(TEXT("Rig.")))
            {
                T.Kind = LitRing;
                T.On = FCString::Atoi(*Id);
                USceneComponent* Root = It->GetRootComponent();
                if (!Pieces.IsValidIndex(T.On) || !Root)
                {
                    UE_LOG(LogBooth, Warning, TEXT("rig: %s wants piece %s, there is none"), *It->GetName(), *Id);
                    continue;
                }
                if (Root->Mobility != EComponentMobility::Movable)
                {
                    UE_LOG(LogBooth, Warning, TEXT("rig: %s can't ride on piece %d, it has to be movable"),
                           *It->GetName(), T.On);
                    continue;
                }
                Riders.Add(*It);
                FRider& Who = RiderOf.AddDefaulted_GetRef();
                Who.On = T.On;
                Who.Home = It->GetActorTransform();
            }
            else if (Id.RemoveFromStart(TEXT("Show.Tube")))
            {
                T.Kind = LitTube;
                if (Id.RemoveFromStart(TEXT(".")))
                    T.On = FCString::Atoi(*Id);
            }
            else if (Id == TEXT("Show.Bar"))
                T.Kind = LitBar;
            else if (Id == TEXT("Show.Sign"))
                T.Kind = LitSign;
            else if (Id == TEXT("Show.House"))
                T.Kind = LitHouse;
            else
            {
                if (Id.StartsWith(TEXT("Show.")))
                    UE_LOG(LogBooth, Warning, TEXT("lights: nobody knows the tag %s"), *Id);
                continue;
            }
            TArray<UStaticMeshComponent*> Parts;
            It->GetComponents(Parts);
            int32 Found = 0;
            for (UStaticMeshComponent* C : Parts)
                for (const FName& Slot : C->GetMaterialSlotNames())
                {
                    const FString Name = Slot.ToString();
                    FLit One = T;
                    if (T.Kind == LitRing && Name.StartsWith(TEXT("OrreryLeaf")))
                        One.Kind = LitLeaf;
                    else if (T.Kind == LitRing
                                 ? !Name.StartsWith(TEXT("OrreryRing"))
                                 : !(Name.StartsWith(TEXT("OrreryLit")) || Name.StartsWith(TEXT("OrreryTube")) ||
                                     Name.StartsWith(TEXT("OrreryTrussLED"))))
                        continue;
                    UMaterialInstanceDynamic* D = C->CreateDynamicMaterialInstance(C->GetMaterialIndex(Slot));
                    if (!D || (One.Kind != LitLeaf &&
                               !D->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Power")), One.Full)))
                        continue;
                    if (One.Kind != LitLeaf)
                    {
                        D->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Color")), One.Own);
                        for (const TCHAR* Own : {TEXT("Breath"), TEXT("Kick"), TEXT("Dim"), TEXT("Flash")})
                            D->SetScalarParameterValue(Own, 0);
                    } // or it would pump with the song by itself
                    Lits.Add(D);
                    LitOf.Add(One);
                    ++Found;
                }
            if (!Found && T.Kind != LitRing)
                UE_LOG(LogBooth, Warning, TEXT("lights: %s (%s) has nothing that can glow"), *It->GetName(),
                       *Tag.ToString());
        }
}

/** Everything that hangs on the rings, after the rings have moved. */
void AOrreryShow::MovePlants()
{
    for (int32 I = 0; I < Riders.Num(); ++I)
        if (Riders[I])
            Riders[I]->SetActorLocationAndRotation(Moved(RiderOf[I].Home.GetLocation(), RiderOf[I].On),
                                                   Lean(RiderOf[I].On) * RiderOf[I].Home.GetRotation());
    for (int32 N = 0; N < Beds.Num(); ++N)
    {
        FSet& S = Beds[N];
        UInstancedStaticMeshComponent* C = BedMesh[N];
        if (!C || C->GetInstanceCount() != S.Who.Num())
            continue;
        for (int32 K = 0; K < S.Who.Num(); ++K)
        {
            const FOrreryHung& H = Hung[S.Who[K]];
            const bool bOn = Cue.Rig.Pieces.IsValidIndex(H.On);
            FQuat Swing = FQuat::Identity;
            if (H.Long > 1 && Sway > 0)
            {
                float X = 0, Y = 0;
                FOrreryRig::Sway(S.Who[K], H.Long, Clock, bOn ? Cue.Rig.Pieces[H.On].Stir : 0.f, Sway, X, Y);
                Swing = FRotator(X, 0, Y).Quaternion();
            }
            S.Places[K] =
                FTransform(Swing * H.Place.GetRotation(), Moved(H.Place.GetLocation(), H.On), H.Place.GetScale3D());
            const FOrreryCues::FGlow G = Cue.Ring(H.On);
            const FLinearColor L =
                FMath::Lerp(Air, Beam, G.White) * (G.Lv * LeafLight) + Beam * (Green * LeafLight);
            const float D[4] = {L.R, L.G, L.B, S.Who[K] * .618f};
            C->SetCustomData(
                K, MakeArrayView(D, 4),
                false); // the glow of its ring and the white from the front, for a leaf material that wants it
        }
        C->BatchUpdateInstancesTransforms(0, S.Places, true, false, true);
        C->MarkRenderStateDirty();
    }
    for (int32 N = 0; N < Ropes.Num(); ++N)
    {
        FSet& S = Ropes[N];
        UInstancedStaticMeshComponent* C = RopeMesh[N];
        if (!C || C->GetInstanceCount() != S.Who.Num())
            continue;
        for (int32 K = 0; K < S.Who.Num(); ++K)
        {
            const FOrreryStrand& R = Strands[S.Who[K]];
            const FVector A = Moved(R.A, R.OnA), D = Moved(R.B, R.OnB) - A;
            S.Places[K] = FTransform(FQuat::FindBetweenVectors(FVector::UpVector, D), A,
                                     FVector(1, 1, FMath::Max(.001, D.Size() / FMath::Max(1.f, R.Long))));
        }
        C->BatchUpdateInstancesTransforms(0, S.Places, true, false, true);
        C->MarkRenderStateDirty();
    }
}

/** The song's arc comes from the base class, in Now. OrreryCues.h says where every ring is and how bright
 * everything is, this puts it on the lamps. */
void AOrreryShow::MoveLamps(float Dt)
{
    using namespace OrreryLight;
    if (!Beams || !Flares)
        return;
    Rays.Reset();
    const FSongMoment& M = Now.M;
    const bool bDrop = Now.bDrop;
    FOrreryAsk Q;
    Q.Stage = Now.Stage;
    Q.Beat = M.Beat;
    Q.To = Now.ToDrop;
    Q.Since = bDrop ? M.BeatsSinceDrop : 1000.f;
    Q.Size = FMath::Clamp(Now.Size + .10f * (FMath::Max(1, M.DropNumber) - 1), 0.f, 1.f);
    Q.Bps = Now.Bps;
    Q.Clock = Clock;
    Q.Punch = Now.Punch;
    Q.Look = M.Look;
    Q.Drop = M.DropNumber;
    Q.bCalm = Now.bCalm;
    Q.Play = M.Play;
    {
        const ABoothDeck* Deck = ABoothDeck::Get(this);
        Q.Bass = Deck && !Deck->Audio->bMute ? Deck->Thump : 1.f;
    } // the notes, and how much bass the mixer lets through

#if !UE_BUILD_SHIPPING
    Cue.Rig.Force = GPose;
#endif
    Cue.Step(Q, Dt);
    {
        const ABoothIntro* In = ABoothIntro::Get(this);
        MoveWire(Dt, In);
        const float Hold = !In || !In->bShowing ? 0.f
                           : In->bFlying ? 1 - FMath::SmoothStep(In->Length() - 2.5f, In->Length(), In->Clock)
                                         : 1.f;
        Arrive = FMath::Max(GreenIn * Hold, Arrive - Dt);
        Green = FMath::Max(Cue.Green, Arrive);
    } // on the start screen and in the flight the plants are always lit, steady, whatever the song does. Gone when
      // you land
    MovePlants();
    const bool bBlack = Cue.bBlack;
    Now.bBlack = bBlack; // our own dark: longer than the desk's before the biggest drops
    // ---- one colour at a time, and what the crowd, the smoke and the screens hear of it
    const FOrreryCues::FPair& Pair = FOrreryCues::Pair(Cue.Colours);
    const float Mix = FMath::Min(1.f, Dt * (bDrop || bBlack ? 30.f : 4.f));
    Air = FMath::Lerp(Air, Pair.Air, Mix);
    Beam = FMath::Lerp(Beam, Pair.Beam, Mix);
    Desk.Main = Now.Main = Now.Tone = Desk.Tone = Air;
    Desk.Warm = Now.Warm = Beam;
    const float Even = FMath::Min(1.f, 1.5f / FMath::Max(.1f, Air.R + Air.G + Air.B)),
                Lit = Cue.Room * CrowdLight * Even;
    White = Cue.White;
    RoomColor = Air * Lit + HitWhite * White * 1.5f * HitCrowd;
    Desk.Room = Now.Room = Cue.Room;
    Desk.White = Now.White = White;
    FBoothLag::Seen[0] = Cue.Room;
    FBoothLag::Seen[1] = White;
    FBoothLag::Seen[2] = Now.Punch;
    if (Fill)
    {
        Fill->SetLightColor(FMath::Lerp(Air, HitWhite, White));
        Fill->SetIntensity(FillBase * FillPower *
                           FMath::Clamp((bBlack ? .04f : .11f) + 1.5f * Lit + HitSky * White, 0.f, 2.2f));
        Fill->SetVolumetricScatteringIntensity(3 * White);
    }
    const APlayerCameraManager* Eye = UGameplayStatics::GetPlayerCameraManager(this, 0);
    const FVector Cam = Eye ? Eye->GetCameraLocation() : FVector::ZeroVector;
    const float D2R = PI / 180;
    for (int32 I = 0; I < Fixtures.Num(); ++I)
    {
        const FBoothFixture& F = Fixtures[I];
        const int32 On = RingOf(I);
        const FVector At = Moved(F.At, On);
        FVector Dir = (F.Aim - F.At).GetSafeNormal();
        FLinearColor C = Air;
        float Lv = 0, Speed = 5, Deep = 0;
        const bool bBeam = F.Kind == EBoothFixture::Beam, bStrobe = F.Kind == EBoothFixture::Strobe,
                   bWash = F.Kind == EBoothFixture::Wash, bKey = F.Kind == EBoothFixture::Key,
                   bColumn = F.Kind == EBoothFixture::Down;
        if (bBeam)
        {
            FOrreryCues::FAim To;
            const FOrreryCues::FGlow G =
                F.Group == 0 ? Cue.Beam(NumOf[I], TurnOf[I], To)
                             : Cue.Halo(NumOf[I], TurnOf[I], To, F.Group == 2 ? (At.Y > 0 ? 0 : 1) : 2);
            if (F.Group == 2)
                To.Out *= .5f;
            FOrreryCues::Mix(G, Air, Beam, C, Lv);
            Speed = To.Speed;
            Deep =
                1 - G.White; // Deep: a beam in the room's colour, which the eye sees much weaker than a white one
            const float A = TurnOf[I] * 2 * PI;
            const FVector Out(-FMath::Cos(A), FMath::Sin(A), 0), Round(FMath::Sin(A), FMath::Cos(A), 0);
            Dir = (Out * FMath::Tan(FMath::Clamp(To.Out, -70.f, 70.f) * D2R) +
                   Round * FMath::Tan(FMath::Clamp(To.Round, -70.f, 70.f) * D2R) +
                   FVector::UpVector * (To.bUp ? 1 : -1))
                      .GetSafeNormal();
            if (To.bWith)
                Dir = Lean(On).RotateVector(Dir);
        }
        else if (bStrobe)
        {
            const FOrreryCues::FGlow G =
                F.Group == 1 ? Cue.Small(On)
                             : Cue.Flood(F.Group ? .9f : .35f, FMath::Clamp(float(At.X) / 2600, 0.f, 1.f));
            FOrreryCues::Mix(G, Air, HitWhite, C, Lv);
        }
        else if (bWash)
        {
            if (F.Group == 1)
            {
                Lv = Green;
                C = Beam;
            }
            else if (F.Group == 2)
                FOrreryCues::Mix(Cue.Ring(On), Air, Beam, C, Lv);
            else
            {
                const float Hit = White * HitCrowd;
                Lv = Lit + Hit;
                C = (Air * Lit + HitWhite * Hit) * (1 / FMath::Max(Lv, .001f));
            }
        }
        else if (bKey)
        {
            Lv = Cue.Key;
            C = F.Group ? Air : Warm;
        }
        else if (bColumn)
        {
            Lv = F.Group ? .5f : .6f * Cue.Room;
            if (F.Group)
                C = Warm;
        }
        const bool bSteady = bColumn && F.Group == 1;
        if (bBlack && !Now.bCalm && !bSteady && !(bWash && F.Group == 1))
            Lv = 0;
        // Keep the moving-head phase independent of display rate. After
        // acquiring the drop direction, the cue supplies the exact angle.
        const bool bArc = bBeam && Cue.Circles() && !bBlack;
        const float Follow =
            bArc ? FMath::SmoothStep(0.f, Now.bCalm ? .92f : .37f, Cue.SwingBeat) : FMath::Min(1.f, Dt * Speed);
        Aim[I] = FQuat::Slerp(Aim[I], Dir.ToOrientationQuat(), Follow);
        Dir = Aim[I].GetForwardVector();
        Lv = Level[I] = bSteady ? Lv : Cue.Glow(Level[I], Lv, Dt);
        float Lens = Lv, Shaft = Lv;
        FLinearColor Glass = C, RayTint = C;
        if (bBeam && !bBlack)
            SongLamp(I, Lens, Glass, Shaft, RayTint);
        if (!bBlack && SpotOf[I] >= 0 && PadLights.Peak > 0)
        {
            RollLamp(SpotOf[I], Lens, Glass, .84f);
            RollLamp(SpotOf[I], Shaft, RayTint, .18f);
        }
        if (BeamOf[I] >= 0) // the light in the air
        {
            const float Ground = Dir.Z < -.02f && At.X + Dir.X * At.Z / -Dir.Z < StageX ? 0.f : FloorZ,
                        Long = Dir.Z < -.02f  ? FMath::Min(2600.f, float((At.Z - Ground) / -Dir.Z))
                               : Dir.Z > .02f ? FMath::Clamp(float((RoofZ - At.Z) / Dir.Z), 100.f, 2600.f)
                                              : 2600.f,
                        R = bKey      ? Long * .12f
                            : bColumn ? 10 + Long * .10f
                                      : (5 + Long * .0085f) *
                                            FMath::Lerp(.45f, 1.f,
                                                        FMath::SmoothStep(
                                                            350.f, 1300.f,
                                                            float(FVector::Dist2D(Cam, At + Dir * Long * .5f)))),
                        P = Shaft * BeamPower *
                            (bKey      ? (F.Group ? .05f : 0.f)
                             : bColumn ? (bSteady ? (bBlack ? .025f : .05f) : .12f)
                             : bBeam   ? FMath::Lerp(.26f, .60f, Deep)
                                       : 0.f);
            Beams->UpdateInstanceTransform(
                BeamOf[I], FTransform(Aim[I], At + Dir * 16, P > .004f ? FVector(Long, R, R) : FVector(.001f)),
                true, false, true);
            const float D[5] = {RayTint.R * P, RayTint.G * P, RayTint.B * P, I * .959f, 0};
            Beams->SetCustomData(BeamOf[I], MakeArrayView(D, 5), false);
            if (P > .05f && !bKey)
                Rays.Add({At, Dir, Long, R, RayTint * P}); // so the smoke catches them
        }
        // ---- the lamp itself: a card that always faces you
        const FVector To = (Cam - At).GetSafeNormal();
        const float Face = FMath::Pow(FMath::Max(0.f, float(Dir | To)), bStrobe ? 1.f : 24.f),
                    G = F.Kind == EBoothFixture::Laser ? 0.f
                        : bKey                         ? Lens * .03f
                                                       : Lens * ((bBeam     ? 1.f
                                                                  : bStrobe ? .6f
                                                                            : .35f) +
                                         1.4f * Face),
                    Size = ((bBeam     ? 60.f
                             : bStrobe ? (F.Group == 1   ? 22.f
                                          : F.Group == 2 ? 55.f
                                                         : 40.f)
                                       : 14.f) +
                            110 * FMath::Sqrt(G) * (.12f + Face) * (F.Group == 1 && bStrobe ? .5f : 1.f)) *
                           (bStrobe ? GlareSize
                            : bBeam ? .6f
                                    : 1.f),
                    Hot = bStrobe ? GlareLight
                          : bBeam ? 3.4f
                                  : 6.f;
        const float GlassPower = bBeam ? BoothOptics::Orrery.Emit(G * Hot, bBlack, Now.bCalm) : G * Hot;
        const FVector Centre = bBeam && F.bHead ? At + Dir * 26 + To * 2 : At + Dir * 17;
        Flares->UpdateInstanceTransform(
            I, FTransform(To.ToOrientationQuat(), Centre, G > .003f ? FVector(1, Size, Size) : FVector(.001f)),
            true, false, true);
        const float D[4] = {Glass.R * GlassPower, Glass.G * GlassPower, Glass.B * GlassPower, 0};
        Flares->SetCustomData(I, MakeArrayView(D, 4), false);
        if (SpotOf[I] >= 0) // where a beam lands on the heads
        {
            const float Far = Dir.Z < -.05f ? float((At.Z - FloorZ - 168) / -Dir.Z) : 0.f;
            const FVector P = At + Dir * Far;
            const float S = Far > 0 && Far < 2400 && P.X > StageX
                                ? Lv * CrowdLight * float(.75 + .25 * FMath::Sin(P.X * .11) * FMath::Sin(P.Y * .13))
                                : 0.f;
            Flares->UpdateInstanceTransform(Fixtures.Num() + SpotOf[I],
                                            FTransform((Cam - P).GetSafeNormal().ToOrientationQuat(), P,
                                                       S > .003f ? FVector(1, 78, 52) : FVector(.001f)),
                                            true, false, true);
            const float D2[4] = {C.R * S * 1.2f, C.G * S * 1.2f, C.B * S * 1.2f, 0};
            Flares->SetCustomData(Fixtures.Num() + SpotOf[I], MakeArrayView(D2, 4), false);
        }
        if (Heads && Yokes && F.bHead && !bStrobe)
        {
            const FQuat Body = Lean(On);
            Yokes->UpdateInstanceTransform(
                I,
                FTransform(Body * FRotator(0, Body.UnrotateVector(Dir).Rotation().Yaw, 0).Quaternion(),
                           At + Body.RotateVector(FVector(0, 0, 28))),
                true, false, true);
            Heads->UpdateInstanceTransform(I, FTransform(Aim[I], At), true, false, true);
            if (Bases && On >= 0)
                Bases->UpdateInstanceTransform(I, FTransform(Body, At + Body.RotateVector(FVector(0, 0, 48))), true,
                                               false, true);
        }
        if (LightOf[I] >= 0)
        {
            USpotLightComponent* L = Lights[LightOf[I]];
            if (On >= 0)
                L->SetWorldLocation(At);
            L->SetWorldRotation(Aim[I]);
            L->SetLightColor(C);
            L->SetIntensity(Lv * LightPower *
                            (bKey      ? (F.Group ? 95.f : 30.f)
                             : bWash   ? (F.Group == 2 ? 90.f : 220.f)
                             : bStrobe ? 600.f * FMath::Lerp(1.f, HitCrowd, FMath::Clamp(Cue.Blind * 4, 0.f, 1.f))
                                       : 1500.f));
        }
    }
    // ---- rings, their leaves, tubes, signs
    const float Red = FMath::Clamp((Air.R - FMath::Max(Air.G, Air.B)) * 1.5f, 0.f,
                                   1.f); // while the night is red the tubes keep their own red-orange
    for (int32 I = 0; I < Lits.Num(); ++I)
    {
        FLit& T = LitOf[I];
        UMaterialInstanceDynamic* D = Lits[I];
        if (!D)
            continue;
        if (T.Kind == LitLeaf)
        {
            FLinearColor C;
            float Lv;
            FOrreryCues::Mix(Cue.Ring(T.On), Air, Beam, C, Lv);
            D->SetVectorParameterValue(TEXT("Glow"), C * (Lv * LeafLight));
            D->SetScalarParameterValue(TEXT("Stir"),
                                       Cue.Rig.Pieces.IsValidIndex(T.On) ? Cue.Rig.Pieces[T.On].Stir : 0.f);
            continue;
        }
        FOrreryCues::FGlow G = T.Kind == LitRing ? Cue.Ring(T.On)
                                                 : FOrreryCues::FGlow{T.Kind == LitTube   ? Cue.TubeAt(T.On)
                                                                      : T.Kind == LitBar  ? Cue.Bars
                                                                      : T.Kind == LitSign ? (bBlack ? .3f : .9f)
                                                                      : bBlack            ? 0.f
                                                                                          : 1.f,
                                                                      0};
        if (T.Kind == LitRing)
        {
            FLinearColor C;
            FOrreryCues::Mix(G, Air, Beam, C, G.Lv);
            D->SetVectorParameterValue(TEXT("Color"), C);
        }
        else if (T.Kind == LitTube || T.Kind == LitBar)
            D->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(Air, T.Own, Red));
        if (FMath::Abs(G.Lv - T.Level) < .002f && (G.Lv > 0 || T.Level == 0))
            continue;
        T.Level = G.Lv;
        D->SetScalarParameterValue(TEXT("Power"), T.Full * G.Lv * (T.Kind == LitRing ? RingPower : 1.f));
    }
    const float Shelf = bBlack ? ShelfDark : 1.f;
    for (int32 I = 0; I < Shelves.Num(); ++I)
        if (Shelves[I])
            Shelves[I]->SetScalarParameterValue(TEXT("Power"), ShelfPower[I] * Shelf);
    for (int32 I = 0; I < ShelfLamps.Num(); ++I)
        if (ShelfLamps[I])
            ShelfLamps[I]->SetIntensity(ShelfFull[I] * Shelf);
    for (int32 I = 0; I < House.Num(); ++I)
        if (House[I])
            House[I]->SetIntensity(HouseFull[I] * (bBlack ? .03f : 1.f));
    Beams->MarkRenderStateDirty();
    Flares->MarkRenderStateDirty();
    if (Heads && Yokes)
    {
        Yokes->MarkRenderStateDirty();
        Heads->MarkRenderStateDirty();
        if (Bases && FixtureOn.Num())
            Bases->MarkRenderStateDirty();
    }
    if (Board)
        UKismetMaterialLibrary::SetVectorParameterValue(this, Board, TEXT("Calm"),
                                                        FLinearColor(Now.bCalm ? 1.f : 0.f, 0, 0, 0));
    if (Leaves)
    {
        for (const TPair<const TCHAR*, float>& P :
             {TPair<const TCHAR*, float>(TEXT("Green"), FMath::Max(Green, .35f * White)),
              TPair<const TCHAR*, float>(TEXT("Plants"), Cue.Plants)})
            UKismetMaterialLibrary::SetScalarParameterValue(this, Leaves, P.Key, P.Value);
        UKismetMaterialLibrary::SetVectorParameterValue(this, Leaves, TEXT("Air"),
                                                        FLinearColor(Air.R, Air.G, Air.B, Cue.Room));
        UKismetMaterialLibrary::SetVectorParameterValue(this, Leaves, TEXT("Beam"), Beam);
    }
}
