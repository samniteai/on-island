#include "BoothScreens.h"
#include "BoothPhase.h"
#include "Algo/BinarySearch.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "BoothCueAudio.h"
#include "BoothDeck.h"
#include "BoothFxRack.h"
#include "BoothMenu.h"
#include "BoothSettings.h"
#include "BoothShots.h"
#include "IslandCore.h"
#include "Async/Async.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/Font.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TextureResource.h"

static const FLinearColor Blue(0.012f, 0.10f, 0.95f), Amber(0.95f, 0.36f, 0.012f), Cream(1.f, 0.86f, 0.62f),
    White(0.9f, 0.9f, 0.9f), Dim(0.28f, 0.28f, 0.28f), Red(0.95f, 0.02f, 0.02f);

struct FTris
{
    TArray<FCanvasUVTri> T;

    void Box(float X, float Y, float W, float H, FLinearColor C)
    {
        FCanvasUVTri A;
        A.V0_Color = A.V1_Color = A.V2_Color = C;
        A.V0_UV = A.V1_UV = A.V2_UV = FVector2D(0, 0);
        A.V0_Pos = FVector2D(X, Y);
        A.V1_Pos = FVector2D(X + W, Y);
        A.V2_Pos = FVector2D(X + W, Y + H);
        T.Add(A);
        A.V1_Pos = FVector2D(X + W, Y + H);
        A.V2_Pos = FVector2D(X, Y + H);
        T.Add(A);
    }

    void Tri(FVector2D P, FVector2D Q, FVector2D R, FLinearColor C)
    {
        FCanvasUVTri A;
        A.V0_Color = A.V1_Color = A.V2_Color = C;
        A.V0_UV = A.V1_UV = A.V2_UV = FVector2D(0, 0);
        A.V0_Pos = P;
        A.V1_Pos = Q;
        A.V2_Pos = R;
        T.Add(A);
    }

    void Frame(float X, float Y, float W, float H, float L, FLinearColor C)
    {
        Box(X, Y, W, L, C);
        Box(X, Y + H - L, W, L, C);
        Box(X, Y, L, H, C);
        Box(X + W - L, Y, L, H, C);
    }

    void Arc(FVector2D M, float R0, float R1, float A0, float A1, FLinearColor C)
    {
        const int32 N = FMath::Max(2, FMath::CeilToInt(FMath::Abs(A1 - A0) / 5.f));
        for (int32 I = 0; I < N; ++I)
        {
            auto P = [&](int32 K, float R) {
                const float A = FMath::DegreesToRadians(FMath::Lerp(A0, A1, float(K) / N));
                return M + FVector2D(FMath::Sin(A), -FMath::Cos(A)) * R;
            };
            Tri(P(I, R0), P(I, R1), P(I + 1, R1), C);
            Tri(P(I, R0), P(I + 1, R1), P(I + 1, R0), C);
        }
    }

    // one column of a see-through waveform: cream inside amber inside blue, side by side and never on top of each
    // other, so the colours stay clean at 80%
    void Wave(float X, float Mid, float W, float Low, float Middle, float High, float Q)
    {
        auto See = [Q](FLinearColor C) {
            C *= Q;
            C.A = .8f;
            return C;
        };
        float In = High;
        if (High > 0)
            Box(X, Mid - High, W, High * 2, See(Cream));
        for (const TPair<float, FLinearColor>& Next :
             {TPair<float, FLinearColor>(Middle, Amber), TPair<float, FLinearColor>(Low, Blue)})
            if (Next.Key > In)
            {
                Box(X, Mid - Next.Key, W, Next.Key - In, See(Next.Value));
                Box(X, Mid + In, W, Next.Key - In, See(Next.Value));
                In = Next.Key;
            }
    }

    void Flush(FCanvas* C, bool bClear = false)
    {
        if (T.Num())
        {
            FCanvasTriangleItem Item(T, GWhiteTexture);
            Item.BlendMode = bClear ? SE_BLEND_Translucent : SE_BLEND_Opaque;
            C->DrawItem(Item);
            T.Reset();
        }
    }
};

