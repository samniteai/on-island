#include "BoothShots.h"
#if PLATFORM_MAC
#include "IslandPointer.h"
#endif
#include "BoothVenues.h"
#include "BoothCrowd.h"
#include "BoothMenu.h"
#include "BoothMidi.h"
#include "BoothScreens.h"
#include "Framework/Application/SlateApplication.h"
#include "BoothDeck.h"
#include "BoothFx.h"
#include "BoothIntro.h"
#include "BoothPlayer.h"
#include "BoothWobble.h"
#include "IslandCore.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "CanvasItem.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "Fonts/CompositeFont.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "ImageUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
    UStaticMesh* Model(const TCHAR* N)
    {
        return LoadObject<UStaticMesh>(nullptr,
                                       *FString::Printf(TEXT("/Game/Shots/%s/StaticMeshes/%s.%s"), N, N, N));
    }

    const FTransform Gone(FQuat::Identity, FVector(0, 0, -5000), FVector(.001f));
    const FVector TrayOffer(0, 40, 110.6f),
        TrayHigh(-32, 14.5f, 144.8f); // where a tray sits on the hands, from blender/out/crowd/bodies.json
    // a bottle in a hostess's hands, in her own space (she faces +Y): standing on her palm, and tipped 25 degrees
    // past level with its mouth over your glass
    const FTransform BottleShow(FQuat(FRotator(0, 90, 0)), FVector(0, 34.5f, 112.2f)),
        BottlePour(FRotationMatrix::MakeFromZX(FVector(0, .9063f, -.4226f), FVector(0, .4226f, .9063f)).ToQuat(),
                   FVector(0, 30, 150));
    const FVector SparkTip(2.95f, 0, 13); // the sparkler's tip, from the bottle's mouth
    constexpr float
        PourFrom = .95f,
        PourTo = 1.75f,
        Drinks = 1.45f; // seconds: the stream runs, then the drinking part starts this much later than the reach

    float Ease(float A, float B, float T)
    {
        return FMath::SmoothStep(A, B, T);
    }

    FVector Seat(int32 I)
    {
        return I == 0 ? FVector(0, 0, 1.3f)
                      : FVector(10.6f * FMath::Cos(I * PI / 3), 10.6f * FMath::Sin(I * PI / 3), 1.3f);
    } // seven glasses on a tray

    float Hash(float X)
    {
        return FMath::Frac(FMath::Sin(X * 127.1f) * 43758.547f);
    }
}

bool UShotAudio::LoadAll(const FString& Folder)
{
    static const TCHAR* N[Clips] = {TEXT("shot_cork"), TEXT("shot_pour"),  TEXT("shot_clink"),
                                    TEXT("shot_gulp"), TEXT("shot_thunk"), TEXT("whoosh")};
    FString E;
    bool bOk = true;
    if (!Scanner.LoadWav(Folder / TEXT("laser.wav"), E) || Scanner.Channels != 2)
    {
        Scanner.Pcm.Reset();
        UE_LOG(LogBooth, Warning, TEXT("Optional laser sweep unavailable"));
    }
    for (int32 I = 0; I < Clips; ++I)
        bOk &= Clip[I].LoadWav(Folder / N[I] + TEXT(".wav"), E);
    return bOk;
}

int32 UShotAudio::OnGenerateAudio(float* Out, int32 Num)
{
    FMemory::Memzero(Out, Num * sizeof(float));
    const FBooth8D::FHead Head;
    Table.Aim(Head.To(Where), .85f, Num / 2, Rate);
    const bool bAround = FBooth8D::Mode != 0;
    TArray<float, TInlineAllocator<2048>> There;
    There.SetNumZeroed(Num / 2);
    for (int32 C = 0; C < Clips; ++C)
    {
        if (Seen[C] != Asked[C])
        {
            Seen[C] = Asked[C];
            At[C] = 0;
        }
        const int64 N = Clip[C].Pcm.Num() / 2;
        if (At[C] < 0)
            continue;
        const int16* P = Clip[C].Pcm.GetData();
        for (int32 I = 0; I + 1 < Num && At[C] < N; I += 2, ++At[C])
        {
            if (bAround && C != 3 && C < 5)
            {
                There[I / 2] += (P[At[C] * 2] + P[At[C] * 2 + 1]) / 65536.f;
                continue;
            }
            Out[I] += P[At[C] * 2] / 32768.f;
            Out[I + 1] += P[At[C] * 2 + 1] / 32768.f;
        }
        if (At[C] >= N)
            At[C] = -1;
    }
    if (bAround)
        for (int32 I = 0; I + 1 < Num; I += 2)
            Table.Add(There[I / 2], Out[I],
                      Out[I + 1]); // cork, pour and glass come from the table; the gulp is in your own head
    // The scanner recording already contains its stereo travel and full decay.
    // Keep the second pass softer and pan it in the opposite direction.
    const int64 Frames = Scanner.Pcm.Num() / 2;
    for (int32 Pass = 0; Pass < 2 && Frames > 1; ++Pass)
    {
        const int32 Serial = Scan[Pass].load();
        double& Pos = Cursor[Pass];
        if (Scanned[Pass] != Serial)
        {
            Scanned[Pass] = Serial;
            Pos = 0.;
        }
        if (Pos < 0.)
            continue;
        const double Step = double(Scanner.SampleRate) / Rate * (Pass ? 1.08 : 1.);
        const float Gain = (Pass ? .30f : .40f) / 32768.f;
        for (int32 I = 0; I + 1 < Num && Pos < Frames - 1; I += 2, Pos += Step)
        {
            const int64 F = int64(Pos);
            const int16* Data = Scanner.Pcm.GetData() + 2 * F;
            for (int32 Channel = 0; Channel < 2; ++Channel)
            {
                const int32 Side = Channel ^ Pass;
                Out[I + Channel] += Gain * FMath::Lerp(float(Data[Side]), float(Data[Side + 2]), float(Pos - F));
            }
        }
        if (Pos >= Frames - 1)
            Pos = -1.;
    }
    return Num;
}

