#include "BoothCrowd.h"
#include "BoothDensity.h"
#include "LoftClearance.h"
#include "CrowdFinish.h"
#include "BoothHillside.h"
#include "BoothSocial.h"
#include "BoothPodium.h"
#include "BoothFan.h"
#include "BoothFanTrack.h"
#include "BoothContact.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/StaticMesh.h"
#include "Components/PointLightComponent.h"
#include "Materials/MaterialInterface.h"
#include "BoothIntro.h"
#include "BoothPhoneTrack.h"
#include "BoothGuardTrack.h"
#include "BoothDeck.h"
#include "BoothFx.h"
#include "BoothShots.h"
#include "IslandCore.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialParameterCollection.h"
#include "Misc/FileHelper.h"
#if !UE_BUILD_SHIPPING
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "UnrealClient.h"
// Optional age override for visual checks. Negative uses the real visit clock.
static TAutoConsoleVariable<float> GBoothFanAge(
    TEXT("Booth.FanAge"), -1.f,
    TEXT("Inspect ROOM TWO's guest departure with -DanceReview. Exit remains final until a new visit."));
// Offscreen review in a development build. Capture frames on the very same
// beat clock as the materials, independently of PNG write time.
static FAutoConsoleCommand GBoothCrowdFilm(
    TEXT("Booth.CrowdFilm"), TEXT("Booth.CrowdFilm <output folder> <frame count> with -DanceReview"),
    FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
        if (A.Num() != 2 || !FParse::Param(FCommandLine::Get(), TEXT("DanceReview")) || FApp::UseFixedTimeStep())
            return;
        const int32 Frames = FMath::Clamp(FCString::Atoi(*A[1]), 1, 450);
        IFileManager::Get().MakeDirectory(*A[0], true);
        const double OldDelta = FApp::GetFixedDeltaTime();
        FApp::SetFixedDeltaTime(1. / 30.);
        FApp::SetUseFixedTimeStep(true);
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Dir = A[0], Frame = 0, Frames,
                                                                            OldDelta](float) mutable {
            if (Frame == Frames)
            {
                FApp::SetUseFixedTimeStep(false);
                FApp::SetFixedDeltaTime(OldDelta);
                UE_LOG(LogBooth, Display, TEXT("DANCE_TAKE %s %d"), *Dir, Frame);
                return false;
            }
            FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("f_%04d.png"), Frame++), false, false);
            return true;
        }));
    }));
#endif

namespace
{
    BoothGuard::FPost GuardPosts[6];
    struct FTint
    {
        float Share;
        FLinearColor C;
    };

    const FLinearColor Black(.010f, .010f, .012f), White(.60f, .58f, .54f), Grey(.16f, .16f, .165f),
        Navy(.012f, .02f, .055f), Beige(.40f, .31f, .21f), Sky(.27f, .38f, .52f), Brown(.10f, .05f, .028f),
        Pink(.55f, .24f, .28f), Wine(.10f, .008f, .016f), Denim(.075f, .125f, .23f), Red(.42f, .012f, .012f);
    const FLinearColor Champagne(.42f, .30f, .16f), Silver(.40f, .40f, .43f), Emerald(.010f, .085f, .045f),
        Cobalt(.014f, .035f, .22f), Rose(.42f, .15f, .19f), Leopard(.42f, .24f, .105f);

    const FTint WomanTop[] = {{.61f, Black}, {.19f, White}, {.04f, Wine}, {.04f, Beige},
                              {.04f, Brown}, {.03f, Pink},  {.03f, Red},  {.02f, Sky}},
                ManTop[] = {{.41f, Black}, {.35f, White}, {.07f, Sky},  {.06f, Beige}, {.05f, Grey},
                            {.02f, Navy},  {.02f, Brown}, {.01f, Pink}, {.01f, Wine}}; // counted from 589 people on
                                                                                       // six real nights
    const FTint WomanLow[] = {{.60f, Black}, {.20f, Denim}, {.10f, White}, {.10f, Beige}},
                ManLow[] = {{.40f, Black}, {.22f, Denim}, {.14f, Navy}, {.14f, Beige}, {.10f, Grey}};
    const FTint GuestTop[] = {
        {.50f, Black},   {.13f, White}, {.08f, Champagne}, {.06f, Silver}, {.06f, Wine},
        {.05f, Emerald}, {.05f, Rose},  {.03f, Cobalt},    {.04f, Beige}}; // women behind the booth: black as
                                                                           // counted (six in ten), the rest dressed
                                                                           // up. No plain red, that is what the
                                                                           // hostesses wear

    template <int32 N> FLinearColor Pick(const FTint (&T)[N], float R)
    {
        for (const FTint& X : T)
        {
            if ((R -= X.Share) < 0)
                return X.C;
        }
        return T[0].C;
    }

    // Values are linear reflectance, before the club lighting and the shirt white limit.
    struct FMix
    {
        int32 Dark, Light, Earth;
    }; // percentages, remainder is colour

    struct FClubPalette
    {
        FMix Floor, Booth;
        FLinearColor Shirt[6], Top[6];
        bool bOpenAir;
    };

    const FLinearColor Graphite(.036f, .039f, .047f), WashedBlack(.067f, .062f, .060f), Ink(.015f, .027f, .058f),
        Espresso(.054f, .030f, .023f), Charcoal(.021f, .022f, .024f), Slate(.090f, .118f, .152f),
        Cream(.56f, .48f, .355f), Chalk(.49f, .49f, .47f), Pearl(.455f, .430f, .445f), Linen(.465f, .400f, .307f),
        Fog(.383f, .411f, .445f), Stone(.290f, .261f, .224f), Mushroom(.204f, .154f, .125f),
        Camel(.331f, .192f, .091f), Tobacco(.205f, .090f, .044f), Olive(.128f, .138f, .059f),
        Khaki(.287f, .245f, .148f), Sage(.186f, .295f, .196f), Pine(.026f, .108f, .079f),
        Petrol(.027f, .129f, .153f), Indigo(.042f, .070f, .195f), Cornflower(.138f, .249f, .431f),
        IceBlue(.276f, .401f, .498f), Plum(.147f, .039f, .102f), Aubergine(.080f, .028f, .085f),
        Claret(.214f, .023f, .048f), Clay(.339f, .104f, .064f), Apricot(.541f, .265f, .143f),
        Butter(.574f, .458f, .165f), Lilac(.312f, .230f, .394f), Blush(.478f, .284f, .262f),
        Bronze(.321f, .166f, .065f), FadedDenim(.162f, .238f, .327f), RawDenim(.032f, .055f, .095f);

    const FClubPalette& PaletteFor(const FString& Venue)
    {
        // Floors and raised guest groups were counted separately. The GardenPalette booth
        // keeps green for the plants. Plain scarlet is reserved for the service team.
        static const FClubPalette BasePalette = {{31, 34, 12},
                                                 {51, 16, 12},
                                                 {Sky, IceBlue, Blush, Olive, Wine, Indigo},
                                                 {Rose, Claret, Champagne, Plum, Cobalt, Emerald},
                                                 false};
        static const FClubPalette RoomTwo = {{47, 25, 10},
                                             {55, 18, 10},
                                             {Denim, Indigo, Olive, Petrol, Wine, Cornflower},
                                             {Claret, Silver, Aubergine, Rose, Petrol, Cobalt},
                                             false};
        static const FClubPalette UpperPalette = {{38, 31, 11},
                                                  {48, 23, 10},
                                                  {Pine, Indigo, Denim, Olive, Petrol, Sky},
                                                  {Silver, Rose, Lilac, Pine, Cobalt, Blush},
                                                  false};
        static const FClubPalette GardenPalette = {{32, 34, 13},
                                                   {43, 23, 14},
                                                   {IceBlue, Cornflower, Clay, Blush, Denim, Indigo},
                                                   {Lilac, Rose, IceBlue, Apricot, Cornflower, Plum},
                                                   true};
        static const FClubPalette SidePalette = {{26, 39, 13},
                                                 {39, 27, 14},
                                                 {Sage, IceBlue, Blush, Cornflower, Clay, Olive},
                                                 {Champagne, Butter, Blush, Plum, Apricot, Sage},
                                                 true};
        if (Venue == TEXT("Fugue"))
            return RoomTwo;
        if (Venue == TEXT("Orrery"))
            return UpperPalette;
        if (Venue == TEXT("Motley"))
            return GardenPalette;
        if (Venue == TEXT("Wyrd"))
            return SidePalette;
        static const FClubPalette Hillside = {{21, 33, 25},
                                              {25, 28, 26},
                                              {Linen, Clay, Olive, Bronze, Apricot, Sage},
                                              {Butter, Plum, Sage, Blush, Champagne, Clay},
                                              true};
        if (Venue == TEXT("Hillside"))
            return Hillside;
        return BasePalette;
    }

    template <int32 N> FLinearColor Swatch(const FLinearColor (&Colors)[N], FRandomStream& Stream)
    {
        return Colors[Stream.RandHelper(N)];
    }

    FLinearColor OutfitTop(const FClubPalette& Palette, const FMix& Mix, int32 Roll, bool bWoman, int32 Fabric,
                           FRandomStream& Stream)
    {
        static const FLinearColor Dark[] = {Black,       Black,    Black, Charcoal, Charcoal,
                                            WashedBlack, Graphite, Ink,   Espresso};
        static const FLinearColor Light[] = {White, White, Cream, Chalk, Linen, Fog, Pearl};
        static const FLinearColor Earth[] = {Grey, Stone, Mushroom, Tobacco, Slate, Brown, Beige};
        static const FLinearColor Sun[] = {Beige, Stone, Camel, Mushroom, Khaki, Tobacco, Grey};
        static const FLinearColor Metal[] = {Champagne, Silver, Bronze, Rose, Wine, Cobalt};
        if (Roll < Mix.Dark)
            return Swatch(Dark, Stream);
        if (Fabric == 2)
            return Swatch(Metal, Stream);
        if (Roll < Mix.Dark + Mix.Light)
            return Swatch(Light, Stream);
        if (Roll < Mix.Dark + Mix.Light + Mix.Earth)
            return Palette.bOpenAir ? Swatch(Sun, Stream) : Swatch(Earth, Stream);
        return bWoman ? Swatch(Palette.Top, Stream) : Swatch(Palette.Shirt, Stream);
    }

    FLinearColor OutfitLower(FLinearColor Base, FLinearColor Top, bool bOpenAir, FRandomStream& Stream)
    {
        // Keep the original cut and denim frequency. Pair strong tops with quiet bottoms.
        static const FLinearColor Jeans[] = {RawDenim, Denim, FadedDenim, Slate};
        static const FLinearColor Dark[] = {Black, Black, Charcoal, Graphite, WashedBlack, Ink, Espresso};
        static const FLinearColor Light[] = {Cream, Linen, Beige, Stone, Khaki};
        static const FLinearColor Mid[] = {Grey, Slate, Mushroom, Tobacco};
        if (Base.Equals(Denim))
            return Swatch(Jeans, Stream);
        if (Base.Equals(Beige) || Base.Equals(White) ||
            (bOpenAir && FMath::Max3(Top.R, Top.G, Top.B) < .35f && Stream.FRand() < .23f))
            return Swatch(Light, Stream);
        if (Base.Equals(Grey))
            return Swatch(Mid, Stream);
        return Swatch(Dark, Stream);
    }
}

ABoothCrowd::ABoothCrowd()
{
    PrimaryActorTick.bCanEverTick = true;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    Voice = CreateDefaultSubobject<UCrowdAudio>(TEXT("Voice"));
    Voice->SetupAttachment(RootComponent);
    Voice->bAllowSpatialization = false;
    Voice->bAutoActivate = false;
}

// ---------------------------------------------------------------- what the crowd sounds like
bool UCrowdAudio::LoadLoops(const FString& Folder)
{
    FString E;
    const TCHAR* Files[5] = {TEXT("drops.wav"), TEXT("callers.wav"), TEXT("whistles.wav"),
                             TEXT("whistles_free.wav"), TEXT("shouts.wav")};
    for (int32 K = 0; K < 5; ++K)
        if (!Bank[K].LoadWav(Folder / Files[K], E))
            UE_LOG(LogBooth, Warning, TEXT("crowd: %s"), *E);
    const TPair<const TCHAR*, float*> Names[] = {{TEXT("drop_level"), &Is.DropLevel},
                                                 {TEXT("drop_top"), &Is.DropTop},
                                                 {TEXT("climb_seconds"), &Is.ClimbSeconds},
                                                 {TEXT("climb_low"), &Is.ClimbLow},
                                                 {TEXT("climb_high"), &Is.ClimbHigh},
                                                 {TEXT("murmur"), &Is.Murmur},
                                                 {TEXT("murmur_build"), &Is.MurmurBuild},
                                                 {TEXT("murmur_break"), &Is.MurmurBreak},
                                                 {TEXT("murmur_drop"), &Is.MurmurDrop},
                                                 {TEXT("murmur_drop_beats"), &Is.MurmurDropBeats},
                                                 {TEXT("roar_first"), &Is.RoarFirst},
                                                 {TEXT("roar_first_beats"), &Is.RoarFirstBeats},
                                                 {TEXT("roar_tail"), &Is.RoarTail},
                                                 {TEXT("roar_tail_beats"), &Is.RoarTailBeats},
                                                 {TEXT("callers"), &Is.Callers},
                                                 {TEXT("caller_level"), &Is.CallerLevel},
                                                 {TEXT("caller_first"), &Is.CallerFirst},
                                                 {TEXT("caller_seconds"), &Is.CallerSeconds},
                                                 {TEXT("free_rate"), &Is.FreeRate},
                                                 {TEXT("free_level"), &Is.FreeLevel},
                                                 {TEXT("free_seconds"), &Is.FreeSeconds},
                                                 {TEXT("frees"), &Is.Frees},
                                                 {TEXT("free_slot"), &Is.FreeSlot},
                                                 {TEXT("smoke"), &Is.Smoke},
                                                 {TEXT("whistle_level"), &Is.WhistleLevel},
                                                 {TEXT("whistle_players"), &Is.WhistlePlayers},
                                                 {TEXT("whistle_bars_min"), &Is.WhistleBarsMin},
                                                 {TEXT("whistle_bars_max"), &Is.WhistleBarsMax},
                                                 {TEXT("whistle_early_ms"), &Is.WhistleEarlyMs},
                                                 {TEXT("whistle_spread_ms"), &Is.WhistleSpreadMs},
                                                 {TEXT("drops"), &Is.Drops},
                                                 {TEXT("drop_slot"), &Is.DropSlot},
                                                 {TEXT("drop_lead"), &Is.DropLead},
                                                 {TEXT("whistles"), &Is.Whistles},
                                                 {TEXT("whistle_slot"), &Is.WhistleSlot},
                                                 {TEXT("whistle_pre"), &Is.WhistlePre},
                                                 {TEXT("caller_count"), &Is.CallerCount},
                                                 {TEXT("caller_slot"), &Is.CallerSlot},
                                                 {TEXT("murmur_idle"), &Is.MurmurIdle},
                                                 {TEXT("murmur_muted"), &Is.MurmurMuted},
                                                 {TEXT("open_bed_db"), &Is.OpenBed},
                                                 {TEXT("open_event_db"), &Is.OpenEvent},
                                                 {TEXT("groove_whistles"), &Is.GrooveWhistles},
                                                 {TEXT("groove_woos"), &Is.GrooveWoos},
                                                 {TEXT("break_woos"), &Is.BreakWoos},
                                                 {TEXT("build_woos"), &Is.BuildWoos},
                                                 {TEXT("groove_shouts"), &Is.GrooveShouts},
                                                 {TEXT("break_shouts"), &Is.BreakShouts},
                                                 {TEXT("build_shouts"), &Is.BuildShouts},
                                                 {TEXT("whistle_over_min"), &Is.WhistleOver[0]},
                                                 {TEXT("whistle_over_max"), &Is.WhistleOver[1]},
                                                 {TEXT("woo_over_min"), &Is.WooOver[0]},
                                                 {TEXT("woo_over_max"), &Is.WooOver[1]},
                                                 {TEXT("shout_over_min"), &Is.ShoutOver[0]},
                                                 {TEXT("shout_over_max"), &Is.ShoutOver[1]},
                                                 {TEXT("talk_event_db"), &Is.TalkEvent},
                                                 {TEXT("shouts"), &Is.Shouts},
                                                 {TEXT("shout_slot"), &Is.ShoutSlot}};
    TArray<FString> Lines;
    FFileHelper::LoadFileToStringArray(Lines, *(Folder / TEXT("crowd.txt")));
    for (const FString& Line : Lines)
    {
        FString Name, Value;
        if (Line.Split(TEXT(" "), &Name, &Value))
            for (const auto& N : Names)
                if (Name == N.Key)
                    *N.Value = FCString::Atof(*Value);
    }
    if (!Loop[2].LoadWav(Folder / TEXT("applause.wav"), E))
        UE_LOG(LogBooth, Warning, TEXT("crowd: %s"), *E);
    const bool bLoops =
        Loop[0].LoadWav(Folder / TEXT("murmur.wav"), E) && Loop[1].LoadWav(Folder / TEXT("roar.wav"), E);
    const auto BodyOf = [](const FBoothSong& S) {
        const int32 N = FMath::Max(1, S.SampleRate / 50 * S.Channels);
        TArray<float> P;
        float Top = 0;
        for (int32 A = 0; A + N <= S.Pcm.Num(); A += N)
        {
            float Sum = 0;
            for (int32 K = A; K < A + N; ++K)
                Sum += FMath::Square(S.Pcm[K] / 32768.f);
            P.Add(Sum / N);
            Top = FMath::Max(Top, Sum / N);
        }
        double Sum = 0;
        int32 Many = 0;
        for (float X : P)
            if (X > Top * .01f)
            {
                Sum += X;
                ++Many;
            }
        return Many ? float(FMath::Sqrt(Sum / Many)) : 0.f;
    }; // without the silence in between
    for (int32 K = 0; K < 5; ++K)
        Body[K] = BodyOf(Bank[K]);
    BedBody = BodyOf(Loop[0]);
    return bLoops;
}

void UCrowdAudio::Throw(int32 B, int32 Slot, float Seconds, float Speed, double Wait, float Level, float Pan,
                        bool bFlip)
{
    const FBoothSong& S = Bank[B];
    const int64 Total = S.Pcm.Num() / FMath::Max(1, S.Channels),
                First = int64(double(Slot) * Seconds * S.SampleRate);
    if (First + 2 >= Total || (B == 2 && Wait < -.04 * Rate))
        return; // a whistle that comes too late is not whistled
    for (FShot& Q : Shot)
        if (!Q.From)
        {
            Q.Step = Speed * S.SampleRate / Rate;
            Q.At = First + FMath::Max(0.0, -Wait) * Q.Step;
            Q.End = FMath::Min<int64>(First + int64(double(Seconds) * S.SampleRate), Total) - 2;
            if (Q.At >= Q.End)
                return;
            Q.Wait = FMath::Max(0, FMath::RoundToInt32(Wait));
            Q.Open = Wait < 0 ? 0 : 1;
            Q.L = Level * FMath::Cos(Pan * HALF_PI) * UE_SQRT_2;
            Q.R = Level * FMath::Sin(Pan * HALF_PI) * UE_SQRT_2;
            Q.bFlip = bFlip;
            Q.From = &S;
            return;
        }
}

void UCrowdAudio::Call(int32 Num)
{
    // the time at which this piece of sound starts, without the small hiccups of the machine. The song's own clock
    // points at the middle of a piece, hence the half
    const double Real = FPlatformTime::Seconds();
    Clock += Span;
    Span = Num / 2 / double(Rate);
    Clock = FMath::Abs(Real - Clock) > .06 ? Real : Clock + (Real - Clock) * .05;
    const auto Till = [&](double T) {
        return (T - Clock) * Rate + Num / 4;
    };
    if (const int32 D = Drops;
        D != SeenDrop) // never the same reaction twice in a row, a little faster or slower, sometimes mirrored,
                       // with a few people sticking out at moments of their own
    {
        SeenDrop = D;
        const int32 Kinds = FMath::Max(1, int32(Is.Drops));
        int32 K = int32(Rand01() * Kinds);
        if (K == LastDrop)
            K = (K + 1) % Kinds;
        LastDrop = K;
        const double T = Till(DropAt);
        const float Speed = .96f + .08f * Rand01();
        Throw(0, K, Is.DropSlot, Speed, T - Is.DropLead / Speed * Rate, Is.DropLevel, .5f, Rand01() < .5f);
        for (int32 N = 0; N < int32(Is.Callers); ++N)
        {
            const float R = Rand01(), Loud = .45f + .55f * Rand01(), Pan = .08f + .84f * Rand01(),
                        Fast = .92f + .20f * Rand01();
            Throw(1, int32(Rand01() * Is.CallerCount), Is.CallerSlot, Fast,
                  T + (Is.CallerFirst + (N ? R * R * Is.CallerSeconds : .25f * R)) * Rate,
                  Is.CallerLevel * Loud * (1 - .5f * R), Pan);
        }
    }
    if (Rand01() < Loose * Span)
        Throw(3, int32(Rand01() * Is.Frees), Is.FreeSlot, .95f + .10f * Rand01(), Rand01() * Num / 2,
              Is.FreeLevel * (.4f + .6f * Rand01()),
              .05f + .90f * Rand01()); // now and then somebody whistles for no reason
    // single people between drops. As loud as the bed asks for, so they stay in front of it whatever the bed is set
    // to
    const float Bed = Murmur * BedBody *
                      FMath::Pow(10.f, ((Talk.Talking() ? Is.TalkEvent : 0) + Talk.Is.EventDb +
                                        (Is.OpenEvent - Is.OpenBed) * FBoothRoom::Open) /
                                           20);
    static const int32 From[3] = {3, 1, 4};
    const float Many[3] = {Is.Frees, Is.CallerCount, Is.Shouts},
                Long[3] = {Is.FreeSlot, Is.CallerSlot, Is.ShoutSlot};
    const float* Over[3] = {Is.WhistleOver, Is.WooOver, Is.ShoutOver};
    for (int32 K = 0; K < 3; ++K)
        if (Rand01() < EachMinute[K] / 60 * Span && Body[From[K]] > 0)
        {
            const int32 N = int32(Rand01() * Many[K]);
            const float Fast = .94f + .14f * Rand01(), Up = FMath::Lerp(Over[K][0], Over[K][1], Rand01()),
                        Pan = .04f + .92f * Rand01();
            Throw(From[K], N, Long[K], Fast, Rand01() * Num / 2, Bed / Body[From[K]] * FMath::Pow(10.f, Up / 20),
                  Pan);
        }
    if (const int32 W = Whistles; W != SeenWhistle) // one person whistles all three beats of a bar, others join in
                                                    // here and there; the next bar it is somebody else
    {
        SeenWhistle = W;
        const int32 Kinds = FMath::Max(1, int32(Is.Whistles));
        const float Power = WhistlePower;
        const double T = Till(WhistleAt);
        if (WhistleCount == 0)
        {
            LeadPipe = (LeadPipe + 1 + int32(Rand01() * (Kinds - 1))) % Kinds;
            LeadPan = .12f + .76f * Rand01();
            LeadSpeed = .92f + .16f * Rand01();
        }
        for (int32 N = 0; N < FMath::Max(1, int32(Is.WhistlePlayers)); ++N)
        {
            if (N > 0 && Rand01() > .45f)
                continue;
            const float Speed = N ? .90f + .22f * Rand01() : LeadSpeed * (.985f + .03f * Rand01()),
                        Pan = N ? .05f + .90f * Rand01() : LeadPan,
                        Loud = N ? .25f + .45f * Rand01() : .85f + .15f * Rand01();
            Throw(2, N ? int32(Rand01() * Kinds) : LeadPipe, Is.WhistleSlot, Speed,
                  T + (-Is.WhistlePre / Speed + (Rand01() * Is.WhistleSpreadMs - Is.WhistleEarlyMs) * .001f) * Rate,
                  Power * Loud, Pan);
        }
    }
}

