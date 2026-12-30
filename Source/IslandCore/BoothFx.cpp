#include "BoothFx.h"
#include "BoothAir.h"
#include "BoothOptics.h"
#include "BoothLag.h"
#include "BoothDeck.h"
#include "BoothPlayer.h"
#include "IslandCore.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/LocalFogVolumeComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/ConfigCacheIni.h"

static UInstancedStaticMeshComponent* Cards3D(AActor* Owner, const TCHAR* Name, const TCHAR* Mesh, const TCHAR* Mat,
                                              int32 Floats)
{
    UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(Owner, Name);
    C->SetupAttachment(Owner->GetRootComponent());
    C->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Mesh));
    if (Mat)
        if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, Mat))
            C->SetMaterial(0, M);
    C->SetNumCustomDataFloats(Floats);
    C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    C->SetCastShadow(false);
    C->SetMobility(EComponentMobility::Movable);
    C->bAffectDynamicIndirectLighting = false;
    C->RegisterComponent();
    return C;
}

// ---------------------------------------------------------------- light show
static int32 GFull = -1; // the player's choice: 1 the full show, 0 the calm one, -1 not read yet

bool ABoothShow::Flashing()
{
    if (GFull < 0)
    {
        bool bFull = true;
        if (GConfig)
            GConfig->GetBool(TEXT("Booth"), TEXT("Flashing"), bFull, GGameUserSettingsIni);
        GFull = bFull;
    }
    return GFull > 0;
}

void ABoothShow::SetFlashing(bool bFull)
{
    GFull = bFull;
    if (GConfig)
    {
        GConfig->SetBool(TEXT("Booth"), TEXT("Flashing"), bFull, GGameUserSettingsIni);
        GConfig->Flush(false, GGameUserSettingsIni);
    }
    UE_LOG(LogBooth, Display, TEXT("flashing lights: %s"), bFull ? TEXT("full show") : TEXT("calm"));
}

static FAutoConsoleCommand GFlashCmd(
    TEXT("Booth.Flash"),
    TEXT("Booth.Flash 0|1: 0 calm: at most two fast flashes a second, soft swells; 1 the full show, at most five"),
    FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
        if (A.Num())
            ABoothShow::SetFlashing(FCString::Atoi(*A[0]) != 0);
        else
            UE_LOG(LogBooth, Display, TEXT("Booth.Flash %d"), int32(ABoothShow::Flashing()));
    }));

#if !UE_BUILD_SHIPPING
// Booth.Moment: puts the lights (not the music, not the crowd's own clock) at any point of a drop, for photographs
static struct FTryMoment
{
    bool bOn = false, bRun = false;
    float To = 0, Size = .8f;
    int32 Number = 1;
} GTry;

static FAutoConsoleCommand GMomentCmd(
    TEXT("Booth.Moment"),
    TEXT(
        "Booth.Moment <beats to the drop, negative is after it> <drop size 0 to 1> [play] [which drop: 1 or 2], Booth.Moment off"),
    FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
        if (!A.Num() || A[0] == TEXT("off"))
        {
            GTry.bOn = false;
            return;
        }
        GTry = FTryMoment();
        GTry.bOn = true;
        GTry.To = FCString::Atof(*A[0]);
        if (A.Num() > 1)
            GTry.Size = FMath::Clamp(FCString::Atof(*A[1]), 0.f, 1.f);
        for (int32 I = 2; I < A.Num(); ++I)
            if (A[I] == TEXT("play"))
                GTry.bRun = true;
            else
                GTry.Number = FMath::Max(1, FCString::Atoi(*A[I]));
    }));

static void TryHit(FSongHit& H, const TArray<float>& At, float Beat, float Gap)
{
    TArray<float> Keep;
    for (float T : At)
        if (!Keep.Num() || (T - Keep.Last() >= Gap && Keep[0] + 4 - T >= Gap))
            Keep.Add(T);
    for (float T : Keep)
    {
        const float Ago = FMath::Fmod(FMath::Fmod(Beat, 4.f) - T + 4, 4.f);
        if (Ago < H.Ago)
        {
            H.Ago = Ago;
            H.Strong = 1;
        }
        if (4 - Ago < H.Next)
        {
            H.Next = 4 - Ago;
            H.NextStrong = 1;
        }
    }
}

static void TryLane(FSongLane& L, const TArray<float>& At, float Beat, float Bps, float Long,
                    float Since) // the notes At (beats in a bar), over and over
{
    L.Bars = 1;
    L.Steps = At.Num();
    L.Long = Long;
    L.Since = Since;
    L.Sure = 1;
    TryHit(L.All, At, Beat, 0);
    TryHit(L.Five, At, Beat, Bps / 5);
    TryHit(L.Two, At, Beat, Bps / 2);
    TArray<FSongNote> All;
    for (int32 I = 0; I < At.Num(); ++I)
        for (int32 K = 0; K < 4; ++K)
        {
            FSongNote N;
            N.Strong = 1;
            N.Step = I;
            N.Ago = FMath::Fmod(FMath::Fmod(Beat, 4.f) - At[I] + 4, 4.f) + 4 * K;
            All.Add(N);
        }
    All.Sort([](const FSongNote& A, const FSongNote& B) { return A.Ago < B.Ago; });
    for (int32 I = 0; I < 4; ++I)
        L.Past[I] = All[I];
}

static FSongMoment TryMoment(float Bps,
                             float Dt) // a made-up song of two drops, with the drop you asked for on beat 1024
{
    if (GTry.bRun)
        GTry.To -= Dt * Bps;
    const float To = GTry.To;
    const bool bDrop = To <= 0;
    FSongMoment M;
    M.bPlaying = true;
    M.Beat = 1024 - To;
    M.Seconds = M.Beat / Bps;
    M.BeatInBar = 1 + FMath::FloorToInt(M.Beat) % 4;
    M.Part = bDrop      ? ESongPart::Drop
             : To <= 32 ? ESongPart::Build
             : To <= 64 ? ESongPart::Breakdown
                        : ESongPart::Groove;
    const bool bFull = bDrop || To > 64;
    M.PartProgress = bDrop ? FMath::Min(1.f, -To / 64) : To <= 32 ? 1 - To / 32 : .5f;
    if (bDrop)
        M.BeatsSinceDrop = -To;
    else
        M.BeatsToDrop = To;
    M.bKick = M.bBass = bFull;
    M.Low = bFull ? .9f * FMath::Exp(-FMath::Frac(M.Beat) * 3) : .05f;
    M.Mid = .4f;
    M.High = .4f;
    M.Hype = bDrop ? 1.f : .4f;
    M.Look = 32 + FMath::FloorToInt((M.Beat - 1024) / 32);
    M.Energy = bDrop ? 1.f : bFull ? .7f : .25f;
    M.Tension = bDrop ? 0.f : FMath::Clamp(1 - To / 64, 0.f, 1.f);
    M.DropSize = GTry.Size;
    M.DropNumber = GTry.Number;
    M.Drops = 2;
    M.BreakBeats = 64;
    const float Since = bDrop ? -To : 1000.f;
    M.Play.Busy = bDrop ? 1.f : bFull ? .8f : .1f;
    if (bFull)
    {
        TryLane(M.Play.Kick, {0, 1, 2, 3}, M.Beat, Bps, .3f, Since);
        TryLane(M.Play.Bass, {0, 1, 2, 2.75f, 3.5f}, M.Beat, Bps, .6f, Since);
        TryLane(M.Play.Snare, {1, 3}, M.Beat, Bps, .2f, Since);
        if (bDrop)
            TryLane(M.Play.Pluck, {.75f, 1.5f, 2.25f, 3.25f}, M.Beat, Bps, .25f, Since);
    } // a pattern as well, so the lamps that follow the notes show in the photographs
    else if (To <= 8)
    {
        const float Rate = To > 4 ? 2 : 4;
        TArray<float> At;
        for (float T = 0; T < 4; T += 1 / Rate)
            At.Add(T);
        TryLane(M.Play.Roll, At, M.Beat, Bps, 1 / Rate, 8 - To);
        M.Play.Roll.Steps = 24;
        M.Play.RollGo = 1 - To / 8;
        M.Play.RollRate = Rate;
    }
    return M;
}
#endif