ABoothScreens::ABoothScreens()
{
    PrimaryActorTick.bCanEverTick = true;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ABoothScreens::InstallTurntables()
{
    UWorld* World = GetWorld();
    if (!World || !World->IsGameWorld() || World->IsPreviewWorld() || Master != 2 || Record[0].IsValid())
        return;
    const FString Venue = UGameplayStatics::GetCurrentLevelName(this);
    const bool bGarden = Venue == TEXT("Motley");
    if (!bGarden && Venue != TEXT("Loft"))
        return;
    const int32 Count = bGarden ? 1 : 2;
    UStaticMesh* Body = LoadObject<UStaticMesh>(
        nullptr, TEXT("/Game/Motley/IslandTurntable/StaticMeshes/IslandTurntable.IslandTurntable"));
    UStaticMesh* Disc =
        LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Motley/IslandRecord/StaticMeshes/IslandRecord.IslandRecord"));
    UStaticMesh* Loom = LoadObject<UStaticMesh>(
        nullptr, bGarden ? TEXT("/Game/Motley/GardenPhono/StaticMeshes/GardenPhono.GardenPhono")
                         : TEXT("/Game/Loft/TerracePhono/StaticMeshes/TerracePhono.TerracePhono"));
    auto Ready = [](UStaticMesh* M) {
        return IsValid(M) && M->GetBoundingBox().GetSize().GetMin() > 0.;
    };
    if (!Ready(Body) || !Ready(Disc) || !Ready(Loom))
    {
        UE_LOG(LogBooth, Warning, TEXT("Vinyl %s kept original booth. Body %d record %d loom %d"), *Venue,
               int32(Ready(Body)), int32(Ready(Disc)), int32(Ready(Loom)));
        return;
    }

    // The original CDJs are independent actors for the chassis and jog wheels.
    // Resolve the whole swap first so an old map or missing piece leaves the booth intact.
    TArray<AStaticMeshActor*> Retire;
    TArray<TPair<UStaticMeshComponent*, double>> Adjust;
    bool bPlayer[2] = {};
    int32 OldLoom = 0;
    for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
    {
        UStaticMeshComponent* C = It->GetStaticMeshComponent();
        if (!C || !C->GetStaticMesh())
            continue;
        const FName Asset = C->GetStaticMesh()->GetFName();
        const int32 Side = It->ActorHasTag(TEXT("P1")) ? 0 : (!bGarden && It->ActorHasTag(TEXT("P4")) ? 1 : -1);
        if (Side >= 0)
        {
            bPlayer[Side] |= Asset == TEXT("BostromPlayer") && !It->IsHidden();
            Retire.Add(*It);
        }
        else if (bGarden && Asset == TEXT("BoothCables"))
        {
            Retire.Add(*It);
            ++OldLoom;
        }
        else if (bGarden && Asset == TEXT("Headphones") &&
                 C->GetComponentLocation().Equals(FVector(16, -108, 99.2), .2))
            Adjust.Emplace(C, -10.);
        else if (!bGarden && Asset == TEXT("BoothBottleWater"))
        {
            const double Sign = C->GetComponentLocation().Y < 0. ? -1. : 1.;
            if (C->GetComponentLocation().Equals(FVector(38., 102. * Sign, 98.), .2))
                Adjust.Emplace(C, 3.8 * Sign);
        }
    }
    if (!bPlayer[0] || (!bGarden && !bPlayer[1]))
    {
        UE_LOG(LogBooth, Warning,
               TEXT("Vinyl %s kept original booth. Expected tagged players missing or already replaced"), *Venue);
        return;
    }

    TArray<UStaticMeshComponent*> Built;
    auto Part = [&](UStaticMesh* Mesh, USceneComponent* Parent, const FVector& Position) {
        UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
        C->SetMobility(EComponentMobility::Movable);
        C->SetupAttachment(Parent);
        C->SetRelativeTransform(Parent == GetRootComponent()
                                    ? FTransform(Position).GetRelativeTransform(Parent->GetComponentTransform())
                                    : FTransform(Position));
        C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        C->SetGenerateOverlapEvents(false);
        C->SetCanEverAffectNavigation(false);
        C->SetVisibility(false);
        C->SetStaticMesh(Mesh);
        if (Mesh == Disc)
            C->SetCastShadow(false);
        C->RegisterComponent();
        Built.Add(C);
        return C;
    };
    Part(Loom, GetRootComponent(), FVector::ZeroVector);
    UStaticMeshComponent* NewRecord[2] = {};
    for (int32 D = 0; D < Count; ++D)
    {
        UStaticMeshComponent* Base =
            Part(Body, GetRootComponent(), FVector(bGarden ? 25.65 : 21.65, D ? 79. : -79., 98.));
        NewRecord[D] = Part(Disc, Base, FVector(0., -5.1, 0.));
    }
    if (!IsActorTickEnabled())
        SetActorTickEnabled(true);
    if (!IsActorTickEnabled() || Built.ContainsByPredicate([](UStaticMeshComponent* C) {
            return !C->IsRegistered() || !C->GetStaticMesh();
        }))
    {
        for (int32 I = Built.Num() - 1; I >= 0; --I)
            Built[I]->DestroyComponent();
        UE_LOG(LogBooth, Warning, TEXT("Vinyl %s kept original booth. Component registration or tick unavailable"),
               *Venue);
        return;
    }
    for (AStaticMeshActor* Old : Retire)
        Old->SetActorHiddenInGame(true);
    for (auto& Move : Adjust)
    {
        Move.Key->SetMobility(EComponentMobility::Movable);
        Move.Key->AddWorldOffset(FVector(0., Move.Value, 0.));
    }
    for (UStaticMeshComponent* C : Built)
        C->SetVisibility(true);
    for (int32 D = 0; D < Count; ++D)
    {
        Record[D] = NewRecord[D];
        // Different centre colours make the two moving pressings easy to
        // distinguish in the dark, even with the onscreen deck hints hidden.
        if (D == 1)
        {
            if (UMaterialInterface* PressingInk =
                    LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Mat/MI_PlugBlue.MI_PlugBlue")))
                NewRecord[D]->SetMaterialByName(TEXT("RedPlastic"), PressingInk);
        }
        // Local spill from the indoor booth lamps. Keep the dance floor and
        // the sunset booth untouched, including during a blackout.
        if (bGarden)
            continue;
        UPointLightComponent* Task = NewObject<UPointLightComponent>(this);
        Task->SetupAttachment(GetRootComponent());
        Task->SetMobility(EComponentMobility::Movable);
        Task->SetRelativeLocation(GetRootComponent()->GetComponentTransform().InverseTransformPosition(
            NewRecord[D]->GetComponentLocation() + FVector(10., 5., 45.)));
        Task->SetCastShadows(false);
        Task->SetIntensityUnits(ELightUnits::Candelas);
        Task->SetLightColor(FLinearColor(1.f, .81f, .63f));
        Task->SetIntensity(.44f);
        Task->SetSourceRadius(6.f);
        Task->SetAttenuationRadius(68.f);
        Task->SetVolumetricScatteringIntensity(0.f);
        Task->SetSpecularScale(.34f);
        Task->RegisterComponent();
    }
    UE_LOG(LogBooth, Display,
           TEXT("Vinyl %s installed %d at %s, P2/P3 live, %d retired (%d looms), %d props moved, tick %d"), *Venue,
           Count, bGarden ? TEXT("P1") : TEXT("P1/P4"), Retire.Num(), OldLoom, Adjust.Num(),
           int32(IsActorTickEnabled()));
}

void ABoothScreens::TurnRecords(float Dt, const ABoothDeck* Booth)
{
    for (int32 D = 0; D < 2; ++D)
    {
        UStaticMeshComponent* C = Record[D].Get();
        if (!C || !C->IsRegistered())
            continue;
        double Target = 0., Film = -1.;
        if (Booth && Booth->Audio && Booth->On[D])
        {
            const FBoothVoice& V = Booth->Audio->Deck[D];
            if (Booth->FilmClock >= 0.)
            {
                if (Booth->Audio->Lead == D)
                    Film = Booth->FilmClock;
            }
            else if (V.bRun || V.bHand)
                Target = FMath::Clamp(V.Speed.load(), -4.f, 4.f);
        }
        if (!Motor[D].Step(Dt, Target, Film))
            continue;
        C->SetRelativeRotation(FRotator(0., Motor[D].Angle, 0.));
        if (!Motor[D].bSeenRunning && Motor[D].Speed > .5)
        {
            Motor[D].bSeenRunning = true;
            UE_LOG(LogBooth, Display, TEXT("Vinyl P%d follows deck %d, spindle %s, motor %.2f rpm"), D ? 4 : 1,
                   D + 1, *C->GetComponentLocation().ToString(), Motor[D].Speed * (100. / 3.));
        }
    }
}

void ABoothScreens::BeginPlay()
{
    Super::BeginPlay();
    if (FPackageName::DoesPackageExist(TEXT("/Game/Fx/F_Screen")))
        Font = LoadObject<UFont>(nullptr, TEXT("/Game/Fx/F_Screen.F_Screen"));
    if (!Font)
        Font = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/Roboto.Roboto"));
    InstallTurntables();
    Faces.SetNum(4);
    for (int32 I = 0; I < 4; ++I)
    {
        if (HasRecord(I))
            continue;
        auto Target = [&](int32 W, int32 H) {
            UTextureRenderTarget2D* R = NewObject<UTextureRenderTarget2D>(this);
            R->ClearColor = FLinearColor::Black;
            R->bAutoGenerateMips = true;
            R->InitCustomFormat(W, H, PF_B8G8R8A8, true);
            R->UpdateResourceImmediate(true);
            return R;
        };
        Faces[I].Screen = Target(ScreenSize.X, ScreenSize.Y);
        Faces[I].Jog = Target(256, 256);
    }
    for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
    {
        UStaticMeshComponent* Gear = It->GetStaticMeshComponent();
        const UStaticMesh* Asset = Gear ? Gear->GetStaticMesh() : nullptr;
        static const FName Unit(TEXT("BostromFX")), Mixer(TEXT("BostromMixer")), Player(TEXT("BostromPlayer"));

        auto RecordHardware = [&](BoothConsoleMath::EHardwareUnit Id) {
            FBoothHardwareUnit& H = HardwareUnits[static_cast<int32>(Id)];
            H.Mesh = Gear;
            H.WorldTransform = Gear->GetComponentTransform();
            H.LocalBounds = Asset->GetBoundingBox();
            H.WorldBounds = Gear->Bounds.GetBox();
            H.bValid = true;
        };

        // The stand is recessed by different amounts in each booth. Cache its
        // actual top edge and full 3D hardware transform/bounds during the existing gear scan.
        if (Asset && !It->IsHidden())
        {
            const FName AssetName = Asset->GetFName();
            if (AssetName == Mixer)
            {
                const FBox Box = Gear->Bounds.GetBox();
                if (!MixerEdge.IsSet())
                {
                    MixerEdge = FVector(Box.Min.X, Box.GetCenter().Y, Box.Min.Z + 1.);
                    MixerTop = FVector(Box.Max.X, Box.GetCenter().Y, Box.Max.Z);
                }
                if (!HardwareUnits[static_cast<int32>(BoothConsoleMath::EHardwareUnit::CenterMixer)].bValid)
                    RecordHardware(BoothConsoleMath::EHardwareUnit::CenterMixer);
            }
            else if (AssetName == Player)
            {
                const int32 Side = It->ActorHasTag(TEXT("P2")) ? 0 : (It->ActorHasTag(TEXT("P3")) ? 1 : -1);
                if (Side >= 0)
                {
                    const FBox Box = Gear->Bounds.GetBox();
                    if (!PlayerAnchor[Side].IsSet())
                        PlayerAnchor[Side] = FVector(Box.Max.X - 2., Box.GetCenter().Y, Box.Max.Z);
                    const auto UnitId = Side == 0 ? BoothConsoleMath::EHardwareUnit::LeftCdj
                                                  : BoothConsoleMath::EHardwareUnit::RightCdj;
                    if (!HardwareUnits[static_cast<int32>(UnitId)].bValid)
                        RecordHardware(UnitId);
                }
                else if (It->ActorHasTag(TEXT("P1")) && !HasRecord(0))
                {
                    if (!HardwareUnits[static_cast<int32>(BoothConsoleMath::EHardwareUnit::OuterLeftCdj)].bValid)
                        RecordHardware(BoothConsoleMath::EHardwareUnit::OuterLeftCdj);
                }
                else if (It->ActorHasTag(TEXT("P4")) && !HasRecord(3))
                {
                    if (!HardwareUnits[static_cast<int32>(BoothConsoleMath::EHardwareUnit::OuterRightCdj)].bValid)
                        RecordHardware(BoothConsoleMath::EHardwareUnit::OuterRightCdj);
                }
            }
            else if (AssetName == Unit)
            {
                const FBox Bounds = Gear->Bounds.GetBox();
                if (!RollAnchor.IsSet())
                {
                    RollAnchor = FVector(Bounds.Max.X - 3., Bounds.GetCenter().Y, Bounds.Max.Z);
                    UE_LOG(LogBooth, Display, TEXT("Roll hint at %s"), *RollAnchor.GetValue().ToString());
                }
                if (!HardwareUnits[static_cast<int32>(BoothConsoleMath::EHardwareUnit::RmxFx)].bValid)
                    RecordHardware(BoothConsoleMath::EHardwareUnit::RmxFx);
            }
        }
        int32 N = -1;
        for (int32 I = 0; I < 4; ++I)
            if (It->ActorHasTag(*FString::Printf(TEXT("P%d"), I + 1)))
                N = I;
        if (N < 0 || HasRecord(N))
            continue;
        UStaticMeshComponent* C = It->GetStaticMeshComponent();
        FPlayerFace& F = Faces[N];
        const int32 HardwareIdx = N == 1   ? static_cast<int32>(BoothConsoleMath::EHardwareUnit::LeftCdj)
                                  : N == 2 ? static_cast<int32>(BoothConsoleMath::EHardwareUnit::RightCdj)
                                  : N == 0 ? static_cast<int32>(BoothConsoleMath::EHardwareUnit::OuterLeftCdj)
                                           : static_cast<int32>(BoothConsoleMath::EHardwareUnit::OuterRightCdj);
        for (FName Slot : C->GetMaterialSlotNames())
        {
            const FString S = Slot.ToString();
            const bool bJog = S.Contains(TEXT("JOGSCREEN"));
            if (!bJog && !S.Contains(TEXT("SCREEN")))
                continue;
            if (!bJog && !HardwareUnits[HardwareIdx].ScreenMesh.IsValid())
                HardwareUnits[HardwareIdx].ScreenMesh = C;
            if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Fx/M_Screen.M_Screen")))
            {
                UMaterialInstanceDynamic* D = UMaterialInstanceDynamic::Create(M, this);
                D->SetTextureParameterValue(
                    TEXT("Picture"),
                    bJog
                        ? F.Jog.Get()
                        : F.Screen.Get()); // Keep the backing plate and unlit beat lamps below the bloom threshold.
                D->SetScalarParameterValue(TEXT("Power"), bJog ? 1.25f : .85f);
                C->SetMaterialByName(Slot, D);
                F.Mats.Add(D);
            }
        }
        if (It->ActorHasTag(TEXT("JogWheel")))
        {
            F.Wheel = C;
            F.WheelRest = C->GetComponentTransform();
            F.WheelMid = C->GetStaticMesh()->GetBoundingBox().GetCenter();
            HardwareUnits[HardwareIdx].JogWheelMesh = C;
        }
    }
    ReloadConsoleLayout();
    UE_LOG(LogBooth, Display, TEXT("Deck hints left %d right %d mixer %d rmx %d"), int32(PlayerAnchor[0].IsSet()),
           int32(PlayerAnchor[1].IsSet()), int32(MixerEdge.IsSet()),
           int32(HardwareUnits[static_cast<int32>(BoothConsoleMath::EHardwareUnit::RmxFx)].bValid));
    // An unused deck still has a powered standby LCD. Render once,
    // without polling or allocating new targets in the tick path.
    for (int32 I = 0; I < Faces.Num(); ++I)
    {
        if (HasRecord(I) || Faces[I].Mats.IsEmpty())
            continue;
        Draw(Faces[I], I + 1, false);
        DrawJog(Faces[I], I - (Master - 1), false);
    }
    if (!Waiting.Num())
    {
        FFileHelper::LoadFileToStringArray(Waiting, *(ABoothDeck::DataDir() / TEXT("start.txt")));
        if (Waiting.Num())
            Waiting.RemoveAt(0);
    } // the lines after the first: what the outer players show
    int32 W = 0;
    for (int32 I = 0; I < 4; ++I)
    {
        if (I + 1 == Master || !Waiting.IsValidIndex(W))
            continue;
        const FString Id = Waiting[W++];
        if (HasRecord(I))
            continue;
        const FString Path = ABoothDeck::DataDir() / Id + TEXT(".json");
        Faces[I].Id = Id;
        Async(EAsyncExecution::ThreadPool, [Weak = TWeakObjectPtr<ABoothScreens>(this), Path, I] {
            FString Error;
            TSharedPtr<FBoothSong> S = FBoothSong::Load(Path, Error, false);
            AsyncTask(ENamedThreads::GameThread, [Weak, S, I] {
                if (Weak.IsValid() && S)
                {
                    FPlayerFace& F = Weak->Faces[I];
                    if (F.Song)
                        return;
                    F.Song = S;
                    F.At = S->Beats.Num() ? S->Beats[0] : 0;
                    Weak->Draw(F, I + 1, false);
                    Weak->DrawJog(F, I - (Weak->Master - 1), false);
                }
            });
        });
    }
}

void ABoothScreens::Text(FCanvas* C, float X, float Y, const FString& S, float Px, FLinearColor Col, int32 Align)
{
    if (!Font)
        return;
    const float K = Px / FMath::Max(1.f, Font->GetMaxCharHeight());
    int32 W = 0, H = 0;
    Font->GetStringHeightAndWidth(S, H, W);
    FCanvasTextItem T(FVector2D(X - (Align == 1   ? W * K / 2
                                     : Align == 2 ? W * K
                                                  : 0),
                                Y),
                      FText::FromString(S), Font, Col);
    T.Scale = FVector2D(K, K);
    T.BlendMode = SE_BLEND_Translucent;
    C->DrawItem(T);
}

void FBoothOverview::Prepare(const TSharedPtr<FBoothSong>& Song, float Pitch, int32 Count, bool bHud)
{
    if (Step == Pitch && Samples.Num() == Count && Source.Pin() == Song)
        return;
    Step = Pitch;
    Source = Song;
    Samples.SetNumUninitialized(Count);
    const int32 Cols = Song->Wave.Num() / 3;
    float Loud = bHud ? .2f : 1.f;
    if (bHud)
    {
        for (int32 I = 0; I < 90; ++I)
        {
            float Sum = 0;
            for (int32 K = 0; K < 8; ++K)
            {
                float A, B, C;
                Song->Column(FMath::Min(Cols - 1, int32((I + K / 8.f) / 90 * Cols)), A, B, C);
                Sum += FMath::Max(A, B * .8f);
            }
            Loud = FMath::Max(Loud, Sum / 8);
        }
    }
    for (int32 I = 0; I < Count; ++I)
    {
        const int32 First = int32(double(I) * Pitch * Cols);
        const int32 Last = FMath::Min(Cols, FMath::Max(bHud ? 0 : First + 1, int32(double(I + 1) * Pitch * Cols)));
        const int32 Hop = FMath::Max(1, (Last - First) / (bHud ? 10 : 8));
        FVector3f Sum = FVector3f::ZeroVector;
        int32 N = 0;
        for (int32 K = First; K < Last; K += Hop)
        {
            float A, B, C;
            Song->Column(K, A, B, C);
            Sum += FVector3f(A, B, C);
            ++N;
        }
        if (N)
            Sum *= 1.f / (N * Loud);
        Samples[I] = bHud ? Sum.ComponentMin(FVector3f(1.f)) : Sum;
    }
}

void ABoothScreens::Draw(FPlayerFace& F, int32 Number, bool bPlaying)
{
    FTextureRenderTargetResource* R = F.Screen ? F.Screen->GameThread_GetRenderTargetResource() : nullptr;
    if (!R)
        return;
    const float W = ScreenSize.X, H = ScreenSize.Y, U = H / 720.f;
    FCanvas C(R, nullptr, GetWorld(), GetWorld()->GetFeatureLevel());
    C.Clear(FLinearColor(0.002f, 0.002f, 0.003f));
    FTris T;
    const FBoothSong* S = F.Song.Get();
    const double Now = F.At;
    const int32 RawDeckIdx = Number - Master;
    const bool bLiveDeck = (RawDeckIdx == 0 || RawDeckIdx == 1);
    const int32 DeckIdx = FMath::Clamp(RawDeckIdx, 0, 1);
    const ABoothDeck* LiveDeck = ABoothDeck::Get(this);
    const BoothConsoleMath::ECdjScreenTab ActiveTab =
        bLiveDeck ? DeckScreenTab[DeckIdx] : BoothConsoleMath::ECdjScreenTab::Perform;

    T.T.Reserve(S ? int32(W * 6) + 384 : 192);
    FString Section, ToGo;
    FLinearColor MeterTint = White;
    // Top bar + Single-Source-of-Truth tab bar from BoothConsoleMath::GetCdjScreenRects()
    T.Box(0, 0, W, 74 * U, FLinearColor(0.020f, 0.021f, 0.024f));
    T.Box(0, 0, 78 * U, 74 * U, FLinearColor(0.02f, 0.09f, 0.28f));
    T.Box(92 * U, 7 * U, 60 * U, 60 * U, FLinearColor(0.16f, 0.02f, 0.03f));
    T.Tri(FVector2D(92 * U, 67 * U), FVector2D(152 * U, 7 * U), FVector2D(152 * U, 67 * U),
          FLinearColor(0.5f, 0.09f, 0.02f));
    for (const BoothConsoleMath::FCdjScreenRect& Rect : BoothConsoleMath::GetCdjScreenRects())
    {
        if (!Rect.bAlwaysVisible)
            continue;
        const bool bSel = (Rect.Tab == ActiveTab);
        const float RX = float(Rect.X0 * W), RY = float(Rect.Y0 * H);
        const float RW = float((Rect.X1 - Rect.X0) * W), RH = float((Rect.Y1 - Rect.Y0) * H);
        T.Box(RX, RY, RW, RH, bSel ? FLinearColor(0.05f, 0.26f, 0.62f) : FLinearColor(0.045f, 0.046f, 0.055f));
        T.Frame(RX, RY, RW, RH, 2 * U, bSel ? FLinearColor(0.24f, 0.72f, 1.f) : FLinearColor(0.14f, 0.16f, 0.22f));
    }

    if (ActiveTab == BoothConsoleMath::ECdjScreenTab::Prefs)
    {
        const auto& Cfg = FBoothSettings::Get().Data;
        const FBoothVoice* V = (LiveDeck && LiveDeck->Audio) ? &LiveDeck->Audio->Deck[DeckIdx] : nullptr;
        auto IsLitPref = [&](BoothConsoleMath::ECdjScreenButton Id) -> bool {
            switch (Id)
            {
            case BoothConsoleMath::ECdjScreenButton::PrefCueRouting: return Cfg.AudioOutputMode > 0;
            case BoothConsoleMath::ECdjScreenButton::PrefSplitCue:
                return LiveDeck && LiveDeck->Audio && LiveDeck->Audio->bSplitCue.load();
            case BoothConsoleMath::ECdjScreenButton::PrefKeyLock: return V && V->bKeyLock.load();
            case BoothConsoleMath::ECdjScreenButton::PrefQuantize: return LiveDeck && LiveDeck->bQuantize[DeckIdx];
            case BoothConsoleMath::ECdjScreenButton::PrefFilterMode: return V && V->ColorFxMode.load() > 0;
            case BoothConsoleMath::ECdjScreenButton::PrefCrossCurve: return LiveDeck && LiveDeck->CrossfaderCurve > 0;
            default: return false;
            }
        };
        for (const BoothConsoleMath::FCdjScreenRect& Rect : BoothConsoleMath::GetCdjScreenRects())
        {
            if (Rect.bAlwaysVisible || Rect.Tab != BoothConsoleMath::ECdjScreenTab::Prefs)
                continue;
            const bool bLit = IsLitPref(Rect.Id);
            const float RX = float(Rect.X0 * W), RY = float(Rect.Y0 * H);
            const float RW = float((Rect.X1 - Rect.X0) * W), RH = float((Rect.Y1 - Rect.Y0) * H);
            T.Box(RX, RY, RW, RH, bLit ? FLinearColor(0.04f, 0.22f, 0.42f) : FLinearColor(0.032f, 0.036f, 0.048f));
            T.Frame(RX, RY, RW, RH, 2 * U, bLit ? FLinearColor(0.20f, 0.85f, 0.55f) : FLinearColor(0.16f, 0.20f, 0.30f));
        }
        T.Flush(&C);
        Text(&C, 39 * U, 20 * U, TEXT("USB1"), 24 * U, White, 1);
        Text(&C, 168 * U, 20 * U, FString::Printf(TEXT("DECK %d  UTILITY / PREFS"), DeckIdx + 1), 30 * U, White);
        for (const BoothConsoleMath::FCdjScreenRect& Rect : BoothConsoleMath::GetCdjScreenRects())
        {
            if (!Rect.VisibleOn(ActiveTab))
                continue;
            const float CX = float(0.5 * (Rect.X0 + Rect.X1) * W);
            const float CY = float(0.5 * (Rect.Y0 + Rect.Y1) * H);
            if (Rect.bAlwaysVisible)
            {
                Text(&C, CX, CY - 12 * U, UTF8_TO_TCHAR(Rect.Label), 22 * U, White, 1);
                continue;
            }
            FString Sub;
            if (LiveDeck && LiveDeck->Audio)
            {
                const FBoothVoice& Voice = LiveDeck->Audio->Deck[DeckIdx];
                switch (Rect.Id)
                {
                case BoothConsoleMath::ECdjScreenButton::PrefCueRouting:
                    Sub = Cfg.AudioOutputMode == 2 ? TEXT("4-CH SPLIT")
                          : Cfg.AudioOutputMode == 1 ? TEXT("DUAL OUT")
                                                     : TEXT("GAME DEFAULT");
                    break;
                case BoothConsoleMath::ECdjScreenButton::PrefSplitCue:
                    Sub = LiveDeck->Audio->bSplitCue.load() ? TEXT("ON (L=CUE / R=MST)") : TEXT("OFF");
                    break;
                case BoothConsoleMath::ECdjScreenButton::PrefCueMixDown:
                case BoothConsoleMath::ECdjScreenButton::PrefCueMixUp:
                    Sub = FString::Printf(TEXT("%d%% MST"), FMath::RoundToInt(LiveDeck->Audio->CueMix.load() * 100.f));
                    break;
                case BoothConsoleMath::ECdjScreenButton::PrefKeyLock:
                    Sub = Voice.bKeyLock.load() ? TEXT("ON (MASTER TEMPO)") : TEXT("OFF");
                    break;
                case BoothConsoleMath::ECdjScreenButton::PrefFilterMode:
                    Sub = UTF8_TO_TCHAR(BoothFxRack::ColorFxName(Voice.ColorFxMode.load()));
                    break;
                case BoothConsoleMath::ECdjScreenButton::PrefQuantize:
                    Sub = LiveDeck->bQuantize[DeckIdx] ? TEXT("ON") : TEXT("OFF");
                    break;
                case BoothConsoleMath::ECdjScreenButton::PrefFilterRes:
                    Sub = FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Voice.ColorRes.load() * 100.f));
                    break;
                case BoothConsoleMath::ECdjScreenButton::PrefTempoRange:
                    Sub = UTF8_TO_TCHAR(FBoothSettingsData::TempoRangeLabel(LiveDeck->TempoRangeIndex));
                    break;
                case BoothConsoleMath::ECdjScreenButton::PrefCrossCurve:
                    Sub = UTF8_TO_TCHAR(BoothDsp::CrossfaderCurveLabel(LiveDeck->CrossfaderCurve));
                    break;
                case BoothConsoleMath::ECdjScreenButton::PrefOpenBrowse:
                    Sub = TEXT("OPEN CRATE");
                    break;
                default:
                    break;
                }
            }
            Text(&C, CX, CY - 24 * U, UTF8_TO_TCHAR(Rect.Label), 20 * U, Amber, 1);
            if (!Sub.IsEmpty())
                Text(&C, CX, CY + 4 * U, Sub, 24 * U, White, 1);
        }
        C.Flush_GameThread(true);
        F.Screen->UpdateResourceImmediate(false);
        return;
    }

    if (ActiveTab == BoothConsoleMath::ECdjScreenTab::Browse)
    {
        for (const BoothConsoleMath::FCdjScreenRect& Rect : BoothConsoleMath::GetCdjScreenRects())
        {
            if (Rect.bAlwaysVisible || Rect.Tab != BoothConsoleMath::ECdjScreenTab::Browse)
                continue;
            const float RX = float(Rect.X0 * W), RY = float(Rect.Y0 * H);
            const float RW = float((Rect.X1 - Rect.X0) * W), RH = float((Rect.Y1 - Rect.Y0) * H);
            T.Box(RX, RY, RW, RH, FLinearColor(0.05f, 0.24f, 0.56f));
            T.Frame(RX, RY, RW, RH, 3 * U, FLinearColor(0.30f, 0.78f, 1.f));
        }
        T.Flush(&C);
        Text(&C, 39 * U, 20 * U, TEXT("USB1"), 24 * U, White, 1);
        Text(&C, 168 * U, 20 * U, FString::Printf(TEXT("DECK %d  TRACK BROWSER"), DeckIdx + 1), 30 * U, White);
        for (const BoothConsoleMath::FCdjScreenRect& Rect : BoothConsoleMath::GetCdjScreenRects())
        {
            if (!Rect.VisibleOn(ActiveTab))
                continue;
            const float CX = float(0.5 * (Rect.X0 + Rect.X1) * W);
            const float CY = float(0.5 * (Rect.Y0 + Rect.Y1) * H);
            Text(&C, CX, CY - (Rect.bAlwaysVisible ? 12 * U : 16 * U), UTF8_TO_TCHAR(Rect.Label),
                 Rect.bAlwaysVisible ? 22 * U : 34 * U, White, 1);
        }
        C.Flush_GameThread(true);
        F.Screen->UpdateResourceImmediate(false);
        return;
    }

    const float Mid = 250 * U, Tall = 104 * U, Play = W / 2;
    if (S)
    {
        // Four beat lamps belong to this physical player. A compact readout
        // sits in the unused gutters above the waveform, never on the HUD.
        static const TCHAR* const Parts[] = {TEXT("INTRO"), TEXT("GROOVE"), TEXT("BUILD"),
                                             TEXT("BREAK"), TEXT("DROP"),   TEXT("OUTRO")};
        const FSongPhrase* Next = nullptr;
        for (const FSongPhrase& P : S->Phrases)
        {
            if (P.Start > Now)
            {
                Next = &P;
                break;
            }
            if (P.End > Now && int32(P.Part) < UE_ARRAY_COUNT(Parts))
                Section = Parts[int32(P.Part)];
        }
        const BoothPhase::FDisplay Phase =
            BoothPhase::Read(S->Beats.GetData(), S->BeatNumber.GetData(),
                             FMath::Min(S->Beats.Num(), S->BeatNumber.Num()), Now, Next ? Next->Start : -1.);
        if (Phase.Beat)
        {
            MeterTint = bPlaying ? (Phase.Beat == 1 ? Amber : White) : Dim;
            for (int32 K = 0; K < 4; ++K)
            {
                const bool bLit = K + 1 == Phase.Beat;
                const float X = Play + (K * 80 - 158) * U;
                T.Box(X, 88 * U, 76 * U, 15 * U, bLit ? MeterTint : FLinearColor(.010f, .018f, .038f));
                if (bLit)
                    T.Box(X, 106 * U, 76 * U * Phase.Progress, 4 * U, MeterTint);
            }
            if (Next && Phase.Remaining && int32(Next->Part) < UE_ARRAY_COUNT(Parts))
                ToGo = FString::Printf(TEXT("%s   -%d"), Parts[int32(Next->Part)], Phase.Remaining);
        }
        // the big waveform, playhead in the middle. Drawn in real time, so a song that is sped up looks squeezed
        // and two synced songs line up beat for beat
        const float PerSec = W / (Seconds * FMath::Max(.3f, F.Tempo));
        const int32 Bars = W / 2;
        const int32 Cols = S->Wave.Num() / 3;
        const int32 Many = FMath::Max(1, FMath::CeilToInt(2 / PerSec * S->WavePerSecond));
        for (int32 I = 0; I < Bars; ++I)
        {
            const double Sec = Now + (I * 2 - Play) / PerSec;
            const int32 K = FMath::FloorToInt(Sec * S->WavePerSecond / Many) * Many;
            if (K < 0 || K >= Cols)
                continue; // in steps that stay put, or a wide view shimmers while it scrolls
            float L = 0, M = 0, Hi = 0;
            for (int32 N = K; N < FMath::Min(Cols, K + Many); ++N)
            {
                float A, B, D;
                S->Column(N, A, B, D);
                L = FMath::Max(L, A);
                M = FMath::Max(M, B);
                Hi = FMath::Max(Hi, D);
            }
            const float X = I * 2;
            T.Box(X, Mid - L * Tall, 2, L * Tall * 2, Blue);
            const float A = M * Tall * 0.86f;
            T.Box(X, Mid - A, 2, A * 2, Amber);
            const float B = Hi * Tall * 0.62f;
            T.Box(X, Mid - B, 2, B * 2, Cream);
        }
        for (int32 I = Algo::LowerBound(S->Beats, Now - Play / PerSec);
             I < S->Beats.Num() && S->Beats[I] <= Now + Play / PerSec; ++I)
        {
            const float X = Play + (S->Beats[I] - Now) * PerSec;
            if (X < 0 || X > W)
                continue;
            const bool bOne = S->BeatNumber[I] == 1;
            if (!bOne && Seconds > 14)
                continue;
            const FLinearColor Col = bOne ? Red : FLinearColor(0.5f, 0.5f, 0.5f);
            for (float Y : {Mid - Tall - 22 * U, Mid + Tall + 10 * U})
                T.Box(X - (bOne ? 1.5f : 0.75f) * U, Y, (bOne ? 3 : 1.5f) * U, (bOne ? 14 : 10) * U, Col);
        }
        if (F.Cue >= 0)
        {
            const float X = Play + (F.Cue - Now) * PerSec;
            if (X > 0 && X < W)
                T.Tri(FVector2D(X - 11 * U, Mid + Tall + 36 * U), FVector2D(X + 11 * U, Mid + Tall + 36 * U),
                      FVector2D(X, Mid + Tall + 14 * U), Amber);
        }
        // Live DJ telemetry: active loop region, hot cue markers (A-H), and slip ghost playhead
        if (LiveDeck && LiveDeck->Audio)
        {
            const FBoothVoice& Voice = LiveDeck->Audio->Deck[DeckIdx];
            if (Voice.bLoopActive.load() && S->SampleRate > 0)
            {
                const double InSec = Voice.LoopInFrame.load() / double(S->SampleRate);
                const double OutSec = Voice.LoopOutFrame.load() / double(S->SampleRate);
                const float LX0 = FMath::Clamp(Play + float(InSec - Now) * PerSec, 0.f, W);
                const float LX1 = FMath::Clamp(Play + float(OutSec - Now) * PerSec, 0.f, W);
                if (LX1 > LX0 + 1.f)
                {
                    const FLinearColor LoopCol =
                        Voice.bLoopRoll.load() ? FLinearColor(0.85f, 0.25f, 0.95f, 0.26f)
                                               : FLinearColor(0.12f, 0.85f, 0.35f, 0.24f);
                    T.Box(LX0, Mid - Tall - 10 * U, LX1 - LX0, Tall * 2 + 20 * U, LoopCol);
                }
            }
            for (int32 Slot = 0; Slot < ABoothDeck::NumHotCues; ++Slot)
            {
                const auto& HC = LiveDeck->HotCues[DeckIdx][Slot];
                if (HC.TimeSec < 0.0)
                    continue;
                const float HX = Play + float(HC.TimeSec - Now) * PerSec;
                if (HX > 0.f && HX < W)
                {
                    T.Box(HX - 1.5f * U, Mid - Tall - 24 * U, 3 * U, Tall * 2 + 48 * U, HC.Color * 0.75f);
                    T.Tri(FVector2D(HX - 8 * U, Mid - Tall - 28 * U), FVector2D(HX + 8 * U, Mid - Tall - 28 * U),
                          FVector2D(HX, Mid - Tall - 14 * U), HC.Color);
                }
            }
            const double SlipAt = Voice.SlipHeard.load();
            if (SlipAt >= 0.0)
            {
                const float SX = Play + float(SlipAt - Now) * PerSec;
                if (SX > 0.f && SX < W)
                    T.Box(SX - 1.5f * U, Mid - Tall - 26 * U, 3 * U, Tall * 2 + 52 * U,
                          FLinearColor(1.f, 0.28f, 0.42f));
            }
        }
        // overview of the whole song with its sections
        const float OX = 118 * U, OW = W - 270 * U, OY = 668 * U, OH = 62 * U;
        const float Done = Now / FMath::Max(1.0, S->Seconds);
        F.Overview.Prepare(F.Song, 2.f / OW, FMath::FloorToInt(OW / 2), false);
        for (int32 I = 0; I < F.Overview.Samples.Num(); ++I)
        {
            const FVector3f& Bar = F.Overview.Samples[I];
            const float L = Bar.X, M = Bar.Y, Hi = Bar.Z;
            const float Shade = float(I) * 2 / OW < Done ? 0.28f : 1.f;
            const float X = OX + I * 2;
            T.Box(X, OY - L * OH, 2, L * OH, Blue * Shade);
            T.Box(X, OY - M * OH * 0.8f, 2, M * OH * 0.8f, Amber * Shade);
            T.Box(X, OY - Hi * OH * 0.5f, 2, Hi * OH * 0.5f, Cream * Shade);
        }
        if (LiveDeck && LiveDeck->Audio && S->Seconds > 0.0)
        {
            const FBoothVoice& Voice = LiveDeck->Audio->Deck[DeckIdx];
            if (Voice.bLoopActive.load() && S->SampleRate > 0)
            {
                const float InFrac = float((Voice.LoopInFrame.load() / double(S->SampleRate)) / S->Seconds);
                const float OutFrac = float((Voice.LoopOutFrame.load() / double(S->SampleRate)) / S->Seconds);
                if (OutFrac > InFrac)
                    T.Box(OX + InFrac * OW, OY - OH, FMath::Max(2.f, (OutFrac - InFrac) * OW), OH,
                          FLinearColor(0.12f, 0.85f, 0.35f, 0.32f));
            }
            for (int32 Slot = 0; Slot < ABoothDeck::NumHotCues; ++Slot)
            {
                const auto& HC = LiveDeck->HotCues[DeckIdx][Slot];
                if (HC.TimeSec >= 0.0)
                    T.Box(OX + float(HC.TimeSec / S->Seconds) * OW - 1.5f * U, OY - OH - 4 * U, 3 * U, 10 * U,
                          HC.Color);
            }
        }
        static const FLinearColor PartCol[6] = {FLinearColor(.45f, .06f, .06f), FLinearColor(.05f, .16f, .7f),
                                                FLinearColor(.5f, .28f, .02f),  FLinearColor(.05f, .4f, .32f),
                                                FLinearColor(.06f, .55f, .06f), FLinearColor(.28f, .3f, .36f)};
        for (const FSongPhrase& P : S->Phrases)
            T.Box(OX + P.Start / S->Seconds * OW, OY + 4 * U,
                  FMath::Max(1.0, (P.End - P.Start) / S->Seconds * OW - 2), 6 * U, PartCol[int32(P.Part)]);
        T.Box(OX + Done * OW - 1.5f * U, OY - OH - 6 * U, 3 * U, OH + 18 * U, White);
    }
    if (S)
    {
        T.Box(Play - 1.5f * U, Mid - Tall - 30 * U, 3 * U, Tall * 2 + 60 * U, Red);
        T.Tri(FVector2D(Play - 9 * U, Mid - Tall - 34 * U), FVector2D(Play + 9 * U, Mid - Tall - 34 * U),
              FVector2D(Play, Mid - Tall - 20 * U), Red);
        T.Tri(FVector2D(Play - 9 * U, Mid + Tall + 38 * U), FVector2D(Play + 9 * U, Mid + Tall + 38 * U),
              FVector2D(Play, Mid + Tall + 24 * U), White);
    }
    T.Frame(18 * U, 496 * U, 82 * U, 82 * U, 2 * U, White);
    T.Frame(W - 208 * U, 496 * U, 190 * U, 82 * U, 2 * U, bPlaying ? Amber : White);
    T.Box(262 * U, 520 * U, 98 * U, 30 * U, FLinearColor(0.02f, 0.18f, 0.8f));
    T.Box(W - 356 * U, 494 * U, 76 * U, 24 * U, White);
    // PERFORM tab interactive touch strip from shared BoothConsoleMath::GetCdjScreenRects()
    for (const BoothConsoleMath::FCdjScreenRect& Rect : BoothConsoleMath::GetCdjScreenRects())
    {
        if (Rect.bAlwaysVisible || Rect.Tab != BoothConsoleMath::ECdjScreenTab::Perform)
            continue;
        bool bLit = false;
        if (LiveDeck && LiveDeck->Audio)
        {
            const FBoothVoice& V = LiveDeck->Audio->Deck[DeckIdx];
            switch (Rect.Id)
            {
            case BoothConsoleMath::ECdjScreenButton::PerfKeyLock: bLit = V.bKeyLock.load(); break;
            case BoothConsoleMath::ECdjScreenButton::PerfSlip: bLit = V.bSlipMode.load(); break;
            case BoothConsoleMath::ECdjScreenButton::PerfQuantize: bLit = LiveDeck->bQuantize[DeckIdx]; break;
            case BoothConsoleMath::ECdjScreenButton::PerfPfl: bLit = V.bCuePfl.load(); break;
            case BoothConsoleMath::ECdjScreenButton::PerfColorFx: bLit = V.ColorFxMode.load() > 0; break;
            case BoothConsoleMath::ECdjScreenButton::PerfBeatFx:
                bLit = LiveDeck->Audio->bBeatFxOn.load() || LiveDeck->Audio->RmxSceneDepth.load() > 0.01f ||
                       LiveDeck->Audio->bRmxReleaseHeld.load() || LiveDeck->Audio->bRmxXPadOn.load();
                break;
            default: break;
            }
        }
        const float RX = float(Rect.X0 * W), RY = float(Rect.Y0 * H);
        const float RW = float((Rect.X1 - Rect.X0) * W), RH = float((Rect.Y1 - Rect.Y0) * H);
        T.Box(RX, RY, RW, RH, bLit ? FLinearColor(0.05f, 0.28f, 0.50f) : FLinearColor(0.028f, 0.032f, 0.042f));
        T.Frame(RX, RY, RW, RH, 2 * U, bLit ? FLinearColor(0.28f, 0.90f, 0.62f) : FLinearColor(0.14f, 0.17f, 0.24f));
    }
    T.Flush(&C);
    Text(&C, 39 * U, 20 * U, TEXT("USB1"), 24 * U, White, 1);
    for (const BoothConsoleMath::FCdjScreenRect& Rect : BoothConsoleMath::GetCdjScreenRects())
    {
        if (!Rect.VisibleOn(ActiveTab))
            continue;
        const float CX = float(0.5 * (Rect.X0 + Rect.X1) * W);
        const float CY = float(0.5 * (Rect.Y0 + Rect.Y1) * H);
        if (Rect.bAlwaysVisible)
        {
            Text(&C, CX, CY - 12 * U, UTF8_TO_TCHAR(Rect.Label), 22 * U, White, 1);
        }
        else
        {
            FString Label = UTF8_TO_TCHAR(Rect.Label);
            if (LiveDeck && LiveDeck->Audio)
            {
                const FBoothVoice& V = LiveDeck->Audio->Deck[DeckIdx];
                if (Rect.Id == BoothConsoleMath::ECdjScreenButton::PerfColorFx && V.ColorFxMode.load() > 0)
                    Label = UTF8_TO_TCHAR(BoothFxRack::ColorFxName(V.ColorFxMode.load()));
                else if (Rect.Id == BoothConsoleMath::ECdjScreenButton::PerfBeatFx)
                {
                    if (LiveDeck->Audio->RmxSceneDepth.load() > 0.01f)
                        Label = FString::Printf(TEXT("RMX:%s"),
                                                UTF8_TO_TCHAR(BoothFxRack::RmxSceneModeName(LiveDeck->Audio->RmxSceneMode.load())));
                    else if (LiveDeck->Audio->bBeatFxOn.load())
                        Label = FString::Printf(TEXT("FX:%s"),
                                                UTF8_TO_TCHAR(BoothFxRack::BeatFxName(LiveDeck->Audio->BeatFxType.load())));
                }
            }
            Text(&C, CX, CY - 10 * U, Label, 18 * U, White, 1);
        }
    }
    Text(&C, 59 * U, 500 * U, TEXT("PLAYER"), 17 * U, White, 1);
    Text(&C, 59 * U, 518 * U, FString::FromInt(Number), 56 * U, White, 1);
    Text(&C, 170 * U, 498 * U, TEXT("TRACK"), 17 * U, White, 1);
    Text(&C, 311 * U, 524 * U, TEXT("GATE CUE"), 18 * U, White, 1);
    Text(&C, W - 113 * U, 500 * U, TEXT("BPM"), 17 * U, White, 1);
    const FString RangeStr =
        LiveDeck ? FString(UTF8_TO_TCHAR(FBoothSettingsData::TempoRangeLabel(LiveDeck->TempoRangeIndex)))
                 : FString(TEXT("±6"));
    Text(&C, W - 318 * U, 496 * U, RangeStr, 20 * U, FLinearColor::Black, 1);
    Text(&C, W - 430 * U, 498 * U, TEXT("TEMPO"), 17 * U, White, 1);
    Text(&C, W - 430 * U, 526 * U, FString::Printf(TEXT("%+.2f%%"), (F.Tempo - 1) * 100), 40 * U, White, 1);
    Text(&C, 520 * U, 498 * U, TEXT("TIME"), 17 * U, White);
    if (LiveDeck && LiveDeck->Audio)
    {
        const FBoothVoice& Voice = LiveDeck->Audio->Deck[DeckIdx];
        FString Badges;
        if (Voice.bKeyLock.load())
            Badges += TEXT("MT  ");
        if (LiveDeck->bQuantize[DeckIdx])
            Badges += TEXT("Q  ");
        if (Voice.bSlipMode.load())
            Badges += TEXT("SLIP  ");
        if (Voice.bCuePfl.load())
            Badges += TEXT("PFL  ");
        if (LiveDeck->Audio->RmxSceneDepth.load() > 0.01f)
            Badges += FString::Printf(TEXT("RMX:%s "),
                                      UTF8_TO_TCHAR(BoothFxRack::RmxSceneModeName(LiveDeck->Audio->RmxSceneMode.load())));
        if (!Badges.IsEmpty())
            Text(&C, 262 * U, 496 * U, Badges.TrimEnd(), 18 * U, Amber);
    }
    if (S)
    {
        if (!Section.IsEmpty())
            Text(&C, 20 * U, 82 * U, Section, 25 * U, Cream);
        if (!ToGo.IsEmpty())
            Text(&C, W - 20 * U, 82 * U, ToGo, 25 * U, White, 2);
        const int32* LibrarySlot = FBoothCrate::Get().ById.Find(S->Id);
        const FString Track =
            F.bBuiltIn ? TEXT("01")
                       : (LibrarySlot ? FString::Printf(TEXT("%02d"), *LibrarySlot + 1) : FString(TEXT("--")));
        FString Title = S->bIncluded          ? FString()
                        : S->Artist.IsEmpty() ? S->Title
                                              : S->Title + TEXT(" - ") + S->Artist;
        if (Font)
        {
            const float K = 36 * U / FMath::Max(1.f, Font->GetMaxCharHeight());
            const float Available = W - 696 * U;
            auto Fits = [&](const FString& Value) {
                int32 Tw = 0, Th = 0;
                Font->GetStringHeightAndWidth(Value, Th, Tw);
                return Tw * K <= Available;
            };
            if (!Fits(Title))
            {
                int32 Lo = 0, Hi = FMath::Min(96, Title.Len());
                while (Lo < Hi)
                {
                    const int32 N = (Lo + Hi + 1) / 2;
                    if (Fits(Title.Left(N) + TEXT("…")))
                        Lo = N;
                    else
                        Hi = N - 1;
                }
                Title = Title.Left(Lo) + TEXT("…");
            }
        }
        Text(&C, 166 * U, 3 * U, Title, 36 * U, White);
        Text(&C, 168 * U, 40 * U,
             FString::Printf(TEXT("%02d:%02d    %.1f    %s"), int32(S->Seconds) / 60, int32(S->Seconds) % 60,
                             S->Bpm, *S->Key),
             28 * U, White);
        const double Shown = FMath::Max(0.0, Now);
        const double Remain = FMath::Max(0.0, S->Seconds - Shown);
        Text(&C, 520 * U, 514 * U, FString::Printf(TEXT("%02d:%02d"), int32(Shown) / 60, int32(Shown) % 60), 70 * U,
             White);
        Text(&C, 690 * U, 540 * U, FString::Printf(TEXT(".%03d"), int32(FMath::Frac(Shown) * 1000)), 36 * U, White);
        Text(&C, 780 * U, 500 * U, FString::Printf(TEXT("-%02d:%02d"), int32(Remain) / 60, int32(Remain) % 60), 22 * U,
             Dim * 2.2f);
        Text(&C, W - 113 * U, 516 * U, FString::Printf(TEXT("%.1f"), S->Bpm * F.Tempo), 58 * U, White, 1);
        Text(&C, 170 * U, 518 * U, Track, FMath::Min(52.f, 172.f / FMath::Max(1, Track.Len())) * U, White, 1);
        Text(&C, W - 74 * U, 594 * U, TEXT("KEY"), 18 * U, Dim * 2, 1);
        Text(&C, W - 74 * U, 612 * U, S->Key, 48 * U, White, 1);
        Text(&C, 59 * U, 612 * U, TEXT("BEAT JUMP"), 15 * U, White, 1);
        Text(&C, 59 * U, 628 * U, TEXT("32"), 32 * U, White, 1);
    }
    else
    {
        Text(&C, W / 2, 246 * U, TEXT("Load a track"), 34 * U, Dim, 1);
        Text(&C, 520 * U, 514 * U, TEXT("--:--"), 70 * U, Dim);
        Text(&C, W - 113 * U, 518 * U, TEXT("---.-"), 48 * U, Dim, 1);
    }
    C.Flush_GameThread(true);
    F.Screen->UpdateResourceImmediate(false);
}

