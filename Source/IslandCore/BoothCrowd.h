// The dancing crowd. The graphics card moves every person from the song's beat; this class only decides who does
// what.

#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/SynthComponent.h"
#include "BoothSong.h"
#include "Booth8D.h"
#include "BoothRoom.h"
#include "BoothWobble.h"
#include "BoothHear.h"
#include "BoothTalk.h"
#include "BoothGroove.h"
#include "BoothFloorRhythm.h"
#include "BoothAttention.h"
#include "BoothFanVisit.h"
#include "LoftRail.h"
#include "BoothCrowd.generated.h"

class UInstancedStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;
class UMaterialParameterCollection;

struct FCrowdNumbers
{
    float DropLevel = .48f, DropTop = .8f, ClimbSeconds = 3, ClimbLow = .1f, ClimbHigh = .33f, RoarFirst = .1f,
          RoarFirstBeats = 6, RoarTail = .03f, RoarTailBeats = 26, Smoke = .2f, Murmur = .14f, MurmurBuild = .15f,
          MurmurBreak = .17f, MurmurDrop = .14f, MurmurDropBeats = 16, MurmurIdle = .42f, MurmurMuted = .46f,
          OpenBed = -5, OpenEvent = -2; // MurmurDrop: the bed for this many beats from a drop on, so a louder room
                                        // in between never takes anything from the reaction
    float Callers = 5, CallerLevel = .2f, CallerFirst = .5f, CallerSeconds = 4, WhistleLevel = .17f,
          WhistlePlayers = 3, WhistleBarsMin = 3, WhistleBarsMax = 5, WhistleEarlyMs = 3, WhistleSpreadMs = 9,
          FreeRate = .28f, FreeLevel = .08f, FreeSeconds = 8;
    // single people between drops: a minute, and dB above the bed
    float GrooveWhistles = 4, GrooveWoos = 6, BreakWoos = 12, BuildWoos = 15, GrooveShouts = 4, BreakShouts = 8,
          BuildShouts = 8, WhistleOver[2] = {3, 6}, WooOver[2] = {4, 8}, ShoutOver[2] = {3, 6}, TalkEvent = -3,
          Shouts = 14, ShoutSlot = 1.2f;
    float Drops = 5, DropSlot = 10, DropLead = .6f, Whistles = 18, WhistleSlot = .5f, WhistlePre = .01f,
          CallerCount = 18, CallerSlot = 1.5f, Frees = 16, FreeSlot = 1.35f; // how the files are cut up
};

/** Crowd reactions use external sounds. The reference mix used CC0 festival crowd audio by kyles (629852). */
UCLASS()
class UCrowdAudio : public USynthComponent
{
    GENERATED_BODY()
public:
    bool LoadLoops(const FString& Folder);
    std::atomic<float> Murmur{0.f}, Roar{0.f}, Applause{0.f};
    std::atomic<float> EachMinute[3] = {
        {0.f}, {0.f}, {0.f}}; // whistles, woos and shouts of single people between drops
    std::atomic<float> Outside{0.f}; // 1 while you're still at the start screen
    std::atomic<int32> Drops{0}, Whistles{0}, WhistleCount{0};
    std::atomic<float> WhistlePower{0.f}, Loose{0.f};
    std::atomic<double> DropAt{0}, WhistleAt{0}; // called a little ahead, with the exact moment (FPlatformTime
                                                 // seconds) it has to land. Loose: free whistles a second
    FCrowdNumbers Is; // set once, before the sound starts
    FBoothTalk Talk; // what single guests say (BoothTalk.h)
protected:
    virtual bool Init(int32& SampleRate) override;
    virtual int32 OnGenerateAudio(float* Out, int32 NumSamples) override;

private:
    FBoothWobble Tipsy;
    FBoothRoom Room;
    float Wet = 0;
    FBoothSpot Spot[4];
    float Flat = 0, Inside = 1;
    FBoothSong Loop[3];
    int64 At[3] = {};
    float Gain[3] = {};
    int32 Rate = 48000;
    uint32 Seed = 0x9E3779B9;

    float Rand01()
    {
        Seed ^= Seed << 13;
        Seed ^= Seed >> 17;
        Seed ^= Seed << 5;
        return (Seed & 0xFFFFFF) / 16777216.f;
    }