ABoothShow::ABoothShow()
{
    PrimaryActorTick.bCanEverTick = true;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

ABoothShow* ABoothShow::Get(const UObject* Ctx)
{
    UWorld* W = Ctx ? Ctx->GetWorld() : nullptr;
    if (!W)
        return nullptr;
    TActorIterator<ABoothShow> It(W);
    return It ? *It : nullptr;
}

UInstancedStaticMeshComponent* ABoothShow::Make(const TCHAR* Name, const TCHAR* Mesh, const TCHAR* Mat,
                                                int32 Floats)
{
    return Cards3D(this, Name, Mesh, Mat, Floats);
}

void ABoothShow::BeginPlay()
{
    Super::BeginPlay();
    if (ABoothDeck* D = ABoothDeck::Get(this))
        AddTickPrerequisiteActor(D);
    FBoothRoom::Open = OpenAir;
    for (TActorIterator<ASkyLight> It(GetWorld()); It; ++It)
    {
        Fill = It->GetLightComponent();
        FillBase = Fill->Intensity;
    }
    Board = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Fx/MPC_Show.MPC_Show"));
    bCeil = Board && Board->GetVectorParameterByName(TEXT("Ceil"));
    bBars = Board &&
            Board->GetVectorParameterByName(TEXT("Bars")); // an older light board has no lines for the ceiling yet
    if (bSmoke && TActorIterator<ASmokeCannon>(GetWorld()))
        Haze(HazePower);
    Hang();
    if (const ABoothDeck* Deck = ABoothDeck::Get(this))
    {
        AirOrigin = Deck->GetActorLocation();
        AirSeed = FCrc::StrCrc32(*GetWorld()->GetMapName());
        Motes = Make(TEXT("Air"), TEXT("/Game/Fx/Card/StaticMeshes/Card.Card"),
                     TEXT("/Game/Wyrd/Mat/M_WyrdFlare.M_WyrdFlare"), 4);
        Motes->SetVisibility(false);
        for (int32 I = 0; I < BoothAir::Count; ++I)
            Motes->AddInstance(FTransform(FQuat::Identity, AirOrigin, FVector(.001f)), true);
        UE_LOG(LogBooth, Display, TEXT("Venue air %s slots=%d open=%.2f"), *GetWorld()->GetMapName(),
               Motes->GetInstanceCount(), OpenAir);
    }
}

// More light in the haze: first whiter haze, that costs no sight. Only when it is white already, denser haze, that
// makes the far end paler. 1 is what the level has
void ABoothShow::Haze(float Power)
{
    for (TActorIterator<AExponentialHeightFog> It(GetWorld()); It; ++It)
        if (UExponentialHeightFogComponent* F = It->GetComponent())
        {
            if (HazeOwn < 0)
            {
                HazeOwn = F->FogDensity;
                HazeWhite = FMath::Max(.01f, FLinearColor(F->VolumetricFogAlbedo).G);
            }
            HazePower = FMath::Clamp(Power, 0.f, 4.f);
            const float Want = HazeWhite * HazePower, W = FMath::Min(1.f, Want);
            F->SetVolumetricFogAlbedo(FLinearColor(W, W, W).ToFColor(true));
            F->SetFogDensity(HazeOwn * Want / FMath::Max(W, .001f));
            UE_LOG(
                LogBooth, Display,
                TEXT(
                    "Booth.Haze %.2f: density %.3f (level %.3f), white %.2f (level %.2f), the far end 30 m away loses %.0f %%"),
                HazePower, F->FogDensity, HazeOwn, W, HazeWhite, 100 * (1 - FMath::Exp(-F->FogDensity * 1.5f)));
            return;
        }
}

static FAutoConsoleCommandWithWorldAndArgs GHazeCmd(
    TEXT("Booth.Haze"),
    TEXT("Booth.Haze <times the level's own>: how much light hangs in the haze, 1 is what the level has"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
        if (ABoothShow* S = ABoothShow::Get(W))
            S->Haze(A.Num() ? FCString::Atof(*A[0]) : S->HazePower);
    }));