void ABoothScreens::DrawJog(FPlayerFace& F, int32 DeckIdx, bool bPlaying)
{
    FTextureRenderTargetResource* R = F.Jog ? F.Jog->GameThread_GetRenderTargetResource() : nullptr;
    if (!R)
        return;
    FCanvas C(R, nullptr, GetWorld(), GetWorld()->GetFeatureLevel());
    C.Clear(FLinearColor(0.004f, 0.004f, 0.005f));
    FTris T;
    const FVector2D M(128, 128);

    const ABoothDeck* LiveDeck = ABoothDeck::Get(this);
    const FBoothVoice* Voice =
        (LiveDeck && LiveDeck->Audio && (DeckIdx == 0 || DeckIdx == 1)) ? &LiveDeck->Audio->Deck[DeckIdx] : nullptr;
    const bool bPfl = Voice && Voice->bCuePfl.load();
    const bool bLoop = Voice && Voice->bLoopActive.load() && F.Song && F.Song->SampleRate > 0;
    const bool bRoll = Voice && Voice->bLoopRoll.load();
    const double SlipAt = Voice ? Voice->SlipHeard.load() : -1.0;

    // Outer PFL / Playing status ring (strictly inside 256x256 bounds: max radius 118 px)
    T.Arc(M, 108, 118, 0, 360,
          bPfl       ? FLinearColor(0.95f, 0.56f, 0.05f)
          : bPlaying ? FLinearColor(0.14f, 0.52f, 0.95f)
                     : FLinearColor(0.08f, 0.09f, 0.12f));

    // Inner artwork disc & playback ring
    T.Arc(M, 0, 56, 0, 360, FLinearColor(0.08f, 0.015f, 0.025f));
    T.Arc(M, 0, 56, 200, 330, FLinearColor(0.32f, 0.06f, 0.02f));
    T.Arc(M, 60, 66, 0, 360, bPlaying ? Red : Dim);

    // Main rotation track
    T.Arc(M, 72, 98, F.Angle + 8, F.Angle + 352, White);

    // Active Loop arc (green for Auto-Loop, magenta for Slip Roll)
    if (bLoop)
    {
        const double InSec = Voice->LoopInFrame.load() / double(F.Song->SampleRate);
        const double OutSec = Voice->LoopOutFrame.load() / double(F.Song->SampleRate);
        const float A0 = float(FMath::Fmod(InSec * 200.0, 360.0));
        const float Span = FMath::Clamp(float((OutSec - InSec) * 200.0), 12.f, 350.f);
        T.Arc(M, 99, 107, A0, A0 + Span,
              bRoll ? FLinearColor(0.85f, 0.22f, 0.95f) : FLinearColor(0.15f, 0.88f, 0.36f));
    }

    // Cue point marker (amber wedge on platter track)
    if (F.Cue >= 0.0)
    {
        const float CueAng = float(FMath::Fmod(F.Cue * 200.0, 360.0));
        T.Arc(M, 68, 102, CueAng - 4.5f, CueAng + 4.5f, Amber);
    }

    // Slip ghost needle (coral/pink radial marker when Slip Mode or Loop Roll is active)
    if (SlipAt >= 0.0)
    {
        const float SlipAng = float(FMath::Fmod(SlipAt * 200.0, 360.0));
        T.Arc(M, 56, 105, SlipAng - 2.5f, SlipAng + 2.5f, FLinearColor(1.f, 0.28f, 0.48f));
    }

    // Real playhead needle (crisp red radial indicator from inner hub to outer rim)
    T.Arc(M, 54, 106, F.Angle - 3.5f, F.Angle + 3.5f, Red);
    T.Flush(&C);

    if (F.Song)
    {
        if (!F.Song->bIncluded)
            Text(&C, 128, 102, F.Song->Title.Left(10), 16, White, 1);
        Text(&C, 128, 124, FString::Printf(TEXT("%.1f"), F.Song->Bpm * F.Tempo), 20, bPfl ? Amber : White, 1);
    }
    C.Flush_GameThread(true);
    F.Jog->UpdateResourceImmediate(false);
}