bool UCrowdAudio::Init(int32& SampleRate)
{
    NumChannels = 2;
    Rate = SampleRate;
    if (Talk.Club.bLoft)
        Room.Init(Rate, Talk.Club.Decay, Talk.Club.SkyScale, true);
    else
        Room.Init(Rate);
    Talk.Init(Rate);
    return true;
}

int32 UCrowdAudio::OnGenerateAudio(float* Out, int32 Num)
{
    Call(Num);
    const float Goal[3] = {Murmur, Roar, Applause};
    // 8D: two halves of the dance floor in front of the booth, and the guests on the deck behind it
    const FBooth8D::FHead Head;
    const float FlatGoal = FBooth8D::Mode == 0 ? 1 : 0;
    const FVector3f Where[4] = {{FMath::Clamp(Head.At.X, 400.f, 1200.f), -300, 125},
                                {FMath::Clamp(Head.At.X, 400.f, 1200.f), 300, 125},
                                {-290, -170, 175},
                                {-290, 170, 175}};
    for (int32 S = 0; S < 4; ++S)
        Spot[S].Aim(Head.To(Where[S]),
                    (S < 2 ? .68f : .46f) * 2.68f / (1 + FVector3f::Dist(Where[S], Head.At) / 250), Num / 2, Rate);
    Talk.Aim(Head, Num / 2);
#if !UE_BUILD_SHIPPING
    TArray<float, TInlineAllocator<4096>> Said, Rest, Ring8;
    if (FBoothHear::bOn)
    {
        Ring8.SetNumZeroed(Num);
        Said.SetNumZeroed(Num);
        Rest.SetNumZeroed(Num);
    }
#endif
    for (int32 I = 0; I + 1 < Num; I += 2)
    {
        float X[2] = {}, Back[2] = {}, Ear[2] = {};
        Flat += (FlatGoal - Flat) * .0004f;
        for (int32 L = 0; L < 3; ++L)
        {
            Gain[L] += (Goal[L] - Gain[L]) * (Goal[L] > Gain[L] ? .0002f : (L == 2 ? .0004f : .00002f));
            const int64 N = Loop[L].Pcm.Num() / 2;
            if (!N)
                continue;
            // Let the recording roll independently of the beat. Fade down quickly to leave room for the cheer.
            if (L == 2 && Goal[L] == 0 && Gain[L] < .00001f)
            {
                Gain[L] = 0;
                At[L] = (At[L] + 1) % N;
                continue;
            }
            const int16* P = Loop[L].Pcm.GetData() + At[L] * 2;
            X[0] += P[0] / 32768.f * Gain[L];
            X[1] += P[1] / 32768.f * Gain[L];
            const int16* Q = Loop[L].Pcm.GetData() + (At[L] + N / 2) % N * 2;
            Back[0] += Q[0] / 32768.f * Gain[L];
            Back[1] += Q[1] / 32768.f * Gain[L];
            At[L] = (At[L] + 1) % N;
        }
        for (FShot& Q : Shot)
            if (Q.From)
            {
                if (Q.Wait > 0)
                {
                    --Q.Wait;
                    continue;
                }
                const int64 F = int64(Q.At);
                if (F >= Q.End)
                {
                    Q.From = nullptr;
                    continue;
                }
                const int32 Ch = Q.From->Channels, Far = Ch > 1 ? 1 : 0;
                const float T = float(Q.At - F);
                const int16* P = Q.From->Pcm.GetData() + F * Ch;
                Q.Open += (1 - Q.Open) * .01f;
                Q.At += Q.Step;
                X[Q.bFlip ? 1 : 0] += FMath::Lerp(float(P[0]), float(P[Ch]), T) / 32768.f * Q.Open * Q.L;
                X[Q.bFlip ? 0 : 1] += FMath::Lerp(float(P[Far]), float(P[Ch + Far]), T) / 32768.f * Q.Open * Q.R;
            }
        for (int32 S = 0; S < 2; ++S)
        {
            Spot[S].Add(X[S], Ear[0], Ear[1]);
            Spot[S + 2].Add(Back[S], Ear[0], Ear[1]);
        }
        float WetL, WetR;
        Room.Run(X[0], X[1], WetL, WetR);
        Wet += (FBoothRoom::Around * .55f - Wet) * .00008f;
        float Word[2] = {};
        Talk.Add(X[0], X[1], Flat, Word[0], Word[1]);
#if !UE_BUILD_SHIPPING
        if (Said.Num())
            for (int32 S = 0; S < 2; ++S)
            {
                Said[I + S] = Word[S] * Inside;
                Ring8[I + S] = Talk.Echo[S] * Inside;
                Rest[I + S] = FMath::Tanh(FMath::Lerp(Ear[S], X[S] * .8f, Flat) + (S ? WetR : WetL) * Wet) * Inside;
            }
#endif
        for (int32 S = 0; S < 2; ++S)
            Out[I + S] =
                FMath::Tanh(FMath::Lerp(Ear[S], X[S] * .8f, Flat) + (S ? WetR : WetL) * Wet + Word[S]) * Inside;
        Inside += (1 - (.8f - .35f * FBoothRoom::Open) * Outside - Inside) * .0002f;
    }
#if !UE_BUILD_SHIPPING
    if (Said.Num())
    {
        FBoothHear::Put(FBoothHear::Voice, Said.GetData(), Num);
        FBoothHear::Put(FBoothHear::Echo, Ring8.GetData(), Num);
        FBoothHear::Put(FBoothHear::Crowd, Rest.GetData(), Num);
    }
#endif
    Tipsy.Run(Out, Num, Rate);
    return Num;
}

void ABoothCrowd::Sound(const FSongMoment& M)
{

    const FCrowdNumbers& Is = Voice->Is;
    const ABoothDeck* D = ABoothDeck::Get(this);
    const int32 Lead = D ? D->Audio->Lead.load() : 0;
    const float Bps = D && D->Song ? D->Song->Bpm / 60 * D->Audio->Deck[Lead].Speed : 0,
                PerSec = FMath::Max(.8f, Bps);
    const bool bFull = D && D->Thump > .3f, bMuted = D && D->Audio->bMute;
    const float S = M.BeatsSinceDrop, To = M.BeatsToDrop, Due = (To - M.Ahead) / PerSec;
    const bool bBuild = M.Part == ESongPart::Build;
    float Mur = Is.Murmur, Ro = .005f; // Due: seconds until the drop sounds
    if (!M.bPlaying)
    {
        Mur = Is.MurmurIdle;
        Ro = .017f;
    }
    else if (Due > 0 && (bBuild || Due < Is.ClimbSeconds))
    {
        Mur = Is.MurmurBuild;
        Ro = Is.ClimbLow * FMath::Pow(Is.ClimbHigh / Is.ClimbLow,
                                      FMath::Max(0.f, 1 - Due / Is.ClimbSeconds) * (bFull ? 1.f : .5f));
    } // with the bass out only you know when the drop comes, so they only get half as far
    else if (M.Part == ESongPart::Breakdown && Due > 0)
    {
        Mur = Is.MurmurBreak;
        Ro = .03f;
    }
    else if (const float Ago = Due > 0 ? S + M.Ahead : -Due * PerSec; Ago < 48)
    {
        if (Ago < Is.MurmurDropBeats)
            Mur = Is.MurmurDrop;
        Ro = Is.RoarFirst * FMath::Exp(-Ago / Is.RoarFirstBeats) +
             Is.RoarTail * FMath::Exp(-Ago / Is.RoarTailBeats) + .005f;
    } // the reaction itself is thrown further down
    for (TActorIterator<ASmokeCannon> C(GetWorld()); C; ++C)
        if (C->SinceFired < 5)
            Ro = FMath::Max(
                Ro, Is.Smoke * (1 - C->SinceFired /
                                        6)); // people scream when the smoke hits, but the smoke is not the drop
    Ro = FMath::Max(Ro, .22f * Cheer); // the people around you react as you walk through
    if (bMuted)
    {
        Mur = FMath::Max(Mur, Is.MurmurMuted);
        Ro = FMath::Max(Ro, .04f);
    } // music muted: the room is still full of people
    if (Mur != Is.MurmurDrop)
        Mur *= FMath::Pow(10.f, (Is.OpenBed * FBoothRoom::Open + Voice->Talk.Is.MurmurDb) /
                                    20); // no walls that give it back
    const ABoothIntro* In = ABoothIntro::Get(this);
    const bool bBreak = M.Part == ESongPart::Breakdown && Due > 0, bRests = !M.bPlaying || bMuted,
               bJust = !bRests && ((Due > 0 && Due < Is.ClimbSeconds) || (S + M.Ahead) < Is.MurmurDropBeats),
               bIn = !(In &&
                       In->bShowing); // the climb, the drop and what comes right after it belong to the whole room
    const float Rate[3] = {bBuild || bBreak || bRests ? 0.f : Is.GrooveWhistles,
                           bBuild             ? Is.BuildWoos * (1 + FMath::Clamp(1 - Due / 12, 0.f, 1.f))
                           : bBreak || bRests ? Is.BreakWoos
                                              : Is.GrooveWoos,
                           bBuild             ? Is.BuildShouts
                           : bBreak || bRests ? Is.BreakShouts
                                              : Is.GrooveShouts};
    for (int32 K = 0; K < 3; ++K)
        Voice->EachMinute[K] =
            bJust || !bIn
                ? 0.f
                : Rate[K] * Voice->Talk.Is.EventRate; // breaks and build-ups have their free whistles already
    if (Voice->Talk.Talking())
        Mur *= FMath::Pow(10.f, -Voice->Talk.Is.MurmurDip / 20);
    Voice->Murmur = Mur;
    Voice->Roar = Ro;
    Voice->Loose = M.bPlaying && !bMuted &&
                           (bBuild || M.Part == ESongPart::Breakdown || (S + M.Ahead) / PerSec < Is.FreeSeconds)
                       ? Is.FreeRate
                       : 0.f;
    const bool bHands = M.bPlaying && !bMuted && (bBuild || (M.Part == ESongPart::Breakdown && M.Tension > .5f)) &&
                        To < 17.f && To > .4f;
    Voice->Applause = bHands ? FMath::Lerp(.065f, .19f, 1.f - To / 17.f) : 0.f;
    // the reaction to a drop, and whistles on beats 1, 2 and 3. Both are called ahead of time with the exact
    // moment, taken from the song as it sounds right now
    if (!M.bPlaying || bMuted || Bps < .8f)
        return;
    FSongMoment Real = D->Song->At(D->Heard(Lead));
    const double Time = FPlatformTime::Seconds();
    if (D->BuildingToSwap())
    {
        // The outgoing song's markers don't know about the filter. Let the room swell,
        // but hold the one-shot until the swap so Back can still cancel it.
        Real.BeatsToDrop = 1000;
        Real.BeatsSinceDrop = Due > 0 ? 1000.f : -Due * PerSec;
        if (Due > 0)
            NextDrop = FMath::Min(NextDrop, Time + Due);
    }
    const float Until = bFull ? Real.BeatsToDrop : 1000, Gone = FMath::Min(S, bFull ? Real.BeatsSinceDrop : 1000.f);
    const bool bSoon = Until / PerSec < Is.DropLead / .96f + .15f;
    if ((bSoon || Gone < 1.5f) && Time > NextDrop)
    {
        NextDrop = Time + 6;
        Voice->DropAt = Time + (bSoon ? Until / PerSec : -FMath::Max(Gone / PerSec, Is.DropTop));
        Voice->Drops = Voice->Drops + 1;
#if !UE_BUILD_SHIPPING
        UE_LOG(LogBooth, Display, TEXT("Crowd drop triggered, since %.2f, until %.2f"), Gone, Until);
#endif
    } // a drop nobody saw coming starts at its loudest
    const int32 Next = FMath::CeilToInt32(Real.Beat - .02f);
    const float Step = Next - Real.Beat;
    if (Next == WhistleBeat || Step / PerSec > .12f)
        return;
    WhistleBeat = Next;
    const int32 Count = (Real.BeatInBar + 3 + Next - FMath::FloorToInt32(Real.Beat)) % 4;
    const float Left = Until - Step,
                After = Left < .3f ? -Left : FMath::Min(S + M.Ahead, bFull ? Real.BeatsSinceDrop : 1000.f) + Step;
    if (After < 1)
        WhistleBars = FMath::RandRange(int32(Is.WhistleBarsMin), int32(Is.WhistleBarsMax));
    float Power = 0;
    if (After < WhistleBars * 4 - .3f)
        Power = Is.WhistleLevel * FMath::Lerp(1.f, .3f, FMath::Max(0.f, After) / (WhistleBars * 4));
    if (Count < 3 && Power > 0)
    {
        Voice->WhistlePower = Power;
        Voice->WhistleCount = Count;
        Voice->WhistleAt = Time + Step / PerSec;
        Voice->Whistles = Voice->Whistles + 1;
    }
}

UInstancedStaticMeshComponent* ABoothCrowd::Part(
    TMap<TPair<UStaticMesh*, UMaterialInterface*>, UInstancedStaticMeshComponent*>& Have, UStaticMesh* M,
    UMaterialInterface* Skin)
{
    if (!M)
        return nullptr;
    if (UInstancedStaticMeshComponent** F = Have.Find({M, Skin}))
        return *F;
    UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this);
    C->SetStaticMesh(M);
    if (Skin)
        C->SetMaterial(0, Skin);
    C->SetMobility(EComponentMobility::Movable);
    C->NumCustomDataFloats = Floats;
    C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    C->SetCastShadow(false);
    C->bAffectDynamicIndirectLighting = false;
    C->bAffectDistanceFieldLighting = false;
    C->SetVisibleInRayTracing(false);
    C->SetBoundsScale(1.5f);
    C->SetupAttachment(RootComponent);
    BoothDensity::Lighten(C, M);
    C->RegisterComponent();
    Parts.Add(C);
    Have.Add({M, Skin}, C);
    return C;
}