void ABoothShow::Hang()
{
    Beams = Make(TEXT("Beams"), TEXT("/Game/Fx/Beam/StaticMeshes/Beam.Beam"), TEXT("/Game/Fx/M_Beam.M_Beam"), 5);
    Flares =
        Make(TEXT("Flares"), TEXT("/Game/Fx/Card/StaticMeshes/Card.Card"), TEXT("/Game/Fx/M_Flare.M_Flare"), 4);
    const bool bMeshes =
        LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Hw/MovingHeadHead/StaticMeshes/MovingHeadHead.MovingHeadHead"),
                                nullptr, LOAD_NoWarn | LOAD_Quiet) != nullptr;
    if (bMeshes)
    {
        Bases = Make(TEXT("Bases"), TEXT("/Game/Hw/MovingHeadBase/StaticMeshes/MovingHeadBase.MovingHeadBase"),
                     nullptr, 0);
        Yokes = Make(TEXT("Yokes"), TEXT("/Game/Hw/MovingHeadYoke/StaticMeshes/MovingHeadYoke.MovingHeadYoke"),
                     nullptr, 0);
        Heads = Make(TEXT("Heads"), TEXT("/Game/Hw/MovingHeadHead/StaticMeshes/MovingHeadHead.MovingHeadHead"),
                     nullptr, 0);
    }
    for (int32 I = 0; I < Fixtures.Num(); ++I)
    {
        const FBoothFixture& F = Fixtures[I];
        const FQuat Q = (F.Aim - F.At).ToOrientationQuat();
        Aim.Add(Q);
        Level.Add(0);
        Desk.Place(int32(F.Kind), F.At, F.Aim);
        const bool bBeam = F.Kind == EBoothFixture::Beam || F.Kind == EBoothFixture::Laser ||
                           F.Kind == EBoothFixture::Key || F.Kind == EBoothFixture::Down;
        const int32 N = F.Kind == EBoothFixture::Laser ? 14 : bBeam ? 1 : 0;
        BeamOf.Add(N ? Beams->GetInstanceCount() : -1);
        for (int32 K = 0; K < N; ++K)
            Beams->AddInstance(FTransform(Q, F.At, FVector(0.001f)));
        Flares->AddInstance(FTransform(Q, F.At, FVector(0.001f)));
        SpotOf.Add(F.Kind == EBoothFixture::Beam ? Spots++ : -1);
        if (bMeshes)
        {
            const bool bShow = F.bHead && F.Kind != EBoothFixture::Laser && F.Kind != EBoothFixture::Strobe;
            const FVector S(bShow ? 1.f : 0.0001f);
            Bases->AddInstance(FTransform(FQuat::Identity, F.At + FVector(0, 0, 48), S));
            Yokes->AddInstance(FTransform(FQuat::Identity, F.At + FVector(0, 0, 28), S)); // F.At is the tilt axis
            Heads->AddInstance(FTransform(Q, F.At, S));
        }
        int32 L = -1;
        if (F.bRealLight)
        {
            USpotLightComponent* S = NewObject<USpotLightComponent>(this);
            S->SetupAttachment(RootComponent);
            S->SetMobility(EComponentMobility::Movable);
            S->IntensityUnits = ELightUnits::Candelas;
            const bool bKey = F.Kind == EBoothFixture::Key, bWash = F.Kind == EBoothFixture::Wash,
                       bStrobe = F.Kind == EBoothFixture::Strobe;
            S->SetOuterConeAngle(bStrobe ? 70 : bWash ? 38 : bKey ? 15 : 8);
            S->SetInnerConeAngle(bStrobe ? 30 : bWash ? 14 : bKey ? 7 : 4);
            S->SetAttenuationRadius(2600);
            S->SetIntensity(0);
            S->SetCastShadows(bKey || (bWash && F.At.X < 0));
            S->SetVolumetricScatteringIntensity(bStrobe ? 2.5f
                                                : bWash ? 4.6f * (F.At.X > 600   ? .3f
                                                                  : F.At.Z < 250 ? .4f
                                                                                 : 1.f)
                                                        : 0.6f);
            S->RegisterComponent();
            S->SetWorldLocationAndRotation(F.At, Q);
            L = Lights.Add(S); // the crowd casts no shadows, and the two far lamps cost more than they show. The
                               // number before it: how much of the light stays hanging in the haze. A white hit has
                               // to light the air, not only the people
        }
        LightOf.Add(L);
    }
    for (int32 I = 0; I < Spots; ++I)
        Flares->AddInstance(FTransform(FQuat::Identity, FVector::ZeroVector, FVector(0.001f)));
    Desk.Sort();
    // Order by physical position, independent of asset import order. The
    // bass answers on both wings and snares can travel across the truss.
    TArray<int32> Row;
    MusicBank.Init(-1, Fixtures.Num());
    for (int32 I = 0; I < Fixtures.Num(); ++I)
        if (SpotOf[I] >= 0)
            Row.Add(I);
    Row.Sort([this](int32 A, int32 B) {
        const FVector& Left = Fixtures[A].At;
        const FVector& Right = Fixtures[B].At;
        if (Left.Y != Right.Y)
            return Left.Y < Right.Y;
        return Left.X != Right.X ? Left.X < Right.X : A < B;
    });
    for (int32 J = 0; J < Row.Num(); ++J)
        MusicBank[Row[J]] = (8 * J + 4) / Row.Num();
}

// The haze keeps part of its last picture, so light would hang in it after the lamps went out. While the lights
// flash it has to let go faster. Costs nothing, the haze only shimmers a bit more
void ABoothShow::Fog(float Keep)
{
    if (Keep == FogWas)
        return;
    if (static IConsoleVariable* V =
            IConsoleManager::Get().FindConsoleVariable(TEXT("r.VolumetricFog.HistoryWeight"));
        V)
    {
        if (FogWas < 0)
            FogOwn = V->GetFloat();
        FogWas = Keep;
        V->Set(Keep, ECVF_SetByCode);
    }
}

void ABoothShow::EndPlay(const EEndPlayReason::Type Why)
{
    Fog(FogOwn);
    Super::EndPlay(Why);
} // back to what the project itself asks for

void ABoothShow::Tick(float Dt)
{
    Super::Tick(Dt);
    Clock += Dt;
    Arc(Dt);
    MoveLamps(Dt);
    ScatterAir();
    Tell();
}

static TAutoConsoleVariable<int32> GBoothMotes(TEXT("Booth.Motes"), 1,
                                               TEXT("Dust in the room light. 0 off, 1 on."));

void ABoothShow::ScatterAir()
{
    if (!Motes)
        return;
    const APlayerCameraManager* Eye = UGameplayStatics::GetPlayerCameraManager(this, 0);
    if (!Eye || Now.bBlack || Now.bCalm || !GBoothMotes.GetValueOnGameThread())
    {
        if (Motes->IsVisible())
            Motes->SetVisibility(false);
        return;
    }

    const FVector Cam = Eye->GetCameraLocation();
    const float FillPeak = FMath::Max3(RoomColor.R, RoomColor.G, RoomColor.B);
    const float Bounce = FMath::Min(.022f, .014f / FMath::Max(.01f, FillPeak));
    const FLinearColor Backlight = RoomColor * (Bounce * BoothAir::Ramp(FillPeak * 3.f - .24f));
    uint32 Active = 0;
    for (int32 I = 0; I < BoothAir::Count; ++I)
    {
        const BoothAir::FMote P = BoothAir::At(AirSeed + 17u * I, Clock, OpenAir);
        if (P.Fade <= 0.f)
            continue;
        const FVector At = AirOrigin + FVector(P.X, P.Y, P.Z), To = Cam - At;
        const float Distance = float(To.Size());
        const float Fade = P.Fade * BoothAir::DistanceFade(Distance);
        if (Fade <= 0.f)
            continue;
        // The garden uses the sky and bounced light. Other rooms also sample
        // the cones built this frame by their own moving heads.
        FLinearColor Lit = Backlight;
        for (const FRay& Ray : Rays)
        {
            const FVector V = At - Ray.At;
            const double Along = V | Ray.Dir;
            const float Weight =
                BoothAir::Scatter(float(Along), Ray.Long, Ray.Wide, float((V - Ray.Dir * Along).SizeSquared()));
            Lit += Ray.Light * (.22f * Weight);
        }
        const float Peak = FMath::Max3(Lit.R, Lit.G, Lit.B);
        const float Power = Fade / (1.f + 9.f * Peak);
        if (Peak * Power < .001f)
            continue;
        Active |= 1u << I;
        // The bright centre of the existing additive material covers about a
        // tenth of its card. Limit its angular size as the camera approaches.
        const float D = FMath::Min(P.Diameter, Distance * .018f);
        Motes->UpdateInstanceTransform(I, FTransform(To.ToOrientationQuat(), At, FVector(1, D, D)), true, false,
                                       true);
        const float Color[] = {Lit.R * Power, Lit.G * Power, Lit.B * Power, 0.f};
        Motes->SetCustomData(I, MakeArrayView(Color, 4), false);
    }
    for (uint32 Retired = VisibleMotes & ~Active; Retired; Retired &= Retired - 1)
    {
        const float Off[] = {0.f, 0.f, 0.f, 0.f};
        Motes->SetCustomData(FMath::CountTrailingZeros(Retired), MakeArrayView(Off, 4), false);
    }
    if (Motes->IsVisible() != (Active != 0))
        Motes->SetVisibility(Active != 0);
    if (Active)
        Motes->MarkRenderStateDirty();
    VisibleMotes = Active;
}