ABoothScreens* ABoothScreens::Get(const UObject* Ctx)
{
    UWorld* W = Ctx ? Ctx->GetWorld() : nullptr;
    if (!W)
        return nullptr;
    TActorIterator<ABoothScreens> It(W);
    return It ? *It : nullptr;
}

void ABoothScreens::Zoom(int32 Steps)
{
    static const float Wide[] = {2.5f, 4, 7, 11, 16, 24, 36, 60};
    int32 At = 0;
    for (int32 I = 1; I < 8; ++I)
        if (FMath::Abs(Wide[I] - Seconds) < FMath::Abs(Wide[At] - Seconds))
            At = I;
    Seconds = Wide[FMath::Clamp(At - Steps, 0, 7)];
    bStale[0] = bStale[1] = bAgain = true;
}

static const FLinearColor PartTint[6] = {FLinearColor(.45f, .06f, .06f), FLinearColor(.05f, .16f, .7f),
                                         FLinearColor(.5f, .28f, .02f),  FLinearColor(.05f, .4f, .32f),
                                         FLinearColor(.06f, .55f, .06f), FLinearColor(.28f, .3f, .36f)};

void ABoothScreens::Whole(FCanvas* C, int32 D, float X0, float Y0, float W, float H, float U, bool bNow) const
{
    const ABoothDeck* B = ABoothDeck::Get(this);
    if (!B || !B->On[D] || B->On[D]->Seconds <= 0)
        return;
    const FBoothSong& S = *B->On[D];
    const float Px = FMath::Max(1.5f, 2 * U), Wh = H - 5 * U, Mid = Y0 + Wh / 2, Half = Wh * .46f;
    const int32 Bars = W / Px;
    FTris T;
    T.T.Reserve(Bars * 10 + 128);
    T.Box(X0, Y0, W, H, FLinearColor(.0035f, .0035f, .0045f, .47f));
    FBoothOverview& Overview = HudOverview[D];
    Overview.Prepare(B->On[D], Px / W, Bars, true);
    const float Edge = (bNow || B->Blending() ? B->Heard(D) : B->CuePoint(D)) / S.Seconds * W;
    const float Soft = bNow ? 1.f : .72f;
    for (int32 I = 0; I < Bars; ++I)
    {
        const FVector3f& Bar = Overview.Samples[I];
        const float L = Bar.X, M = Bar.Y, Hi = Bar.Z;
        const float X = I * Px, Q = X < Edge ? .22f : Soft;
        T.Wave(X0 + X, Mid, Px, L * Half, M * Half * .8f, Hi * Half * .5f, Q);
    }
    for (const FSongPhrase& P : S.Phrases)
        T.Box(X0 + P.Start / S.Seconds * W, Y0 + H - 4 * U,
              FMath::Max(1.f, float((P.End - P.Start) / S.Seconds) * W - 2 * U), 4 * U,
              PartTint[int32(P.Part)] * (bNow ? 1.4f : .9f));
    const FLinearColor Pin = bNow || B->Blending() ? White : Amber;
    T.Box(X0 + Edge - 1.5f * U, Y0 - 3 * U, 3 * U, H + 6 * U, Pin);
    T.Tri(FVector2D(X0 + Edge - 8 * U, Y0 - 5 * U), FVector2D(X0 + Edge + 8 * U, Y0 - 5 * U),
          FVector2D(X0 + Edge, Y0 + 6 * U), Pin);
    T.Flush(C, true);
}