AShotsTable::AShotsTable()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    Sound = CreateDefaultSubobject<UShotAudio>(TEXT("Sound"));
    Sound->SetupAttachment(RootComponent);
    Sound->bAllowSpatialization = false;
    Sound->bAutoActivate = false;
    Post = CreateDefaultSubobject<UPostProcessComponent>(TEXT("Post"));
    Post->SetupAttachment(RootComponent);
    Post->bUnbound = true;
    Post->Priority = 6;
    Glow = CreateDefaultSubobject<UPointLightComponent>(TEXT("Glow"));
    Glow->SetupAttachment(RootComponent);
    Glow->SetRelativeLocation(FVector(30, 0, 178));
    Glow->SetCastShadows(false);
    Glow->SetAttenuationRadius(310);
    Glow->SetLightColor(FLinearColor(1, .62f, .30f));
    Glow->SetIntensityUnits(ELightUnits::Candelas);
    Glow->SetIntensity(3);
    Glow->SetSourceRadius(12);
    Arm = CreateDefaultSubobject<USceneComponent>(TEXT("Arm"));
    Arm->SetupAttachment(RootComponent);
}

AShotsTable* AShotsTable::Get(const UObject* Ctx)
{
    UWorld* W = Ctx ? Ctx->GetWorld() : nullptr;
    if (!W)
        return nullptr;
    TActorIterator<AShotsTable> It(W);
    return It ? *It : nullptr;
}

UStaticMeshComponent* AShotsTable::Thing(const TCHAR* Name, USceneComponent* To, UMaterialInterface* Skin)
{
    UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
    C->SetMobility(EComponentMobility::Movable);
    if (UStaticMesh* M = Model(Name))
        C->SetStaticMesh(M);
    else
        UE_LOG(LogBooth, Warning, TEXT("no model %s"), Name);
    if (Skin)
        C->SetMaterial(0, Skin);
    C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    C->SetCastShadow(false);
    C->SetupAttachment(To ? To : RootComponent.Get());
    C->RegisterComponent();
    Keep.Add(C);
    return C;
}

UInstancedStaticMeshComponent* AShotsTable::Many(UStaticMesh* M, UMaterialInterface* Skin, int32 Floats)
{
    UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this);
    C->SetMobility(EComponentMobility::Movable);
    C->SetStaticMesh(M);
    if (Skin)
        C->SetMaterial(0, Skin);
    C->NumCustomDataFloats = Floats;
    C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    C->SetCastShadow(false);
    C->SetBoundsScale(1.5f);
    C->SetupAttachment(RootComponent);
    C->RegisterComponent();
    Keep.Add(C);
    return C;
}