void ABoothShow::SongLamp(int32 Fixture, float& Lens, FLinearColor& Glass, float& Shaft, FLinearColor& Tint,
                          bool bNarrow) const
{
    if (Now.bBlack || !MusicBank.IsValidIndex(Fixture) || MusicBank[Fixture] < 0)
        return;
    const auto& Hit = Accents.Bank[MusicBank[Fixture]];
    if (Hit.Bass + Hit.Snare < .003f)
        return;
    // More contrast for isolated notes during the build. Only the glass
    // and narrow shafts carry these faster changes. Keep the venue colour.
    const float Lift = Now.Stage == FBoothLights::Build || Now.Stage == FBoothLights::Break ? 1.f
                       : Now.bDrop                                                          ? .69f
                                                                                            : .84f;
    const float Weight = Hit.Snare / (Hit.Snare + Hit.Bass);
    const FLinearColor Hue = FMath::Lerp(FLinearColor(1, .66f, .27f), FLinearColor(.61f, .85f, 1), Weight);
    const FLinearColor Accent = FMath::Lerp(Glass, Hue, .64f);
    const auto Add = [&](float& LevelNow, FLinearColor& Color, float Amount) {
        const float Extra = Amount * Lift / (1.f + .46f * LevelNow);
        LevelNow += Extra;
        Color = FMath::Lerp(Color, Accent, Extra / LevelNow);
    };
    Add(Lens, Glass, FMath::Max(.64f * Hit.Bass, .78f * Hit.Snare));
    if (bNarrow)
        Add(Shaft, Tint, FMath::Max(.34f * Hit.Bass, .24f * Hit.Snare));
}

void ABoothShow::SongBulb(int32 Bank, float& Lens, FLinearColor& Glass) const
{
    if (Now.bBlack)
        return;
    const auto& Hit = Accents.Bank[Bank];
    const float Extra = FMath::Max(.36f * Hit.Bass, .51f * Hit.Snare) / (1.f + Lens);
    if (Extra < .003f)
        return;
    Lens += Extra;
    const FLinearColor Tungsten = Hit.Bass > Hit.Snare ? FLinearColor(1, .48f, .12f) : FLinearColor(1, .87f, .61f);
    Glass = FMath::Lerp(Glass, Tungsten, Extra / Lens);
}

void ABoothShow::RollLamp(int32 Number, float& LevelNow, FLinearColor& Color, float Power) const
{
    if (Power <= 0 || Number < 0 || PadLights.Peak <= 0 || Now.bBlack)
        return;
    const float Hit = PadLights.Bank[Number % 8];
    if (Hit == 0)
        return;
    const FLinearColor Tint = Hit < 0 ? FLinearColor(1.f, .48f, .10f) : FLinearColor(.40f, .79f, 1.f);
    const float Extra = FMath::Abs(Hit) * Power;
    LevelNow += Extra;
    Color = FMath::Lerp(Color, Tint, Extra / LevelNow);
}

void ABoothShow::Arc(float Dt)
{
    const ABoothDeck* Deck = ABoothDeck::Get(this);
    FSongMoment M = Deck ? Deck->Now() : FSongMoment();
    const FBoothSong* Song = Deck ? Deck->Song.Get() : nullptr;
    const float Bps = Song ? FMath::Max(1.f, Song->Bpm / 60.f * Deck->Audio->Deck[Deck->Audio->Lead].Tempo) : 2.1f;
    float Bass =
        Deck ? (Deck->Audio->bMute ? 1.f : Deck->Thump) : 1.f; // muted: the song runs on, and so does the show
#if !UE_BUILD_SHIPPING
    if (GTry.bOn)
    {
        M = TryMoment(Bps, Dt);
        Bass = 1;
    }
#endif
    Desk.Step(M, Bps, Song ? FCrc::StrCrc32(*Song->Id) : 0, Bass, Now.bCalm = bReduceFlashing || !Flashing(),
              Dt); // the same song always gets the same show
    const bool bDrop = Now.bDrop = Desk.Stage == FBoothLights::Drop,
               bBlack = Now.bBlack = Desk.Stage == FBoothLights::Black;
    White = Desk.White;
    PadLights = Deck ? Deck->PadLights : FBoothRollLights::FFrame{};
    Accents = Deck && M.bPlaying && !bBlack ? Deck->SongLights(Now.bCalm) : FBoothAccents{};
#if !UE_BUILD_SHIPPING
    // The silent lighting bench supplies note lanes in place of a deck.
    if (GTry.bOn)
    {
        Accents = {};
        for (const FSongLane* Lane : {&M.Play.Bass, &M.Play.Snare, &M.Play.Roll})
            if (Lane->On())
                for (const FSongNote& N : Lane->Past)
                {
                    const bool bLow = Lane == &M.Play.Bass;
                    const int32 Bank = bLow ? FBoothAccents::Pair(M.Beat - N.Ago) : N.Step;
                    Accents.Light(bLow, Bank, N.Ago / Bps, N.Strong, Now.bCalm);
                }
    }
#endif
    Now.M = M;
    Now.Bps = Bps;
    Now.Stage = Desk.Stage;
    Now.Room = Desk.Room;
    Now.White = White;
    Now.Punch = Desk.Punch;
    Now.Tension = M.Tension;
    Now.Flash = Desk.FlashNow();
    Now.FlashEvery = Desk.FlashEvery();
    Now.bHard = Desk.Hard();
    Now.ToDrop = Desk.Go;
    Now.SinceDrop = M.BeatsSinceDrop;
    Now.Size = Desk.Size;
    Now.Heat = Desk.Heat;
    Now.Scene = Desk.Scene;
    Now.Pair = Desk.Pair;
    Now.SceneName = FBoothLights::Show(Desk.Scene).Name;
    Now.Main = Desk.Main;
    Now.Warm = Desk.Warm;
    Now.Tone = Desk.Tone;
    FBoothLag::Seen[0] = Desk.Room;
    FBoothLag::Seen[1] = White;
    FBoothLag::Seen[2] = Desk.Punch;
#if !UE_BUILD_SHIPPING
    if (StageWas != int32(Desk.Stage))
    {
        static const TCHAR* Names[] = {TEXT("idle"),  TEXT("groove"), TEXT("break"),
                                       TEXT("build"), TEXT("black"),  TEXT("DROP")};
        UE_LOG(LogBooth, Display, TEXT("lights: %s at beat %.2f, %.2f to the drop, size %.2f, colours %d%s%s"),
               Names[int32(Desk.Stage)], M.Beat, M.BeatsToDrop, Desk.Size, Desk.Pair, bDrop ? TEXT(", ") : TEXT(""),
               bDrop ? FBoothLights::Show(Desk.Scene).Name : TEXT(""));
    }
#endif
    StageWas = int32(Desk.Stage);
    Fog(Desk.bSnap || bBlack || Desk.Stage == FBoothLights::Build || (bDrop && M.BeatsSinceDrop < 16)
            ? FMath::Min(.4f, FogOwn)
            : FogOwn);
    const FLinearColor Cream(1.f, 0.93f, 0.85f);
    RoomColor = Desk.Main * Desk.Room + Cream * White * 0.9f;
    if (Fill)
    {
        Fill->SetLightColor(FMath::Lerp(Desk.Main, Cream, White));
        Fill->SetIntensity(FillBase * FillPower * FMath::Clamp(.04f + 1.5f * Desk.Room + 1.6f * White, 0.f, 2.2f));
        Fill->SetVolumetricScatteringIntensity(3 * White);
    } // it leaves the haze alone, except on a white hit: then the air itself lights up. Black gear and shiny lids
      // mirror this light, so it has to go out with the rest
}