void ABoothCrowd::BeginPlay()
{
    Super::BeginPlay();
    if (ABoothDeck* D = ABoothDeck::Get(this))
        AddTickPrerequisiteActor(D);
    LoadTalk();
    if (Voice->LoadLoops(ABoothDeck::ShipDir() / TEXT("sound")))
        Voice->Start();
    else
        UE_LOG(LogBooth, Warning, TEXT("no crowd sound in game/data/sound"));
    Board = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Fx/MPC_Show.MPC_Show"));
    Rnd.Initialize(Seed);
    TMap<TPair<UStaticMesh*, UMaterialInterface*>, UInstancedStaticMeshComponent*> Have;
    TArray<int32> Sex[2];
    for (int32 I = 0; I < Looks.Num(); ++I)
        Sex[Looks[I].bWoman].Add(I);
    if (!Sex[0].Num() || !Sex[1].Num())
        return;
    UStaticMesh* Shade = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
    UInstancedStaticMeshComponent* Blobs = nullptr;

    struct FSeen
    {
        FVector At;
        int32 Look;
        FName Face;
        FLinearColor Top = FLinearColor::Transparent;
    };

    TArray<FSeen> Seen;
    if (const AShotsTable* Bar = AShotsTable::Get(this))
        for (const FHostess& H : Bar->Girls)
            if (H.Mesh)
                Seen.Add({H.At, INDEX_NONE,
                          FName(*H.Mesh->GetName().Replace(
                              TEXT("_host"),
                              TEXT("")))}); // guests don't look like the hostess they stand next to either
    // Reserve one existing front-row place per booth, clear of the light over the mixer.
    const FString Venue = UGameplayStatics::GetCurrentLevelName(this);
    const int32 FirstPerson = Seen.Num(); // hostesses precede the crowd
    const FClubPalette& Palette = PaletteFor(Venue);
    const auto FloorStyle = Venue == TEXT("Fugue")      ? BoothGroove::Fugue
                            : Venue == TEXT("Wyrd")     ? BoothGroove::Wyrd
                            : Venue == TEXT("Motley")   ? BoothGroove::Motley
                            : Venue == TEXT("Orrery")   ? BoothGroove::Orrery
                            : Venue == TEXT("Loft")     ? BoothGroove::Loft
                            : Venue == TEXT("Hillside") ? BoothGroove::Hillside
                                                        : BoothGroove::IslandCore;
#if !UE_BUILD_SHIPPING
    bDanceReview = FParse::Param(FCommandLine::Get(), TEXT("DanceReview"));
    if (bDanceReview)
        if (ABoothShow* Review = ABoothShow::Get(this))
            AddTickPrerequisiteActor(Review);
#endif
    const uint32 DyeSeed = HashCombineFast(uint32(Seed), GetTypeHash(Venue));
#if !UE_BUILD_SHIPPING
    const bool bCheckWardrobe = FParse::Param(FCommandLine::Get(), TEXT("CheckWardrobe"));
#endif
    const bool bRoomFour = Venue == TEXT("Motley");
    bLoft = Venue == TEXT("Loft");
    // Finish the array before keeping pointers to individual guests.
    BoothDensity::Fill(Venue, Spots, this);
    if (bLoft)
        Wall.Open(this);
    if (Venue == TEXT("Hillside"))
        BoothHillside::Fill(Spots);
    // The stage cast uses existing high-detail, fully textured adult looks.
    // The crop and shorts cuts use the same pose atlases as the rest of the
    // room. Keep ordinary casting and its random stream independent of this.
    int32 PodiumLooks[4] = {INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE};
    const FCrowdSpot* FanSpot = nullptr;
    // Only the departing guest needs independently hideable body and clothing.
    decltype(Have) FanParts;
    decltype(Have) BehindParts;
    if (FloorStyle == BoothGroove::Fugue)
    {
        const FName Wardrobe[] = {TEXT("MI_Female_Party_01_crop_shorts"), TEXT("MI_Female_Shades_03_crop_skirt"),
                                  TEXT("MI_Female_Party_02_crop_skirt"), TEXT("MI_Female_Adult_03_crop_skirt")};
        for (int32 J = 0; J < 4; ++J)
        {
            PodiumLooks[J] = Looks.IndexOfByPredicate([&](const FCrowdLook& Look) {
                return Look.bWoman && Look.Near && Look.Skin && Look.Skin->GetFName() == Wardrobe[J];
            });
            if (PodiumLooks[J] == INDEX_NONE)
                UE_LOG(LogBooth, Warning, TEXT("ROOM TWO missing stage outfit %s"), *Wardrobe[J].ToString());
        }
        // The first row immediately behind the DJ. Avoid the middle of the
        // walking lane and the two-phone guest. Each grip belongs to the rig
        // already on that mark, so a map edit cannot move it to a different arm.
        const FVector Anchors[] = {{-126.8, -131.7, 0}, {-116.7, -84.9, 0}, {-116.3, 85.5, 0}, {-126.8, 130.2, 0}};
        // Take Who from each serialized Fugue spot. The Blender export has
        // the same floor marks but an earlier cast on three of these seats.
        const FName Guests[] = {
            TEXT("Female_Glam_17_L0:MI_Female_Glam_17_glam"), TEXT("Female_Sis_32_L0:MI_Female_Glam_32_glam"),
            TEXT("Male_Adult_09_L0:MI_Male_Adult_09_tee"), TEXT("Female_Sis_31_L0:MI_Female_Glam_31_glam")};
        const FCrowdSpot* Front[4] = {};
        TArray<int32, TInlineAllocator<4>> Candidates;
        for (int32 J = 0; J < 4; ++J)
        {
            Front[J] = Spots.FindByPredicate([&](const FCrowdSpot& Q) {
                return Q.bGuest && Q.Booth > 0 && !Q.bStays && Q.Detail == 0 && Q.Who == Guests[J] &&
                       FVector::DistSquared(Q.At, Anchors[J]) < 9.;
            });
            if (Front[J])
                Candidates.Add(J);
        }
        // Draw without replacement until each eligible guest has held it.
        // Skip the previous holder across the boundary between rounds.
        static uint8 Served = 0;
        static int32 LastFan = INDEX_NONE;
        UE_LOG(LogBooth, Display, TEXT("ROOM TWO sign draw %d eligible"), Candidates.Num());
        const auto HasHeld = [](int32 Seat) {
            return (Served & (1u << Seat)) != 0;
        };
        if (Candidates.ContainsByPredicate([&](int32 Seat) { return !HasHeld(Seat); }))
            Candidates.RemoveAll(HasHeld);
        else
            Served = 0;
        if (Candidates.Num() > 1)
            Candidates.RemoveSingle(LastFan);
        if (Candidates.Num())
        {
            FRandomStream Draw(int32(FGuid::NewGuid().A));
            FanSeat = Candidates[Draw.RandHelper(Candidates.Num())];
            FanBoard = BoothFan::Make(this);
            if (FanBoard.IsValid())
            {
                Served |= 1u << FanSeat;
                LastFan = FanSeat;
                FanSpot = Front[FanSeat];
                Arrival = ABoothIntro::Get(this);
                if (ABoothShow* Show = ABoothShow::Get(this))
                    AddTickPrerequisiteActor(Show);
            }
        }
        if (!FanSpot)
            UE_LOG(LogBooth, Warning, TEXT("ROOM TWO fan or cardboard cutout unavailable"));
    }
    const FCrowdSpot *GuestASpot = nullptr, *GuestBSpot = nullptr;
    UStaticMesh *GuestAMesh = nullptr, *GuestBMesh = nullptr;
    UMaterialInterface *GuestASkin = nullptr, *GuestBSkin = nullptr;
    if (bLoft)
    {
        GuestAMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Crowd/GuestA/GuestA/StaticMeshes/GuestA.GuestA"));
        GuestASkin = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Crowd/GuestA/MI_GuestA.MI_GuestA"));
        GuestBMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Crowd/GuestB/GuestB/StaticMeshes/GuestB.GuestB"));
        GuestBSkin = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Crowd/GuestB/MI_GuestB.MI_GuestB"));
        // Replace two existing guests on opposite sides of the walkable lane.
        // Keep each guest's movement bounds, and never disturb the dance floor.
        auto FrontRow = [this](const FVector& Where) -> const FCrowdSpot* {
            double Best = TNumericLimits<double>::Max();
            const FCrowdSpot* Seat = nullptr;
            for (const FCrowdSpot& Q : Spots)
            {
                if (!Q.bGuest || Q.bStays || Q.Detail != 0 || FMath::Abs(Q.At.Z) > 8. || Q.At.X > -70. ||
                    Q.At.X < -215. || Where.Y * Q.At.Y <= 0.)
                    continue;
                const double D = FVector::DistSquared2D(Q.At, Where);
                if (D < Best)
                {
                    Best = D;
                    Seat = &Q;
                }
            }
            return Seat;
        };
        if (GuestAMesh && GuestASkin)
            GuestASpot = FrontRow(FVector(-124, -122, 0));
        if (GuestBMesh && GuestBSkin)
            GuestBSpot = FrontRow(FVector(-131, 64, 0));
        if (!GuestASpot || !GuestBSpot)
            UE_LOG(LogBooth, Warning, TEXT("ROOM SIX front row incomplete"));
    }
    const FCrowdSpot* AtDecks = nullptr;
    UStaticMesh* TwinMesh = nullptr;
    UMaterialInterface* TwinSkin = nullptr;
    if (Venue == TEXT("Fugue") || Venue == TEXT("Orrery") || Venue == TEXT("Wyrd"))
    {
        // ROOM TWO: left of the DJ. ROOM FIVE: first group behind the right monitor.
        // ROOM THREE: further around the left shoulder. Keep the seat's own movement limits.
        const FVector Place = Venue == TEXT("Fugue")    ? FVector(-82.5, -136., 0.)
                              : Venue == TEXT("Orrery") ? FVector(-173.3, 120.6, 0.)
                                                        : FVector(-132.7, -155.8, 0.);
        double Nearest = 40.;
        for (const FCrowdSpot& Q : Spots)
        {
            if (!Q.bGuest || Q.bStays || Q.Booth <= 0 || FMath::Abs(Q.At.Z) > 10 || FMath::Abs(Q.At.Y) < 100)
                continue;
            const double D = FVector::Dist2D(Q.At, Place);
            if (D < Nearest)
            {
                Nearest = D;
                AtDecks = &Q;
            }
        }
        if (AtDecks)
        {
            TwinMesh =
                LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Crowd/TwoPhones/GuestE/StaticMeshes/GuestE.GuestE"));
            TwinSkin = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Crowd/TwoPhones/MI_GuestE.MI_GuestE"));
        }
        if (!AtDecks || !TwinMesh || !TwinSkin)
            UE_LOG(LogBooth, Warning, TEXT("Two-phone guest unavailable in %s"), *Venue);
    }
    // Front of the guest group, just over the DJ's right shoulder.
    // In Wyrd the camera guest is across the booth, on the other side.
    const FCrowdSpot* DonSpot = nullptr;
    UStaticMesh* DonMesh = nullptr;
    UMaterialInterface* DonSkin = nullptr;
    if (Venue == TEXT("IslandCore") || Venue == TEXT("Wyrd"))
    {
        const FVector Place = Venue == TEXT("IslandCore") ? FVector(-136., 126., 0.) : FVector(-129.1, 140.6, 0.);
        double Nearest = 15.;
        for (const FCrowdSpot& Q : Spots)
        {
            if (!Q.bGuest || Q.bStays || Q.Detail != 0)
                continue;
            if (AtDecks && (Q.At.Y * AtDecks->At.Y >= 0 || FVector::Dist2D(Q.At, AtDecks->At) < 290.))
                continue;
            const double D = FVector::Dist(Q.At, Place);
            if (D < Nearest)
            {
                Nearest = D;
                DonSpot = &Q;
            }
        }
        if (DonSpot)
        {
            DonMesh =
                LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Crowd/GuestF/GuestF/StaticMeshes/GuestF.GuestF"));
            DonSkin = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Crowd/GuestF/MI_GuestF.MI_GuestF"));
        }
        if (!DonSpot || !DonMesh || !DonSkin)
        {
            DonSpot = nullptr;
            UE_LOG(LogBooth, Warning, TEXT("Guest F unavailable in %s"), *Venue);
        }
    }
    // All posts replace ordinary floor positions. Keep the two sets of guests separate.
    const FCrowdSpot* GuardSpots[6] = {};
    int32 GuardLooks[6] = {};
    const FCrowdSpot* BrimSpot = nullptr;
    UStaticMesh* BrimMesh = nullptr;
    UMaterialInterface* BrimSkin = nullptr;
    if (bRoomFour || bLoft)
    {
        const FVector2D Indoor[] = {{302, -405}, {286, 251}, {603, -591}, {682, 195}, {975, -487}, {1080, 203}};
        const FVector2D Posts[] = {{306, -308}, {252, 235}, {577, -451}, {667, 400}, {933, -150}, {938, -614}};
        const FName Shirts[] = {TEXT("MI_Male_Adult_16_tee"),   TEXT("MI_Male_Adult_01_tee"),
                                TEXT("MI_Male_Adult_08_shirt"), TEXT("MI_Male_Adult_09_tee"),
                                TEXT("MI_Male_Adult_16_tee"),   TEXT("MI_Male_Shades_08_shirt")};
        for (int32 J = 0; J < UE_ARRAY_COUNT(Posts); ++J)
        {
            GuardLooks[J] = Looks.IndexOfByPredicate([&](const FCrowdLook& Q) {
                return !Q.bWoman && Q.Near && Q.Skin && Q.Skin->GetFName() == Shirts[J];
            });
            if (GuardLooks[J] == INDEX_NONE)
                continue;
            double Best = 95.; // disjoint search radii prevent assigning one person to two posts
            for (const FCrowdSpot& Q : Spots)
            {
                if (Q.bGuest || Q.Booth > 0 || !Q.Who.IsNone() || FMath::Abs(Q.At.Z + (bLoft ? 62. : 80.)) > 2.)
                    continue;
                const double D = (FVector2D(Q.At) - (bLoft ? Indoor[J] : Posts[J])).Size();
                if (D < Best)
                {
                    Best = D;
                    GuardSpots[J] = &Q;
                }
            }
        }
    }
    if (bRoomFour)
    {
        // GuestD replaces the man in black in the BesideR group, one
        // guest in from the right monitor. Use the existing booth movement.
        const FVector Place(-83.6, 134.5, 0.);
        double Nearest = 15.;
        for (const FCrowdSpot& Q : Spots)
        {
            if (!Q.bGuest || Q.Booth <= 0 || Q.bStays || Q.Detail != 0)
                continue;
            const double D = FVector::Dist(Q.At, Place);
            if (D < Nearest)
            {
                Nearest = D;
                BrimSpot = &Q;
            }
        }
        if (BrimSpot)
        {
            BrimMesh = LoadObject<UStaticMesh>(
                nullptr, TEXT("/Game/Crowd/BrimGuest/BrimGuest/StaticMeshes/BrimGuest.BrimGuest"));
            BrimSkin =
                LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Crowd/BrimGuest/MI_BrimGuest.MI_BrimGuest"));
        }
        if (!BrimSpot || !BrimMesh || !BrimSkin)
            UE_LOG(LogBooth, Warning, TEXT("Brim guest unavailable in %s"), *Venue);
    }
    // These six variations are built on the Adult_08 rig. Load after forming the
    // original casting pools so extra hairstyles don't give one face six votes.
    const TCHAR* ClubStyles[] = {TEXT("AfroLinen"), TEXT("AfroShades"), TEXT("LocsLoose"),
                                 TEXT("LocsUp"),    TEXT("BaldCrew"),   TEXT("BaldShades")};
    const TCHAR* ClubSheets[] = {TEXT("GP_06"), TEXT("GP_06"), TEXT("GP_11"),
                                 TEXT("GP_08"), TEXT("GP_11"), TEXT("GP_11")};
    const int32 FirstStyle = Looks.Num();
    const int32 Rig = Looks.IndexOfByPredicate(
        [](const FCrowdLook& Q) { return Q.Skin && Q.Skin->GetFName() == TEXT("MI_Male_Adult_08_shirt"); });
    if (Rig != INDEX_NONE)
    {
        for (int32 I = 0; I < UE_ARRAY_COUNT(ClubStyles); ++I)
        {
            const auto MeshFor = [&](int32 Detail) {
                const FString Name = FString::Printf(TEXT("%s_L%d"), ClubStyles[I], Detail);
                return LoadObject<UStaticMesh>(
                    nullptr,
                    *FString::Printf(TEXT("/Game/Crowd/ClubMen/%s/StaticMeshes/%s.%s"), *Name, *Name, *Name));
            };
            FCrowdLook Extra = Looks[Rig]; // phone and hand stay on the same clip
            Extra.Near = MeshFor(0);
            Extra.Mid = MeshFor(1);
            Extra.Far = MeshFor(2);
            Extra.Skin = LoadObject<UMaterialInterface>(
                nullptr, *FString::Printf(TEXT("/Game/Crowd/ClubMen/MI_%s.MI_%s"), ClubSheets[I], ClubSheets[I]));
            Extra.Face = FName(ClubStyles[I]);
            if (!Extra.Near || !Extra.Mid || !Extra.Far || !Extra.Skin || !Extra.Phone || !Extra.PhoneSkin)
                break;
            Looks.Add(Extra);
        }
    }
    // Share the phone meshes whose local bounds include all 31 motion clips.
    // Keep the matching rig from this map when running against older cooked data.
    if (bRoomFour)
    {
        TMap<UStaticMesh*, UStaticMesh*> Animated;
        for (FCrowdLook& Look : Looks)
        {
            UStaticMesh* Base = Look.Phone.Get();
            if (!Base)
                continue;
            if (!Animated.Contains(Base))
            {
                const FString N = Base->GetName();
                const FString Path = FString::Printf(TEXT("/Game/Loft/Handsets/%s.%s"), *N, *N);
                Animated.Add(Base, LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet));
            }
            if (UStaticMesh* Bounded = Animated.FindRef(Base))
                Look.Phone = Bounded;
        }
    }
    const bool bClubLooks = Looks.Num() == FirstStyle + UE_ARRAY_COUNT(ClubStyles);
    if (!bClubLooks)
        UE_LOG(LogBooth, Warning, TEXT("Club men unavailable in %s"), *Venue);
    // Across the DJ from GuestD, in the left monitor group. Register this
    // look after the random pools so it only replaces the chosen booth spot.
    const FCrowdSpot* GuestCSpot = nullptr;
    int32 GuestCLook = INDEX_NONE;
    if (bRoomFour)
    {
        const FVector BesideLeft(-82., -137.6, 0.);
        double Best = 15.;
        for (const FCrowdSpot& Q : Spots)
        {
            if (!Q.bGuest || Q.Booth <= 0 || Q.bStays || Q.Detail != 0)
                continue;
            const double D = FVector::Dist(Q.At, BesideLeft);
            if (D < Best)
            {
                Best = D;
                GuestCSpot = &Q;
            }
        }
        if (GuestCSpot)
        {
            FCrowdLook GuestC{};
            GuestC.Near =
                LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Crowd/GuestC/GuestC/StaticMeshes/GuestC.GuestC"));
            GuestC.Skin = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Crowd/GuestC/MI_GuestC.MI_GuestC"));
            GuestC.Face = TEXT("GuestC");
            GuestC.bBooth = true;
            if (GuestC.Near && GuestC.Skin)
                GuestCLook = Looks.Add(GuestC);
        }
        if (GuestCLook == INDEX_NONE)
            UE_LOG(LogBooth, Warning, TEXT("GuestC guest unavailable in %s"), *Venue);
    }
    TArray<FVector> StylePlaces[3];
    bool InBooth[3] = {};
    TArray<FIntPoint> Pairs;
    int32 Spared = 0;
    // Keep the registration local to this venue. Query the final body before
    // choosing its mesh, without changing the cast or any of its random rolls.
    TArray<FVector, TInlineAllocator<48>> SocialMarks;
    TArray<int32, TInlineAllocator<48>> Distant;
    for (const auto& A : BoothSocial::Members)
        if (A.Room == FloorStyle)
            SocialMarks.Emplace(A.X, A.Y, A.Z);
    CrowdFinish::FOutfits Finishes(this);
    int32 Movers = 0, Unknown = 0;
    bool bOwnDice = false;
    for (const FCrowdSpot& S : Spots)
    {
        if (S.Booth > 0 && !bOwnDice)
        {
            bOwnDice = true;
            Rnd.Initialize(Seed + 101);
        } // the packed places come last
        const bool bW = Rnd.FRand() < (S.Women >= 0 ? S.Women : S.bGuest ? .46f : .27f);
        int32 L = INDEX_NONE;
        float Least = 1e9f;
        TArray<TPair<int32, float>, TInlineAllocator<64>> Close;
        const float CloseRadius = S.Booth > 0 ? 300.f : 280.f;
        const double CloseRadiusSq = FMath::Square(double(CloseRadius));
        for (int32 I = 0; I < Seen.Num(); ++I)
        {
            const double D2 = FVector::DistSquared2D(Seen[I].At, S.At);
            if (D2 >= CloseRadiusSq || FMath::Abs(Seen[I].At.Z - S.At.Z) >= 120)
                continue;
            // Match Dist2D's double square root and the original float cutoff and insertion order.
            const float D = float(FMath::Sqrt(D2));
            if (D < CloseRadius)
                Close.Add({I, D});
        }
        for (int32 I : Sex[bW]) // nobody stands near their own twin: the same person counts most, the same face in
                                // other clothes a bit less, and the closer the worse
        {
            const FCrowdLook& K = Looks[I];
            if (K.bBooth && S.Booth <= 0)
                continue;
            if (!(S.Detail == 0   ? K.Near
                  : S.Detail == 1 ? K.Mid
                                  : K.Far) ||
                (S.bGuest && K.Skin && K.Skin->GetName().Contains(TEXT("tank"))))
                continue;
            float Bad = Rnd.FRand() * .7f +
                        (S.Detail == 0 && bW && !K.bBest ? (S.bGuest ? .5f : 0)
                         : K.bBest && !S.bGuest          ? .3f
                                                         : 0) -
                        (K.bBooth ? .6f * S.Booth : 0);
            for (const TPair<int32, float>& C : Close)
            {
                const FSeen& O = Seen[C.Key];
                Bad += O.Look == I        ? 6 * FMath::Square(FMath::Max(0.f, 1 - C.Value / 280))
                       : O.Face == K.Face ? 4 * FMath::Square(FMath::Max(0.f, 1 - C.Value / 220))
                                          : 0;
            }
            // Keep similar men in shades out of the immediate group even in IslandCore's random casting.
            if (DonSpot && !bW && FVector::DistSquared2D(S.At, DonSpot->At) < 150. * 150. &&
                (K.Face == TEXT("Male_Shades_08") || K.Face == TEXT("Male_Adult_08")))
                continue;
            if (Bad < Least)
            {
                Least = Bad;
                L = I;
            }
        }
        if (!S.Who.IsNone())
        {
            int32 His = INDEX_NONE;
            for (int32 I = 0; I < Looks.Num() && His < 0; ++I)
                if (const FCrowdLook& Q = Looks[I];
                    Q.Near && Q.Skin && (S.Detail == 0 || (S.Detail == 1 ? Q.Mid : Q.Far)) &&
                    FName(*(Q.Near->GetName() + TEXT(":") + Q.Skin->GetName())) == S.Who)
                    His = I;
            if (His >= 0)
                L = His;
            else
                ++Unknown;
        }
        if (L == INDEX_NONE)
            continue;
        const bool bGiven = !S.Who.IsNone();
        const FCrowdLook& K = Looks[L];
        Seen.Add({S.At, L, K.Face});
        FPerson P;
        P.Look = L;
        P.Eager = S.Eager;
        P.Hand = Rnd.FRand();
        P.Film = Rnd.FRand();
        P.Late = S.bGuest ? Rnd.FRandRange(.8f, 2.2f) : Rnd.FRandRange(0.f, 1.2f);
        static const int32 Rests[] = {0,  0,  0,  0,  0,  0,  1,  1, 1, 1, 25, 25,
                                      25, 26, 26, 26, 27, 28, 28, 2, 3, 4, 29, 30};
        P.Rest = Rests[Rnd.RandHelper(UE_ARRAY_COUNT(Rests))];
        Rnd.FRand();
        if (P.Film < .3f && S.Detail < 2 && K.Phone)
            P.Rest %= 5;
        static const int32 Ups[] = {19, 23, 20, 20, 21, 20, 22, 6, 5, 11};
        P.Up = Ups[Rnd.RandHelper(
            10)]; // pointing, soft fists, bent fist pumps, claps: straight arms are the rare ones now
        P.Wild = Rnd.FRand() < .45f ? 8 : Rnd.FRand() < .6f ? 9 : 10;
        P.Still = Rnd.FRand();
        if (S.Booth > 0) // no room: only what stays closest to the body. Measured in the pose files: elbows and
                         // hands within 31 to 39 cm of the middle, the calm sway (12) needs 46. Up in the air there
                         // is room: claps overhead, soft fists, both arms up
        {
            static const int32 Tight[] = {3, 3, 4, 4, 29, 29, 29, 30, 30, 25},
                               High[] = {22, 22, 11, 20, 20, 11, 6, 11};
            P.Rest = Tight[Rnd.RandHelper(P.Phone || (P.Film < .3f && S.Detail < 2 && K.Phone) ? 4 : 10)];
            P.Up = P.Wild = High[Rnd.RandHelper(8)];
            P.Calm = Rnd.FRand() < .5f ? 29 : 30;
            P.Booth = S.Booth;
        }
        const bool bVip = bW && S.bGuest && S.Women >= .5f;
        FLinearColor T = bVip ? Pick(GuestTop, Rnd.FRand())
                         : bW ? Pick(WomanTop, Rnd.FRand())
                              : Pick(ManTop, Rnd.FRand());
        if (S.bGuest && !bVip && Rnd.FRand() < .52f)
            T = Black;
        const FLinearColor B = bW ? Pick(WomanLow, Rnd.FRand()) : Pick(ManLow, Rnd.FRand());
        if (bVip)
            for (int32 Try = 0; Try < 4 && T != Black; ++Try)
            {
                bool bTwice = false;
                for (const FPerson& O : People)
                    if (O.D[0] == T.R && O.D[2] == T.B && FVector::DistSquared2D(O.Home, S.At) < 95 * 95)
                    {
                        bTwice = true;
                        break;
                    }
                if (!bTwice)
                    break;
                T = Pick(GuestTop, Rnd.FRand());
            } // two friends in the same gold dress: no
        float Cloth = 0;
        if (bVip)
        {
            const float R = Rnd.FRand();
            Cloth = R < .24f ? 1 : R < .38f ? 2 : R < .43f ? 3 : 0;
            if (Cloth == 3)
                T = Leopard;
        } // a quarter satin, one in seven sequins, one in twenty leopard: seen in the photos, never the majority
        if (bGiven)
        {
            T = S.Top;
            Cloth = S.Stuff;
        }
        const FLinearColor Lower = bGiven ? S.Low : B;
        const float Init[Floats] = {T.R,
                                    T.G,
                                    T.B,
                                    Lower.R,
                                    Lower.G,
                                    Lower.B,
                                    float(P.Rest),
                                    float(P.Rest),
                                    -100.f,
                                    Rnd.RandHelper(8) * 2 + Rnd.FRandRange(-.06f, .08f),
                                    (Rnd.FRand() < (bW ? .15f : .7f) ? 1.f : 0.f) + 2 * Cloth,
                                    bGiven ? S.Shade : Rnd.FRand(),
                                    0.f,
                                    0.f,
                                    0.f};
        FMemory::Memcpy(P.D, Init, sizeof(Init));
        P.Home = S.At;
        P.Yaw = S.Yaw;
        P.Scale = Rnd.FRandRange(.94f, 1.05f);
        P.Luck = Rnd.FRand();
        P.Quick = Rnd.FRandRange(3.2f, 7.5f);
        P.bMoves =
            S.bGuest && !S.bStays && S.At.X < (Pocket > 0 ? -10 : -60) &&
            S.At.X > -382 - FMath::Max(98.f, DeckCorner) && S.At.Z < 60 &&
            FMath::Abs(S.At.Y) < (S.At.X > -150 ? FMath::Max3(DeckWide, DjFloorRight, DjFloorLeft) : DeckWide) + 27;
        P.bDj = S.At.X > -150 && (Barrier() || FMath::Abs(S.At.Y) > DjFloorIn - 12 || S.At.X > -100);
        P.bWatch = S.Booth > 0 && !P.bMoves;
        Movers += P.bMoves;
        if (S.Detail == BoothDensity::Behind)
        {
            P.Scale = .94f;
            P.Hand = 2.f;
        }
        // After normal rolls, so an assignment doesn't change the random choices for other people.
        if (bRoomFour || bLoft)
            for (int32 J = 0; J < UE_ARRAY_COUNT(GuardSpots); ++J)
                if (GuardSpots[J] == &S)
                {
                    P.bGuard = true;
                    P.Look = GuardLooks[J];
                    P.Scale = 1.18f;
                    P.Yaw = (FVector(bLoft ? 730 : 430, -60, S.At.Z) - S.At).Rotation().Yaw;
                    P.Rest = P.Calm = bLoft ? 12 : J & 1 ? BoothGuard::Shift : BoothGuard::Stand;
                    P.Up = P.Wild = 23;
                    P.Film = P.Hand = 1.f;
                    P.Eager = 0.f;
                    P.D[0] = P.D[1] = .008f;
                    P.D[2] = .010f; // black cotton
                    P.D[3] = P.D[4] = .013f;
                    P.D[5] = .016f; // charcoal trousers
                    P.D[6] = P.D[7] = float(P.Rest);
                    P.D[10] = 0.f; // matte fabric, black shoes
                    Seen.Last().Look = P.Look;
                    Seen.Last().Face = Looks[P.Look].Face;
                    break;
                }
        if (P.bGuard)
        {
            GuardPosts[Guards.Num()] = BoothGuard::FPost(Guards.Num());
            Guards.Add(People.Num());
        }
        if (&S == AtDecks && TwinMesh && TwinSkin)
        {
            P.bTwoPhones = true;
            P.Yaw = (FVector(-52, 0, 0) - P.Home).Rotation().Yaw;
            P.Scale = 1.f;
            P.Rest = P.Calm = P.Up = P.Wild = 0;
            P.D[6] = P.D[7] = P.D[10] = 0;
            P.D[11] = .118f;
            UE_LOG(LogBooth, Display, TEXT("Two-phone guest in %s at %s"), *Venue, *P.Home.ToString());
        }
        if (&S == GuestASpot || &S == GuestBSpot)
        {
            // Each custom atlas contains one private 16-beat clip at row zero.
            P.bGuestA = &S == GuestASpot;
            P.bGuestB = &S == GuestBSpot;
            P.Scale = 1.f;
            P.Yaw = (FVector(-52, 0, 0) - P.Home).Rotation().Yaw;
            P.Rest = P.Calm = P.Up = P.Wild = 0;
            P.Film = P.Hand = 1.f;
            if (P.bGuestA)
            {
                P.D[0] = P.D[1] = P.D[2] = .46f;
                P.D[3] = .011f;
                P.D[4] = .014f;
                P.D[5] = .022f;
            }
            else
            {
                P.D[0] = .075f;
                P.D[1] = .070f;
                P.D[2] = .083f;
                P.D[3] = P.D[4] = .030f;
                P.D[5] = .035f;
            }
            P.D[6] = P.D[7] = P.D[9] = P.D[10] = 0.f;
            P.D[11] = .104f;
            UE_LOG(LogBooth, Display, TEXT("%s in %s at %s"), P.bGuestA ? TEXT("GuestA") : TEXT("GuestB"), *Venue,
                   *P.Home.ToString());
        }
        if (&S == DonSpot)
        {
            P.bGuestF = true;
            // Use the open side of the first row for his wider shoulders, clear
            // of the rail in IslandCore and between the two dancers in Wyrd.
            P.Home = Venue == TEXT("IslandCore") ? FVector(-80., 158., S.At.Z) : FVector(-123., 148., S.At.Z);
            P.Yaw = (FVector(-52., 0., P.Home.Z) - P.Home).Rotation().Yaw;
            P.Scale = 208.f / 180.974f; // Keep his proportions and both feet on the booth floor.
            P.Rest = P.Up = P.Wild = 25; // small two-step, hands low
            P.Calm = 29; // gentle weight shifts
            P.Film = P.Hand = 1.f;
            P.D[0] = Black.R;
            P.D[1] = Black.G;
            P.D[2] = Black.B;
            P.D[3] = P.D[4] = .014f;
            P.D[5] = .016f;
            P.D[6] = P.D[7] = float(P.Rest);
            P.D[10] = 0.f;
            P.D[11] = .118f;
            UE_LOG(LogBooth, Display, TEXT("Guest F in %s at %s"), *Venue, *P.Home.ToString());
        }
        P.bGuestD = &S == BrimSpot && BrimMesh && BrimSkin && !P.bGuard;
        if (P.bGuestD)
        {
            P.D[0] = .083f;
            P.D[1] = .009f;
            P.D[2] = .016f;
            P.D[3] = P.D[4] = .017f;
            P.D[5] = .022f;
            P.Yaw = (FVector(-52., 0., P.Home.Z) - P.Home).Rotation().Yaw;
            P.Scale = 186.f / 180.90f;
            P.Rest = P.Up = P.Wild = 25;
            P.Calm = 29;
            P.Film = P.Hand = 1.f;
            P.D[6] = P.D[7] = float(P.Rest);
            P.D[10] = 0.f;
            P.D[11] = .073f;
            UE_LOG(LogBooth, Display, TEXT("GuestD guest in %s at %s (booth %d, DJ side %d, moves %d)"), *Venue,
                   *P.Home.ToString(), int32(P.Booth > 0), int32(P.bDj), int32(P.bMoves));
        }
        // Leave room for the chest print at the deck sightline. The adjacent
        // dancer stays in the same pocket beside the left stack.
        if (GuestCLook != INDEX_NONE && P.bDj && S.bGuest && S.Booth > 0 &&
            FVector::DistSquared(S.At, FVector(-48., -112., 0.)) < 4.)
            P.Home.X += 8.;
        const bool bGuestC = &S == GuestCSpot && GuestCLook != INDEX_NONE;
        if (bGuestC)
        {
            P.Look = GuestCLook;
            P.Home.Y = -134.5;
            P.Yaw = (FVector(-52., 0., P.Home.Z) - P.Home).Rotation().Yaw;
            P.Scale = 185.f / 180.90f;
            P.Rest = P.Up = P.Wild = 25;
            P.Calm = 29;
            P.Film = P.Hand = 1.f;
            P.D[3] = .021f;
            P.D[4] = .022f;
            P.D[5] = .024f;
            P.D[6] = P.D[7] = float(P.Rest);
            P.D[10] = 0.f;
            P.D[11] = .145f;
            UE_LOG(LogBooth, Display, TEXT("GuestC guest in %s at %s (booth %d, DJ side %d, moves %d)"), *Venue,
                   *P.Home.ToString(), int32(P.Booth > 0), int32(P.bDj), int32(P.bMoves));
        }
        const bool bFixed = P.bGuard || P.HasOwnDance() || P.bTwoPhones || P.bGuestF || P.bGuestD || bGuestC;
        const int32 StageSlot = FloorStyle == BoothGroove::Fugue && !bFixed && !S.bGuest && S.Booth <= 0 && !bGiven
                                    ? BoothPodium::Find(S.At.X, S.At.Y, S.At.Z)
                                    : INDEX_NONE;
        if (StageSlot >= 0)
        {
            P.Look = PodiumLooks[StageSlot & 3];
            if (P.Look == INDEX_NONE)
                P.Look = Looks.IndexOfByPredicate([](const FCrowdLook& Q) { return Q.bWoman && Q.Near && Q.Skin; });
            if (P.Look == INDEX_NONE)
            {
                Seen.Pop();
                continue;
            }
            Seen.Last().Look = P.Look;
            Seen.Last().Face = Looks[P.Look].Face;
        }
        // Cast regular men only. Give each silhouette a chance at the decks and
        // scatter the others across the floor, balconies and tables. Stay off staff posts.
        if (bClubLooks && !K.bWoman && !bFixed && StageSlot < 0 && &S != FanSpot)
        {
            FRandomStream Choice(HashCombineFast(DyeSeed ^ 0x6B9DDF41u, GetTypeHash(S.At)));
            const bool bCloseGuest = S.bGuest && FVector::DistSquared(S.At, FVector(-52, 0, 0)) < 285. * 285.;
            if (bCloseGuest || Choice.FRand() < .225f)
            {
                const int32 Start = Choice.RandHelper(3);
                for (int32 Try = 0; Try < 3; ++Try)
                {
                    const int32 Family = (Start + Try) % 3;
                    if (bCloseGuest && InBooth[Family])
                        continue;
                    bool bClear = true;
                    for (int32 Group = 0; Group < 3 && bClear; ++Group)
                    {
                        const double Separation = Group == Family ? 305. : bCloseGuest ? 92. : 78.;
                        for (const FVector& At : StylePlaces[Group])
                            if (FVector::DistSquared(At, S.At) < Separation * Separation)
                            {
                                bClear = false;
                                break;
                            }
                    }
                    if (!bClear)
                        continue;
                    // Sleeveless tops stay on the more casual floors.
                    const bool bAlternate = Choice.FRand() < (Palette.bOpenAir ? .48f : .28f) &&
                                            (Family != 1 || (!S.bGuest && Venue != TEXT("IslandCore")));
                    P.Look = FirstStyle + 2 * Family + int32(bAlternate);
                    StylePlaces[Family].Add(S.At);
                    if (bCloseGuest)
                        InBooth[Family] = true;
                    P.D[10] = float(int32(P.D[10]) & 1);
                    P.D[11] = Family == 0 ? Choice.FRandRange(.004f, .036f) : Choice.FRandRange(.022f, .096f);
#if !UE_BUILD_SHIPPING
                    if (bCheckWardrobe)
                        UE_LOG(LogBooth, Display, TEXT("CAST %s %d %s %d %d %d %.0f %.0f %.0f"), *Venue,
                               People.Num(), ClubStyles[P.Look - FirstStyle], S.Detail, int32(S.bGuest),
                               int32(bCloseGuest), S.At.X, S.At.Y, S.At.Z);
#endif
                    break;
                }
            }
        }
        // IslandCore's original rear guest marks are in several tightly nested
        // rows. Leave the conflicting anonymous marks unoccupied. Do this
        // after the cast roll to preserve everyone else's random stream.
        if (FloorStyle == BoothGroove::IslandCore && S.bGuest && !bFixed && !bGiven && P.bMoves && !P.bDj &&
            S.Booth <= 0 && FMath::Abs(S.At.Z - 30.) < 1.)
        {
            bool Crowded = false;
            for (const auto& Adj : Close)
            {
                const int32 Other = Adj.Key - FirstPerson;
                if (Adj.Value >= 49 || !People.IsValidIndex(Other))
                    continue;
                const FPerson& Next = People[Other];
                if (Next.Dance.Guest && FMath::Abs(P.Home.Z - Next.Home.Z) < 18.)
                {
                    Crowded = true;
                    break;
                }
            }
            if (Crowded)
            {
                Seen.Pop();
                --Movers;
                ++Spared;
                continue;
            }
        }
        const FCrowdLook& Body = Looks[P.Look];
        // Use the existing nearby list once, in both directions. Each dancer
        // owns their local coordinates even if facing away from the stage.
        P.Dance.Regular = !bFixed;
        P.Dance.Woman = Body.bWoman;
        P.Dance.Booth = S.Booth > 0 || (S.bGuest && P.bMoves && FMath::Abs(P.Home.Z) < 55.);
        P.Dance.Guest = S.bGuest;
        P.Dance.StageSlot = StageSlot;
        P.Dance.Seed = HashCombineFast(DyeSeed ^ 0x513ab72u, GetTypeHash(S.At));
        P.Dance.Room = FloorStyle;
        P.Dance.Group = GetTypeHash(FIntVector(FMath::FloorToInt(S.At.X / 164.), FMath::FloorToInt(S.At.Y / 164.),
                                               FMath::RoundToInt(S.At.Z / 48.)));
        if (!bFixed)
            P.D[9] = P.Dance.Phase();
        if (&S == FanSpot)
        {
            FanGuest = People.Num();
            P.bFan = true;
            // Soft fists close to the chest. The hand toward the aisle keeps
            // the little print by the shoulder between the front-row guests.
            constexpr float Turns[] = {8.f, -24.f, 5.f, -24.f};
            constexpr float Heights[] = {.95f, .94f, .933f, .94f};
            P.Yaw = (FVector(-52, 0, 0) - P.Home).Rotation().Yaw + Turns[FanSeat];
            // The two inside guests step half a foot forward so the free
            // fist swings clear of the adjoining guest at the rail.
            if (FanSeat == 1 || FanSeat == 2)
            {
                P.Home.X += 16.;
                Seen.Last().At = P.Home;
            }
            P.Scale = Heights[FanSeat];
            P.Rest = P.Calm = P.Up = P.Wild = 20;
            P.D[6] = P.D[7] = float(P.Rest);
            P.Hand = P.Film = 1.f;
        }
        if (StageSlot >= 0)
        {
            // Spread the silhouettes in the view from the decks. Each woman stays
            // on her own box, clear of the step, drinks and the staggered corners.
            const auto& Mark = BoothPodium::Stage[StageSlot & 3];
            if (StageSlot < 4)
            {
                P.Home.X = Mark.X;
                P.Home.Y = Mark.Y;
                P.Yaw = Mark.Yaw;
                P.Scale = Mark.Scale;
                P.D[9] = Mark.Phase;
                Seen.Last().At = P.Home;
            }
            else
                P.Yaw = (FVector(-52, 0, S.At.Z) - P.Home).Rotation().Yaw + (StageSlot % 2 ? 11.f : -9.f);
            P.Film = 1.f;
            P.Late = Mark.Lag;
            P.Eager = 1.f;
        }
        for (const auto& Adj : Close)
        {
            const int32 Other = Adj.Key - FirstPerson;
            if (Adj.Value > 118 || !People.IsValidIndex(Other))
                continue;
            FPerson& Neighbour = People[Other];
            if (FMath::Abs(P.Home.Z - Neighbour.Home.Z) > 62)
                continue;
            Pairs.Emplace(Other, People.Num());
        }
        // Anonymous distant marks cannot receive a phone or be called for dialogue.
        // Keep the medium mesh for their hands and faces on the nearer rails
        // and in the dining areas seen by the fly-in lens.
        bool bSocialDetail = false;
        if (S.Detail == 2 && !bFixed && !bGiven && !P.bMoves && !P.bWatch && !P.bFan && StageSlot < 0 &&
            S.Booth <= 0)
        {
            const double Dist2 = FVector::DistSquared2D(P.Home, FVector(-52, 0, 0));
            if (Dist2 > 850. * 850. &&
                SocialMarks.ContainsByPredicate([&P](const FVector& At) { return P.Home.Equals(At, .75); }))
            {
                Distant.Add(People.Num());
                bSocialDetail = Body.Mid && (Dist2 < 1600. * 1600. || FloorStyle == BoothGroove::Hillside ||
                                             FloorStyle == BoothGroove::Wyrd || FloorStyle == BoothGroove::Motley);
            }
        }
        const FTransform X(FRotator(0, P.Yaw - 90.f, 0), P.Home,
                           P.bGuard ? FVector(1.32, 1.32, P.Scale) : FVector(P.Scale));
        UMaterialInterface* Outfit = Finishes.For(Body.Skin.Get(), bSocialDetail ? 1 : S.Detail, bFixed);
        if (P.bFan)
            P.Mesh = Part(FanParts, Body.Near, Body.Skin);
        else if (P.bGuestD)
            P.Mesh = Part(Have, BrimMesh, BrimSkin);
        else if (P.bGuestB)
            P.Mesh = Part(Have, GuestBMesh, GuestBSkin);
        else if (P.bGuestA)
            P.Mesh = Part(Have, GuestAMesh, GuestASkin);
        else if (P.bGuestF)
            P.Mesh = Part(Have, DonMesh, DonSkin);
        else if (P.bTwoPhones)
            P.Mesh = Part(Have, TwinMesh, TwinSkin);
        else
            P.Mesh = Part(S.Detail == BoothDensity::Behind ? BehindParts : Have,
                          P.bGuard || StageSlot >= 0 || S.Detail == 0 ? Body.Near
                          : S.Detail == 1 || bSocialDetail            ? Body.Mid
                                                                      : Body.Far,
                          Outfit);
        P.At = P.Mesh->AddInstance(X, true);
        if (!bFixed && P.Film < .3f && S.Detail < 2 && Body.Phone)
        {
            if (!bRoomFour && !bLoft)
            {
                P.Phone = Part(P.bFan ? FanParts : Have, Body.Phone, Body.PhoneSkin);
                P.PhoneAt = P.Phone->AddInstance(X, true);
            }
            else if (!S.bGuest && S.At.Z < -60 && Body.PhoneSkin &&
                     LoftClearance::ClearClip(P.Dance, P.Home.X, P.Scale, 7) == 7)
            {
                FilmingSpots.Add(People.Num());
                if (!PhoneProp)
                {
                    PhoneProp = Part(Have, Body.Phone, Body.PhoneSkin);
                    // The phone is only 5 cm tall in the reference pose. Its vertex
                    // animation lifts it ~90 cm above that pose, out of the crowd.
                    if (Body.Phone->GetBounds().BoxExtent.Z < 50.)
                        PhoneProp->SetBoundsScale(44.f);
                    PhoneProp->SetVisibility(false);
                }
            }
        }
        if (!bFixed && Body.Skirt &&
            (StageSlot >= 0 || S.Detail == 0 ||
             (S.Detail == 1 && S.bGuest &&
              FVector::Dist2D(S.At, FVector(-200, 0, 0)) <
                  (S.Booth > 0 ? 450 : 600)))) // further away nobody can tell
        {
            P.Skirt = Part(P.bFan ? FanParts : Have, Body.Skirt, Outfit);
            P.SkirtAt = P.Skirt->AddInstance(X, true);
        }
        // Add the temporary contact shadow last on entry so removing it never renumbers another guest.
        if (!P.bFan && Shade && S.Detail < 2 && (S.bGuest || S.Detail == 0))
        {
            if (!Blobs)
            {
                Blobs =
                    Part(Have, Shade, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Crowd/M_Blob.M_Blob")));
            }
            P.Blob = Blobs->AddInstance(
                FTransform(FRotator::ZeroRotator, P.Home + FVector(0, 0, .7f), FVector(.95f, .95f, 1)), true);
            Shades = Blobs;
        }
        // Do this after casting. The original colours still drive the VIP retries above,
        // so the same faces, movement, shoes, hair and accessories land in the same places.
        // The left spot keeps its original RGB in P.D during the VIP retries.
        // Commit GuestC's white tee at the same time as all final tops below.
        const FLinearColor Original = bGuestC ? White : FLinearColor(P.D[0], P.D[1], P.D[2]);
        FLinearColor NewTop = Original;
        if (!bFixed)
        {
            FRandomStream Dye(HashCombineFast(DyeSeed, GetTypeHash(S.At)));
            const FMix& Mix = S.bGuest ? Palette.Booth : Palette.Floor;
            int32 Roll = Dye.RandHelper(100);
            // Keep the tan base under leopard print. Other fabrics keep their original
            // finish. Try another shade within the same family for nearby repeats.
            if (Cloth != 3)
            {
                // Under red light a row of ink, charcoal and black can read as one block.
                // Break up solid groups in the first rows with one of this club's accents.
                if (S.bGuest && FVector::DistSquared(S.At, FVector(-52, 0, 0)) < 260. * 260. &&
                    Roll < Mix.Dark + Mix.Light)
                {
                    int32 Alike = 0;
                    bool bHasColour = false;
                    for (const auto& Neighbour : Close)
                    {
                        if (Neighbour.Value > 90.f)
                            continue;
                        const FLinearColor& C = Seen[Neighbour.Key].Top;
                        if (C.A == 0.f)
                            continue;
                        const float Peak = FMath::Max3(C.R, C.G, C.B);
                        bHasColour |= Peak - FMath::Min3(C.R, C.G, C.B) > .13f;
                        if (Neighbour.Value < 72.f && (Roll < Mix.Dark ? Peak < .08f : Peak > .37f))
                            ++Alike;
                    }
                    if (Alike >= 2 && !bHasColour)
                        Roll = 99;
                }
                for (int32 Try = 0; Try < 7; ++Try)
                {
                    NewTop = OutfitTop(Palette, Mix, Roll, K.bWoman, int32(Cloth), Dye);
                    bool bRepeat = false;
                    for (const auto& Neighbour : Close)
                    {
                        const FSeen& Other = Seen[Neighbour.Key];
                        if (Other.Top == NewTop && (Other.Look == L || Neighbour.Value < (S.bGuest ? 110.f : 85.f)))
                        {
                            bRepeat = true;
                            break;
                        }
                    }
                    if (!bRepeat)
                        break;
                }
            }
            const FLinearColor Bottom = OutfitLower(Lower, NewTop, Palette.bOpenAir, Dye);
            P.D[3] = Bottom.R;
            P.D[4] = Bottom.G;
            P.D[5] = Bottom.B;
        }
        if (StageSlot >= 0)
        {
            const FLinearColor Tops[] = {Silver, Claret, Champagne, White,    Rose,
                                         Black,  Silver, Aubergine, Champagne};
            const FLinearColor Bottoms[] = {Black, Black, Champagne, Silver, Black, Claret, Black, Black, Black};
            const float ShadeKeys[] = {.102f, .063f, .036f, .098f, .12f, .037f, .09f, .066f, .04f};
            NewTop = Tops[StageSlot];
            const FLinearColor& Low = Bottoms[StageSlot];
            P.D[3] = Low.R;
            P.D[4] = Low.G;
            P.D[5] = Low.B;
            P.D[10] = StageSlot == 0 || StageSlot == 2 || StageSlot == 6 ? 4.f : 2.f;
            P.D[11] = ShadeKeys[StageSlot];
        }
        Seen.Last().Top = NewTop;
#if !UE_BUILD_SHIPPING
        if (bCheckWardrobe)
            UE_LOG(LogBooth, Display, TEXT("WARDROBE %s %d %d %d %d %d %d %.0f %.0f %.0f %06x %06x %06x %06x"),
                   *Venue, People.Num(), int32(S.bGuest), int32(S.Booth > 0), int32(bFixed), P.Look,
                   int32(P.D[10]) / 2, P.Home.X, P.Home.Y, P.Home.Z, Original.ToFColorSRGB().ToPackedRGBA() >> 8,
                   NewTop.ToFColorSRGB().ToPackedRGBA() >> 8, Lower.ToFColorSRGB().ToPackedRGBA() >> 8,
                   FLinearColor(P.D[3], P.D[4], P.D[5]).ToFColorSRGB().ToPackedRGBA() >> 8);
#endif
        People.Add(P);
    }
    BoothDensity::OrreryBehind.Start(BehindParts);
    if (bRoomFour || bLoft)
    {
        Arrival = ABoothIntro::Get(this);
        if (ABoothShow* Show = ABoothShow::Get(this))
            AddTickPrerequisiteActor(Show);
    }
    if (bRoomFour)
    {
        UE_LOG(LogBooth, Display, TEXT("ROOM FOUR %d guards, %d possible phone incidents"), Guards.Num(),
               FilmingSpots.Num());
    }
    if (bLoft)
    {
        NextCheck = 2.5f;
        UE_LOG(LogBooth, Display, TEXT("ROOM SIX | %d guards, %d phones, %d lines"), Guards.Num(),
               People.FilterByPredicate([](const FPerson& P) { return P.Phone || P.bTwoPhones; }).Num(),
               Chat.Lines.Num());
    }
    if (Spared)
        UE_LOG(LogBooth, Display, TEXT("CROWD left %d overlapping rear guest marks clear"), Spared);
    // Keep IslandCore's original floor pass. Three other main floors have local
    // overlaps where rows meet. Only the affected anonymous dancers can move.
    const bool bIslandCoreSpacing = FloorStyle == BoothGroove::IslandCore;
    if (bIslandCoreSpacing || FloorStyle == BoothGroove::Fugue || FloorStyle == BoothGroove::Motley ||
        FloorStyle == BoothGroove::Wyrd)
    {
        const double FloorZ = bIslandCoreSpacing                  ? -48.
                              : FloorStyle == BoothGroove::Motley ? -80.
                              : FloorStyle == BoothGroove::Wyrd   ? -67.
                                                                  : -70.;
        TArray<FVector> Origin;
        TArray<bool> CanShift;
        for (const FPerson& P : People)
        {
            const int32 Id = Origin.Num();
            Origin.Add(P.Home);
            CanShift.Add(P.Dance.Regular && !P.Dance.Guest && !P.Dance.Booth && !P.bMoves && P.Home.X > 150 &&
                         FMath::Abs(P.Home.Z - FloorZ) < 1 &&
                         (bIslandCoreSpacing ||
                          (!P.bFan && P.Dance.StageSlot < 0 && !Distant.Contains(Id) && Spots.IsValidIndex(Id) &&
                           Spots[Id].Who.IsNone() && Spots[Id].At.Equals(P.Home, .01))));
        }
        if (!bIslandCoreSpacing)
        {
            // Freeze everyone else, including extras in an adjacent row.
            TArray<uint8> Overlap;
            Overlap.Init(0, People.Num());
            for (const FIntPoint& Pair : Pairs)
                if (CanShift[Pair.X] && CanShift[Pair.Y] &&
                    FVector::DistSquared2D(Origin[Pair.X], Origin[Pair.Y]) < 35. * 35.)
                    Overlap[Pair.X] = Overlap[Pair.Y] = 1;
            for (int32 I = 0; I < People.Num(); ++I)
                CanShift[I] = Overlap[I] != 0;
        }
        const auto Adjust = [&](int32 Id, FVector Move) {
            FPerson& Q = People[Id];
            Q.Home = Origin[Id] + (Q.Home + Move - Origin[Id]).GetClampedToMaxSize(14.);
            Q.Home.X = FMath::Max(Q.Home.X, 150.);
        };
        for (int32 Pass = 0; Pass < 12; ++Pass)
        {
            for (const FIntPoint& Pair : Pairs)
            {
                const int32 I = Pair.X, J = Pair.Y;
                if (!CanShift[I] && !CanShift[J])
                    continue;
                const FPerson& A = People[I];
                const FPerson& B = People[J];
                if (FMath::Abs(A.Home.Z - B.Home.Z) > 8)
                    continue;
                FVector Delta = A.Home - B.Home;
                Delta.Z = 0;
                const double Dist = Delta.Size(), Width = bIslandCoreSpacing ? 20.5 * (A.Scale + B.Scale) : 38.;
                if (Dist >= Width)
                    continue;
                const FVector Step = (Dist < .001 ? FVector(0, 1, 0) : Delta / Dist) *
                                     (.77 * (Width - Dist) / (int32(CanShift[I]) + int32(CanShift[J])));
                if (CanShift[I])
                    Adjust(I, Step);
                if (CanShift[J])
                    Adjust(J, -Step);
            }
        }
        for (int32 I = 0; I < People.Num(); ++I)
        {
            FPerson& P = People[I];
            if (P.Home.Equals(Origin[I], .001))
                continue;
            const FTransform X(FRotator(0, P.Yaw - 90.f, 0), P.Home, FVector(P.Scale));
            Each(P, [&X](UInstancedStaticMeshComponent* C, int32 At) {
                C->UpdateInstanceTransform(At, X, true, false, true);
            });
            if (P.Blob >= 0 && Shades)
                Shades->UpdateInstanceTransform(
                    P.Blob, FTransform(FRotator::ZeroRotator, P.Home + FVector(0, 0, .7f), FVector(.95, .95, 1)),
                    true, false, true);
        }
        if (Shades)
            Shades->MarkRenderStateDirty();
#if !UE_BUILD_SHIPPING
        if (bDanceReview)
        {
            int32 Before = 0, After = 0;
            for (const FIntPoint& Pair : Pairs)
            {
                if (!CanShift[Pair.X] || !CanShift[Pair.Y])
                    continue;
                Before += FVector::Dist2D(Origin[Pair.X], Origin[Pair.Y]) < 35;
                After += FVector::Dist2D(People[Pair.X].Home, People[Pair.Y].Home) < 35;
            }
            UE_LOG(LogBooth, Display, TEXT("DANCE_SPACING %s anonymous floor pairs under 35cm %d to %d"), *Venue,
                   Before, After);
        }
#endif
    }
    // Match existing marks only. Feet stay planted on the authored surface.
    // Apply the new stance before measuring clearance for either person's arms.
    int32 Joined = 0;
    const int32 Groups = BoothSocial::Place(
        FloorStyle,
        [&](const BoothSocial::FMember& A) {
            const FVector At(A.X, A.Y, A.Z);
            for (const int32 Id : Distant)
                if (People[Id].Home.Equals(At, .75))
                    return Id;
            return int32(INDEX_NONE);
        },
        [&](int32 Id, int32 Index) {
            FPerson& P = People[Id];
            P.Social = int16(Index);
            const auto& Member = BoothSocial::Members[Index];
            P.Yaw = Member.Stance;
            P.Hand = P.Film = 1.f;
            const FTransform X(FRotator(0, P.Yaw - 90.f, 0), P.Home, FVector(P.Scale));
            Each(P, [&X](UInstancedStaticMeshComponent* C, int32 At) {
                C->UpdateInstanceTransform(At, X, true, false, true);
            });
            // The far rail and terrace have warm practicals but the crowd shader's
            // lamp term reaches only the booth. Limit this spill to the two groups
            // below those lights. No per-frame changes or room-wide fill.
            if (FloorStyle == BoothGroove::IslandCore && Member.Role == 0 &&
                (Member.Group == 4 || Member.Group == 15))
            {
                const bool bRail = Member.Group == 4;
                const FVector Pool = P.Home + (bRail ? FVector(-52., 33.5, 216.) : FVector(-42., 3., 226.));
                UPointLightComponent* Spill = NewObject<UPointLightComponent>(this);
                Spill->SetupAttachment(GetRootComponent());
                Spill->SetMobility(EComponentMobility::Movable);
                Spill->SetRelativeLocation(
                    GetRootComponent()->GetComponentTransform().InverseTransformPosition(Pool));
                Spill->SetCastShadows(false);
                Spill->SetIntensityUnits(ELightUnits::Candelas);
                Spill->SetLightColor(FLinearColor(1.f, .61f, .36f));
                Spill->SetIntensity(bRail ? .75f : .6f);
                Spill->SetSourceRadius(13.f);
                Spill->SetAttenuationRadius(148.f);
                Spill->SetVolumetricScatteringIntensity(0.f);
                Spill->SetSpecularScale(.17f);
                Spill->RegisterComponent();
            }
            ++Joined;
        });
    UE_LOG(LogBooth, Display, TEXT("SOCIAL %s | %d groups, %d distant guests"), *Venue, Groups, Joined);
    const auto Measure = [this](FPerson& A, const FPerson& B, int32 Index) {
        if (!A.Dance.Regular)
            return;
        const double Range = FVector::DistSquared2D(A.Home, B.Home);
        if (Range < 85. * 85.)
        {
            int32 Pos = 0;
            while (Pos < A.NearCount && FVector::DistSquared2D(People[A.Neighbours[Pos]].Home, A.Home) < Range)
                ++Pos;
            if (Pos < 6)
            {
                if (A.NearCount < 6)
                    ++A.NearCount;
                for (int32 j = A.NearCount - 1; j > Pos; --j)
                    A.Neighbours[j] = A.Neighbours[j - 1];
                A.Neighbours[Pos] = Index;
            }
        }
        const FVector Delta = (B.Home - A.Home) / A.Scale;
        float SinYaw, CosYaw;
        FMath::SinCos(&SinYaw, &CosYaw, FMath::DegreesToRadians(A.Yaw));
        A.Dance.Space.Add(Delta.Y * CosYaw - Delta.X * SinYaw, Delta.X * CosYaw + Delta.Y * SinYaw,
                          B.Scale / A.Scale * (B.bGuard ? 1.25f : 1.f));
    };
    for (const FIntPoint& Pair : Pairs)
    {
        Measure(People[Pair.X], People[Pair.Y], Pair.Y);
        Measure(People[Pair.Y], People[Pair.X], Pair.X);
    }
    // Pair actual neighbours near the console, on the same level and facing
    // roughly the same way. Their identities stay stable through song changes.
    // Keep all moving guests, props, phone candidates and set pieces separate.
    const auto CanPair = [](const FPerson& P) {
        return P.Dance.Regular && !P.bPaired && !P.bFan && !P.bMoves && !P.bWatch && !P.Dance.Guest &&
               P.Social == INDEX_NONE && P.Dance.StageSlot < 0 && !P.Phone && P.Film >= .3f &&
               P.Home.SizeSquared2D() < 700. * 700.;
    };
    TArray<int32> FrontRows;
    for (int32 I = 0; I < People.Num(); ++I)
        if (CanPair(People[I]))
            FrontRows.Add(I);
    FrontRows.Sort(
        [this](int32 A, int32 B) { return People[A].Home.SizeSquared2D() < People[B].Home.SizeSquared2D(); });
    for (int32 I : FrontRows)
    {
        if (Exchanges.Num() >= 24)
            break;
        FPerson& A = People[I];
        if (A.bPaired)
            continue;
        for (int32 K = 0; K < A.NearCount; ++K)
        {
            const int32 J = A.Neighbours[K];
            FPerson& B = People[J];
            if (!CanPair(B) || FMath::Abs(A.Home.Z - B.Home.Z) > 15.)
                continue;
            const float Bearing = float((B.Home - A.Home).Rotation().Yaw);
            const float First = BoothAttention::Glance(FMath::FindDeltaAngleDegrees(A.Yaw, Bearing));
            const float Second = BoothAttention::Glance(FMath::FindDeltaAngleDegrees(B.Yaw, Bearing + 180.f));
            if (First == 0.f || Second == 0.f)
                continue;
            Exchanges.Add(
                BoothAttention::FExchange{I, J, HashCombineFast(A.Dance.Seed, B.Dance.Seed), First, Second});
            A.bPaired = B.bPaired = true;
            break;
        }
    }
    UE_LOG(LogBooth, Display, TEXT("GLANCES %s | %d near-floor pairs"), *Venue, Exchanges.Num());
    // Reuse the fixed collision neighbours, once. An aisle, a step, staff,
    // phone props and the separate staged routines break up a response.
    const auto OnFloor = [](const FPerson& P) {
        return P.Dance.Regular && !P.Dance.Guest && !P.Dance.Booth && !P.bFan && !P.bWatch && !P.bMoves &&
               !P.Phone && P.Social == INDEX_NONE && P.Dance.StageSlot < 0;
    };
    int32 Circles = 0, Members = 0;
    for (FPerson& A : People)
    {
        if (!OnFloor(A))
            continue;
        unsigned Occupied = 0;
        for (int32 K = 0; K < A.NearCount; ++K)
            Occupied |= 1u << BoothFloorRhythm::Start(People[A.Neighbours[K]].D[9]);
        A.D[9] = BoothFloorRhythm::Separate(A.D[9], A.Dance.Seed, Occupied);
        if (A.Circle.Count)
            continue;
        FPerson* Group[4] = {&A};
        int32 Count = 1;
        for (int32 K = 0; K < A.NearCount && Count < 4; ++K)
        {
            FPerson& B = People[A.Neighbours[K]];
            if (B.Circle.Count || !OnFloor(B) || FMath::Abs(A.Home.Z - B.Home.Z) > 14.)
                continue;
            Group[Count++] = &B;
        }
        if (Count < 2)
            continue;
        for (int32 J = 0; J < Count; ++J)
        {
            FPerson& Member = *Group[J];
            Member.Circle = {A.Dance.Seed, uint8(J), uint8(Count)};
            for (int32 K = 0; K < Count; ++K)
                if (J != K)
                {
                    const float Bearing = float((Group[K]->Home - Member.Home).Rotation().Yaw);
                    const float Angle = BoothAttention::Glance(FMath::FindDeltaAngleDegrees(Member.Yaw, Bearing));
                    Member.Circle.Bearing[K] = int8(FMath::RoundToInt(FMath::Clamp(Angle, -.35f, .35f) * 100.f));
                }
        }
        ++Circles;
        Members += Count;
    }
    UE_LOG(LogBooth, Display, TEXT("FLOOR %s | %d groups, %d dancers"), *Venue, Circles, Members);
    // Commit the new tops together only after the last original VIP pick.
    for (int32 I = 0; I < People.Num(); ++I)
    {
        FPerson& P = People[I];
        const FLinearColor& Top = Seen[FirstPerson + I].Top;
        if (P.Social != INDEX_NONE)
        {
            const auto& Member = BoothSocial::Members[P.Social];
            const auto Pose = BoothSocial::Pose(Member, P.Dance, GetWorld()->GetTimeSeconds());
            P.D[6] = P.D[7] = float(Pose.Clip);
            P.D[13] = P.D[14] = Pose.Gaze;
            P.D[8] = -100.f;
#if !UE_BUILD_SHIPPING
            if (bDanceReview)
                UE_LOG(LogBooth, Display,
                       TEXT("SOCIAL_SEAT %s group %d role %d at %.0f %.0f %.0f yaw %.0f gaze %.0f clip %d"), *Venue,
                       int32(Member.Group), int32(Member.Role), P.Home.X, P.Home.Y, P.Home.Z, P.Yaw,
                       FMath::RadiansToDegrees(Pose.Gaze), Pose.Clip);
#endif
        }
        else if (P.Dance.Regular && !P.bFan)
        {
            // Start at rest even with an empty deck. The idle beat may be frozen.
            P.Rest = BoothGroove::Fit(P.Dance, P.Rest, false);
            P.Calm = BoothGroove::Fit(P.Dance,
                                      BoothGroove::Unit(P.Dance.Seed + 72) < .38f   ? 31
                                      : BoothGroove::Unit(P.Dance.Seed + 73) < .65f ? 32
                                                                                    : P.Calm,
                                      false);
            P.Rest = LoftClearance::ClearClip(P.Dance, P.Home.X, P.Scale, P.Rest);
            P.Calm = LoftClearance::ClearClip(P.Dance, P.Home.X, P.Scale, P.Calm);
            P.D[6] = P.D[7] = float(P.Calm);
        }
        P.D[0] = Top.R;
        P.D[1] = Top.G;
        P.D[2] = Top.B;
        Each(P, [&P](UInstancedStaticMeshComponent* C, int32 At) {
            C->SetCustomData(At, MakeArrayView(P.D, Floats), false);
        });
    }
    if (bRoomFour)
        for (int32 I : Guards)
        {
            People[I].D[9] = BoothGuard::Held;
            People[I].Mesh->SetCustomDataValue(People[I].At, 9, BoothGuard::Held, false);
        }
    for (UInstancedStaticMeshComponent* C : Parts)
        C->MarkRenderStateDirty();
    if (FanBoard.IsValid())
        TrackFan(0.f, true);
    UE_LOG(LogTemp, Display, TEXT("CROWD %d people in %d parts"), People.Num(), Parts.Num());
    if (Unknown)
        UE_LOG(LogTemp, Warning,
               TEXT("CROWD %d places name somebody who is not in the list of looks: the dice chose"), Unknown);
    if (MostMovers > 0 && Movers > MostMovers)
        UE_LOG(LogTemp, Warning, TEXT("CROWD %d people have to make way, more than %d: they will shake"), Movers,
               MostMovers);
}