void ABoothScreens::Strip(FCanvas* C, int32 D, float X0, float Y0, float W, float H, float U) const
{
    const ABoothDeck* B = ABoothDeck::Get(this);
    if (!B || !B->On[D])
        return;
    const FBoothSong& S = *B->On[D];
    const double Now = B->Heard(D);
    const float Tempo = FMath::Max(.3f, B->Audio->Deck[D].Tempo.load()), PerSec = W / (Seconds * Tempo),
                Px = FMath::Max(1.5f, 1.6f * U), Half = H * .43f, Mid = Y0 + H * .5f, Play = W / 2;
    const int32 Bars = W / Px, Cols = S.Wave.Num() / 3,
                Many = FMath::Max(1, FMath::CeilToInt(Px / PerSec * S.WavePerSecond));
    FTris T;
    T.T.Reserve(Bars * 10 + 128);
    T.Box(X0, Y0, W, H, FLinearColor(.0035f, .0035f, .0045f, .47f));
    for (int32 I = 0; I < Bars; ++I)
    {
        const float X = I * Px;
        const double Sec = Now + (X - Play) / PerSec;
        const int32 K = FMath::FloorToInt(Sec * S.WavePerSecond / Many) * Many;
        if (K < 0 || K >= Cols)
            continue;
        float L = 0, M = 0, Hi = 0;
        for (int32 N = K; N < FMath::Min(Cols, K + Many); ++N)
        {
            float a, b, c;
            S.Column(N, a, b, c);
            L = FMath::Max(L, a);
            M = FMath::Max(M, b);
            Hi = FMath::Max(Hi, c);
        }
        T.Wave(X0 + X, Mid, Px, L * Half, M * Half * .86f, Hi * Half * .62f, 1);
    }
    for (int32 I = Algo::LowerBound(S.Beats, Now - Play / PerSec);
         I < S.Beats.Num() && S.Beats[I] <= Now + Play / PerSec; ++I)
    {
        const float X = Play + (S.Beats[I] - Now) * PerSec;
        const bool bOne = S.BeatNumber[I] == 1;
        if (X < 0 || X > W || (!bOne && Seconds > 14) || (Seconds > 40 && I % 16))
            continue;
        for (float Y : {Y0, Y0 + H - 7 * U})
            T.Box(X0 + X - U, Y, 2 * U, 7 * U, bOne ? Red : FLinearColor(.4f, .4f, .4f));
    }
    static const FLinearColor PartCol[6] = {FLinearColor(.45f, .06f, .06f), FLinearColor(.05f, .16f, .7f),
                                            FLinearColor(.5f, .28f, .02f),  FLinearColor(.05f, .4f, .32f),
                                            FLinearColor(.06f, .55f, .06f), FLinearColor(.28f, .3f, .36f)};
    for (const FSongPhrase& P : S.Phrases)
    {
        const float A = FMath::Clamp(Play + float(P.Start - Now) * PerSec, 0.f, W),
                    Z = FMath::Clamp(Play + float(P.End - Now) * PerSec, 0.f, W);
        if (Z - A > 1)
            T.Box(X0 + A, D ? Y0 : Y0 + H - 3 * U, Z - A - 1, 3 * U, PartCol[int32(P.Part)]);
    } // where the buildups and drops are: handy when zoomed out
    const float Cue = Play + (B->CuePoint(D) - Now) * PerSec;
    if (Cue > 6 * U && Cue < W - 6 * U)
        T.Tri(FVector2D(X0 + Cue - 7 * U, Y0 + H), FVector2D(X0 + Cue + 7 * U, Y0 + H),
              FVector2D(X0 + Cue, Y0 + H - 11 * U), Amber);
    T.Box(X0 + Play - 1.2f * U, Y0, 2.4f * U, H, Red);
    T.Flush(C, true);
}