void ABoothShow::MoveLamps(float Dt)
{
    const FVector Cam = UGameplayStatics::GetPlayerCameraManager(this, 0)
                            ? UGameplayStatics::GetPlayerCameraManager(this, 0)->GetCameraLocation()
                            : FVector::ZeroVector;

    const float T = Now.M.bPlaying ? Now.M.Beat : Clock * 0.7f;
    Rays.Reset();
    for (int32 I = 0; I < Fixtures.Num(); ++I)
    {
        const FBoothFixture& F = Fixtures[I];
        const FLampNow Do = Desk.Lamp(I);
        const FLinearColor C = Do.Color;
        const bool bStrobe = F.Kind == EBoothFixture::Strobe, bWash = F.Kind == EBoothFixture::Wash,
                   bLaser = F.Kind == EBoothFixture::Laser, bKey = F.Kind == EBoothFixture::Key,
                   bDown = F.Kind == EBoothFixture::Down, bB = F.Kind == EBoothFixture::Beam;
        FVector Dir = (Do.To - F.At).GetSafeNormal();
        if (Do.Pan != 0 || Do.Tilt != 0)
            Dir = FRotationMatrix(Dir.Rotation()).TransformVector(FRotator(Do.Tilt, Do.Pan, 0).Vector());
        if (bLaser)
            Dir = FRotationMatrix(Dir.Rotation())
                      .TransformVector(FRotator(9 * FMath::Sin(T * PI / 8), 0, 0).Vector());
        Aim[I] = FQuat::Slerp(Aim[I], Dir.ToOrientationQuat(), FMath::Min(1.f, Dt * Do.Speed));
        Dir = Aim[I].GetForwardVector();
        Level[I] = Do.Level > Level[I] || Do.bSnap ? Do.Level
                                                   : FMath::Lerp(Level[I], Do.Level, FMath::Min(1.f, Dt * 12.f));
        const float Lv =
            Level[I]; // on at once, in the same picture as the beat. Off softly, unless it has to be hard
        float Lens = Lv, Shaft = Lv;
        FLinearColor Glass = C, RayTint = C;
        if (bB)
            SongLamp(I, Lens, Glass, Shaft, RayTint);
        if (!Now.bBlack && SpotOf[I] >= 0 && PadLights.Peak > 0)
        {
            RollLamp(SpotOf[I], Lens, Glass, .84f);
            RollLamp(SpotOf[I], Shaft, RayTint, .18f);
        }
        if (BeamOf[I] >= 0)
        {
            const int32 N = bLaser ? 14 : 1;
            for (int32 K = 0; K < N; ++K)
            {
                FVector D = Dir;
                if (bLaser)
                {
                    const float Fan = (K - (N - 1) / 2.f) * 5.2f * (0.75f + 0.25f * FMath::Sin(T * PI / 16));
                    D = FRotationMatrix(Aim[I].Rotator()).TransformVector(FRotator(0, Fan, 0).Vector());
                }
                float Long = 1900;
                if (D.Z < -0.02f)
                    Long = FMath::Min(Long, (F.At.Z + 48) / -D.Z);
                const float R = (bLaser  ? 2.4f
                                 : bKey  ? Long * 0.13f
                                 : bDown ? 10.f + Long * 0.015f
                                         : 9.f + Long * 0.0125f) *
                                Do.Zoom,
                            P = Shaft * BeamPower *
                                (bLaser  ? 2.2f
                                 : bKey  ? 0.03f
                                 : bDown ? 0.42f
                                         : 0.62f);
                Beams->UpdateInstanceTransform(BeamOf[I] + K,
                                               FTransform(D.ToOrientationQuat(), F.At + D * (bLaser ? 0 : 16),
                                                          P > 0.004f ? FVector(Long, R, R) : FVector(0.001f)),
                                               true, false, true);
                const float Data[5] = {RayTint.R * P, RayTint.G * P, RayTint.B * P, float(I * 7 + K) * 0.137f,
                                       bLaser ? 1.f : 0.f};
                Beams->SetCustomData(BeamOf[I] + K, MakeArrayView(Data, 5), false);
                if (P > .05f && !bKey && !bLaser)
                    Rays.Add({F.At, D, Long, R, RayTint * P});
            }
        }
        // a flare on the lens that blooms when the lamp points at you
        const FVector To = (Cam - F.At).GetSafeNormal();
        const float Face = FMath::Pow(FMath::Max(0.f, Dir | To), bWash || bStrobe ? 2.f : 24.f);
        const float S = bWash ? (F.bHead ? 0.05f * Lens : 0.f)
                              : Lens * ((bB                 ? 1.0f
                                         : bDown || bStrobe ? 0.45f
                                                            : 0.10f) +
                                        1.4f * Face),
                    Size = bStrobe ? 30.f + 90.f * FMath::Sqrt(S) * (.45f + Face)
                                   : (bB ? 82.f : 14.f) + 110.f * FMath::Sqrt(S) * (bB ? Face : 0.25f + Face);
        // The imported single-sided M_Flare card shows its -X face. Turn
        // only the lens cards around, leaving floor hits and strobes alone.
        // MovingHeadHead's front rim sits 25 cm from the tilt axis.
        const bool bLens = F.bHead && (bB || bDown);
        const float GlassPower = bLens ? BoothOptics::IslandCore.Emit(S * 2.65f, Now.bBlack, Now.bCalm) : S * 6.f;
        const float Diameter = bLens ? Size * .68f : Size;
        const FVector Centre = bLens ? F.At + Dir * 26 + To * 2 : F.At + Dir * 17;
        Flares->UpdateInstanceTransform(I,
                                        FTransform((bLens ? -To : To).ToOrientationQuat(), Centre,
                                                   S > .003f ? FVector(1, Diameter, Diameter) : FVector(.001f)),
                                        true, false, true);
        const float FD[4] = {Glass.R * GlassPower, Glass.G * GlassPower, Glass.B * GlassPower, 0};
        Flares->SetCustomData(I, MakeArrayView(FD, 4), false);
        if (SpotOf[I] >= 0) // and where the beam lands on the heads: small and very bright, with dark in between
        {
            const float Far = Dir.Z < -.05f ? (F.At.Z - 118) / -Dir.Z : 0;
            const FVector Hit = F.At + Dir * Far;
            const bool bLands = Far > 0 && Far < 1900 && !(Hit.X > -170 && Hit.X < 130 && FMath::Abs(Hit.Y) < 340);
            const float G = bLands ? Lv * (.75f + .25f * FMath::Sin(Hit.X * .11f) * FMath::Sin(Hit.Y * .13f)) : 0;
            const FVector ToEye = (Cam - Hit).GetSafeNormal();
            Flares->UpdateInstanceTransform(
                Fixtures.Num() + SpotOf[I],
                FTransform(ToEye.ToOrientationQuat(), Hit,
                           G > .003f ? FVector(1, 92 * Do.Zoom, 58 * Do.Zoom) : FVector(0.001f)),
                true, false, true);
            const float SD[4] = {C.R * G * 5, C.G * G * 5, C.B * G * 5, 0};
            Flares->SetCustomData(Fixtures.Num() + SpotOf[I], MakeArrayView(SD, 4), false);
        }
        if (Heads && F.bHead)
        {
            const FRotator R = Dir.Rotation();
            Yokes->UpdateInstanceTransform(I,
                                           FTransform(FRotator(0, R.Yaw, 0), F.At + FVector(0, 0, 28),
                                                      Yokes->PerInstanceSMData[I].Transform.GetScaleVector()),
                                           true, false, true);
            Heads->UpdateInstanceTransform(
                I, FTransform(Aim[I], F.At, Heads->PerInstanceSMData[I].Transform.GetScaleVector()), true, false,
                true);
        }
        if (LightOf[I] >= 0)
        {
            USpotLightComponent* L = Lights[LightOf[I]];
            L->SetWorldRotation(Aim[I]);
            L->SetLightColor(C);
            L->SetIntensity(Lv * LightPower *
                            (bKey      ? 40.f
                             : bWash   ? (F.At.X < 0     ? 80.f
                                          : F.At.Z < 250 ? 120.f
                                                         : 420.f)
                             : bStrobe ? 380.f
                                       : 1700.f));
        } // the two washes at the far end draw the bright edge round heads and hands, so they are the strong ones.
          // The two behind the DJ light faces
    }
    Beams->MarkRenderStateDirty();
    Flares->MarkRenderStateDirty();
    if (Heads)
    {
        Yokes->MarkRenderStateDirty();
        Heads->MarkRenderStateDirty();
    }
}