void ABoothCrowd::TrackFan(float Beat, bool bReport)
{
    USceneComponent* Cutout = FanBoard.Get();
    if (!Cutout || !People.IsValidIndex(FanGuest))
        return;
    FPerson& Guest = People[FanGuest];
    const auto Visible = [&](bool bActive) {
        Cutout->SetVisibility(bActive, true);
        Each(Guest, [bActive](UInstancedStaticMeshComponent* C, int32) {
            check(C->GetInstanceCount() == 1);
            C->SetVisibility(bActive);
        });
    };
    // BeginPlay order can vary. Wait for the first tick to inspect the intro.
    if (bReport)
        Visible(false);
    else
    {
        const bool bFirst = FanVisit.Start < 0.;
        const ABoothIntro* Intro = Arrival.Get();
        if (!FanVisit.Update(GetWorld()->GetRealTimeSeconds(), Intro && Intro->bShowing && !Intro->bFlying))
            return;
        if (bFirst)
        {
            Visible(true);
            if (Shades)
                Guest.Blob = Shades->AddInstance(
                    FTransform(FRotator::ZeroRotator, Guest.Home + FVector(Guest.Off, .7), FVector(.95, .95, 1)),
                    true);
            UE_LOG(LogBooth, Display, TEXT("ROOM TWO fan arrived seat %d at %.3f flying %d"), FanSeat,
                   FanVisit.Start, int(Intro && Intro->bFlying));
        }
#if !UE_BUILD_SHIPPING
        if (bDanceReview && GBoothFanAge.GetValueOnGameThread() >= 0.f)
            FanVisit.Age = GBoothFanAge.GetValueOnGameThread();
#endif
        if (FanVisit.Left())
        {
            Visible(false);
            Guest.bMoves = Guest.bWatch = false;
            if (Shades && Guest.Blob >= 0)
            {
                check(Guest.Blob == Shades->GetInstanceCount() - 1);
                Shades->RemoveInstance(Guest.Blob);
                Guest.Blob = INDEX_NONE;
            }
            // No other index in the room changes. Free the space in the local dance solver.
            for (FPerson& Other : People)
                for (int32 J = 0; J < Other.NearCount; ++J)
                    if (Other.Neighbours[J] == FanGuest)
                    {
                        Other.Neighbours[J] = Other.Neighbours[--Other.NearCount];
                        Other.LastMove = INDEX_NONE;
                        break;
                    }
            FanBoard.Reset();
            UE_LOG(LogBooth, Display, TEXT("ROOM TWO fan left seat %d after %.3f seconds"), FanSeat, FanVisit.Age);
            return;
        }
    }
    FTransform Actual;
    if (!Guest.Mesh->GetInstanceTransform(Guest.At, Actual, true))
        return;
    // Turn out of the crowd with the print still in the same hand.
    const float Away = FMath::SmoothStep(-.72f, 0.f, float(FanVisit.Age - BoothFan::FVisit::Duration));
    const float Turn = Away * (Guest.Home.Y > 0 ? 32.f : -32.f);
    if (Away > 0.f)
    {
        Actual.SetRotation(FRotator(0, Guest.Yaw + Guest.Turn - 90.f + Turn, 0).Quaternion());
        Each(Guest, [&](UInstancedStaticMeshComponent* C, int32 At) {
            C->UpdateInstanceTransform(At, Actual, true, true, false);
        });
    }
    // Read back the actual instance so the hand stays attached while
    // turning, stepping aside or coming back from the bar.
    const float Phase = Beat + Guest.D[9];
    const FVector Palm = Actual.TransformPosition(BoothFan::Palm(FanSeat, Phase));
    const APawn* DJ = UGameplayStatics::GetPlayerPawn(this, 0);
    const FVector Eye =
        DJ ? FVector(DJ->GetActorLocation().X, DJ->GetActorLocation().Y, 168.) : FVector(-52, 0, 168);
    const float Roll = 2.8f * FMath::Sin((Phase - .2f) * .5f * PI);
    const FRotator Aim(6.f - 12.f * Away, (Eye - Palm).Rotation().Yaw + Turn * 2.5f, Roll);
    Cutout->SetWorldLocationAndRotation(Palm, Aim);
    if (bReport)
    {
        const FVector Centre = Cutout->GetComponentTransform().TransformPosition(FVector(.5, 0, 17.));
        const FRotator View = (Centre - Eye).Rotation();
        UE_LOG(LogBooth, Display, TEXT("ROOM TWO fan seat %d %s clip %d at %s, print %s, look %.1f %.1f"), FanSeat,
               *Guest.Mesh->GetStaticMesh()->GetName(), Guest.Rest, *Guest.Home.ToString(), *Centre.ToString(),
               View.Yaw, View.Pitch);
    }
}