void ABoothScreens::Tick(float Dt)
{
    Super::Tick(Dt);
    const ABoothDeck* B = ABoothDeck::Get(this);
    if (Record[0].IsValid())
        TurnRecords(Dt, B);
    if (Master < 1 || !Faces.IsValidIndex(Master) || !B || !B->Audio)
        return;
    bool bGo[2] = {}, bWas[2] = {};
    for (int32 D = 0; D < 2; ++D)
    {
        FPlayerFace& F = Faces[Master - 1 + D];
        const FBoothVoice& V = B->Audio->Deck[D];
        if (!B->On[D])
            continue;
        const double Now = B->FilmClock >= 0 && B->Audio->Lead == D ? B->FilmClock : B->Heard(D);
        uint32 Hash = uint32(DeckScreenTab[D]);
        Hash = Hash * 31u + uint32(V.bKeyLock.load()) + (uint32(V.bSlipMode.load()) << 1) +
               (uint32(B->bQuantize[D]) << 2) + (uint32(V.bCuePfl.load()) << 3) +
               (uint32(V.bLoopActive.load()) << 4) + (uint32(V.bLoopRoll.load()) << 5) +
               (uint32(B->Audio->bBeatFxOn.load()) << 6) + (uint32(B->Audio->bSplitCue.load()) << 7);
        Hash = Hash * 31u + uint32(V.ColorFxMode.load()) + uint32(FMath::RoundToInt(V.ColorRes.load() * 100.f)) * 7u;
        Hash = Hash * 31u + uint32(B->TempoRangeIndex) + uint32(B->CrossfaderCurve) * 5u +
               uint32(FBoothSettings::Get().Data.AudioOutputMode) * 11u;
        Hash = Hash * 31u + uint32(FMath::RoundToInt(B->Audio->CueMix.load() * 100.f)) +
               uint32(B->Audio->RmxSceneMode.load()) * 13u +
               uint32(B->Audio->RmxSceneDepth.load() > 0.01f ? 1 : 0) * 17u;
        const bool bTelemetryChanged = (Hash != LastTelemetryHash[D]);
        LastTelemetryHash[D] = Hash;
        bWas[D] = bTelemetryChanged || F.Song != B->On[D] || F.At != Now || F.Tempo != V.Tempo ||
                  F.Cue != B->CuePoint(D) || F.bTransport != V.bRun;
        bGo[D] = F.bTransport = V.bRun;
        F.bBuiltIn = B->bOpening && B->Song == B->On[D];
        F.Song = B->On[D];
        F.At = Now;
        F.Tempo = V.Tempo;
        F.Cue = B->CuePoint(D);
        F.Angle = FMath::Fmod(F.At * 200.0, 360.0);
        if (F.Wheel)
        {
            const FVector Axis = F.WheelRest.GetUnitAxis(EAxis::Z), P = F.WheelRest.TransformPosition(F.WheelMid);
            const FQuat Q(Axis, FMath::DegreesToRadians(F.Angle));
            F.Wheel->SetWorldLocationAndRotation(P + Q.RotateVector(F.WheelRest.GetLocation() - P),
                                                 Q * F.WheelRest.GetRotation());
        }
    }
    if (bAgain)
    {
        bAgain = false;
        bWas[0] = bWas[1] = true;
    }
    bStale[0] |= bWas[0];
    bStale[1] |= bWas[1];
    Wait -= Dt;
    if (Wait > 0)
        return;
    const bool bBoth = bStale[0] && bStale[1];
    Wait = 1.f / FMath::Max(5.f, DrawsPerSecond) / (bBoth ? 2 : 1); // two decks going: they take turns
    Turn = bStale[1 - Turn] ? 1 - Turn : Turn;
    if (!bStale[Turn])
        return;
    bStale[Turn] = false;
    FPlayerFace& F = Faces[Master - 1 + Turn];
    Draw(F, Master + Turn, bGo[Turn]);
    DrawJog(F, Turn, bGo[Turn]);
}