void ABoothShow::Tell()
{
    if (!Board)
        return;
    const FSongMoment& M = Now.M;
    const ABoothDeck* Deck = ABoothDeck::Get(this);
    const auto Put = [this](const TCHAR* Name, const FLinearColor& V) {
        UKismetMaterialLibrary::SetVectorParameterValue(this, Board, Name, V);
    };
    Put(TEXT("Room"), RoomColor);
    Put(TEXT("Tone"), Desk.Tone);
    if (Deck)
        Put(TEXT("Meter"), Deck->Meters);
    Put(TEXT("Song"), FLinearColor(M.Beat, M.Low, M.High, M.Hype));
    Put(TEXT("Prev"), FLinearColor(FMath::Abs(M.Beat - PrevBeat) > 1 ? M.Beat : PrevBeat, 0, 0, 0));
    PrevBeat = M.Beat;
    Put(TEXT("Look"), FLinearColor(Desk.Room, White, Now.bDrop ? 1 : 0,
                                   Now.bBlack                          ? 0.f
                                   : Desk.Stage == FBoothLights::Build ? .15f
                                   : Desk.Stage == FBoothLights::Break ? .25f
                                                                       : 1.f));
    if (bCeil)
        Put(TEXT("Ceil"), Desk.Ceil);
    if (bBars)
        Put(TEXT("Bars"), Desk.Bars);
}

// ---------------------------------------------------------------- the sound of the jet
bool UHissAudio::Init(int32& SampleRate)
{
    NumChannels = 2;
    Rate = SampleRate;
    return true;
}

int32 UHissAudio::OnGenerateAudio(float* Out, int32 Num)
{
    const FBooth8D::FHead Head;
    for (int32 C = 0; C < 2; ++C)
        Jet[C].Aim(Head.To(Where[C]), .9f, Num / 2, Rate); // 8D: one jet from each side
    const bool bAround = FBooth8D::Mode != 0;
    const bool bGo = bOpen;
    const float Close = Near;
    const int32 S = Shots;
    if (S != Seen)
    {
        Seen = S;
        Thump = 1;
        ThumpPhase = 0;
    }
    for (int32 I = 0; I + 1 < Num; I += 2)
    {
        Env += ((bGo ? 1.f : 0.f) - Env) *
               (bGo ? 0.0016f : 0.00006f); // opens in about 15 ms, trails off over half a second
        Thump *= 0.9998f;
        ThumpPhase += (42.f + 75.f * Thump) / Rate;
        const float Kick = FMath::Sin(2 * PI * ThumpPhase) * Thump * .25f;
        Crackle += ((Noise() > 0.9994f ? 1.f : 0.f) - Crackle) * 0.02f;
        const float Rough = 0.86f + 0.14f * FMath::Sin(ThumpPhase * 3.1f) + Crackle;
        float Ear[2] = {}, Raw[2];
        for (int32 C = 0; C < 2; ++C)
        {
            const float N = Noise();
            Lp[C] += (N - Lp[C]) * (0.30f + 0.45f * Env);
            Hp[C] += (Lp[C] - Hp[C]) * 0.045f;
            Body[C] += (N - Body[C]) * 0.02f;
            const float X = (Lp[C] - Hp[C]) * 0.50f + Body[C] * 5.f;
            Raw[C] = X * Env * Env * Rough * (.85f + .4f * Thump);
            Jet[C].Add(Raw[C], Ear[0], Ear[1]);
        }
        for (int32 C = 0; C < 2; ++C)
            Out[I + C] = FMath::Tanh(
                ((bAround ? Ear[C] : Raw[C]) + Kick) * Close *
                .18f); // about 11 dB under the music at a drop: you hear it go, it never covers the song
    }
    Tipsy.Run(Out, Num, Rate);
    return Num;
}