void ABoothCrowd::PhoneBeam(const FVector& From, const FVector& To, float Amount)
{
    // A short, additive stage effect with both ends supplied by the crowd poses.
    const FVector Span = To - From;
    const double Length = Span.Size();
    if (!(Amount > .001f && Length > 1.0))
    {
        if (PhoneLine && PhoneLine->IsVisible())
        {
            PhoneLine->SetVisibility(false);
            PhoneGlint->SetVisibility(false);
            if (PhoneBounce)
                PhoneBounce->SetVisibility(false);
#if !UE_BUILD_SHIPPING
            UE_LOG(LogBooth, Display, TEXT("%s warning beam off"), bLoft ? TEXT("ROOM SIX") : TEXT("ROOM FOUR"));
#endif
        }
        return;
    }
    if (!PhoneLine)
    {
        if (bTriedPhoneLine)
            return;
        bTriedPhoneLine = true;
        if (!bLoft && UGameplayStatics::GetCurrentLevelName(this) != TEXT("Motley"))
            return;
        UStaticMesh* LineMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Fx/Beam/StaticMeshes/Beam.Beam"));
        UStaticMesh* CardMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Fx/Card/StaticMeshes/Card.Card"));
        UMaterialInterface* LineMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Fx/M_Beam.M_Beam"));
        UMaterialInterface* CardMat =
            LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Wyrd/Mat/M_WyrdFlare.M_WyrdFlare"));
        if (!LineMesh || !CardMesh || !LineMat || !CardMat)
            return;
        auto MakeCue = [this](UStaticMesh* Mesh, UMaterialInterface* Mat, int32 Count) {
            UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this);
            C->SetupAttachment(GetRootComponent());
            C->SetMobility(EComponentMobility::Movable);
            C->SetCanEverAffectNavigation(false);
            C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            C->SetCastShadow(false);
            C->SetVisibleInRayTracing(false);
            C->bAffectDynamicIndirectLighting = false;
            C->bAffectDistanceFieldLighting = false;
            C->SetStaticMesh(Mesh);
            C->SetMaterial(0, Mat);
            C->SetNumCustomDataFloats(Count);
            C->SetVisibility(false);
            C->RegisterComponent();
            C->SetComponentTickEnabled(false);
            C->AddInstance(FTransform::Identity);
            return C;
        };
        PhoneLine = MakeCue(LineMesh, LineMat, 5);
        PhoneGlint = MakeCue(CardMesh, CardMat, 4);
        if (!PhoneBounce)
        {
            // A tiny local reflection outlines the case and hand against a dark crowd.
            PhoneBounce = NewObject<UPointLightComponent>(this);
            PhoneBounce->SetupAttachment(GetRootComponent());
            PhoneBounce->SetMobility(EComponentMobility::Movable);
            PhoneBounce->SetIntensityUnits(ELightUnits::Candelas);
            PhoneBounce->SetAttenuationRadius(38.f);
            PhoneBounce->SetSourceRadius(3.f);
            PhoneBounce->SetCastShadows(false);
            PhoneBounce->SetVisibility(false);
            PhoneBounce->RegisterComponent();
        }
    }

    // Beam.glb extends 1 cm along local X. The last custom value selects the thin line.
    const float Fade = FMath::Min(1.f, Amount);
    // Alternate colours by guard, so a returning guard keeps the same pointer.
    const bool bGreen = (!bLoft && FlyGuard >= 0 && Guard == FlyGuard) || (Guards.IndexOfByKey(Guard) & 1) != 0;
    const FLinearColor Beam = (bGreen ? FLinearColor(.01f, 5.2f, .055f) : FLinearColor(8.f, .012f, .014f)) * Fade;
    const float Tint[5] = {Beam.R, Beam.G, Beam.B, .37f, 1.f};
    PhoneLine->UpdateInstanceTransform(0, FTransform(Span.ToOrientationQuat(), From, FVector(Length, 1.36, 1.36)),
                                       true, false, true);
    PhoneLine->SetCustomData(0, MakeArrayView(Tint, 5), true);

    // Depth fade softens the last part of the line. Keep a small glint on the casing.
    const APlayerCameraManager* Eye = UGameplayStatics::GetPlayerCameraManager(this, 0);
    const FVector Facing = (Eye ? Eye->GetCameraLocation() - To : -Span).GetSafeNormal();
    const float Shine[4] = {Beam.R * .35f, Beam.G * .35f, Beam.B * .35f, 0.f};
    PhoneGlint->UpdateInstanceTransform(
        0, FTransform(Facing.ToOrientationQuat(), To + Facing * 1.25, FVector(1., 13., 13.)), true, false, true);
    PhoneGlint->SetCustomData(0, MakeArrayView(Shine, 4), true);
    if (PhoneBounce && Filmer != INDEX_NONE)
    {
        PhoneBounce->SetWorldLocation(To + Facing * 10. + FVector(0, 0, 5));
        PhoneBounce->SetLightColor(bGreen ? FLinearColor(.17f, 1.f, .32f) : FLinearColor(1.f, .15f, .09f));
        PhoneBounce->SetIntensity(.21f * Fade);
    }
    if (!PhoneLine->IsVisible())
    {
#if !UE_BUILD_SHIPPING
        if (!bLoft && FlyGuard >= 0 && Guard == FlyGuard)
            UE_LOG(LogBooth, Display, TEXT("ROOM FOUR arriving camera cue"));
#endif
        PhoneLine->SetVisibility(true);
        UE_LOG(LogBooth, Display, TEXT("%s (%s)"),
               bLoft ? TEXT("ROOM SIX warning beam on") : TEXT("ROOM FOUR warning beam on"),
               bGreen ? TEXT("green") : TEXT("red"));
        PhoneGlint->SetVisibility(true);
        if (PhoneBounce)
            PhoneBounce->SetVisibility(Filmer != INDEX_NONE);
    }
}