    struct FShot
    {
        const FBoothSong* From = nullptr;
        double At = 0, Step = 1;
        int64 End = 0;
        int32 Wait = 0;
        float L = 0, R = 0, Open = 0;
        bool bFlip = false;
    };

    FBoothSong Bank[5];
    float Body[5] = {}, BedBody = 0;
    FShot Shot[28];
    double Clock = 0, Span = 0;
    int32 SeenDrop = 0, SeenWhistle = 0, LastDrop = -1, LeadPipe = 0;
    float LeadPan = .5f, LeadSpeed = 1; // Bank: drops, single voices, whistles on the beat, free ones, shouts.
                                        // Body: how loud the sounds in it are on average, and the murmur
    void Throw(int32 B, int32 Slot, float Seconds, float Speed, double Wait, float Level, float Pan,
               bool bFlip = false);
    void Call(int32 Num);
};

USTRUCT(BlueprintType)
struct FCrowdLook
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    TObjectPtr<UStaticMesh> Near;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    TObjectPtr<UStaticMesh> Mid;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    TObjectPtr<UStaticMesh> Far;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    TObjectPtr<UStaticMesh> Phone;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    TObjectPtr<UStaticMesh> Skirt; // a real skirt over the body, for dresses and short skirts
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    TObjectPtr<UMaterialInterface> Skin;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    TObjectPtr<UMaterialInterface> PhoneSkin;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    bool bWoman = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    bool bBest = false; // the finest people (smile, make-up): only a Near size, for those you see from close by
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    FName Face; // whose face it is, so twins in different clothes stay apart too
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    bool bBooth = false; // made for the people round the booth: only stands on places with Booth above 0
};

USTRUCT(BlueprintType)
struct FCrowdSpot
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    FVector At = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    float Yaw = 0; // direction they look, degrees
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    float Eager = 1; // 1 by the booth, 0 at the back: how many hands and phones go up
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    int32 Detail = 1; // 0 near, 1 middle, 2 far
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    bool bGuest = false; // booth guests and tables: darker clothes, calmer, a beat late
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    float Women =
        -1; // chance that a woman stands here, 0 to 1. Below 0: the usual share for a guest or for the floor
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    float Booth = 0; // packed round the booth: narrow dances, and this much more often one of the booth looks.
                     // These places come last in the list, they have their own dice, so the floor stays as it was
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    bool bStays = false; // never steps aside. Only where you can't walk

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    FName Who; // mesh:skin, for example Guest_01_L0:MI_Guest_01
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    FLinearColor Top = FLinearColor::Black;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    FLinearColor Low = FLinearColor::Black;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    int32 Stuff = 0; // 1 satin, 2 sequins, 3 leopard
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    float Shade = 0; // 0 to 1: the shade of hair and skin
};