// ---------------------------------------------------------------- CO2
ASmokeCannon::ASmokeCannon()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    Hiss = CreateDefaultSubobject<UHissAudio>(TEXT("Hiss"));
    Hiss->SetupAttachment(RootComponent);
    Hiss->bAllowSpatialization = false;
    Hiss->bAutoActivate = false;
    Nozzles = {FVector(330, -590, 420), FVector(330, 590, 420), FVector(820, -640, 440), FVector(820, 640, 440)};
}

void ASmokeCannon::BeginPlay()
{
    Super::BeginPlay();
    const FName Venue(*UGameplayStatics::GetCurrentLevelName(this));
    if (Venue == TEXT("Loft"))
    {
        SetActorTickEnabled(false);
        return;
    }
    const bool bHall = Venue == TEXT("Orrery"), bIslandCore = Venue == TEXT("IslandCore");
    bAutoJet = bHall || bIslandCore || Venue == TEXT("Fugue") || Venue == TEXT("Wyrd");
    // Front edge, lip height, rise and throw for the different stages.
    // A low roof needs a shorter roll-out.
    FBoothFrontBank& Bank = Cloud.Front;
    if (bIslandCore)
        Bank = {155, 103, 337, 274, 1.f};
    else if (bHall)
    {
        Bank = FBoothFrontBank::Hall();
        // Replace the serialized cluster on one side. Keep the stereo
        // hiss at the same two ceiling ports as the visible plumes.
        Nozzles = {FVector(Bank.Lip, -Bank.Wing, Bank.PortZ), FVector(Bank.Lip, Bank.Wing, Bank.PortZ)};
        BlastSeconds = FMath::Min(BlastSeconds, 1.55f);
    }
    else if (Venue == TEXT("Fugue"))
        Bank = {128, 107, 377, 306, 1.f};
    else if (Venue == TEXT("Wyrd"))
        Bank = {125, 91, 293, 254, .88f};
    // The engine supports 32 volumes per view by default. Use at most 22
    // and reuse every component. No lights or shadow maps are added.
    Plume.Reserve(Bank.Cells());
    for (int32 I = 0; I < Bank.Cells(); ++I)
    {
        ULocalFogVolumeComponent* V = NewObject<ULocalFogVolumeComponent>(this);
        V->SetupAttachment(GetRootComponent());
        V->SetMobility(EComponentMobility::Movable);
        V->SetVisibility(false);
        V->FogAlbedo = FLinearColor(.91f, .94f, .98f);
        V->FogPhaseG = .18f;
        V->FogStartDistance = 175.f;
        // UE combines radial and height coverage multiplicatively. A zero
        // height density would erase even a thick radial core.
        V->HeightFogFalloff = 1.f;
        V->HeightFogExtinction = 1.8f;
        V->RegisterComponent();
        Plume.Add(V);
    }
    // Start from the map's tuning so live changes from Booth.Smoke still work.
    Cloud.Thick = Thick;
    Cloud.Girth = Girth;
    Cloud.Fade = Fade;
    Cloud.Body = Body;
    Cloud.Apart = Apart;
    Cloud.Stay = Stay;
    Cloud.Lane = Lane;
    Cloud.Thicken(bHall, bIslandCore);
    Lane = Cloud.Lane;
    Thick = Cloud.Thick;
    Girth = Cloud.Girth;
    Fade = Cloud.Fade;
    Body = Cloud.Body;
    Apart = Cloud.Apart;
    Stay = Cloud.Stay;
    Cards = Cards3D(this, TEXT("Cards"), TEXT("/Game/Fx/Card/StaticMeshes/Card.Card"),
                    TEXT("/Game/Fx/M_Puff.M_Puff"), 6);
    Cards->SetTranslucentSortPriority(10);
    for (int32 C = 0; C < 2 && C < Nozzles.Num(); ++C)
        Hiss->Where[C] = FVector3f(Nozzles[C]);
    Hiss->Start();
    if (ABoothPlayer* P = Cast<ABoothPlayer>(UGameplayStatics::GetPlayerPawn(this, 0)))
        P->OnSmoke.AddDynamic(this, &ASmokeCannon::Fire);
    else
        GetWorldTimerManager().SetTimerForNextTick([this] {
            if (ABoothPlayer* Q = Cast<ABoothPlayer>(UGameplayStatics::GetPlayerPawn(this, 0)))
                Q->OnSmoke.AddDynamic(this, &ASmokeCannon::Fire);
        });
}

void ASmokeCannon::Fire()
{
    Blast(false);
}

void ASmokeCannon::Blast(bool bDownbeat)
{
    // A tap shortly before the drop must not lock out its burst. Treat
    // simultaneous taps and downbeats as one valve opening.
    if (!Cards || SinceFired < (bDownbeat ? .20f : BlastSeconds + .4f))
        return;
    if (const ABoothShow* Show = ABoothShow::Get(this))
        if (!Show->bSmoke)
            return; // this club has none
    SinceFired = 0;
    Hiss->Shots = Hiss->Shots + 1;
    UE_LOG(LogBooth, Display, TEXT("CO2 fired"));
}

void ASmokeCannon::UpdatePlume(const FVector& Cam)
{
    bHasPlume = false;
    for (int32 I = 0; I < Plume.Num(); ++I)
    {
        ULocalFogVolumeComponent* V = Plume[I];
        const FBoothFrontBank::FCell C = Cloud.Front.Sample(I, SinceFired, BlastSeconds, Cam);
        // Constant-density transform updates use the engine's fast proxy
        // path. Quantize changes to extinction during opening and release.
        const float Density = FMath::RoundToFloat(C.Density * 24.f) / 24.f;
        if (Density <= 0.f)
        {
            if (V->IsVisible())
                V->SetVisibility(false);
            continue;
        }
        V->SetWorldTransform(
            FTransform(FQuat::Identity, C.At, FVector(C.Radius / ULocalFogVolumeComponent::GetBaseVolumeSize())));
        if (V->RadialFogExtinction != Density)
            V->SetRadialFogExtinction(Density);
        if (!V->IsVisible())
            V->SetVisibility(true);
        bHasPlume = true;
    }
}

#if !UE_BUILD_SHIPPING
static TAutoConsoleVariable<int32> GPrismCards(
    TEXT("Booth.PrismCards"), 1, TEXT("Show smoke textures. Set to 0 to inspect only 3D fog volumes."));
#endif