// One physical prop per room. The phone and hand share their clips and clock.
// Release both before returning the two people to the regular dance scheduler.
void ABoothCrowd::WatchPhones(const FSongMoment& M, float Dt)
{
    if (Guards.IsEmpty() || FilmingSpots.IsEmpty())
        return;
    constexpr float Blend = 1.5f, Point = Blend + .1f, BeamOff = 8.f;
    const float Beat = M.Beat;
    const TCHAR* Venue = bLoft ? TEXT("ROOM SIX") : TEXT("ROOM FOUR");
    const bool bBlack =
        Board && UKismetMaterialLibrary::GetVectorParameterValue(this, Board, TEXT("Look")).A < .02f;
    const bool bLive =
        !bBlack && M.bPlaying && FlyGuard == INDEX_NONE && (!Arrival.IsValid() || !Arrival->bShowing);
    if (Filmer == INDEX_NONE)
    {
        if (!bLive)
            return;
        NextCheck -= Dt;
        if (NextCheck > 0.f)
            return;
        NextCheck = 1.f;
    }
    // Use the actual view. A mesh shared by an entire crowd is "recently rendered"
    // even when the individual in question is behind the player.
    const APlayerCameraManager* Eye = UGameplayStatics::GetPlayerCameraManager(this, 0);
    const APlayerController* Player = UGameplayStatics::GetPlayerController(this, 0);
    int32 W = 0, H = 0;
    if (Player)
        Player->GetViewportSize(W, H);
    const FVector Camera = Eye ? Eye->GetCameraLocation() : FVector::ZeroVector;
    const FQuat View = Eye ? Eye->GetCameraRotation().Quaternion() : FQuat::Identity;
    const double Half = Eye ? FMath::Tan(FMath::DegreesToRadians(Eye->GetFOVAngle() * .5f)) : 0.;
    auto InView = [&](const FVector& World, double Margin) {
        const FVector V = View.UnrotateVector(World - Camera);
        const double Width = V.X * Half * Margin;
        return V.X > 10. && W > 0 && H > 0 && FMath::Abs(V.Y) < Width && FMath::Abs(V.Z) * W < Width * H;
    };
    // The dancers are collision-free. Reject sight lines through another head or
    // torso when selecting a better candidate, without tracing against every mesh.
    auto Clear = [&](const FVector& From, const FVector& To, int32 Target, int32 Source) {
        const FVector Ray = To - From;
        const double LengthSq = Ray.SizeSquared2D();
        if (LengthSq < 1.)
            return false;
        for (int32 I = 0; I < People.Num(); ++I)
        {
            if (I == Target || I == Source)
                continue;
            const FPerson& Other = People[I];
            const FVector Base = Other.Home + FVector(Other.Off, 0.);
            const double U = ((Base.X - From.X) * Ray.X + (Base.Y - From.Y) * Ray.Y) / LengthSq;
            if (U <= 0. || U >= 1.)
                continue;
            const FVector Hit = From + U * Ray;
            const double Height = (Hit.Z - Base.Z) / Other.Scale;
            if (Height < 0. || Height > (Looks[Other.Look].bWoman ? 168. : 178.))
                continue;
            const double Radius = Height > 144. ? 11. : 18.;
            if (FVector::DistSquared2D(Hit, Base) < Radius * Radius)
                return false;
        }
        return true;
    };
    auto Pose = [Beat](FPerson& P, int32 Clip, bool bCut = false, float From = 0.f, float Look = 0.f) {
        P.D[6] = bCut ? float(Clip) : P.D[7];
        P.D[7] = float(Clip);
        P.D[8] = bCut ? -10000.f : Beat;
        P.D[13] = From;
        P.D[14] = Look;
        Each(P, [&P](UInstancedStaticMeshComponent* C, int32 At) {
            C->SetCustomData(At, MakeArrayView(P.D, Floats), true);
        });
    };
    if (Filmer == INDEX_NONE)
    {
        // Rotate through posts. Only offer a guest whose raised phone will be in frame.
        const int32 Post = Guards[PostIndex++ % Guards.Num()];
        const FPerson& Watch = People[Post];

        // Bound the expensive visibility checks even if the whole dance floor
        // is blocked. Only the eight strongest in-frame candidates reach them.
        struct FCandidate
        {
            int32 Index;
            float Score;
            FVector Raised;
        };

        TArray<FCandidate, TInlineAllocator<9>> Candidates;
        for (int32 I : FilmingSpots)
        {
            const FPerson& Q = People[I];
            const FVector Span = Q.Home - Watch.Home;
            const double Distance = Span.Size2D();
            if (I == LastFilmer || Distance < 215 || Distance > 650 || FMath::Abs(Span.Y) < 155 ||
                Beat - Q.D[8] < 1.6f ||
                FMath::Abs(FMath::FindDeltaAngleDegrees(Watch.Yaw, float(Span.Rotation().Yaw))) > 84)
                continue;
            const float Score = CheckRandom.FRand() + (FMath::Abs(Q.Home.Y) < Q.Home.X * .7 ? .8f : 0.f) +
                                (Distance < 435 ? .45f : 0.f) + (Q.Scale > 1.01f ? .8f : 0.f);
            FTransform X;
            if ((Candidates.Num() == 8 && Score <= Candidates.Last().Score) || !Q.Mesh->IsVisible() ||
                !Q.Mesh->GetInstanceTransform(Q.At, X, true))
                continue;
            const FVector Raised = X.TransformPosition(BoothPhoneBack(Looks[Q.Look].bWoman, Beat + Point + Q.D[9]));
            if (!InView(Raised, .89))
                continue;
            int32 Rank = 0;
            while (Rank < Candidates.Num() && Candidates[Rank].Score > Score)
                ++Rank;
            Candidates.Insert(FCandidate{I, Score, Raised}, Rank);
            if (Candidates.Num() > 8)
                Candidates.Pop(EAllowShrinking::No);
        }
        FTransform Seat;
        for (const FCandidate& Choice : Candidates)
        {
            const FPerson& Q = People[Choice.Index];
            if (!Clear(Camera, Choice.Raised, Choice.Index, INDEX_NONE) ||
                !Clear(Watch.Home + FVector(0., 0., 168. * Watch.Scale), Choice.Raised, Choice.Index, Post) ||
                !Q.Mesh->GetInstanceTransform(Q.At, Seat, true))
                continue;
            Filmer = Choice.Index;
            break;
        }
        if (Filmer == INDEX_NONE)
            return;
        FPerson& F = People[Filmer];
        const FCrowdLook& Look = Looks[F.Look];
        PhoneProp->SetStaticMesh(Look.Phone);
        PhoneProp->SetBoundsScale(Look.Phone->GetBounds().BoxExtent.Z < 50. ? 44.f : 1.5f);
        PhoneProp->SetMaterial(0, Look.PhoneSkin);
        if (PhoneProp->GetStaticMesh() != Look.Phone.Get() || PhoneProp->AddInstance(Seat, true) != 0)
        {
            PhoneProp->ClearInstances();
            Filmer = INDEX_NONE;
            return;
        }
        Guard = Post;
        F.Phone = PhoneProp;
        F.PhoneAt = 0;
        Pose(F, 7);
        PhoneProp->SetCustomDataValue(0, 11, .03f, true); // steady screen without a flash
        PhoneProp->SetVisibility(true);
        StartCheck = LastCheckBeat = Beat;
        ReleaseAt = BeamOff;
        CheckAge = TurnAmount = GuardTurn = 0.f;
        UE_LOG(LogBooth, Display, TEXT("%s phone up %d, guard %d"), Venue, Filmer, Guard);
    }

    FPerson& F = People[Filmer];
    FPerson& G = People[Guard];
    const float T = Beat - StartCheck;
    CheckAge += Dt;
    FTransform Handset;
    const bool bAttached = F.Phone == PhoneProp.Get() && F.Phone->IsVisible() && F.Mesh->IsVisible() &&
                           F.Phone->GetInstanceCount() == 1 &&
                           F.Phone->GetStaticMesh() == Looks[F.Look].Phone.Get() &&
                           F.Phone->GetInstanceTransform(F.PhoneAt, Handset, true);
    const bool bJump = Beat < LastCheckBeat - .1f || Beat > LastCheckBeat + FMath::Max(.75f, Dt * 4.f);
    LastCheckBeat = Beat;
    if (!bLive || bJump || !bAttached || CheckAge > 9.f || T >= ReleaseAt + 2.f * Blend + .3f)
    {
        PhoneBeam(FVector::ZeroVector, FVector::ZeroVector, 0.f);
        PhoneProp->SetVisibility(false);
        PhoneProp->ClearInstances();
        F.Phone = nullptr;
        Pose(F, F.Rest, true);
        const float Look = int32(G.D[7]) == 23 ? G.D[13] : G.D[14];
        Pose(G, G.Rest, true, Look, Look);
        const FTransform Rest(FRotator(0, G.Yaw - 90.f, 0), G.Home, FVector(1.32, 1.32, G.Scale));
        G.Mesh->UpdateInstanceTransform(G.At, Rest, true, true, false);
        UE_LOG(LogBooth, Display, TEXT("%s phone down after %.2fs"), Venue, CheckAge);
        LastFilmer = Filmer;
        Filmer = Guard = INDEX_NONE;
        NextCheck = CheckRandom.FRandRange(7.f, 13.f);
        return;
    }
    if (T < Point)
        return;
    const FVector To = Handset.TransformPosition(BoothPhoneBack(Looks[F.Look].bWoman, Beat + F.D[9]));
    const FVector Palm = BoothGuardPalm(Beat + G.D[9]);
    // The instanced handset can have a stale render timestamp on Metal. Check
    // the actual animated phone in the player's view after the arm is raised.
    // Recheck the moving target at light-up. The hand has moved since selection.
    const bool bStarting =
        int32(G.D[7]) == 23 && Beat - G.D[8] >= Blend && T < ReleaseAt && (!PhoneLine || !PhoneLine->IsVisible());
    const bool bSeen = int32(F.D[7]) == 7 && Beat - F.D[8] >= Blend && InView(To, .99) &&
                       (!bStarting || Clear(Camera, To, Filmer, INDEX_NONE));
    if (!bSeen)
        ReleaseAt = FMath::Min(ReleaseAt, T);
    const bool bPoint = T < ReleaseAt;
    if (bPoint)
    {
        const bool bRaise = int32(G.D[7]) != 23;
        // The palm sits to the left of the guard's axis. Compensate for its
        // animated lateral offset so both his hand and the glint track the phone.
        const FVector Span = To - G.Home;
        const float Offset = FMath::Clamp(float(1.32 * Palm.X / FMath::Max(1., Span.Size2D())), -.45f, .45f);
        const float Aim = FMath::FindDeltaAngleDegrees(G.Yaw, float(Span.Rotation().Yaw) +
                                                                  FMath::RadiansToDegrees(FMath::Asin(Offset)));
        if (bRaise)
            Pose(G, 23, false, G.D[14], bLoft ? 0.f : -FMath::Asin(Offset) - BoothGuard::AimsAside);
        GuardTurn =
            bLoft || bRaise ? Aim : GuardTurn + FMath::FindDeltaAngleDegrees(GuardTurn, Aim) * FMath::Min(1.f, Dt);
        TurnAmount = FMath::SmoothStep(0.f, Blend, Beat - G.D[8]);
    }
    else
    {
        if (int32(G.D[7]) == 23)
        {
            // Mirror a partial lift when the camera turns away mid-blend.
            const float Remaining = FMath::Clamp(Blend - (Beat - G.D[8]), 0.f, Blend);
            G.D[6] = G.D[7];
            G.D[7] = float(G.Rest);
            G.D[8] = Beat - Remaining;
            Swap(G.D[13], G.D[14]);
            Each(G, [&G](UInstancedStaticMeshComponent* C, int32 At) {
                C->SetCustomData(At, MakeArrayView(G.D, Floats), true);
            });
        }
        // Hold the handset up until the arm is back down.
        if (T >= ReleaseAt + Blend + .1f && int32(F.D[7]) == 7)
            Pose(F, F.Rest);
    }
    const float Weight = TurnAmount * (1.f - FMath::SmoothStep(ReleaseAt, ReleaseAt + Blend, T));
    const FTransform Turned(FRotator(0, G.Yaw + GuardTurn * Weight - 90.f, 0), G.Home,
                            FVector(1.32, 1.32, G.Scale));
    G.Mesh->UpdateInstanceTransform(G.At, Turned, true, true, false);
    const float Bright = bPoint ? FMath::SmoothStep(Blend, Blend + .25f, Beat - G.D[8]) *
                                      (1.f - FMath::SmoothStep(BeamOff - .25f, BeamOff, T))
                                : 0.f;
    PhoneBeam(Turned.TransformPosition(Palm), To, Bright * (ABoothShow::Flashing() ? 1.f : .4f));
#if !UE_BUILD_SHIPPING
    if (PhoneLine && PhoneLine->IsVisible() &&
        FParse::Param(FCommandLine::Get(), bLoft ? TEXT("LoftPreview") : TEXT("GuardPreview")))
    {
        FTransform Line;
        PhoneLine->GetInstanceTransform(0, Line, true);
        const double Delta = FVector::Dist(To, Line.TransformPosition(FVector(1, 0, 0)));
        UE_LOG(LogBooth, Display, TEXT("%s tracking %d phone %.1f %.1f %.1f error %.5f cm"), Venue, Filmer, To.X,
               To.Y, To.Z, Delta);
        ensureAlways(bSeen && bPoint && bAttached && Delta < .01);
    }
    if (!bLoft && Bright > .01f && PhoneLine && PhoneLine->IsVisible() &&
        FParse::Param(FCommandLine::Get(), TEXT("FlightTrace")))
    {
        FTransform Line;
        if (PhoneLine->GetInstanceTransform(0, Line, true))
            UE_LOG(LogBooth, Display, TEXT("ROOM FOUR tracking %d error %.6f cm"), Filmer,
                   FVector::Dist(To, Line.TransformPosition(FVector(1, 0, 0))));
    }
#endif
}

void ABoothCrowd::LookUp(const FVector& At, float Share, float Seconds)
{
    LookAt = At;
    LookShare = Share;
    LookLong = Seconds;
    LookFrom = GetWorld()->GetTimeSeconds();
}