void AShotsTable::BeginPlay()
{
    Super::BeginPlay();
    Glow->SetRelativeLocation(LampAt);
    Glow->SetAttenuationRadius(LampReach);
    if (Sound->LoadAll(ABoothDeck::ShipDir() / TEXT("sound")))
        Sound->Start();
    else
        UE_LOG(LogBooth, Warning, TEXT("shots table sounds missing"));
    Liquid[0] = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Mat/MI_Amber.MI_Amber"));
    Liquid[1] = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Mat/MI_Vodka.MI_Vodka"));
    if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Fx/M_Drunk.M_Drunk")))
    {
        Blur = UMaterialInstanceDynamic::Create(M, this);
        Post->AddOrUpdateBlendable(Blur, 0.f);
    }
    int32 N = 0, B = 0;
    const TCHAR* Bottles[2] = {TEXT("TequilaBottle"), TEXT("VodkaBottle")};
    for (const FHostess& H : Girls)
    {
        FGirl G;
        G.Scale = .98f + .012f * (N % 4);
        G.Body = Many(H.Mesh, H.Skin, 13);
        if (H.Skin)
        {
            UMaterialInstanceDynamic* Sk = UMaterialInstanceDynamic::Create(H.Skin, this);
            Sk->SetScalarParameterValue(TEXT("Fill"), 1.9f);
            G.Body->SetMaterial(0, Sk);
        }
        G.Body->AddInstance(FTransform::Identity, true);
        const float Clip = H.Job < 2    ? 17
                           : H.Job == 2 ? 16
                                        : 15,
                    D[13] = {H.Dress.R, H.Dress.G,
                             H.Dress.B, H.Dress.R,
                             H.Dress.G, H.Dress.B,
                             Clip,      H.Job < 2 ? 18 : Clip,
                             1e6f,      float((N * 4) % 16) + .1f,
                             0,         .13f + .117f * N,
                             0};
        G.Body->SetCustomData(0, MakeArrayView(D, 13), true);
        if (H.Skirt)
        {
            G.Skirt = Many(H.Skirt, G.Body->GetMaterial(0), 13);
            G.Skirt->AddInstance(FTransform::Identity, true);
            G.Skirt->SetCustomData(0, MakeArrayView(D, 13), true);
        }
        if (H.Job >= 2)
            G.Tray = Thing(TEXT("ServeTray"), nullptr);
        if (H.Job <= 2)
        {
            G.Bottle = Thing(Bottles[H.Job < 2 ? H.Job : B++ % 2], G.Tray);
            if (G.Tray)
                G.Bottle->SetRelativeLocation(FVector(0, 0, 1.3f));
            if (G.Bottle->GetStaticMesh())
                Thing(TEXT("Sparkler"), G.Bottle)
                    ->SetRelativeLocationAndRotation(
                        FVector(0, 0, G.Bottle->GetStaticMesh()->GetBoundingBox().Max.Z), FRotator(0, 180, 0));
        }
        Crew.Add(G);
        ++N;
    }
    Glasses = Many(Model(TEXT("ShotGlass")), nullptr);
    Fills0 = Many(Model(TEXT("ShotFill")), Liquid[0]);
    Fills1 = Many(Model(TEXT("ShotFill")), Liquid[1]);
    for (int32 I = 0; I < Most; ++I)
    {
        Glasses->AddInstance(Gone, true);
        Glasses->AddInstance(Gone, true);
        Fills0->AddInstance(Gone, true);
        Fills1->AddInstance(Gone, true);
    }
    Spark = Many(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")),
                 LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Fx/M_Spark.M_Spark")), 1);
    HandMesh = Thing(TEXT("ShotHand"), Arm);
    HandGlass = Thing(TEXT("ShotGlass"), Arm);
    HandFill = Thing(TEXT("ShotFill"), Arm);
    Arm->SetVisibility(false, true);
    Stream = Thing(TEXT("ShotFill"), nullptr);
    Stream->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
    Stream->SetVisibility(false);
}

void AShotsTable::EndPlay(const EEndPlayReason::Type Why)
{
    FBoothWobble::Drunk = 0;
    Super::EndPlay(Why);
}

void AShotsTable::Choose(int32 Which)
{
    if (bAtTable && !bBusy)
    {
        if (Pick != Which)
            Sound->Play(2);
        Pick = FMath::Clamp(Which, 0, 1);
    }
}

bool AShotsTable::Drink()
{
    if (!bAtTable || bBusy)
        return false;
    if (Count >= Most)
    {
        Refuse = 1;
        return false;
    }
    bBusy = true;
    Step = 0;
    Did = 0;
    Poured = Pick;
    HandFill->SetMaterial(0, Liquid[Pick]);
    Stream->SetMaterial(0,
                        LoadObject<UMaterialInterface>(nullptr, Pick ? TEXT("/Game/Mat/MI_PourClear.MI_PourClear")
                                                                     : TEXT("/Game/Mat/MI_PourGold.MI_PourGold")));
    UE_LOG(LogBooth, Display, TEXT("Shot %d, %s"), Count + 1, Pick ? TEXT("vodka") : TEXT("tequila"));
    return true;
}

void AShotsTable::Hand(float Dt)
{
    ABoothPlayer* You = Cast<ABoothPlayer>(UGameplayStatics::GetPlayerPawn(this, 0));
    HeadTilt = 0;
    if (!You)
        return;
    if (Step < 0)
    {
        const bool bWarm = Time < 25;
        if (bWarm)
            Arm->SetWorldTransform(FTransform(
                FQuat::Identity, You->Camera->GetComponentLocation() + You->GetViewRotation().Vector() * 60,
                FVector(.002f)));
        if (bWarm)
        {
            Stream->SetMaterial(0, LoadObject<UMaterialInterface>(
                                       nullptr, int32(Time * 2) % 2 ? TEXT("/Game/Mat/MI_PourClear.MI_PourClear")
                                                                    : TEXT("/Game/Mat/MI_PourGold.MI_PourGold")));
            HandFill->SetMaterial(0, Liquid[int32(Time * 2) % 2]);
            Stream->SetWorldTransform(FTransform(
                FQuat::Identity, You->Camera->GetComponentLocation() + You->GetViewRotation().Vector() * 60,
                FVector(.0001f)));
        }
        if (Stream->IsVisible() != bWarm)
            Stream->SetVisibility(bWarm);
        if (Arm->IsVisible() != bWarm)
            Arm->SetVisibility(bWarm, true);
        if (!bWarm)
            Arm->SetWorldScale3D(FVector(1));
        return;
    } // drawn too small to see at first, so the skin is ready when you reach for your first glass
    if (Step < PourTo + .6f && (FVector::Dist2D(You->GetActorLocation(), GetActorLocation()) > 230 ||
                                You->GetViewRotation().Vector().X > .35f))
    {
        Step = -1;
        bBusy = false;
        Arm->SetVisibility(false, true);
        return;
    } // you walked off: she puts the bottle down
    Step += Dt;
    const float T = Step;
    const FTransform Eye = You->Camera->GetComponentTransform();
    auto Once = [this, T](int32 Bit, float When) {
        if (T >= When && !(Did & (1u << Bit)))
        {
            Did |= 1u << Bit;
            return true;
        }
        return false;
    };
    // hold out an empty glass while she pours, bring it up, tip it back, bang it down
    const float T2 = T - Drinks;
    const FRotator Flat(0, Eye.Rotator().Yaw, 0);
    const FVector Rest(26, 30, -52), Up(33, 9, -17), Lips(15.5f, 1.2f, -11.5f), Down(34, 22, -44), Rim(-2.4f, 0, 6);
    // where the glass waits: half a metre in front of you, just under the mouth of the bottle in her hands
    float MouthZ = GetActorLocation().Z + 137;
    for (int32 I = 0; I < Crew.Num(); ++I)
        if (Girls[I].Job == Poured && Crew[I].Bottle && Crew[I].Bottle->GetStaticMesh())
            MouthZ = Girls[I].At.Z +
                     Crew[I].Scale * BottlePour
                                         .TransformPosition(
                                             FVector(0, 0, Crew[I].Bottle->GetStaticMesh()->GetBoundingBox().Max.Z))
                                         .Z;
    const FVector Want = Eye.GetLocation() + Flat.RotateVector(FVector(52, Poured ? -4 : 6, 0));
    Glass = FVector(Want.X, Want.Y, MouthZ - 11.5f + .5f * FMath::Sin(Time * 2.1f));
    const FTransform Held(Flat.Quaternion() * FQuat(FRotator(5, 0, 0)), Glass);
    FVector P;
    float Tip = 0;
    if (T2 < 1.05f)
        P = FMath::Lerp(Rest, Up, Ease(.45f, 1.05f, T2));
    else if (T2 < 1.4f)
        P = FMath::Lerp(Up, Lips, Ease(1.05f, 1.4f, T2));
    else if (T2 < 1.95f)
        P = Lips;
    else
        P = FMath::Lerp(Lips, Down, Ease(1.95f, 2.45f, T2));
    Tip = 88 * Ease(1.15f, 1.55f, T2) * (1 - Ease(1.95f, 2.25f, T2));
    HeadTilt = Ease(1.2f, 1.55f, T2) * (1 - Ease(1.95f, 2.4f, T2)) -
               .55f * Ease(.1f, .7f, T) * (1 - Ease(1.75f, 2.35f, T));
    const float Lean = 10 * Ease(.45f, 1.0f, T2) * (1 - Ease(1.1f, 1.4f, T2));
    const FQuat Q(FRotator(Tip, 0, -Lean));
    // the glass tips around its rim, the part that touches your lips
    FTransform Now =
        FTransform(Q, P + Rim - Q.RotateVector(Rim)) * FTransform(Eye.GetRotation(), Eye.GetLocation());
    const float Out = Ease(0, .5f, T) * (1 - Ease(1.85f, 2.4f, T));
    FTransform Mix;
    Mix.Blend(Now, Held, Out);
    Arm->SetWorldTransform(Mix);
    const float Full = Ease(PourFrom + .1f, PourTo, T), Left = Full * (1 - Ease(1.35f, 1.75f, T2));
    Arm->SetVisibility(true, true);
    HandFill->SetVisibility(Left > .05f);
    HandFill->SetRelativeScale3D(FVector(1, 1, FMath::Max(Left, .05f)));
    if (Once(4, .05f))
        Sound->Play(0);
    if (Once(0, PourFrom - .05f))
        Sound->Play(1);
    if (Once(5, Drinks + .75f))
        Sound->Play(2);
    if (Once(1, Drinks + 1.38f))
        Sound->Play(3);
    if (Once(2, Drinks + 1.7f))
    {
        ++Count;
        SinceLast = 0;
    }
    if (Once(3, Drinks + 2.4f))
        Sound->Play(4);
    if (T2 > 2.5f)
    {
        Step = -1;
        bBusy = false;
        Arm->SetVisibility(false, true);
    }
}

void AShotsTable::Sparks(float Dt)
{
    constexpr int32 Each = 60;
    const APlayerCameraManager* Cm = UGameplayStatics::GetPlayerCameraManager(this, 0);
    const FVector EyeAt = Cm ? Cm->GetCameraLocation() : GetActorLocation();
    int32 K = 0;
    const float Beat = ABoothDeck::Get(this) ? ABoothDeck::Get(this)->Now().Hype : .5f;
    for (int32 G = 0; G < Crew.Num(); ++G)
    {
        if (!Crew[G].Bottle)
            continue;
        const FTransform At = Crew[G].Bottle->GetComponentTransform();
        const FVector Top =
                          At.TransformPosition(FVector(0, 0,
                                                       Crew[G].Bottle->GetStaticMesh()
                                                           ? Crew[G].Bottle->GetStaticMesh()->GetBoundingBox().Max.Z
                                                           : 30) +
                                               SparkTip),
                      Ax = At.GetUnitAxis(EAxis::Z), Sx = At.GetUnitAxis(EAxis::X), Sy = At.GetUnitAxis(EAxis::Y);
        for (int32 I = 0; I < Each; ++I, ++K)
        {
            const float Life = .30f + .28f * Hash(I * 3.1f + G), Q = Time / Life + Hash(I * 7.7f + G * 13),
                        A = FMath::Frac(Q), N = FMath::FloorToFloat(Q) + I * 17.3f + G * 91.7f,
                        An = 2 * PI * Hash(N), Sp = 26 + 60 * Hash(N + 1.3f),
                        V = (95 + 85 * Hash(N + 2.7f)) * (.8f + .5f * Beat), S = A * Life;
            const FVector V0 = Ax * V + Sx * (Sp * FMath::Cos(An)) + Sy * (Sp * FMath::Sin(An)),
                          D = V0 - FVector(0, 0, 490 * S), P = Top + V0 * S - FVector(0, 0, 245 * S * S);
            const bool bCore = I < 3;
            const float Far = FMath::Clamp(FVector::Dist(EyeAt, Top) * .0000125f, .0007f, .0042f),
                        Len = bCore ? .010f : (.016f + .026f * Hash(N + 4)) * (1 - A * .5f),
                        Wd = bCore ? .010f : Far * (1 - .5f * A);
            const FTransform X(FRotationMatrix::MakeFromX(D.GetSafeNormal()).ToQuat(),
                               bCore ? Top + Ax * (I * .5f) + Sx * (Hash(N) - .5f) + Sy * (Hash(N + 9) - .5f) : P,
                               FVector(Len, Wd, Wd));
            if (Spark->GetInstanceCount() <= K)
                Spark->AddInstance(X, true);
            else
                Spark->UpdateInstanceTransform(K, X, true, false, true);
            Spark->SetCustomDataValue(K, 0, bCore ? 1.f : FMath::Pow(1 - A, 1.2f), false);
        }
    }
    if (K)
        Spark->MarkRenderStateDirty();
}

void AShotsTable::Tick(float Dt)
{
    Super::Tick(Dt);
    Dt = FMath::Min(Dt, .05f);
    Time += Dt;
    const APawn* You = UGameplayStatics::GetPlayerPawn(this, 0);
    if (!You)
        return;
    const ABoothDeck* Deck = ABoothDeck::Get(this);
    const FSongMoment M = Deck ? Deck->Now() : FSongMoment();
    const FVector P = You->GetActorLocation(), Rel = P - GetActorLocation();
    const FVector Eye = You->GetViewRotation().Vector();
    const ABoothIntro* In = ABoothIntro::Get(this);
    bAtTable = !(In && In->bShowing) && Rel.X > 25 && Rel.X < 165 && FMath::Abs(Rel.Y) < 95 && Rel.Z > 45 &&
               Rel.Z < 140 && Eye.GetSafeNormal2D().X < -.25f;
    Menu += ((bAtTable && !bBusy ? 1.f : 0.f) - Menu) * FMath::Min(1.f, Dt * 9);
    Refuse = FMath::Max(0.f, Refuse - Dt * .45f);
    Hand(Dt);
    // how drunk: climbs over a few seconds after each shot, holds, then clears
    SinceLast += Dt;
    const float Hold = 1 - FMath::Clamp((SinceLast - HoldSeconds) / FMath::Max(1.f, FadeSeconds), 0.f, 1.f),
                Goal = Count / float(Most) * Hold;
    Drunk += FMath::Clamp(Goal - Drunk, -.25f * Dt, .055f * Dt);
    if (Count && Hold <= 0 && Drunk < .002f)
    {
        Count = 0;
        Drunk = 0;
        UE_LOG(LogBooth, Display, TEXT("Sober again"));
    }
    FBoothWobble::Drunk = Drunk;
    if (Blur)
    {
        Post->AddOrUpdateBlendable(Blur, Drunk > .002f ? 1.f : 0.f);
        Blur->SetScalarParameterValue(TEXT("Amount"), Drunk);
    }
    // the hostesses: they sway to the song, turn toward you and hold the trays steady
    int32 Used = 0;
    TSet<UInstancedStaticMeshComponent*> Dirty;
    const float Wide = FVector::Dist2D(P, GetActorLocation());
    for (int32 I = 0; I < Crew.Num(); ++I)
    {
        FGirl& G = Crew[I];
        const FHostess& H = Girls[I];
        const float To = FMath::RadiansToDegrees(FMath::Atan2(P.Y - H.At.Y, P.X - H.At.X)),
                    All = FMath::FindDeltaAngleDegrees(H.Yaw, To), Care = 1 - FMath::SmoothStep(420.f, 640.f, Wide),
                    Lim = H.Job < 2 ? 26 : 34;
        G.Turn += (FMath::Clamp(All, -Lim, Lim) * Care - G.Turn) * FMath::Min(1.f, Dt * 2.2f);
        G.Look +=
            (FMath::DegreesToRadians(FMath::Clamp(FMath::FindDeltaAngleDegrees(H.Yaw + G.Turn, To), -58.f, 58.f)) *
                 Care -
             G.Look) *
            FMath::Min(1.f, Dt * 4);
        // pouring: she steps in until the mouth of the bottle is over your glass, and back when it is full
        const bool bPours = H.Job < 2 && bBusy && Poured == H.Job && Step >= 0;
        G.Pour = bPours ? Ease(.30f, .90f, Step) * (1 - Ease(PourTo + .05f, PourTo + .75f, Step))
                        : FMath::Max(0.f, G.Pour - Dt * 2);
        const float Mouth =
            G.Bottle && G.Bottle->GetStaticMesh() ? G.Bottle->GetStaticMesh()->GetBoundingBox().Max.Z : 30;
        FVector Stand = H.At;
        float Yaw = H.Yaw + G.Turn;
        if (H.Job < 2 && G.Pour > 0)
        {
            const FVector To2 = (Glass - H.At).GetSafeNormal2D();
            const FVector Spot =
                Glass - To2 * (BottlePour.TransformPosition(FVector(0, 0, Mouth)).Y * G.Scale + .5f);
            Stand = H.At + (FVector(Spot.X, Spot.Y, H.At.Z) - H.At).GetClampedToMaxSize2D(190.f) * G.Pour;
            Yaw += FMath::FindDeltaAngleDegrees(Yaw, To2.Rotation().Yaw) * G.Pour;
        }
        const FTransform X(FRotator(0, Yaw - 90, 0), Stand, FVector(G.Scale));
        const float Sw =
            H.Job < 2 ? M.Beat - 1.5f * G.Pour : 1e6f; // the dance shader fades to its second move over 1.5 beats
                                                       // from here, so this sets the fade by hand
        for (UInstancedStaticMeshComponent* C : {G.Body, G.Skirt})
            if (C)
            {
                C->UpdateInstanceTransform(0, X, true, false, false);
                C->SetCustomDataValue(0, 12, G.Look, false);
                C->SetCustomDataValue(0, 8, Sw, false);
                C->MarkRenderStateDirty();
            }
        if (H.Job < 2 && G.Bottle)
        {
            const float K = G.Pour * G.Pour * (3 - 2 * G.Pour);
            FTransform Bt;
            Bt.Blend(BottleShow, BottlePour, K);
            G.Bottle->SetWorldTransform(FTransform(Bt.GetRotation(), Bt.GetLocation()) *
                                        FTransform(X.GetRotation(), X.GetLocation(), X.GetScale3D()));
            if (bPours)
            {
                const bool bRuns = Step > PourFrom && Step < PourTo;
                Stream->SetVisibility(bRuns);
                if (bRuns)
                {
                    const FVector A = G.Bottle->GetComponentTransform().TransformPosition(FVector(-1.2f, 0, Mouth)),
                                  B = Glass + FVector(0, 0, 1 + 3.5f * Ease(PourFrom, PourTo, Step));
                    const FVector L = B - A;
                    const float Wd =
                        .0085f * FMath::Min(1.f, (Step - PourFrom) * 8) * FMath::Min(1.f, (PourTo - Step) * 8);
                    Stream->SetWorldTransform(FTransform(FRotationMatrix::MakeFromZ(L.GetSafeNormal()).ToQuat(),
                                                         (A + B) / 2, FVector(Wd, Wd, L.Size() / 100)));
                }
            }
            else if (!bBusy && Time > 25 && Stream->IsVisible())
                Stream->SetVisibility(false);
        }
        if (!G.Tray)
            continue;
        G.TrayAt = FTransform(X.GetRotation(), X.TransformPosition(H.Job == 2 ? TrayHigh : TrayOffer));
        G.Tray->SetWorldTransform(G.TrayAt);
        if (H.Job > 2)
        {
            const int32 Z = H.Job == 4;
            UInstancedStaticMeshComponent* F = Z ? Fills1 : Fills0;
            for (int32 K = 0; K < Most; ++K)
            {
                const FTransform S = FTransform(FQuat::Identity, Seat(K)) * G.TrayAt;
                Glasses->UpdateInstanceTransform(Z * Most + K, S, true, false, true);
                F->UpdateInstanceTransform(K, S, true, false, true);
            }
            ++Used;
        }
    }
    if (Used)
    {
        Glasses->MarkRenderStateDirty();
        Fills0->MarkRenderStateDirty();
        Fills1->MarkRenderStateDirty();
    }
    if (Wide < 900)
        Sparks(Dt);
    Glow->SetIntensity(LampPower * (2.3f + .9f * M.Low) *
                       (.86f + .14f * FMath::Sin(Time * 31) * FMath::Sin(Time * 19.7f)));
}

// Soft aperture response, built once for the Garden. Project the end of
// the actual moving laser, including camera bank, to locate the lens ghosts.
static UTexture2D* GardenProfile()
{
    constexpr int32 N = 256;
    TArray64<uint8> Pixels;
    Pixels.SetNumUninitialized(N * N * 4);
    for (int32 Y = 0; Y < N; ++Y)
        for (int32 X = 0; X < N; ++X)
        {
            const float U = (2 * X + 1 - N) / float(N), V = (2 * Y + 1 - N) / float(N);
            const float D = U * U + V * V;
            const float Halo = FMath::Exp(-6.f * D) * (1.f - FMath::SmoothStep(.65f, 1.f, D));
            const uint8 P = FMath::RoundToInt(255.f * FMath::Sqrt(Halo));
            const int32 I = 4 * (Y * N + X);
            Pixels[I] = Pixels[I + 1] = Pixels[I + 2] = P;
            Pixels[I + 3] = 255;
        }
    UTexture2D* T = UTexture2D::CreateTransient(N, N, PF_B8G8R8A8, NAME_None, Pixels);
    if (T)
    {
        T->SRGB = true;
        T->Filter = TF_Bilinear;
        T->AddressX = T->AddressY = TA_Clamp;
        T->UpdateResource();
    }
    return T;
}

void ABoothHud::DrawGardenFlare(float W, float H)
{
    if (!FlareProfile || !FlareProfile->GetResource())
        return;
    TActorIterator<ABoothCrowd> Crowd(GetWorld());
    if (!Crowd)
        return;
    // A uniform exposure veil covers even the corners of an ultrawide monitor.
    // Draw it above the moving lens ghosts so the two edit points match in colour.
    const auto Veil = [&]() {
        const float K = Crowd->GardenWash;
        if (K < .001f)
            return;
        const FLinearColor Green =
            FMath::Lerp(FLinearColor(.002f, .42f, .044f), FLinearColor(.069f, 1.f, .22f), K * K);
        FCanvasTileItem Film(FVector2D(-1, -1), FVector2D(W + 2, H + 2),
                             FLinearColor(Green.R, Green.G, Green.B, K));
        Film.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(Film);
    };
    if (Crowd->GardenHit <= .001f)
    {
        Veil();
        return;
    }
    const FVector Hit = Canvas->Project(Crowd->GardenGlint);
    if (Hit.Z <= 0)
    {
        Veil();
        return;
    }
    const FVector2D Center(W * .5, H * .5);
    const FVector2D Ray(Hit.X - Center.X, Hit.Y - Center.Y);
    const float D = Ray.Size() / W;
    const float Exposure = Crowd->GardenHit * (.19f + .81f * FMath::Exp(-30.f * D * D));
    const auto Glow = [&](double Where, float Width, float Height, FLinearColor Tint) {
        const FVector2D Size(Width * W, Height * W);
        Tint *= Exposure;
        Tint.A = 1;
        FCanvasTileItem Tile(Center + Ray * Where - Size * .5, FlareProfile->GetResource(), Size, Tint);
        Tile.BlendMode = SE_BLEND_Additive;
        Canvas->DrawItem(Tile);
    };
    Glow(1., 2.55f, 1.92f, FLinearColor(.018f, .74f, .095f));
    Glow(1., 1.64f, .20f, FLinearColor(.038f, .68f, .14f));
    Glow(1., 1.91f, .012f, FLinearColor(.21f, .92f, .49f));
    Glow(1., .14f, .14f, FLinearColor(.81f, 1.f, .87f));
    Glow(-.58, .33f, .33f, FLinearColor(.01f, .19f, .12f));
    Glow(-1.68, .13f, .13f, FLinearColor(.07f, .22f, .01f));
    Veil();
}

// ---------------------------------------------------------------- words on the screen
void ABoothHud::BeginPlay()
{
    Super::BeginPlay();
    for (const TCHAR* N : {TEXT("Back"), TEXT("Sound"), TEXT("Muted"), TEXT("Next"), TEXT("Up"), TEXT("Close")})
        Buttons.Add(LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("/Game/Shots/T_Btn%s.T_Btn%s"), N, N)));
    FBoothCrate::bLeaving = false;
    List = MakeShared<FBoothMenu>(this);
    if (FSlateApplication::IsInitialized())
        FSlateApplication::Get().RegisterInputPreProcessor(List);
    const FString D = ABoothDeck::ShipDir();
    const TCHAR* N[2] = {TEXT("Inter-Medium.ttf"), TEXT("Inter-Bold.ttf")};
    for (int32 I = 0; I < 2; ++I)
    {
        TSharedRef<FStandaloneCompositeFont> Cf = MakeShared<FStandaloneCompositeFont>(
            NAME_None, D / TEXT("fonts") / N[I], EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
        Cf->FallbackTypeface.Typeface.AppendFont(TEXT("Rest"), D / TEXT("fonts/DroidSansFallback.ttf"),
                                                 EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
        Face[I] = Cf;
    }
    if (UGameplayStatics::GetCurrentLevelName(this) == TEXT("Motley"))
        FlareProfile = GardenProfile();
    Round = FImageUtils::ImportFileAsTexture2D(D / TEXT("ui/round.png"));
    IslandCore = FImageUtils::ImportFileAsTexture2D(D / TEXT("ui/islandcore.png"));
    Island = FImageUtils::ImportFileAsTexture2D(D / TEXT("ui/island.png"));
    Icon0 = FImageUtils::ImportFileAsTexture2D(D / TEXT("ui/icon_tequila.png"));
    Icon1 = FImageUtils::ImportFileAsTexture2D(D / TEXT("ui/icon_vodka.png"));
}

void ABoothHud::EndPlay(const EEndPlayReason::Type Why)
{
    FBoothCrate::bLeaving = true;
    if (List)
        List->CancelAllHolds();
    if (List && FSlateApplication::IsInitialized())
        FSlateApplication::Get().UnregisterInputPreProcessor(List);
#if PLATFORM_MAC
    if (List && !GIsEditor)
        IslandStopWindowPointer();
#endif
    List.Reset();
    Super::EndPlay(Why);
}

FBoothMenu* ABoothHud::Menu(const UObject* Ctx)
{
    const UWorld* W = Ctx ? Ctx->GetWorld() : nullptr;
    const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
    const ABoothHud* H = PC ? Cast<ABoothHud>(PC->GetHUD()) : nullptr;
    return H ? H->List.Get() : nullptr;
}

FString ABoothHud::Fit(const FString& T, float Size, float Most, bool bBold) const
{
    if (!Face[bBold])
        return T;
    const FSlateFontInfo F(Face[bBold], Size * .75f);
    const auto M = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
    if (M->Measure(T, F).X <= Most)
        return T;
    const int32 N = M->FindLastWholeCharacterIndexBeforeOffset(T, F, FMath::Max(1, int32(Most - Size * .8f)));
    return T.Left(FMath::Max(1, N + 1)).TrimEnd() + TEXT("…");
}

// when you mix yourself: both waveforms on top of each other, like on a real player, so you can line up the beats
void ABoothHud::Decks(float W, float H, float U)
{
    const ABoothDeck* D = ABoothDeck::Get(this);
    const ABoothScreens* S = ABoothScreens::Get(this);
    if (!D || !S || D->Mode != 1)
        return;
    if (const ABoothPlayer* P = Cast<ABoothPlayer>(UGameplayStatics::GetPlayerPawn(this, 0));
        P && P->IsBentIn() && !(List && List->IsOpen()))
        return; // Console Mode renders its own beat-aligned stacked waveform bridge directly above the decks
    U *= FBoothMenu::TopSize;
    const float Bw = 900 * U, Bh = 92 * U, X = (W - Bw) / 2, Y = 26 * U;
    const FLinearColor Ink(1, .985f, .95f);
    Box(X - 14 * U, Y - 12 * U, Bw + 28 * U, Bh * 2 + 82 * U, FLinearColor(.004f, .003f, .003f, .62f), 18 * U);
    for (int32 I = 0; I < 2; ++I)
    {
        const float Wy = I ? Y + 29 * U + Bh + 4 * U : Y + 29 * U, Ty = I ? Wy + Bh + 15 * U : Y + 10 * U;
        S->Strip(Canvas->Canvas, I, X, Wy, Bw, Bh, U);
        const FBoothVoice& V = D->Audio->Deck[I];
        const TSharedPtr<FBoothSong>& Q = D->On[I];
        const bool bLead = D->Audio->Lead == I && V.bRun;
        Box(X, Ty - 6 * U, 12 * U, 12 * U, V.bRun ? FLinearColor(.06f, .7f, .12f) : FLinearColor(.35f, .22f, .03f),
            6 * U);
        Say(Q ? Fit(FString::Printf(TEXT("%d   %s"), I + 1, Q->bIncluded ? TEXT("") : *Q->Title), 19 * U,
                    Bw * (V.Color != 0 ? .46f : .62f), bLead)
              : FString::Printf(TEXT("%d   Turn the browse knob to pick a song"), I + 1),
            X + 22 * U, Ty, 19 * U, Ink, bLead, 0);
        if (Q)
        {
            const double Left = FMath::Max(0.0, Q->Seconds - D->Heard(I));
            Say(FString::Printf(TEXT("%.1f BPM   %+.1f%%   %s   -%d:%02d"), Q->Bpm * V.Tempo, (V.Tempo - 1) * 100,
                                *Q->Key, int32(Left) / 60, int32(Left) % 60),
                X + Bw, Ty, 19 * U, Ink, false, 1);
            if (const float Tint = V.Color; Tint != 0)
                Say(FString::Printf(TEXT("%s %.0f%%"), Tint < 0 ? TEXT("LOW PASS") : TEXT("HIGH PASS"),
                                    FMath::Abs(Tint) * 100),
                    X + Bw * .5f, Ty, 19 * U, FLinearColor(.95f, .55f, .12f), true, 0);
        }
    }
}

void ABoothHud::Box(float X, float Y, float W, float H, const FLinearColor& C, float R)
{
    if (!Round || C.A < .004f)
        return;
    R = FMath::Min(R, FMath::Min(W, H) / 2);
    const float Xs[4] = {X, X + R, X + W - R, X + W}, Ys[4] = {Y, Y + R, Y + H - R, Y + H}, U[4] = {0, .5f, .5f, 1};
    for (int32 I = 0; I < 3; ++I)
        for (int32 J = 0; J < 3; ++J)
        {
            const FVector2D S(Xs[I + 1] - Xs[I], Ys[J + 1] - Ys[J]);
            if (S.X <= 0 || S.Y <= 0)
                continue;
            FCanvasTileItem T(FVector2D(Xs[I], Ys[J]), Round->GetResource(), S, FVector2D(U[I], U[J]),
                              FVector2D(I == 1 ? .5f : U[I + 1], J == 1 ? .5f : U[J + 1]), C);
            T.BlendMode = SE_BLEND_Translucent;
            Canvas->DrawItem(T);
        }
}

void ABoothHud::Pic(UTexture2D* T, float X, float Y, float W, float H, float A)
{
    if (!T || A < .004f)
        return;
    FCanvasTileItem I(FVector2D(X, Y), T->GetResource(), FVector2D(W, H), FLinearColor(1, 1, 1, A));
    I.BlendMode = SE_BLEND_Translucent;
    Canvas->DrawItem(I);
}

void ABoothHud::Say(const FString& T, float X, float Y, float Size, const FLinearColor& C, bool bBold, float Align,
                    int32 Spacing)
{
    if (C.A < .004f || !Face[bBold])
        return;
    FSlateFontInfo F(Face[bBold], Size * .75f);
    F.LetterSpacing = Spacing;
    const FVector2D S = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(T, F);
    FCanvasTextItem I(FVector2D(X - S.X * Align, Y - S.Y / 2), FText::FromString(T), F, C);
    I.BlendMode = SE_BLEND_Translucent;
    I.Font = GEngine->GetSmallFont();
    Canvas->DrawItem(I); // the engine refuses text without one of its own fonts attached, but draws ours
}

// The same pixel face as the arcade. One phrase, no box. Keep it clear of
// the landing hint, hide it with the rest of the HUD or under a menu.
void ABoothHud::DrawCaption(float W, float H)
{
    TActorIterator<ABoothCrowd> Crowd(GetWorld());
    FString Words;
    float Opacity;
    if (!Crowd || !Crowd->Caption(Words, Opacity))
        return;
    if (!CaptionFace)
        CaptionFace = MakeShared<FStandaloneCompositeFont>(
            NAME_None, ABoothDeck::ShipDir() / TEXT("fonts/PressStart2P-Regular.ttf"), EFontHinting::None,
            EFontLoadingPolicy::LazyLoad);
    const float Px = FMath::Max(7.f, FMath::Min(H / 94.f, W / 120.f));
    const FSlateFontInfo Font(CaptionFace, Px * .75f);
    const FVector2D Size = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Words, Font);
    const FVector2D Pos(FMath::RoundToFloat((W - Size.X) * .5),
                        FMath::RoundToFloat(H * (Hint > 0 ? .817f : .897f) - Size.Y * .5));
    FCanvasTextItem Item(Pos, FText::FromString(Words), Font, FLinearColor(.97f, .95f, .91f, Opacity));
    Item.EnableShadow(FLinearColor(0, 0, 0, .72f), FVector2D(1, FMath::Max(1.f, Px * .095f)));
    Item.BlendMode = SE_BLEND_Translucent;
    Item.Font = GEngine->GetSmallFont();
    Canvas->DrawItem(Item);
}