void ASmokeCannon::Tick(float Dt)
{
    Super::Tick(Dt);
    const ABoothShow* Show = ABoothShow::Get(this);
    if (bAutoJet && Show && Show->bSmoke)
    {
        // PostUpdateWork follows the deck and lighting desk and sees this frame's downbeat.
        const FSongMoment& M = Show->SongMoment();
        // A large transport jump cuts the old emission before the new
        // drop can fire. Preserve any simultaneous manual trigger.
        if (DropJet.Seek(M.Beat))
        {
            Cloud.Puffs.Reset();
            Cloud.Owed = 0;
            if (SinceFired > 0)
                SinceFired = 1000.f;
        }
        if (DropJet.Step(M.bPlaying, M.Part == ESongPart::Drop, M.BeatsSinceDrop))
            Blast(true);
    }
    Dt = FMath::Min(Dt, 0.05f);
    SinceFired += Dt;
    Hiss->bOpen = SinceFired < BlastSeconds;
    const APlayerCameraManager* Cm = UGameplayStatics::GetPlayerCameraManager(this, 0);
    const FVector Cam = Cm ? Cm->GetCameraLocation() : FVector::ZeroVector;
    Hiss->Near =
        0.35f + 0.65f * FMath::Clamp(1.55f - FVector::Dist2D(Cam, GetActorLocation() + FVector(20, 0, 0)) / 900.f,
                                     0.f, 1.f);
    Cloud.Thick = Thick;
    Cloud.Fade = Fade;
    Cloud.Body = Body;
    Cloud.Stay = Stay;
    Cloud.Lane = Lane;
    Cloud.Apart = Apart;
    Cloud.Girth = Girth;
    if (bHasPlume || SinceFired < BlastSeconds + 1.75f)
        UpdatePlume(Cam);
    Cloud.Step(Dt, SinceFired, BlastSeconds, Nozzles, Inward, Cam);
    TArray<FSmokePuff>& Puffs = Cloud.Puffs;
    bool bAny = Puffs.Num() > 0;
#if !UE_BUILD_SHIPPING
    bAny &= GPrismCards.GetValueOnGameThread() != 0;
#endif
    if (Cards->IsVisible() != bAny)
        Cards->SetVisibility(bAny);
    if (!bAny)
        return;
    Puffs.Sort([&Cam](const FSmokePuff& A, const FSmokePuff& B) {
        return FVector::DistSquared(A.At, Cam) > FVector::DistSquared(B.At, Cam);
    }); // drawn from far to near
    const FLinearColor Air =
        (Show ? Show->RoomColor : FLinearColor(.5f, .5f, .5f)) * 1.4f + FLinearColor(0.012f, 0.012f, 0.012f);
    while (Cards->GetInstanceCount() < Puffs.Num())
        Cards->AddInstance(FTransform(FQuat::Identity, FVector(0, 0, -5000), FVector(0.001f)));
    for (int32 I = 0; I < Cards->GetInstanceCount(); ++I)
    {
        if (I >= Puffs.Num() || Puffs[I].Show < .003f)
        {
            Cards->UpdateInstanceTransform(I, FTransform(FQuat::Identity, FVector(0, 0, -5000), FVector(0.001f)),
                                           true, false, true);
            continue;
        }
        const FSmokePuff& P = Puffs[I];
        const FVector To = Cam - P.At;
        const FQuat Q = FQuat(To.GetSafeNormal(), FMath::DegreesToRadians(P.Turn)) * To.ToOrientationQuat();
        FLinearColor Lit = Air;
        if (P.bFront)
        {
            // A flash through dense white vapour desaturates the core. Thin
            // fringes still pick up the accent colour and individual rays.
            const float Core = P.bBank ? .54f : .81f;
            const float WhiteCore = (.033f + .20f * FMath::Max3(Air.R, Air.G, Air.B)) * Core;
            Lit = Air * (.46f + .17f * P.Seed) + FLinearColor(.86f, .95f, 1.f) * WhiteCore;
        }
        if (Show)
            for (const ABoothShow::FRay& Ray :
                 Show->Rays) // every beam that goes through a puff lights it up, in its own colour
            {
                const FVector V = P.At - Ray.At;
                const double Along = V | Ray.Dir;
                if (Along < 0 || Along > Ray.Long)
                    continue;
                const float Wide = Ray.Wide + P.Wide * .38f,
                            Off = (V - Ray.Dir * Along).SizeSquared() / (Wide * Wide);
                if (Off < 4)
                    Lit += Ray.Light *
                           ((P.bFront ? .38f : .9f) * Catch * FMath::Exp(-Off * 1.6f) *
                            (.35f + .65f * FMath::Min(1.f, 90 / P.Wide))); // the bigger the puff, the smaller the
                                                                           // part of it that is lit
            }
        const float Most = Lit.GetMax() / FMath::Max(.01f, Bright);
        Lit *= 1 / FMath::Pow(1 + Most * Most * Most * Most,
                              .25f); // under the limit as it is, above it only the limit, same colour
        Cards->UpdateInstanceTransform(I, FTransform(Q, P.At, FVector(1, P.Wide, P.bFront ? P.Height : P.Wide)),
                                       true, false, true);
        const float D[6] = {Lit.R, Lit.G, Lit.B, P.Show, P.Age / P.Life * 0.98f, P.Seed};
        Cards->SetCustomData(I, MakeArrayView(D, 6), false);
    }
    Cards->MarkRenderStateDirty();
}

// Tuning in the running game. Without words it tells what is set, "fire" sets it off
static FAutoConsoleCommandWithWorldAndArgs GSmokeCmd(
    TEXT("Booth.Smoke"),
    TEXT("Booth.Smoke [thick|body|stay|fade|lane|apart|inward|girth|bright|catch|blast <number>] ... [fire]"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
        for (TActorIterator<ASmokeCannon> C(W); C; ++C)
        {
            const TPair<const TCHAR*, float*> All[] = {
                {TEXT("thick"), &C->Thick},   {TEXT("body"), &C->Body},         {TEXT("stay"), &C->Stay},
                {TEXT("fade"), &C->Fade},     {TEXT("lane"), &C->Lane},         {TEXT("apart"), &C->Apart},
                {TEXT("inward"), &C->Inward}, {TEXT("girth"), &C->Girth},       {TEXT("bright"), &C->Bright},
                {TEXT("catch"), &C->Catch},   {TEXT("blast"), &C->BlastSeconds}};
            FString Now;
            for (const auto& P : All)
            {
                for (int32 I = 0; I + 1 < A.Num(); ++I)
                    if (A[I] == P.Key)
                        *P.Value = FMath::Max(P.Value == &C->Apart || P.Value == &C->Inward ? -1000.f : .01f,
                                              FCString::Atof(*A[I + 1]));
                Now += FString::Printf(TEXT(" %s %.2f"), P.Key, *P.Value);
            }
            if (A.Contains(TEXT("fire")))
                C->Fire();
            UE_LOG(LogBooth, Display, TEXT("Booth.Smoke%s"), *Now);
        }
    }));