void ABoothCrowd::Tick(float Dt)
{
    Super::Tick(Dt);
    BoothDensity::OrreryBehind.Watch(UGameplayStatics::GetPlayerCameraManager(this, 0));
    const ABoothDeck* Deck = ABoothDeck::Get(this);
    if (!Deck || !People.Num())
        return;
    FSongMoment M = Deck->Now();
    MakeWay(FMath::Min(Dt, .05f));
    Sound(M);
    Chatter(M, Dt);
    if (!bLoft)
        for (int32 I = 0; I < Guards.Num(); ++I)
        {
            FPerson& P = People[Guards[I]];
            if (Guards[I] == FlyGuard)
            {
                P.D[13] = P.D[14] = 0.f;
                continue;
            }
            if (Guards[I] == Guard)
                continue;
            const bool bBack = P.D[8] > M.Beat;
            if (!bBack && (!M.bPlaying || M.Beat < P.D[8] + 1.6f || !GuardPosts[I].Next(Dt)))
                continue;
            P.D[6] = P.D[7];
            P.D[13] = P.D[14];
            P.D[8] = -10000.f;
            if (!bBack)
            {
                P.D[7] = P.Rest = GuardPosts[I].Stance(P.Rest);
                P.D[14] = GuardPosts[I].Look(P.D[13]);
                P.D[8] = M.Beat;
            }
            P.Mesh->SetCustomData(P.At, MakeArrayView(P.D, Floats), true);
        }
    if (PhoneProp)
    {
#if !UE_BUILD_SHIPPING
        // Let lighting artists inspect the handoff while running the silent Booth.Moment preview.
        if (!M.bPlaying && Board &&
            FParse::Param(FCommandLine::Get(), bLoft ? TEXT("LoftPreview") : TEXT("GuardPreview")))
        {
            FSongMoment Preview;
            Preview.Beat = UKismetMaterialLibrary::GetVectorParameterValue(this, Board, TEXT("Song")).R;
            Preview.bPlaying = Preview.Beat > 0.f;
            WatchPhones(Preview, Dt);
        }
        else
#endif
            WatchPhones(M, Dt);
    }
#if !UE_BUILD_SHIPPING
    if (Trips > 0)
        Trip(Dt);
    // Inspect the exact scheduler with the existing silent visual clock.
    // Keep sound, speech and interventions on the deck's own clock.
    if (bDanceReview && !M.bPlaying)
        if (const ABoothShow* Show = ABoothShow::Get(this))
            M = Show->SongMoment();
#endif
    if (FanBoard.IsValid())
        TrackFan(Board ? UKismetMaterialLibrary::GetVectorParameterValue(this, Board, TEXT("Song")).R : M.Beat);

    const float S = M.BeatsSinceDrop, To = M.BeatsToDrop;
    const bool bBreak = M.Part == ESongPart::Breakdown, bBuild = M.Part == ESongPart::Build,
               bLead = To < 32 && M.Part != ESongPart::Drop && M.Part != ESongPart::Outro,
               bOff = !bBreak && !bBuild && !bLead;
    const float Big = M.DropSize > .01f           ? M.DropSize
                      : bLead || bBreak || bBuild ? .5f
                      : (FMath::RoundToInt(M.Beat - S) + 32) / 64 % 3 == 2
                          ? 1.f
                          : .4f; // without a size from the song: every third drop is a big one, as before
    const float Calmer = M.Energy > .01f ? FMath::Lerp(.48f, .22f, M.Energy) : .32f,
                Down = FMath::Clamp((S - 8) / (FMath::Lerp(32.f, 64.f, Big) - 8), 0.f, 1.f),
                Left = FMath::Pow(1 - Down, 1.7f); // Left: how much of the drop is still in them
    const bool bDark = Board && UKismetMaterialLibrary::GetVectorParameterValue(this, Board, TEXT("Look")).A < .02f,
               bHold = bLead && (To < 2 || (bDark && To < 6));
    const APawn* You = UGameplayStatics::GetPlayerPawn(this, 0);
    const FVector2D Dj = You ? FVector2D(You->GetActorLocation()) : FVector2D(-30, 0);
    if (M.Part != PartNow || M.Beat < PartAt)
    {
        PartNow = M.Part;
        PartAt = M.Beat;
    }
    const float Since = M.Beat - PartAt;
    const BoothGroove::FCue Cue{M.Beat,
                                M.Energy,
                                Big,
                                S,
                                To,
                                M.Tension,
                                M.PartProgress,
                                M.bPlaying,
                                M.Part == ESongPart::Intro,
                                M.Part == ESongPart::Outro,
                                bBreak,
                                bBuild,
                                bHold,
                                M.bKick,
                                M.bBass};
    const auto Phrase = BoothFloorRhythm::Listen(Cue, M.Play, M.DropNumber);
    const float RoomTime = GetWorld()->GetTimeSeconds();
    const float ReturnAge = M.bPlaying && Big > .6f && M.Part == ESongPart::Drop ? S : -1.f;
    TSet<UInstancedStaticMeshComponent*> Dirty;
    const int32 Many = FMath::Max(1, FMath::Min(People.Num(), 1600) / (S < .85f ? 3 : 8));
    const float Looked = RoomTime - LookFrom;
    const bool bLooks = Looked < LookLong * 1.2f + 1 && !bHold;
    for (int32 I = 0; I < Many; ++I)
    {
        FPerson& P = People[Cursor];
        const bool bReserved = P.bGuard || P.HasOwnDance() || P.bTwoPhones || P.bFan || Cursor == Filmer;
        Cursor = (Cursor + 1) % People.Num();
        if (bReserved)
            continue;
        const auto Tell = [&P, &Dirty] {
            Each(P, [&](UInstancedStaticMeshComponent* C, int32 At) {
                C->SetCustomData(At, MakeArrayView(P.D, Floats), false);
                Dirty.Add(C);
            });
        };
        if (P.Social != INDEX_NONE)
        {
            const auto Pose =
                BoothSocial::Pose(BoothSocial::Members[P.Social], P.Dance, RoomTime, ReturnAge, M.DropNumber);
            if (BoothSocial::Blend(P.D, P.SocialBlend, Pose, RoomTime, M.Beat, M.bPlaying))
                Tell();
            continue;
        }
        if (P.D[8] > M.Beat + 4)
        {
            P.D[6] = P.D[7];
            P.D[13] = P.D[14];
            P.D[8] = -100;
            Tell();
        }
        float Toward = 0;
        bool bLook = false;
        if (bLooks && !P.bMoves && P.Near < .5f &&
            FMath::Frac(P.Luck * 13.7f) < LookShare) // something flies over: these few look at it, each a moment
                                                     // later than the next, unless it is right behind them
        {
            const float Mine = Looked - FMath::Frac(P.Luck * 71.3f);
            Toward = FMath::FindDeltaAngleDegrees(
                P.Yaw, FMath::RadiansToDegrees(FMath::Atan2(LookAt.Y - P.Home.Y, LookAt.X - P.Home.X)));
            bLook = Mine >= 0 && Mine < LookLong * FMath::Lerp(.8f, 1.2f, FMath::Frac(P.Luck * 37.9f)) &&
                    FMath::Abs(Toward) < 165;
        }
        const int32 StageSlot = P.Dance.StageSlot;
        const bool bTurn = bLook != P.bLook;
        if (M.Beat - P.D[8] < (StageSlot >= 0 || S < 4 || bHold || P.Near > .5f || bTurn ? 1.6f : 6.f))
            continue;
        if (StageSlot < 0 && M.bPlaying && S >= 4 && !bLead && P.Near < .5f && !bTurn &&
            Since < (bBreak ? 6.f : 7.f) * BoothGroove::Unit(P.Dance.Seed + 237))
            continue; // spread the response over several beats except at a return
        // nobody notices at the same moment: each of them is up to 5 beats behind the song on the way up, but not
        // on the drop itself
        const float Own = To + P.Luck * 5, Climb = bLead ? 1 - FMath::Min(Own / 32, 1.f) : 0,
                    Stir =
                        FMath::Max(.5f * Climb + .125f * FMath::CeilToFloat(Climb * 4 - .001f),
                                   bBreak || bBuild ? .3f * M.Tension : 0.f); // half a slope, half steps of 8 beats
        float Up = .06f, UpFar = .03f, Film = .02f, FilmFar = .01f,
              Calm = S >= 13 + P.Luck * 10 ? Calmer
                                           : 0; // Up: share with a hand in the air, Film: with a phone, each by the
                                                // booth and at the back. Calm: share that only sways and nods
        if (bOff)
        {
            Up = FMath::Lerp(.06f, FMath::Lerp(.24f, .74f, Big), Left) *
                 (S < 8 ? FMath::Clamp((S + 2.5f) / 4.f, .5f, 1.f) : 1);
            UpFar = FMath::Max(.03f, Up * .6f);
            Film = FMath::Lerp(.02f, FMath::Lerp(.16f, .30f, Big), Left);
            FilmFar = FMath::Max(.01f, Film * .4f);
        }
        else
        {
            Up = FMath::Lerp(.04f, FMath::Lerp(.20f, .38f, Big), Stir * Stir);
            UpFar = Up * .5f;
            Film = FMath::Lerp(bBreak ? .15f : .10f, FMath::Lerp(.18f, .34f, Big),
                               bLead ? FMath::Clamp((16 - Own) / 12, 0.f, 1.f) : 0.f);
            FilmFar = Film * .4f;
            Calm = FMath::Lerp(bBreak ? .70f : .45f, .12f, Stir);
        }
        const BoothGroove::FRoom& Room = BoothGroove::Rooms[P.Dance.Room];
        const float EnergyOfGroup = BoothGroove::Unit(P.Dance.Group + uint32(M.DropNumber) * 91u);
        const float ShowHands = Room.Lift * (.84f + .32f * EnergyOfGroup) * (P.Dance.Guest ? .78f : 1.f);
        Calm = FMath::Clamp(Calm + Room.Rest * (S < 8 ? .18f : 1.f), 0.f, 1.f);
        const bool bUp = P.Hand < FMath::Lerp(UpFar, Up, P.Eager) * ShowHands;
        int32 Go = P.Phone && P.Film < FMath::Lerp(FilmFar, Film, P.Eager) ? 7 : bUp ? P.Up : P.Rest;
        if (Go != 7)
        {
            if (bHold)
            {
                if (bUp && int32(P.D[7]) != P.Rest && int32(P.D[7]) != P.Calm)
                    Go = int32(P.D[7]);
                else if (P.Still < .65f)
                    Go = P.Calm;
            } // everyone waits for it: hands that are up stay up, the rest stops dancing
            else if (bLead && bUp && Own < 16 && P.Still < .5f)
                Go = P.Luck < .5f ? 22 : 11; // claps
            else if (bOff && bUp && S < FMath::Lerp(5.f, 13.f, Big) + P.Luck * 6 &&
                     P.Still < (P.Eager > .4f ? .5f : .25f) * FMath::Lerp(.7f, 1.25f, Big))
                Go = P.Wild;
            else if (!bUp && 1 - P.Still < Calm)
                Go = P.Calm;
        }
        if (StageSlot >= 0)
            Go = BoothPodium::Move(StageSlot, Cue, M.DropNumber);
        else if (P.Dance.Regular && Go != 7)
        {
            const auto What = !M.bPlaying                       ? BoothGroove::Wait
                              : (bUp && (Go == 22 || Go == 11)) ? BoothGroove::Clap
                              : (bUp && Go == P.Wild)           ? BoothGroove::Peak
                              : bUp                             ? BoothGroove::Hands
                              : Go == P.Calm                    ? BoothGroove::Quiet
                                                                : BoothGroove::Rest;
            Go = BoothGroove::Choose(P.Dance, Cue, What, P.Rest, P.Up, P.Calm, P.Eager);
            if (!bLook && !bTurn && !P.bMoves && P.Near < .1f && P.D[7] != 7.f)
                Go = BoothFloorRhythm::Move(P.Dance, P.Circle, Cue, Phrase, What, Go);
        }
        // In a tight group use chest-level claps and tucked elbows instead of sweeping through neighbours.
        if (P.Booth > 0 && Go == 22 && P.Luck < .42f)
            Go = 11;
        if (P.Near > .5f)
            Go = P.Phone         ? 7
                 : P.Luck < .34f ? P.Up
                 : P.Luck < .80f ? P.Calm
                                 : P.Rest; // you're right there: phones out, hands up, or just staring
        if (!M.bPlaying && !P.Dance.Regular)
            Go = P.Calm; // no music: they sway and wait
        float Face = 0;
        if (M.bPlaying && !P.bMoves && ((bLead && Own < 18) || S < 8 + 16 * P.Luck))
        {
            const float Off = FMath::FindDeltaAngleDegrees(
                P.Yaw, FMath::RadiansToDegrees(FMath::Atan2(Dj.Y - P.Home.Y, Dj.X - P.Home.X)));
            if (FMath::Abs(Off) > 14 && FMath::Abs(Off) < 140)
                Face = FMath::DegreesToRadians(FMath::Clamp(Off * .9f, -58.f, 58.f));
        } // heads up: whoever was talking to a friend looks at the booth now
        if (bLook)
        {
            Face = FMath::DegreesToRadians(FMath::Clamp(Toward, -58.f, 58.f));
            if (P.Phone && FMath::Abs(Toward) < 50)
                Go = 7;
            else if (FMath::Frac(P.Luck * 97.3f) < .33f)
                Go = P.Up;
        }
        P.bLook =
            bLook; // a third of them raise a hand, whoever has a phone and sees it without turning round films it
        if (P.Dance.Regular)
        {
            const bool bMoving = P.bMoves && (P.Vel.SizeSquared() > 49. || P.Near > .4f);
            if (Go == 7 && P.Dance.Booth && (bMoving || P.Dance.Space.Front < 35.f))
                Go = P.Dance.Seed & 1u ? 33 : 37;
            // Limit work to actual new requests. Cache a choice for that phrase
            // so that a near miss does not trigger a new blend every frame.
            const int32 Request = Go;
            if (P.NearCount && !bMoving && M.bPlaying)
            {
                if (P.LastMove != Request || M.Beat < P.CheckedAt || M.Beat - P.CheckedAt > 12.f)
                {
                    const auto CastOf = [](const FPerson& Q) -> BoothGroove::FCast {
                        float SinYaw, CosYaw;
                        FMath::SinCos(&SinYaw, &CosYaw, FMath::DegreesToRadians(Q.Yaw));
                        return {float(Q.Home.X + Q.Off.X),
                                float(Q.Home.Y + Q.Off.Y),
                                float(Q.Home.Z),
                                SinYaw,
                                CosYaw,
                                Q.Scale,
                                Q.D[9],
                                Q.Dance.Regular ? int(Q.D[7]) : 31,
                                Q.Dance.Woman};
                    };
                    BoothGroove::FCast Nearby[6];
                    for (int32 j = 0; j < P.NearCount; ++j)
                        Nearby[j] = CastOf(People[P.Neighbours[j]]);
                    const int32 Fit = BoothGroove::Fit(P.Dance, Request, false);
                    P.Chosen =
                        BoothGroove::Resolve(CastOf(P), Nearby, P.NearCount, M.Beat, Request, Fit, P.Dance.Booth);
                    P.LastMove = Request;
                    P.CheckedAt = M.Beat;
                }
                Go = P.Chosen;
            }
            else
            {
                P.LastMove = -1;
                Go = BoothGroove::Fit(P.Dance, Request, bMoving);
            }
            Go = LoftClearance::ClearClip(P.Dance, P.Home.X, P.Scale, Go);
            if (P.Hand > 1.f && (BoothGroove::Up(Go) || Go == 7))
                Go = P.Calm;
            // A few social glances during quieter phrases. Never take over
            // flight, filmed phone, player-follow or speech head turns.
            if (!P.bPaired && M.bPlaying && !bMoving && !bLook && !bLead && S > 20 && Go != 7 && !P.bMoves &&
                P.Near < .1f && Face == 0.f && (bBreak || M.Part == ESongPart::Groove) &&
                BoothGroove::Unit(P.Dance.Seed + P.Dance.Phrase(M.Beat) * 37u) < .19f)
                Face = BoothFloorRhythm::Glance(P.Circle, Phrase, P.Dance.Seed);
        }
        if (Go == int32(P.D[7]) && FMath::Abs(Face - P.D[14]) < .12f)
            continue;
        // Delay only optional changes until the two poses can share support.
        // No extra wait on the downbeat, in blackout, with a prop or when making way.
        const bool bOptional = P.Dance.Regular && S > 16 && To > 8 && !bHold && !bTurn && P.Near < .1f &&
                               M.bPlaying && BoothGroove::Everyday(int(P.D[7])) && BoothGroove::Everyday(Go);
        const float Reaction = BoothGroove::Unit(P.Dance.Seed + P.Dance.Phrase(M.Beat) * 7351u + uint32(Go));
        float Delay = StageSlot >= 0 ? P.Late
                      : bHold        ? Reaction * FMath::Max(0.f, To - 1.7f)
                      : bTurn        ? 0.f
                                     : P.Late * Reaction *
                                    (S < 4    ? .24f
                                     : To < 8 ? .32f
                                              : .72f);
        if (bOptional)
            Delay += BoothGroove::StepDelay(int(P.D[7]), Go, M.Beat + P.D[9] + Delay);
        P.D[6] = P.D[7];
        P.D[7] = Go;
        P.D[13] = P.D[14];
        P.D[14] = Face;
        P.D[8] = M.Beat + Delay;
        Tell();
    }
    // Slot 12 is free on the stationary floor. Keep this brief exchange
    // independent of the 6-beat dance change limit and the idle song clock.
    const bool bRelaxed =
        !bLooks && (!M.bPlaying || (!bLead && S > 20.f && (bBreak || M.Part == ESongPart::Groove)));
    const auto Available = [&M](const FPerson& P) {
        return !P.bLook && P.D[7] != 7.f && P.D[14] == 0.f && (P.D[13] == 0.f || M.Beat >= P.D[8] + 1.6f);
    };
    const auto GlanceAt = [&Dirty, Dt](FPerson& P, float Goal) {
        const float Angle = BoothAttention::Approach(P.D[12], Goal, Dt);
        if (Angle == P.D[12] || (Angle != 0.f && FMath::Abs(Angle - P.D[12]) < .006f))
            return;
        P.D[12] = Angle;
        Each(P, [&](UInstancedStaticMeshComponent* C, int32 At) {
            C->SetCustomDataValue(At, 12, Angle, false);
            Dirty.Add(C);
        });
    };
    for (const BoothAttention::FExchange& Pair : Exchanges)
    {
        FPerson& A = People[Pair.First];
        FPerson& B = People[Pair.Second];
        float X = 0.f, Y = 0.f;
        if (bRelaxed && Available(A) && Available(B))
            BoothAttention::Exchange(Pair.Key, RoomTime, X, Y);
        GlanceAt(A, X * Pair.FirstAngle);
        GlanceAt(B, Y * Pair.SecondAngle);
    }
    for (UInstancedStaticMeshComponent* C : Dirty)
        C->MarkRenderStateDirty();
}