UCLASS()
class ABoothCrowd : public AActor
{
    GENERATED_BODY()
public:
    ABoothCrowd();
    virtual void BeginPlay() override;
    virtual void Tick(float Dt) override;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    TArray<FCrowdLook> Looks;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    TArray<FCrowdSpot> Spots;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
    int32 Seed = 7;
    // where the people who step aside may stand, cm. The numbers here are the first club's
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lane")
    float DeckWide = 318; // the guests' deck, middle to its side
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lane")
    float DeckFront = -180; // its front edge. In front of -150: there is no barrier behind you, the first row
                            // stands right at your back
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lane")
    float SideFrom = 10000; // further out than this the front edge is at SideFront instead (counters, side tables)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lane")
    float SideFront = -180;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lane")
    float DeckCorner =
        -1; // how much deeper than -352 it goes beside the shots table. Below 0: the first club's own two corners
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lane")
    float LaneHalf = 84; // half the lane that opens for you. Never below 66, your own room is 62
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lane")
    float LaneSeconds = 1.4f; // how long it takes to open
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lane")
    float DjFloorIn = 158; // the DJ's own floor beside you: from here ...
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lane")
    float DjFloorRight = 318; // ... to here on your right
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lane")
    float DjFloorLeft = 218; // and on your left
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lane")
    float Pocket = 0; // friends at the ends of the table: up to this far out, X -62 to -24. 0: nobody
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lane")
    int32 MostMovers = 0; // more than this can't make way without shaking: a warning in the log. 0: no limit
    UPROPERTY(VisibleAnywhere, Category = "Crowd")
    TObjectPtr<UCrowdAudio> Voice;
    /** Something flies over: this share of the people turn their heads to it, everyone at their own moment within a
     * second and for about this many seconds. Some of them raise a hand or film it. Nobody does in the held breath
     * before a drop, and nobody who is making way for you. */
    bool Caption(FString& Text, float& Alpha) const;
    void LookUp(const FVector& At, float Share, float Seconds);
    int32 GardenFlight(float T, float Beat, FVector& Lens, FVector& Aim, float& Fov);
    FVector GardenGlint = FVector::ZeroVector;
    float GardenWash = 0.f;
    float GardenHit = 0.f; // world point on the arriving lens and flash amount
#if !UE_BUILD_SHIPPING
    int32 Trips = 0; // console: Booth.Trips. Walks to the shots table and back by itself and writes down how well
                     // they made way
    void Tell(const FString& Name); // console: Booth.Say. Somebody says this line now
    void WritePeople();
    void Simulate(int32 Starts); // console: Booth.People
    void Report() const; // console: Booth.Crowd. How many people are where, and what share does what
#endif
private:
    // One ROOM TWO front-row guest leaves with their shoulder-height cutout at 1:15.
    TWeakObjectPtr<USceneComponent> FanBoard;
    BoothFan::FVisit FanVisit;
    int32 FanGuest = INDEX_NONE, FanSeat = INDEX_NONE;
    void TrackFan(float Beat, bool bReport = false);
    // Both rooms reserve one temporary prop for the filming intervention.
    bool bLoft = false;
    LoftRail::FRow Wall;
    void WatchPhones(const FSongMoment& M, float Dt);
    int32 FlyGuard = INDEX_NONE, FlyPrint = INDEX_NONE, FlyBrim = INDEX_NONE;
    TArray<int32> FlyNeighbours;
    TWeakObjectPtr<class USpotLightComponent> FlyLamp;
    bool bPrintInsert = false;
    TArray<int32> Guards, FilmingSpots;
    int32 PostIndex = 0, Guard = INDEX_NONE, Filmer = INDEX_NONE, LastFilmer = INDEX_NONE;
    float NextCheck = 6.f, StartCheck = 0, GuardTurn = 0, CheckAge = 0;
    FRandomStream CheckRandom{1729};
    float LastCheckBeat = 0.f, ReleaseAt = 0.f, TurnAmount = 0.f;
    TWeakObjectPtr<class ABoothIntro> Arrival;
    UPROPERTY(Transient)
    TObjectPtr<UInstancedStaticMeshComponent> PhoneProp;
    // Shared phone cue. Call with zero once on exit. The components have no tick.
    void PhoneBeam(const FVector& From, const FVector& To, float Amount);
    UPROPERTY(Transient)
    TObjectPtr<UInstancedStaticMeshComponent> PhoneLine;
    UPROPERTY(Transient)
    TObjectPtr<UInstancedStaticMeshComponent> PhoneGlint;
    UPROPERTY(Transient)
    TObjectPtr<class UPointLightComponent> PhoneBounce;
    bool bTriedPhoneLine = false;
    void Sound(const FSongMoment& M);
    void LoadTalk();
    void Chatter(const FSongMoment& M, float Dt);
    bool Say(int32 Line, int32 Who);
    int32 Speaker(const FTalkLine& L, int32 First = INDEX_NONE); // single guests talking (BoothTalk.cpp)

    struct FChat : FTalkOrder
    {
        int32 Line = 0, Who = INDEX_NONE, Answer = INDEX_NONE, Force = INDEX_NONE, SeenDrop = 0;
        int32 Target = INDEX_NONE, Cue = INDEX_NONE, Reply = INDEX_NONE, Side = 1;
        FVector VoiceOffset = FVector::ZeroVector;
        float Flight = 0, Since = 1000, Quiet = 0, Pause = 0, Dropped = 1000, Entered = 0, Focus = 0;
        bool bFirst = true, bPending = false, bSeen = false, bProtected = false;
        TArray<double> Turns;
    } Chat;

    void LookForTalk(float Dt);
#if !UE_BUILD_SHIPPING
    bool bDanceReview = false;
    void Trip(float Dt);