BoothConsoleMath::ECdjScreenTab ABoothScreens::GetDeckScreenTab(int32 DeckIdx) const
{
    return DeckScreenTab[DeckIdx & 1];
}

void ABoothScreens::SetDeckScreenTab(int32 DeckIdx, BoothConsoleMath::ECdjScreenTab Tab)
{
    const int32 D = DeckIdx & 1;
    if (DeckScreenTab[D] != Tab)
    {
        DeckScreenTab[D] = Tab;
        bStale[D] = true;
    }
}

void ABoothScreens::MarkScreenDirty(int32 DeckIdx)
{
    bStale[DeckIdx & 1] = true;
}

static BoothConsoleMath::FVec3 ToMathVec(const FVector& V)
{
    return {V.X, V.Y, V.Z};
}

static void GetTransformedLocalCorners(const FTransform& Xform, const FBox& LocalBox, BoothConsoleMath::FVec3 Out[8])
{
    const FVector L[8] = {
        FVector(LocalBox.Min.X, LocalBox.Min.Y, LocalBox.Min.Z),
        FVector(LocalBox.Max.X, LocalBox.Min.Y, LocalBox.Min.Z),
        FVector(LocalBox.Min.X, LocalBox.Max.Y, LocalBox.Min.Z),
        FVector(LocalBox.Max.X, LocalBox.Max.Y, LocalBox.Min.Z),
        FVector(LocalBox.Min.X, LocalBox.Min.Y, LocalBox.Max.Z),
        FVector(LocalBox.Max.X, LocalBox.Min.Y, LocalBox.Max.Z),
        FVector(LocalBox.Min.X, LocalBox.Max.Y, LocalBox.Max.Z),
        FVector(LocalBox.Max.X, LocalBox.Max.Y, LocalBox.Max.Z),
    };
    for (int32 I = 0; I < 8; ++I)
        Out[I] = ToMathVec(Xform.TransformPosition(L[I]));
}

void ABoothScreens::RebuildConsoleSurfaces()
{
    using namespace BoothConsoleMath;

    const FBoothHardwareUnit& Left = HardwareUnits[static_cast<int32>(EHardwareUnit::LeftCdj)];
    const FBoothHardwareUnit& Right = HardwareUnits[static_cast<int32>(EHardwareUnit::RightCdj)];
    const FBoothHardwareUnit& Mixer = HardwareUnits[static_cast<int32>(EHardwareUnit::CenterMixer)];

    ConsoleFrame = BuildBoothFrame(Left.bValid, Left.bValid ? ToMathVec(Left.WorldBounds.GetCenter()) : FVec3{},
                                   Right.bValid, Right.bValid ? ToMathVec(Right.WorldBounds.GetCenter()) : FVec3{},
                                   Mixer.bValid, Mixer.bValid ? ToMathVec(Mixer.WorldBounds.GetCenter()) : FVec3{});

    ConsoleUnionBounds = FBox(ForceInit);
    for (int32 I = 0; I < static_cast<int32>(EHardwareUnit::Count); ++I)
    {
        FBoothHardwareUnit& H = HardwareUnits[I];
        if (!H.bValid)
            continue;
        if (UStaticMeshComponent* Comp = H.Mesh.Get())
        {
            H.WorldTransform = Comp->GetComponentTransform();
            H.WorldBounds = Comp->Bounds.GetBox();
            if (const UStaticMesh* M = Comp->GetStaticMesh())
                H.LocalBounds = M->GetBoundingBox();
        }
        FVec3 Corners[8];
        GetTransformedLocalCorners(H.WorldTransform, H.LocalBounds, Corners);
        const FVec3 Axes[3] = {
            ToMathVec(H.WorldTransform.GetUnitAxis(EAxis::X)),
            ToMathVec(H.WorldTransform.GetUnitAxis(EAxis::Y)),
            ToMathVec(H.WorldTransform.GetUnitAxis(EAxis::Z)),
        };
        H.Surface = BuildUnitSurfaceFromCorners(static_cast<EHardwareUnit>(I), Corners, Axes, ConsoleFrame,
                                                HardwareAdjust[I]);
        ConsoleLayout.ApplyToSurface(H.Surface);

        // Anchor CDJ 2-zone jog wheel directly to F.Wheel's actual world component bounds
        if (UStaticMeshComponent* WheelComp = H.JogWheelMesh.Get())
        {
            if (const UStaticMesh* WheelMesh = WheelComp->GetStaticMesh())
            {
                const int32 FaceIdx = (I == static_cast<int32>(EHardwareUnit::LeftCdj))    ? 1
                                      : (I == static_cast<int32>(EHardwareUnit::RightCdj)) ? 2
                                                                                           : -1;
                const FTransform WheelXform =
                    (FaceIdx >= 0 && Faces.IsValidIndex(FaceIdx) && Faces[FaceIdx].Wheel == WheelComp)
                        ? Faces[FaceIdx].WheelRest
                        : WheelComp->GetComponentTransform();
                FVec3 WheelCorners[8];
                GetTransformedLocalCorners(WheelXform, WheelMesh->GetBoundingBox(), WheelCorners);
                AttachJogWheelAnchor(H.Surface, WheelCorners, ConsoleLayout.Units[I].JogInnerRatio);
            }
        }

        // Union of core console units (P2 + BostromMixer + P3 + BostromFX)
        if (I <= static_cast<int32>(EHardwareUnit::RmxFx) && H.WorldBounds.IsValid)
            ConsoleUnionBounds += H.WorldBounds;
    }
}