void ABoothCrowd::MakeWay(float Dt)
{
    const APawn* You = UGameplayStatics::GetPlayerPawn(this, 0);
    if (!You)
        return;
    const FVector P3 = You->GetActorLocation();
    const FVector2D P(P3), V(You->GetVelocity());
    const float Speed = V.Size();
    if (Dt < 1e-4f)
        return;
    const FVector2D Soon = P + V * .1, Path = V * .45;
    const bool bNear = P.X < -64 || !Barrier();
    TSet<UInstancedStaticMeshComponent*> Dirty;
    const float On = 1 - FMath::SmoothStep(-112.f, -72.f, float(P.X));
    const bool bAmong = P.X < -165 && P.X > -400;
    Cheer += ((bAmong ? .35f + .65f * FMath::Min(1.f, Speed / 120) : 0) - Cheer) * FMath::Min(1.f, Dt * 1.5f);
    // out: from your step through the rear gap until you have been back inside for half a second. All that time the
    // lane to the shots table stays open
    LaneClock += Dt;
    if (!bYouOut &&
        (P.X < -165 || (FMath::Abs(P.Y) < 75 && P.X + FMath::Min(V.X, 0.) * .4 < (Barrier() ? -130 : -118))))
    {
        bYouOut = true;
        LaneOpen = 0;
        LaneClock = 0;
    }
    if (bYouOut && (P.X < -112 || V.X < -20))
        LaneClock = 0;
    const bool bBack = bYouOut && LaneClock > .5f;
    if (bBack)
    {
        bYouOut = false;
        LaneClock = 0;
    }
    if (bYouOut)
        LaneOpen = FMath::Min(1.f, LaneOpen + Dt / LaneSeconds);
    // bDj: on the DJ's own floor, otherwise on the guests' deck. By place, not by height, because in the second
    // club both are level
    TArray<FPerson*, TInlineAllocator<192>> Who;
    for (FPerson& Q : People)
        if (Q.bMoves)
            Who.Add(&Q);
    const int32 Num = Who.Num();
    TArray<FVector2D, TInlineAllocator<192>> To, Push;
    TArray<double, TInlineAllocator<192>> Half, Ghost;
    To.SetNumZeroed(Num);
    Push.SetNumZeroed(Num);
    Half.SetNumZeroed(Num);
    Ghost.SetNumZeroed(Num);
    const double Wide = DeckWide;
    auto Front = [this](double Out) {
        return SideFrom > 9000 ? double(DeckFront)
                               : FMath::Lerp(double(DeckFront), double(SideFront),
                                             FMath::SmoothStep(SideFrom - 40., double(SideFrom), Out));
    };
    auto Keep = [this, Wide, &Front](const FPerson& Q, FVector2D& T,
                                     double Open) // inside the walls, clear of the table and the step behind it,
                                                  // and Open cm out of the middle
    {
        if (Q.bDj &&
            !Barrier()) // no barrier: beside you and behind the counters, and round the corner of the table
        {
            const double Out = T.Y * Q.Side;
            const FVector2D Floor(
                FMath::Clamp(T.X, -138., -62.),
                FMath::Clamp(Out, double(DjFloorIn), double(Q.Side > 0 ? DjFloorRight : DjFloorLeft))),
                End(FMath::Clamp(T.X, -62., -24.),
                    FMath::Clamp(Out, double(DjFloorIn), double(FMath::Max(Pocket, DjFloorIn)))),
                Me(T.X, Out);
            const FVector2D& N =
                Pocket > 0 && FVector2D::DistSquared(End, Me) < FVector2D::DistSquared(Floor, Me) ? End : Floor;
            T = FVector2D(N.X, N.Y * Q.Side);
            return;
        }
        if (Q.bDj)
        {
            T.X = FMath::Clamp(T.X, -138., -62.);
            T.Y = Q.Home.Y > 0      ? FMath::Clamp(T.Y, 158., 318.)
                  : Q.Home.Y < -290 ? FMath::Clamp(T.Y, -318., -300.)
                                    : FMath::Clamp(T.Y, -218., -158.);
            return;
        } // on the DJ's own floor
        double Out = FMath::Clamp(T.Y * Q.Side, Open, Wide);
        const double Rear = DeckCorner >= 0 ? -352. - DeckCorner * FMath::SmoothStep(170., 235., Out)
                            : Q.Side > 0    ? -352. - 98. * FMath::SmoothStep(170., 235., Out)
                                            : FMath::Max(FMath::Min(-352., -352. + (170. - Out) * 1.4),
                                                         FMath::Min(-352., -352. - (318. - Out) * .345));
        const double FrontLimit =
            Q.bFan && (FanSeat == 1 || FanSeat == 2) ? FMath::Max(Front(Out), -100.) : Front(Out);
        double Deep = FMath::Clamp(T.X, Rear, FrontLimit);
        if (bYouOut)
            for (int32 K = 0; K < 4; ++K) // round corners, so nobody can be driven into one
            {
                const bool bFront = K < 2, bWall = K % 2 == 0;
                if (!bWall && Open <= 0)
                    continue;
                const double Cx = bFront ? FrontLimit - 70. : Rear + 70., Cy = bWall ? Wide - 70. : Open + 70.,
                             Dx = Deep - Cx, Dy = Out - Cy, Long = FMath::Sqrt(Dx * Dx + Dy * Dy);
                if ((Dx > 0) == bFront && (Dy > 0) == bWall && Long > 70)
                {
                    Deep = Cx + Dx * 70 / Long;
                    Out = Cy + Dy * 70 / Long;
                }
            }
        T = FVector2D(Deep, Out * Q.Side);
    };
    auto Clear = [&Soon](const FPerson& Q, FVector2D& T, double Room) {
        const FVector2D E = T - Soon;
        const double G = E.Size();
        if (G < Room)
            T = Soon + (G > 1 ? E / G : FVector2D(0, Q.Side)) * Room;
    };
    if (Num && !Who[0]->bAim) // the first time: everyone's own place, inside the walls and 30 cm from the next one
    {
        for (int32 I = 0; I < Num; ++I)
        {
            FPerson& Q = *Who[I];
            Q.bAim = true;
            Q.Side = Q.Home.Y < 0 ? -1 : 1;
            To[I] = FVector2D(Q.Home);
            Keep(Q, To[I], 0);
        }
        for (int32 Again = 0; Again < 40; ++Again)
            for (int32 I = 1; I < Num; ++I)
                for (int32 J = 0; J < I; ++J)
                {
                    FVector2D E = To[I] - To[J];
                    const double G = E.Size();
                    if (G >= 30 || G < .01 || (Barrier() && Who[I]->bDj != Who[J]->bDj))
                        continue;
                    E *= (30 - G) * .5 / G;
                    To[I] += E;
                    To[J] -= E;
                    Keep(*Who[I], To[I], 0);
                    Keep(*Who[J], To[J], 0);
                }
        for (int32 I = 0; I < Num; ++I)
        {
            FPerson& Q = *Who[I];
            Q.Aim = To[I];
            Q.Off = FVector2D(Q.Home) - Q.Aim;
            Q.Home = FVector(Q.Aim, Q.Home.Z);
        }
    }
    if (bBack)
        for (int32 Again = 0, Did = 1; Did && Again < 6;
             ++Again) // on the way home everyone takes the nearest free place, so nobody has to cross anybody
        {
            Did = 0;
            for (int32 I = 1; I < Num; ++I)
                for (int32 J = 0; J < I; ++J)
                {
                    FPerson &A = *Who[I], &B = *Who[J];
                    if (A.bDj || B.bDj || A.bFan || B.bFan || A.HasOwnDance() || B.HasOwnDance() || A.bTwoPhones ||
                        B.bTwoPhones || A.bGuestF || B.bGuestF || A.bGuestD || B.bGuestD || A.Side != B.Side)
                        continue;
                    const FVector2D Ha(A.Home), Hb(B.Home);
                    if (FVector2D::DistSquared(A.Aim, Ha) + FVector2D::DistSquared(B.Aim, Hb) >
                        FVector2D::DistSquared(A.Aim, Hb) + FVector2D::DistSquared(B.Aim, Ha) + 4)
                    {
                        Swap(A.Home, B.Home);
                        A.Off += Ha - Hb;
                        B.Off += Hb - Ha;
                        ++Did;
                    }
                }
        }
    for (int32 I = 0; I < Num; ++I)
    {
        const FPerson& Q = *Who[I];
        FVector2D& T = To[I];
        T = Q.Aim;
        if (bYouOut)
        {
            if (!Q.bDj)
            {
                const double Way = FMath::Clamp((-165 - T.X) / 187, 0., 1.);
                Half[I] = FMath::SmoothStep(Way * .5, Way * .5 + .5, double(LaneOpen)) * (LaneHalf + 14 * Way);
            }
            continue;
        } // it opens from the gap towards the table, 84 cm to each side, a little wider by the table
        const FVector2D Go = FVector2D(Q.Home) - T;
        const double Far = Go.Size();
        if (Far > .01)
            T += Go * (FMath::Min(FMath::Min(Far * 1.6, 62 * (.8 + .4 * Q.Luck)) *
                                      FMath::SmoothStep(Q.Luck * .9f, Q.Luck * .9f + .8f, LaneClock) * Dt,
                                  Far) /
                       Far); // a calm stroll home, not all at once
        Ghost[I] = FMath::SmoothStep(2.5f, 5.f, LaneClock) *
                   FMath::SmoothStep(20., 45., Far); // whoever is still stuck after a few seconds may squeeze past
    }
    const double Give = FMath::Min(.45, Dt * 24.);
    if (bYouOut || bNear || LaneClock < 12)
        for (int32 Sweep = 0; Sweep < 3; ++Sweep)
        {
            for (FVector2D& U : Push)
                U = FVector2D::ZeroVector;
            for (int32 I = 1; I < Num; ++I)
                for (int32 J = 0; J < I;
                     ++J) // apart from each other, with a small turn so two who meet slide around each other
                {
                    FVector2D E = To[I] - To[J];
                    const double G2 = E.SizeSquared();
                    const bool bAnticipate = bYouOut && Sweep == 0 && G2 < 52. * 52.;
                    if (G2 > 36. * 36. && !bAnticipate)
                        continue;
                    const FPerson &A = *Who[I], &B = *Who[J];
                    if (Barrier() && A.bDj != B.bDj)
                        continue;
                    // Two people opening the lane yield a little before contact.
                    // Use relative speed, so a group already moving together stays put.
                    if (G2 > 36. * 36.)
                    {
                        if (A.Dance.Regular && B.Dance.Regular && !A.bFan && !B.bFan)
                        {
                            const double Range = FMath::Sqrt(G2);
                            const double Closing = ((B.Vel - A.Vel) | E) / Range;
                            const FVector2D Offset =
                                E * (BoothAttention::SeparationStep(Range, Closing, Dt) / Range);
                            Push[I] += Offset;
                            Push[J] -= Offset;
                        }
                        continue;
                    }
                    const double Lim =
                                     bYouOut
                                         ? 36.
                                         : FMath::Min(
                                               36., FVector2D::Distance(FVector2D(A.Home), FVector2D(B.Home)) - 1) *
                                               (1 - .6 * FMath::Max(Ghost[I], Ghost[J])),
                                 G = FMath::Sqrt(G2), Over = Lim - G - .4;
                    if (Over <= 0)
                        continue;
                    if (G < .5)
                        E = FVector2D(0, 1);
                    E *= Over * Give / FMath::Max(G, 1.);
                    E += FVector2D(-E.Y, E.X) * .35;
                    Push[I] += E;
                    Push[J] -= E;
                }
            for (int32 I = 0; I < Num; ++I)
            {
                const FPerson& Q = *Who[I];
                FVector2D& T = To[I];
                T += Push[I];
                if (!bNear)
                {
                    Keep(Q, T, Half[I]);
                    continue;
                }
                const double Room = Q.bTwoPhones || Q.bFan ? 86 : Q.HasOwnDance() ? 74 : Q.bDj ? 56 : 62;
                if (Speed > 67)
                {
                    const double Along = FMath::Clamp(((T - P) | Path) / Path.SizeSquared(), 0., 1.);
                    const FVector2D E = T - P - Path * Along;
                    const double G = E.Size();
                    if (Along > 0 && G < Room + 6)
                        T += E * ((Room + 6 - G) * .12 / FMath::Max(G, 1.));
                } // out of your way before you get there
                Clear(Q, T, Room);
                Keep(Q, T, Half[I]);
                Clear(Q, T, Room);
                Keep(Q, T, Half[I]);
                const FVector2D E = T - Soon;
                const double G = E.Size(), Lack = Room - G;
                if (Lack > 4 && G > 1)
                {
                    const FVector2D Slip =
                        FVector2D(-E.Y, E.X) * ((V.X * E.Y - V.Y * E.X >= 0 ? .4 : -.4) * Lack / G);
                    FVector2D One = T + Slip, Two = T - Slip;
                    Keep(Q, One, Half[I]);
                    Keep(Q, Two, Half[I]);
                    T = (Two - Soon).Size() > (One - Soon).Size() + 2 ? Two : One;
                } // against a wall or the lane: slip along it
            }
        }
    for (int32 I = 0; I < Num; ++I)
    {
        FPerson& Q = *Who[I];
        const FVector2D H(Q.Home), Old = Q.Aim;
        FVector2D& T = To[I];
        if (bYouOut)
        {
            const FVector2D E = P - Old;
            const double G = E.Size(), In = ((T - Old) | E) / FMath::Max(G, 1.);
            if (In > 0 && G < 230)
            {
                T -= E * ((In - FMath::Min(In * .15, 20. * Dt)) / FMath::Max(G, 1.));
                Keep(Q, T, Half[I]);
            }
        } // nobody steps in closer to you than they already are
        FVector2D Step = T - Old;
        const double Most = FMath::Max(330.f, Speed * 1.6f) * Dt, Size = Step.Size();
        if (Size > Most)
            Step *= Most / Size;
        Q.Aim = Old + Step;
        const FVector2D Was = Q.Off, Need = Q.Aim - (H + Q.Off);
        const double Hot = 1 - FMath::SmoothStep(75., 150., (H + Q.Off - P).Size()),
                     Top = bYouOut ? FMath::Max(150.f, Speed * 1.25f + 40) : 90.f;
        FVector2D Want = Need * (3.6 + 4 * Hot) + Step * (.8 / Dt);
        if (Want.Size() > Top)
            Want *= Top / Want.Size();
        Q.Vel += (Want - Q.Vel) * FMath::Min(1., Dt * (14 + 10 * Hot));
        Q.Off += Q.Vel * Dt;
        if (const double G = (H + Q.Off - P).Size(); P.X < FMath::Max(DeckFront, -180.f) + 53 && G < 36 && G > .01)
        {
            FVector2D Body = P + (H + Q.Off - P) * (36 / G);
            if (!Q.bDj || Barrier())
                Body.X = FMath::Min(Body.X, double(DeckFront));
            Body.Y = FMath::Clamp(Body.Y, -Wide, Wide);
            Q.Off = Body - H;
        } // never inside you
        const FVector2D Me = H + Q.Off, D = P - Me;
        const float Dist = D.Size();
        // eyes on you: the body turns most of the way, the head does the rest
        Q.Near = On * (1 - FMath::SmoothStep(300.f, 470.f, Dist));
        const float ToYou = FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)),
                    All = FMath::FindDeltaAngleDegrees(Q.Yaw, ToYou), WasTurn = Q.Turn, WasLook = Q.D[12];
        if (Q.bTwoPhones)
        {
            // Pan with the DJ, even at the decks where the other guests stop following.
            // Track the pawn rather than the bobbing camera. Keep the head and both grips together.
            const float Delta = FMath::FindDeltaAngleDegrees(Q.Turn, All);
            Q.Turn = FRotator::NormalizeAxis(
                Q.Turn + FMath::Clamp(Delta * (1.f - FMath::Exp(-18.f * Dt)), -270.f * Dt, 270.f * Dt));
        }
        else
            Q.Turn += FMath::Clamp(FMath::FindDeltaAngleDegrees(Q.Turn, All * Q.Near * (.62f + .3f * Q.Luck)) *
                                       FMath::Min(1.f, Dt * Q.Quick * .7f),
                                   -260 * Dt, 260 * Dt);
        const float Look = Q.bTwoPhones || Q.HasOwnDance()
                               ? 0.f
                               : FMath::Clamp(FMath::FindDeltaAngleDegrees(Q.Yaw + Q.Turn, ToYou), -64.f, 64.f) *
                                     On * (1 - FMath::SmoothStep(420.f, 620.f, Dist));
        Q.D[12] += (FMath::DegreesToRadians(Look) - Q.D[12]) * FMath::Min(1.f, Dt * Q.Quick);
        const bool bMoved = (Q.Off - Was).SizeSquared() > .0004f || FMath::Abs(Q.Turn - WasTurn) > .02f,
                   bLooked = FMath::Abs(Q.D[12] - WasLook) > .0005f;
        if (!bMoved && !bLooked)
            continue;
        if (bMoved)
        {
            const FTransform X(FRotator(0, Q.Yaw + Q.Turn - 90, 0), FVector(Me, Q.Home.Z), FVector(Q.Scale));
            Each(Q, [&X](UInstancedStaticMeshComponent* C, int32 At) {
                C->UpdateInstanceTransform(At, X, true, false, false);
            });
            if (Shades && Q.Blob >= 0)
            {
                Shades->UpdateInstanceTransform(
                    Q.Blob, FTransform(FRotator::ZeroRotator, FVector(Me, Q.Home.Z + .7f), FVector(.95f, .95f, 1)),
                    true, false, false);
                Dirty.Add(Shades);
            }
        }
        Each(Q, [&](UInstancedStaticMeshComponent* C, int32 At) {
            if (bLooked)
                C->SetCustomDataValue(At, 12, Q.D[12], false);
            Dirty.Add(C);
        });
    }
    for (FPerson& Q : People)
        if (Q.bWatch) // packed in where you can't walk: they stay where they are, only their heads follow you
        {
            const FVector2D D = P - FVector2D(Q.Home);
            const float Dist = D.Size();
            Q.Near = On * (1 - FMath::SmoothStep(300.f, 470.f, Dist));
            const float Look = FMath::Clamp(FMath::FindDeltaAngleDegrees(
                                                Q.Yaw, FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X))),
                                            -64., 64.) *
                               On * (1 - FMath::SmoothStep(420.f, 620.f, Dist)),
                        Was = Q.D[12];
            Q.D[12] += (FMath::DegreesToRadians(Look) - Q.D[12]) * FMath::Min(1.f, Dt * Q.Quick);
            if (FMath::Abs(Q.D[12] - Was) > .0005f)
                Each(Q, [&](UInstancedStaticMeshComponent* C, int32 At) {
                    C->SetCustomDataValue(At, 12, Q.D[12], false);
                    Dirty.Add(C);
                });
        }
    for (UInstancedStaticMeshComponent* C : Dirty)
        C->MarkRenderStateDirty();
}

#if !UE_BUILD_SHIPPING
#include "HAL/IConsoleManager.h"

/** Walks from the decks to the shots table and back, Trips times. The last time it turns round half way and sets
 * off again while the lane is closing. One line in the log per trip. */
void ABoothCrowd::Trip(float Dt)
{
    APawn* You = UGameplayStatics::GetPlayerPawn(this, 0);
    if (!You)
        return;
    const FVector2D P(You->GetActorLocation());
    FTrip& G = TripNow;
    const bool bTurn = Trips == 1;
    G.Clock += Dt;
    // parts: 0 wait at the decks, 1 half way and 2 back again (last trip only), 3 to the table, 4 stand there, 5
    // home, 6 let them settle
    static const float To[7][2] = {{-52, 0}, {-215, 0}, {-70, 0}, {-330, 0}, {-330, 0}, {-52, 0}, {-52, 0}};
    const FVector2D Way = FVector2D(To[G.Part][0], To[G.Part][1]) - P;
    const float Far = Way.Size();
    if (Far > 6)
        You->AddMovementInput(FVector(Way / Far, 0), FMath::Min(1.f, Far / 25));
    auto Next = [&G](int32 N) {
        G.Part = N;
        G.Clock = 0;
    };
    if (G.Part == 0 && G.Clock > 1.5f)
        Next(bTurn ? 1 : 3);
    else if (G.Part == 1 && (Far < 8 || G.Clock > 5))
        Next(2);
    else if (G.Part == 2 && G.Clock > 1.9f)
        Next(3);
    else if (G.Part == 3 && (Far < 8 || G.Clock > 8))
    {
        G.There = G.Clock;
        Next(4);
    }
    else if (G.Part == 4 && G.Clock > 4)
        Next(5);
    else if (G.Part == 5 && (Far < 8 || G.Clock > 8))
        Next(6);
    TArray<const FPerson*, TInlineAllocator<192>> Who;
    for (const FPerson& Q : People)
    {
        if (Q.bMoves)
            Who.Add(&Q);
        if (Q.Home.Z < 60)
            G.You = FMath::Min(G.You, float((FVector2D(Q.Home) + Q.Off - P).Size()));
    }
    if (G.Part > 0)
    {
        ++G.Frames;
        int32 Tight = 0;
        for (int32 I = 1; I < Who.Num(); ++I)
            for (int32 J = 0; J < I; ++J)
            {
                const float D =
                    (FVector2D(Who[I]->Home) + Who[I]->Off - FVector2D(Who[J]->Home) - Who[J]->Off).Size();
                G.Pair = FMath::Min(G.Pair, D);
                Tight += D < 27;
            }
        G.Tight += Tight;
    }
    if (G.Part == 4 && G.Clock > 2)
    {
        ++G.Still;
        for (const FPerson* Q : Who)
            G.Shake += Q->Vel.Size() > 12;
    } // you stand still, so they should too
    if (G.Part < 6 || G.Clock < 9)
        return;
    int32 Out = 0;
    for (const FPerson* Q : Who)
        Out += Q->Off.Size() > 20;
    UE_LOG(
        LogBooth, Display,
        TEXT(
            "TRIP %d%s: %d make way, %.1f s to the table, closest to you %.0f, closest pair %.0f, pairs under 27 cm %.1f at a time, still moving while you stand %.1f, not home after 9 s %d"),
        ++TripNo, bTurn ? TEXT(" (turned round half way)") : TEXT(""), Who.Num(), G.There, G.You, G.Pair,
        G.Tight / FMath::Max(1, G.Frames), G.Shake / FMath::Max(1, G.Still), Out);
    G = FTrip();
    if (--Trips <= 0)
        TripNo = 0;
}

static FAutoConsoleCommandWithWorldAndArgs GTrips(
    TEXT("Booth.Trips"),
    TEXT("Booth.Trips count: walks to the shots table and back by itself and logs how well they made way"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
        for (TActorIterator<ABoothCrowd> C(W); C; ++C)
            C->Trips = A.Num() ? FCString::Atoi(*A[0]) : 10;
    }));

void ABoothCrowd::Report() const
{
    const TCHAR* Places[] = {TEXT("dance floor"), TEXT("DJ's floor"), TEXT("behind the barrier"),
                             TEXT("deck, sides"), TEXT("level 1"),    TEXT("level 2"),
                             TEXT("terrace"),     TEXT("balconies")};
    constexpr int32 Num = UE_ARRAY_COUNT(Places);

    struct FCount
    {
        int32 All = 0, Women = 0, Size[3] = {}, Do[6] = {};
    } Count[Num + 1];

    int32 Out = 0;
    double Tris = 0;
    for (const FPerson& P : People)
    {
        const FVector& H = P.Home;
        const FCrowdLook& K = Looks[P.Look];
        const int32 W = P.bMoves                 ? (H.Z < 15 ? 1 : 2)
                        : H.X > 130 && H.Z < 60  ? 0
                        : H.Z < 15               ? 1
                        : H.Z < 50               ? 3
                        : H.Z < 100              ? 4
                        : H.Z < 150              ? 5
                        : H.X < 100 && H.Z < 230 ? 6
                                                 : 7,
                    C = int32(P.D[7]),
                    Do = C == 7                                     ? 4
                         : (C == P.Calm || C == 31 || C == 32)      ? 1
                         : C >= 8 && C <= 10                        ? 3
                         : BoothGroove::Up(C) || C == 11 || C == 20 ? 2
                                                                    : 0;
        for (FCount* N : {&Count[W], &Count[Num]})
        {
            ++N->All;
            N->Women += K.bWoman;
            ++N->Size[P.Mesh->GetStaticMesh() == K.Near ? 0 : P.Mesh->GetStaticMesh() == K.Mid ? 1 : 2];
            ++N->Do[Do];
            N->Do[5] += FMath::Abs(P.D[14]) > .1f;
        }
        if (P.bTwoPhones)
            if (const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0))
            {
                FTransform Guest;
                if (P.Mesh->GetInstanceTransform(P.At, Guest, true))
                {
                    const float Target = (Player->GetActorLocation() - Guest.GetLocation()).Rotation().Yaw;
                    const float Aim = FRotator::NormalizeAxis(Guest.Rotator().Yaw + 90.f);
                    UE_LOG(LogBooth, Display, TEXT("Two-phone pan %.1f, DJ bearing %.1f, delta %.1f degrees"), Aim,
                           Target, FMath::FindDeltaAngleDegrees(Aim, Target));
                }
            }
        Out += P.bMoves && P.Off.Size() > 25;
        Each(P,
             [&Tris](UInstancedStaticMeshComponent* Q, int32) { Tris += Q->GetStaticMesh()->GetNumTriangles(0); });
    }
    const ABoothDeck* D = ABoothDeck::Get(this);
    FSongMoment M = D ? D->Now() : FSongMoment();
    if (bDanceReview)
    {
        if (const ABoothShow* Show = ABoothShow::Get(this))
            M = Show->SongMoment();
        int32 Slots[42] = {}, Old = 0, New = 0, WomenNew = 0, MenNew = 0, Odd = 0, Total = 0, Elevated = 0;
        for (const FPerson& Q : People)
            if (Q.Dance.Regular)
            {
                int32 Id = int32(Q.D[7]);
                if (Id < 0 || Id >= 42 || (Id >= 13 && Id <= 18))
                {
                    UE_LOG(LogBooth, Error, TEXT("Unexpected dancer clip %d"), Id);
                    continue;
                }
                ++Slots[Id];
                ++Total;
                Odd += FMath::RoundToInt(Q.D[9]) & 1;
                if (Id >= 31)
                {
                    ++New;
                    if (Q.Dance.Woman)
                        ++WomenNew;
                    else
                        ++MenNew;
                }
                else
                    ++Old;
                Elevated += BoothGroove::Up(Id);
                if (Q.Dance.StageSlot >= 0)
                    UE_LOG(
                        LogBooth, Display,
                        TEXT(
                            "PODIUM slot %d %s %s woman %d at %.1f %.1f %.1f yaw %.1f clip %d to %d change %.2f phase %.2f"),
                        Q.Dance.StageSlot, *Q.Mesh->GetStaticMesh()->GetName(), *Looks[Q.Look].Skin->GetName(),
                        int32(Q.Dance.Woman), Q.Home.X, Q.Home.Y, Q.Home.Z, Q.Yaw, int(Q.D[6]), Id, Q.D[8], Q.D[9]);
            }
        FString Counts;
        for (int32 J = 0; J < 42; ++J)
            if (Slots[J])
                Counts += FString::Printf(TEXT(" %d=%d"), J, Slots[J]);
        UE_LOG(LogBooth, Display,
               TEXT("DANCE %s beat %.2f eligible %d legacy %d new %d women %d men %d odd %d high %d |%s"),
               *UGameplayStatics::GetCurrentLevelName(this), M.Beat, Total, Old, New, WomenNew, MenNew, Odd,
               Elevated, *Counts);
    }
    UE_LOG(
        LogBooth, Display,
        TEXT(
            "CROWD %d people, %d parts, %.2f million triangles, %d stepped aside. Beat %.1f, part %d, to drop %.1f, since drop %.1f, tension %.2f, size %.2f, energy %.2f"),
        People.Num(), Parts.Num(), Tris / 1e6, Out, M.Beat, int32(M.Part), M.BeatsToDrop, M.BeatsSinceDrop,
        M.Tension, M.DropSize, M.Energy);
    for (int32 I = 0; I <= Num; ++I)
        if (const FCount& N = Count[I]; N.All)
        {
            const float P = 100.f / N.All;
            UE_LOG(
                LogBooth, Display,
                TEXT(
                    "CROWD %-18s %4d  women %3.0f%%  near/mid/far %d/%d/%d  dance %.0f%%  sway %.0f%%  hands %.0f%%  jump %.0f%%  film %.0f%%  heads turned %.0f%%"),
                I < Num ? Places[I] : TEXT("all"), N.All, N.Women * P, N.Size[0], N.Size[1], N.Size[2], N.Do[0] * P,
                N.Do[1] * P, N.Do[2] * P, N.Do[3] * P, N.Do[4] * P, N.Do[5] * P);
        }
    int32 Round = 0, Move = 0, Girls = 0, Ours = 0;
    for (const FPerson& P : People)
        if (P.Booth > 0 || P.bMoves)
        {
            ++Round;
            Move += P.bMoves;
            Girls += Looks[P.Look].bWoman;
            Ours += Looks[P.Look].bBooth;
        }
    UE_LOG(
        LogBooth, Display,
        TEXT("CROWD round the booth %d people, %d of them make way (limit %d), women %.0f%%, booth looks %.0f%%"),
        Round, Move, MostMovers, 100.f * Girls / FMath::Max(1, Round), 100.f * Ours / FMath::Max(1, Round));
    int32 Twins = 0, Double = 0;
    for (int32 I = 0; I < People.Num(); ++I)
        if (const FPerson& P = People[I]; P.Booth > 0)
            for (int32 J = 0; J < I; ++J)
                if (const FPerson& O = People[J]; O.Booth > 0 && O.Look == P.Look)
                {
                    const FVector Eye(-52, 0, 0);
                    Double += FVector::Dist2D(P.Home, Eye) < 205 && FVector::Dist2D(O.Home, Eye) < 205;
                    Twins += FVector::Dist2D(P.Home, O.Home) < 300 && P.D[0] == O.D[0] && P.D[1] == O.D[1] &&
                             P.D[2] == O.D[2] && int32(P.D[10]) / 2 == int32(O.D[10]) / 2;
                }
    UE_LOG(LogBooth, Display,
           TEXT("CROWD twins round the booth: %d pairs within 3 m, %d pairs in the first two rows"), Twins, Double);
}

static FAutoConsoleCommandWithWorldAndArgs GCrowd(
    TEXT("Booth.Crowd"), TEXT("How many people are where, and what share does what"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W) {
        for (TActorIterator<ABoothCrowd> C(W); C; ++C)
            C->Report();
    }));
static FAutoConsoleCommandWithWorldAndArgs GCrowdLight(
    TEXT("Booth.CrowdLight"),
    TEXT(
        "Tries another amount of light on the crowd until you quit: name value, for example Booth.CrowdLight Flash .2"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
        UMaterialParameterCollection* Dials =
            LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Crowd/MPC_Crowd.MPC_Crowd"));
        if (!Dials)
            return;
        if (A.Num() > 1)
            UKismetMaterialLibrary::SetScalarParameterValue(W, Dials, FName(*A[0]), FCString::Atof(*A[1]));
        for (const FCollectionScalarParameter& Q : Dials->ScalarParameters)
            UE_LOG(LogBooth, Display, TEXT("CROWD light %s %.4f (starts at %.4f)"), *Q.ParameterName.ToString(),
                   UKismetMaterialLibrary::GetScalarParameterValue(W, Dials, Q.ParameterName), Q.DefaultValue);
    }));
#endif