void ABoothHud::DrawHUD()
{
    Super::DrawHUD();
    if (!Canvas)
        return;
    const float Dt = FMath::Min(RenderDelta, .05f), W = Canvas->SizeX, H = Canvas->SizeY,
                U = FMath::Min(H / 1080.f, W / 1620.f);
    const FLinearColor Ink(1, .985f, .95f), Red(.80f, .02f, .035f);
    const ABoothIntro* In = ABoothIntro::Get(this);
    const bool bStart = In && In->bShowing && !In->bFlying;
    Title += ((bStart ? 1.f : 0.f) - Title) * FMath::Min(1.f, Dt * 5);
    if (!In || !In->bShowing)
        Title = FMath::Min(Title, .9f);
    auto Tint = [](FLinearColor C, float A) {
        C.A *= A;
        return C;
    };
    if (List && (Title > .01f || FBoothVenues::Arriving >= 0 || (In && In->bFlying && In->Clock < .9f)))
        List->DrawStart(W, H, Title); // the arcade menu, see BoothVenues.cpp
    if (List)
        List->Size = FVector2D(W, H);
    if (In && In->bFlying && FlareProfile && In->Clock >= 3.f && In->Clock < 6.5f)
        DrawGardenFlare(W, H);
    if (In && In->bShowing)
    {
        if (List)
        {
            List->DrawAsk(W, H, Dt);
            List->DrawOverlay(W, H, Dt);
            List->DrawFade(W, H, Dt);
        }
        return;
    }
    const ABoothPlayer* Player = Cast<ABoothPlayer>(UGameplayStatics::GetPlayerPawn(this, 0));
    const bool bConsoleActive = Player && (Player->IsBentIn() || Player->GetBendAlpha() > 0.02f);
    if (bClean && !(List && List->Pointing()) && !bConsoleActive)
    {
        NoteFor -= Dt;
        return;
    }
    const bool bCleanConsoleOnly = bClean && bConsoleActive && !(List && List->IsOpen());
    if (!bCleanConsoleOnly)
        Decks(W, H, U);
    // a quiet hint after you land
    if (!bHinted)
    {
        bHinted = true;
        if (In && In->Clock > 1)
        {
            const ABoothDeck* Dk = ABoothDeck::Get(this);
            const UBoothMidi* Md = GetWorld()->GetSubsystem<UBoothMidi>();
            Note =
                Dk && Dk->Mode == 1
                    ? (Md && Md->Found.Len() && !Md->Heard
                           ? Md->Help
                           : TEXT(
                                 "Touch your DJ controller and the decks are yours. TAB for your music, scroll to zoom."))
                : FBoothCrate::Get().bReady ? TEXT("TAB  Browse     RETURN  Queue a song     TAB then N  Mix next")
                : FBoothCrate::Status.Contains(TEXT("FINDING SONGS"))
                    ? TEXT("Finding songs. Press TAB to browse when ready.")
                    : TEXT("Playing the included track. Use Change Music on the start screen.");
            NoteFor = 8.f;
        }
    }
    if (List)
    {
        if (!bCleanConsoleOnly)
        {
            List->Draw(W, H, Dt);
            List->DrawBar(W, H);
            List->DrawQueue(W, H, Dt);
        }
        List->DrawOverlay(W, H, Dt);
    }
    Hint = NoteFor;
    if (Hint > 0)
    {
        NoteFor -= Dt;
        const float A = FMath::Clamp(Hint, 0.f, 1.f) * FMath::Clamp(9.05f - Hint, 0.f, 1.f);
        const float Bw = FMath::Clamp(Note.Len() * 12.2f + 70, 360.f, 900.f) * U;
        Box(W / 2 - Bw / 2, H * .885f, Bw, 54 * U,
            FLinearColor(.006f, .004f, .005f, (List && List->IsOpen() ? .96f : .62f) * A), 27 * U);
        Say(Note, W / 2, H * .885f + 27 * U, 22 * U, Tint(Ink, A), false);
    }
    if (List)
    {
        List->DrawAsk(W, H, Dt);
        List->DrawFade(W, H, Dt);
        if (List->Pointing() || bClean)
            return;
    }
    if (!bClean)
        DrawCaption(W, H);
    const AShotsTable* T = AShotsTable::Get(this);
    if (!T)
        return;
    const float A = T->Menu;
    Slide += (T->SelectedCard() - Slide) * FMath::Min(1.f, Dt * 14);
    const bool bFull = T->Count >= AShotsTable::Most;
    if (A > .01f)
    {
        const float Cw = 236 * U, Ch = 300 * U, G = 18 * U, Pw = Cw * 2 + G * 3, Ph = Ch + 158 * U,
                    X = W - Pw - 60 * U + (1 - A) * 40 * U +
                        FMath::Sin(T->Refuse * 60) * 9 * U * FMath::Max(0.f, T->Refuse - .55f),
                    Y = H / 2 - Ph / 2;
        Box(X, Y, Pw, Ph, FLinearColor(.006f, .004f, .005f, .78f * A), 22 * U);
        Say(bFull ? TEXT("THAT'S SEVEN") : TEXT("PICK YOUR SHOT"), X + G + 6 * U, Y + 35 * U, 25 * U, Tint(Ink, A),
            true, 0, 60);
        if (!bFull)
            Box(X + G + Slide * (Cw + G) - 3 * U, Y + 66 * U - 3 * U, Cw + 6 * U, Ch + 6 * U, Tint(Red, A), 17 * U);
        for (int32 I = 0; I < 2; ++I)
        {
            const float Bx = X + G + I * (Cw + G), By = Y + 66 * U,
                        On = bFull ? .35f : .55f + .45f * (1 - FMath::Abs(Slide - I));
            Box(Bx, By, Cw, Ch, FLinearColor(.035f, .027f, .028f, .96f * A), 14 * U);
            const bool bVodka = AShotsTable::DrinkForCard(I) == 1;
            Pic(bVodka ? Icon1 : Icon0, Bx + Cw / 2 - 80 * U, By + 10 * U, 160 * U, 240 * U, A * On);
            Say(bVodka ? TEXT("VODKA") : TEXT("TEQUILA"), Bx + Cw / 2, By + Ch - 27 * U, 25 * U, Tint(Ink, A * On),
                true, .5f, 40);
            Box(Bx + 12 * U, By + 12 * U, 32 * U, 32 * U, FLinearColor(.12f, .10f, .10f, A * On), 8 * U);
            Say(I ? TEXT("2") : TEXT("1"), Bx + 28 * U, By + 28 * U, 19 * U, Tint(Ink, A * On), true);
        }
        const float Py = Y + 66 * U + Ch + 26 * U;
        for (int32 I = 0; I < AShotsTable::Most; ++I)
        {
            const float R = 15 * U;
            Box(X + G + 6 * U + I * 25 * U, Py - R / 2, R, R,
                I < T->Count ? Tint(Red, A) : FLinearColor(.16f, .14f, .14f, A), R / 2);
        }
        Say(FString::Printf(TEXT("%d of 7"), T->Count), X + Pw - G - 6 * U, Py, 20 * U, Tint(Ink, A * .75f), false,
            1);
        const float Ey = Py + 37 * U;
        if (bFull)
            Say(TEXT("You're done. Come back when the room stops moving."), X + G + 6 * U, Ey, 19 * U,
                Tint(Ink, A * .9f), false, 0);
        else
        {
            Box(X + G + 6 * U, Ey - 16 * U, 32 * U, 32 * U, Tint(Ink, A), 8 * U);
            Say(TEXT("E"), X + G + 22 * U, Ey, 20 * U, FLinearColor(.01f, .008f, .008f, A), true);
            Say(TEXT("or click to take it"), X + G + 50 * U, Ey, 20 * U, Tint(Ink, A * .9f), false, 0);
        }
    }
}