    struct FTrip
    {
        int32 Part = 0, Frames = 0, Still = 0, Bad = 0;
        float Clock = 0, There = 0, You = 1e9f, Pair = 1e9f, Tight = 0, Shake = 0;
    };

    FTrip TripNow;
    int32 TripNo = 0;
#endif
    bool Barrier() const
    {
        return DeckFront <= -150;
    } // a wall between the DJ's floor and the guests' deck: people on either side don't push each other

    void MakeWay(float Dt); // when you step out of the booth a lane to the shots table opens and stays open; they
                            // watch you, and drift back once you are inside again
    bool bYouOut = false;
    float LaneOpen = 0, LaneClock = 0;
    float Cheer = 0;
    UInstancedStaticMeshComponent* Shades = nullptr;
    int32 WhistleBeat = -1, WhistleBars = 4;
    double NextDrop = 0;
    static constexpr int32 Floats =
        15; // what the graphics card gets per person: 0-2 top, 3-5 trousers or skirt, 6 and 7 the dance before and
            // now, 8 the beat it changes on, 9 their own offset, 10 shoes (0 or 1) plus twice the cloth (0 plain, 1
            // satin, 2 sequins, 3 leopard), 11 their own number (hair, skin), 12 turns the head to you when you
            // walk by, 13 and 14 turn the head with the dance before and now. Angles in radians

    struct FPerson
    {
        BoothGroove::FStyle Dance;
        BoothFloorRhythm::FCircle Circle;
        int32 RailSeat = INDEX_NONE;
        bool bFan = false;
        int16 Social = INDEX_NONE;
        bool bPaired = false;
        float SocialBlend = -1.f;
        int32 Neighbours[6] = {}, NearCount = 0, LastMove = -1, Chosen = 31;
        float CheckedAt = -100.f;
        int32 Look = 0;
        UInstancedStaticMeshComponent* Mesh = nullptr;
        UInstancedStaticMeshComponent* Phone = nullptr;
        UInstancedStaticMeshComponent* Skirt = nullptr;
        int32 At = 0, PhoneAt = 0, SkirtAt = 0;
        int32 Rest = 0, Up = 5, Wild = 8, Calm = 12;
        float Still = 0;
        float Hand = 0, Film = 0, Eager = 1, Late = 0;
        float D[Floats] = {};
        FVector Home;
        float Yaw = 0, Scale = 1, Turn = 0, Side = 1, Luck = 0, Quick = 5, Near = 0;
        FVector2D Off = FVector2D::ZeroVector, Vel = FVector2D::ZeroVector, Aim = FVector2D::ZeroVector;
        int32 Blob = -1;
        bool bGuard = false, bTwoPhones = false, bGuestA = false, bGuestB = false, bGuestF = false, bGuestD = false,
             bMoves = false, bAim = false, bDj = false, bWatch = false, bLook = false;
        float Booth = 0;

        bool HasOwnDance() const { return bGuestA || bGuestB; }
    }; // Aim: where they are going, Off: where they are, counted from Home. bDj: on the DJ's own floor. bWatch:
       // stands still, but the head follows you. bLook: the head is turned to what flies over

    static FVector Mouth(const FPerson& P);
    TArray<BoothAttention::FExchange> Exchanges;

    template <typename T> static void Each(const FPerson& P, T Do)
    {
        Do(P.Mesh, P.At);
        if (P.Phone)
            Do(P.Phone, P.PhoneAt);
        if (P.Skirt)
            Do(P.Skirt, P.SkirtAt);
    } // the body and everything it wears or holds

    FVector LookAt = FVector::ZeroVector;
    double LookFrom = -1000;
    float LookShare = 0, LookLong = 0; // see LookUp
    TArray<FPerson> People;
    int32 Cursor = 0;
    float PartAt = -1000;
    ESongPart PartNow = ESongPart::Intro;
    FRandomStream Rnd; // PartAt: the beat on which this part of the song began
    UPROPERTY()
    TArray<TObjectPtr<UInstancedStaticMeshComponent>> Parts;
    UPROPERTY()
    TObjectPtr<UMaterialParameterCollection> Board;
    UInstancedStaticMeshComponent* Part(
        TMap<TPair<UStaticMesh*, UMaterialInterface*>, UInstancedStaticMeshComponent*>& Have, UStaticMesh* M,
        UMaterialInterface* Skin);
};