const BoothConsoleMath::FUnitSurface* ABoothScreens::GetUnitSurface(BoothConsoleMath::EHardwareUnit Unit) const
{
    const int32 Idx = static_cast<int32>(Unit);
    if (Idx < 0 || Idx >= static_cast<int32>(BoothConsoleMath::EHardwareUnit::Count))
        return nullptr;
    return HardwareUnits[Idx].bValid && HardwareUnits[Idx].Surface.bValid ? &HardwareUnits[Idx].Surface : nullptr;
}

FBox ABoothScreens::GetFocusBounds(BoothConsoleMath::EConsoleFocus Focus) const
{
    using namespace BoothConsoleMath;
    auto UnitBox = [&](EHardwareUnit U) -> FBox {
        const FBoothHardwareUnit& H = HardwareUnits[static_cast<int32>(U)];
        return (H.bValid && H.WorldBounds.IsValid) ? H.WorldBounds : FBox(ForceInit);
    };
    FBox Out(ForceInit);
    switch (Focus)
    {
    case EConsoleFocus::LeftCdj:
        Out = UnitBox(EHardwareUnit::LeftCdj);
        break;
    case EConsoleFocus::CenterMixer:
        Out = UnitBox(EHardwareUnit::CenterMixer);
        break;
    case EConsoleFocus::RightCdj:
        Out = UnitBox(EHardwareUnit::RightCdj);
        break;
    case EConsoleFocus::RmxFx:
        Out = UnitBox(EHardwareUnit::RmxFx);
        break;
    case EConsoleFocus::FullConsole:
    default:
        Out = ConsoleUnionBounds;
        break;
    }
    return Out.IsValid ? Out : ConsoleUnionBounds;
}

static FAutoConsoleCommandWithWorldAndArgs GConsoleAxisCmd(
    TEXT("Booth.ConsoleAxis"),
    TEXT("Booth.ConsoleAxis <unit 0..5> <swapUV 0|1> <flipU 0|1> <flipV 0|1> [planeOffsetCm] [marginU] [marginV]"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World) {
        ABoothScreens* Sc = ABoothScreens::Get(World);
        if (!Sc || Args.Num() < 4)
            return;
        const int32 Idx = FCString::Atoi(*Args[0]);
        if (Idx < 0 || Idx >= static_cast<int32>(BoothConsoleMath::EHardwareUnit::Count))
            return;
        BoothConsoleMath::FAxisAdjust& A = Sc->HardwareAdjust[Idx];
        A.bSwapUV = FCString::Atoi(*Args[1]) != 0;
        A.bFlipU = FCString::Atoi(*Args[2]) != 0;
        A.bFlipV = FCString::Atoi(*Args[3]) != 0;
        if (Args.Num() > 4)
            A.PlaneOffsetCm = FCString::Atod(*Args[4]);
        if (Args.Num() > 5)
            A.MarginU = FCString::Atod(*Args[5]);
        if (Args.Num() > 6)
            A.MarginV = FCString::Atod(*Args[6]);
        Sc->RebuildConsoleSurfaces();
        UE_LOG(LogBooth, Display, TEXT("ConsoleAxis[%d]: swap=%d flipU=%d flipV=%d off=%.2f mU=%.3f mV=%.3f"), Idx,
               int32(A.bSwapUV), int32(A.bFlipU), int32(A.bFlipV), A.PlaneOffsetCm, A.MarginU, A.MarginV);
    }));

FString ABoothScreens::ConsoleLayoutFilePath()
{
    const FString SavedPath = FPaths::ProjectSavedDir() / TEXT("Config/ConsoleLayout.json");
    if (FPaths::FileExists(SavedPath))
        return SavedPath;
    const FString UserPath = ABoothDeck::MusicSettingsDir() / TEXT("ConsoleLayout.json");
    if (FPaths::FileExists(UserPath))
        return UserPath;
    return SavedPath;
}

bool ABoothScreens::ReloadConsoleLayout(FString* OutSourcePath)
{
    using namespace BoothConsoleMath;
    ConsoleLayout = FConsoleLayoutConfig::MakeDefault();
    const FString Path = ConsoleLayoutFilePath();
    bool bLoadedOverride = false;
    FString Raw;
    if (FPaths::FileExists(Path) && FFileHelper::LoadFileToString(Raw, *Path))
    {
        const std::string StdJson = TCHAR_TO_UTF8(*Raw);
        if (ConsoleLayout.ApplyJsonOverride(StdJson))
        {
            bLoadedOverride = true;
            if (OutSourcePath)
                *OutSourcePath = Path;
            UE_LOG(LogBooth, Display, TEXT("ConsoleLayout loaded from %s"), *Path);
        }
        else
        {
            UE_LOG(LogBooth, Warning, TEXT("ConsoleLayout %s was malformed; keeping built-in defaults"), *Path);
        }
    }
    for (int32 I = 0; I < static_cast<int32>(EHardwareUnit::Count); ++I)
        HardwareAdjust[I] = ConsoleLayout.Units[I].Adjust;
    RebuildConsoleSurfaces();
    return bLoadedOverride;
}

bool ABoothScreens::HasValid3DConsole() const
{
    using namespace BoothConsoleMath;
    auto ValidUnit = [&](EHardwareUnit U) {
        const FUnitSurface* S = GetUnitSurface(U);
        return S && S->bValid && S->SizeU > 5.0 && S->SizeV > 5.0;
    };
    return ValidUnit(EHardwareUnit::LeftCdj) && ValidUnit(EHardwareUnit::RightCdj) &&
           ValidUnit(EHardwareUnit::CenterMixer);
}

void ABoothScreens::LogHardwareLayout() const
{
    using namespace BoothConsoleMath;
    UE_LOG(LogBooth, Display,
           TEXT("Booth.ConsoleLog Frame: Right=(%.3f,%.3f,%.3f) Front=(%.3f,%.3f,%.3f) Up=(%.3f,%.3f,%.3f) Derived=%d Union=[%s .. %s]"),
           ConsoleFrame.Right.X, ConsoleFrame.Right.Y, ConsoleFrame.Right.Z, ConsoleFrame.Front.X, ConsoleFrame.Front.Y,
           ConsoleFrame.Front.Z, ConsoleFrame.Up.X, ConsoleFrame.Up.Y, ConsoleFrame.Up.Z,
           int32(ConsoleFrame.bDerivedFromDecks), *ConsoleUnionBounds.Min.ToString(),
           *ConsoleUnionBounds.Max.ToString());
    for (int32 I = 0; I < static_cast<int32>(EHardwareUnit::Count); ++I)
    {
        const FBoothHardwareUnit& H = HardwareUnits[I];
        const auto UnitId = static_cast<EHardwareUnit>(I);
        if (!H.bValid)
        {
            UE_LOG(LogBooth, Display, TEXT("  [%d %s] NOT PRESENT"), I, UTF8_TO_TCHAR(HardwareUnitShortName(UnitId)));
            continue;
        }
        const FVector Loc = H.WorldTransform.GetLocation();
        const FRotator Rot = H.WorldTransform.Rotator();
        const FVector Scl = H.WorldTransform.GetScale3D();
        UE_LOG(LogBooth, Display,
               TEXT("  [%d %s] Xform Loc=(%.2f,%.2f,%.2f) Rot=(P=%.1f,Y=%.1f,R=%.1f) Scl=(%.3f,%.3f,%.3f) | Local=[%s..%s] | World=[%s..%s]"),
               I, UTF8_TO_TCHAR(HardwareUnitShortName(UnitId)), Loc.X, Loc.Y, Loc.Z, Rot.Pitch, Rot.Yaw, Rot.Roll,
               Scl.X, Scl.Y, Scl.Z, *H.LocalBounds.Min.ToString(), *H.LocalBounds.Max.ToString(),
               *H.WorldBounds.Min.ToString(), *H.WorldBounds.Max.ToString());
        UE_LOG(LogBooth, Display,
               TEXT("         Surface Origin=(%.2f,%.2f,%.2f) Size=(%.2f x %.2f cm) Normal=(%.3f,%.3f,%.3f) Zones=%d | Jog=%d Center=(%.2f,%.2f,%.2f) R=%.2fcm UV=(%.3f,%.3f)"),
               H.Surface.Origin.X, H.Surface.Origin.Y, H.Surface.Origin.Z, H.Surface.SizeU, H.Surface.SizeV,
               H.Surface.Normal.X, H.Surface.Normal.Y, H.Surface.Normal.Z, int32(H.Surface.Zones.size()),
               int32(H.Surface.Jog.bValid), H.Surface.Jog.WorldCenter.X, H.Surface.Jog.WorldCenter.Y,
               H.Surface.Jog.WorldCenter.Z, H.Surface.Jog.WorldRadiusCm, H.Surface.Jog.CenterU, H.Surface.Jog.CenterV);
    }
}

static FAutoConsoleCommandWithWorldAndArgs GConsoleReloadCmd(
    TEXT("Booth.ConsoleReload"),
    TEXT("Reload ConsoleLayout.json (pass 'dump' to write current layout template to Saved/Config/ConsoleLayout.json)"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World) {
        ABoothScreens* Sc = ABoothScreens::Get(World);
        if (!Sc)
            return;
        if (Args.Num() > 0 && Args[0].Equals(TEXT("dump"), ESearchCase::IgnoreCase))
        {
            const FString Dest = FPaths::ProjectSavedDir() / TEXT("Config/ConsoleLayout.json");
            const std::string Json = Sc->ConsoleLayout.ToJson();
            FFileHelper::SaveStringToFile(UTF8_TO_TCHAR(Json.c_str()), *Dest,
                                          FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
            UE_LOG(LogBooth, Display, TEXT("ConsoleLayout template written to %s"), *Dest);
            ABoothHud::Tell(FString::Printf(TEXT("Wrote %s"), *Dest), 3.f);
            return;
        }
        FString Source;
        const bool bOk = Sc->ReloadConsoleLayout(&Source);
        ABoothHud::Tell(bOk ? FString::Printf(TEXT("Reloaded %s"), *FPaths::GetCleanFilename(Source))
                            : TEXT("ConsoleLayout: using built-in defaults"),
                        2.5f);
    }));

static FAutoConsoleCommandWithWorld GConsoleLogCmd(
    TEXT("Booth.ConsoleLog"),
    TEXT("Dump every captured 3D booth unit's FTransform, local/world FBox, surface basis, and F.Wheel bounds"),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World) {
        if (const ABoothScreens* Sc = ABoothScreens::Get(World))
            Sc->LogHardwareLayout();
    }));
