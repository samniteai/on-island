#include "BoothMenu.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "BoothMusic.h"
#if PLATFORM_MAC
#include "IslandPointer.h"
#include "BoothMacGraphics.h"
#endif
#include "BoothFx.h"
#include "BoothDeck.h"
#include "BoothCarry.h"
#include "BoothIntro.h"
#include "BoothLens.h"
#include "BoothPlayer.h"
#include "BoothMidi.h"
#include "BoothScreens.h"
#include "BoothShots.h"
#include "IslandCore.h"
#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "Engine/Canvas.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Fonts/CompositeFont.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "TextureResource.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"
#include "GenericPlatform/GenericWindow.h"
#include "UObject/UObjectIterator.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

// ---------------------------------------------------------------- how the library looks

enum class ECol : uint8
{
    Playing,
    Number,
    Preview,
    Art,
    Title,
    Artist,
    Bpm,
    Key,
    Stars,
    Time,
    Day,
    Genre,
    Note
};

struct FShelfColumn
{
    ECol What;
    const TCHAR* Name;
    float Wide, Grow, Align;
    bool bSort;
    int32 Spare;
}; // Grow: its share of the room that is left. Spare: 0 always there, else only if there is room, 1 first

struct FShelf
{
    static constexpr float Left = 32, Gap = 14, Top = 226,
                           Tall = 800; // your songs: space on the left, space to the queue, where it starts under
                                       // the waveforms, its height
    static constexpr float
        MixTop = 294,
        MixTall = 750,
        MixWide = 1420; // when you mix yourself: the two waveforms at the top are taller and there is no queue
    static constexpr float
        Bar = 34,
        Head = 24, Row = 24, Foot = 27, Edge = 5, Tree = 232, Indent = 15,
        Slider = 11; // the bar with the name and the search, the column names, one row, the bar with the hints, how
                     // round the corners are, the tree, one step into a folder, the scroll bar
    static constexpr float Text = 14.5f, HeadText = 13.5f, BarText = 15.5f, FootText = 13, Pad = 7, Search = 268,
                           SearchTall = 23, Icon = 13;
    static constexpr float
        BandLow = .49f,
        BandMid = .32f, BandHigh = .25f,
        WavePeak = 60; // how much each band counts in the small waveforms, and the sum that reaches the hot cues
    static constexpr float TitleRoom =
        430; // title and artist together never get less than this: before that, the spare columns go
    static constexpr uint32 Night = 0x000000, Grey = 0x1E1E1E, Strip = 0x1E1E1E, HeadGrey = 0x262626,
                            Line = 0x2C2C2C,
                            Dark = 0x060606; // the two row colours, the bars, the column names, the lines between
                                             // columns, the lines between the parts
    static constexpr uint32 Picked = 0x013A58, PickedTree = 0x164968, Over = 0x2A3238, Blue = 0x1473EB,
                            Words = 0xF0F0F0, Quiet = 0x9A9A9A,
                            Faint = 0x6E6E6E; // the row you are on, the playlist you are on, under the pointer, the
                                              // sort arrow, text and quieter text
    static constexpr uint32 Loaded = 0x00FF00, Coming = 0xFFA21C, Fits = 0x3ACF40, FitsWords = 0x061206,
                            Thumb = 0x3A3A3A,
                            ThumbOver = 0x5A5A5A; // the song that is playing, the one that comes next, keys that
                                                  // mix with the one playing, the scroll bar
    static constexpr uint32 WaveLow = 0x0A5AE6, WaveMid = 0xF2A63A, WaveHigh = 0xFFFFFF,
                            Mark = 0x2FCB3C; // bass, middle and highs of the small waveforms, hot cues
};

static const FShelfColumn Columns[] = {
    {ECol::Playing, TEXT(""), 20, 0, .5f, false, 0},
    {ECol::Number, TEXT("#"), 42, 0, 0, true, 0},
    {ECol::Preview, TEXT("Preview"), 160, 0, .5f, false, 0},
    {ECol::Art, TEXT("Artwork"), 64, 0, .5f, false, 0},
    {ECol::Title, TEXT("Track Title"), 0, 1.75f, 0, true, 0},
    {ECol::Artist, TEXT("Artist"), 0, 1, 0, true, 0},
    {ECol::Bpm, TEXT("BPM"), 65, 0, 1, true, 0},
    {ECol::Key, TEXT("Key"), 50, 0, 0, true, 0},
    {ECol::Stars, TEXT("Rating"), 82, 0, 0, true, 0},
    {ECol::Time, TEXT("Time"), 76, 0, 1, true, 0},
    {ECol::Day, TEXT("Date Added"), 98, 0, 0, true, 0},
    {ECol::Genre, TEXT("Genre"), 112, 0, 0, true, 1},
    {ECol::Note, TEXT("Comments"), 130, 0, 0, true, 2},
};

static FLinearColor Hex(uint32 C, float A = 1)
{
    const auto V = [](uint32 X) {
        return FMath::Pow((X & 255) / 255.f, 2.2f);
    };
    return FLinearColor(V(C >> 16), V(C >> 8), V(C), A);
} // the canvas raises everything to 1/2.2 on the way out

// ---------------------------------------------------------------- your playlists and songs
FBoothCrate& FBoothCrate::Get()
{
    static FBoothCrate C;
    return C;
}

/** Where a key sits on the mixing wheel, 0 to 23, so that every key mixes with the one before and after it: 1A 1B
 * 2B 2A 3A 3B ... (Abm B F# Ebm Bbm Db ...). Reads Am, F#m, Dbm, 8A, 1m and the like. -1: no idea. */
static int32 WheelOf(const FString& Key)
{
    const FString K = Key.TrimStartAndEnd();
    if (K.IsEmpty())
        return -1;
    int32 Num = -1;
    bool bMinor = false;
    const TCHAR F = FChar::ToUpper(K[0]);
    if (FChar::IsDigit(F))
    {
        const TCHAR E = FChar::ToUpper(K[K.Len() - 1]);
        const int32 N = FCString::Atoi(*K);
        if (N < 1 || N > 12)
            return -1;
        if (E == 'A' || E == 'B')
        {
            Num = N - 1;
            bMinor = E == 'A';
        }
        else if (E == 'M' || E == 'D')
        {
            Num = (N + 6) % 12;
            bMinor = E == 'M';
        }
        else
            return -1;
    }
    else
    {
        static const int32 Notes[7] = {9, 11, 0, 2, 4, 5, 7};
        if (F < 'A' || F > 'G')
            return -1;
        int32 Note = Notes[F - 'A'], At = 1;
        for (; At < K.Len(); ++At)
        {
            if (K[At] == '#' || K[At] == 0x266F)
                ++Note;
            else if (K[At] == 'b' || K[At] == 0x266D)
                --Note;
            else
                break;
        }
        const FString Rest = K.Mid(At).TrimStart();
        bMinor = Rest.StartsWith(TEXT("m")) && !Rest.StartsWith(TEXT("maj"), ESearchCase::IgnoreCase);
        Num = (((Note + 12 - (bMinor ? 9 : 0)) * 7) % 12 + 7) % 12;
    }
    return Num * 2 + (bMinor == (Num % 2 == 0) ? 0 : 1);
}

static bool Mixes(int32 A, int32 B)
{
    if (A < 0 || B < 0)
        return false;
    const int32 N = A / 2, M = B / 2, D = (N - M + 12) % 12;
    const auto Minor = [](int32 W) {
        return (W % 2 == 0) == (W / 2 % 2 == 0);
    };
    return D == 0 || ((D == 1 || D == 11) && Minor(A) == Minor(B));
} // the same number, or one up or down

static FString Clean(const FString& T) // line breaks, tabs and emoji have no place in a row
{
    FString O;
    O.Reserve(T.Len());
    for (const TCHAR C : T)
    {
        if (C < 32 || C == 0x7F || C == 0xFEFF || C == 0x200D || C == 0x200B || (C >= 0xD800 && C <= 0xDFFF) ||
            (C >= 0xFE00 && C <= 0xFE0F) || (C >= 0x2028 && C <= 0x202E))
        {
            if (C == '\t' || C == '\n' || C == '\r')
                O.AppendChar(' ');
            continue;
        }
        O.AppendChar(C);
    }
    while (O.ReplaceInline(TEXT("  "), TEXT(" ")))
    {
    }
    O.TrimStartAndEndInline();
    return O.Left(200);
}

static int32 Shelf(const FString& File, int32 Size, TArray<uint8>& Bytes,
                   TMap<uint64, int32>& At) // a file with one small picture a song: which id starts at which byte
{
    if (!FFileHelper::LoadFileToArray(Bytes, *File, FILEREAD_Silent) || Bytes.Num() < 16 ||
        FMemory::Memcmp(Bytes.GetData(), "BSHELF01", 8))
    {
        Bytes.Reset();
        return 0;
    }
    uint32 N = 0, Each = 0;
    FMemory::Memcpy(&N, &Bytes[8], 4);
    FMemory::Memcpy(&Each, &Bytes[12], 4);
    if (int32(Each) != Size || int64(Bytes.Num()) != 16 + int64(N) * (12 + Size))
    {
        Bytes.Reset();
        return 0;
    }
    At.Reserve(N);
    for (uint32 I = 0; I < N; ++I)
    {
        uint64 Id;
        FMemory::Memcpy(&Id, &Bytes[16 + I * 12], 8);
        At.Add(Id, 16 + N * 12 + I * Size);
    }
    return N;
}

bool FBoothCrate::Load(const FString& ExpectedSession)
{
    const FString Dir = ABoothDeck::DataDir();
    FString Text;
    TSharedPtr<FJsonObject> J;
    if (!FFileHelper::LoadFileToString(Text, *(Dir / TEXT("crate.json"))) ||
        !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) || !J)
        return false;
    const TSharedPtr<FJsonObject>* S;
    const TArray<TSharedPtr<FJsonValue>>* L;
    if (!J->TryGetObjectField(TEXT("songs"), S) || !J->TryGetArrayField(TEXT("lists"), L))
        return false;
    if (!ExpectedSession.IsEmpty())
    {
        const TSharedPtr<FJsonObject>* Access;
        if (!J->TryGetObjectField(TEXT("preflight"), Access) ||
            !(*Access)->TryGetStringField(TEXT("session"), Session) || Session != ExpectedSession)
            return false;
        (*Access)->TryGetNumberField(TEXT("denied"), Denied);
        (*Access)->TryGetNumberField(TEXT("skipped"), Skipped);
    }
    if (!(*S)->Values.Num())
        return false;
    Songs.Reset();
    Lists.Reset();
    ById.Reset();
    Tree.Reset();
    TMap<uint64, int32> Wv, Ar;
    Shelf(Dir / TEXT("crate_waves.bin"), WaveCols * 3, Waves, Wv);
    Shelf(Dir / TEXT("crate_art.bin"), ArtW * ArtH * 2, Arts, Ar);
    for (const auto& P : (*S)->Values)
    {
        const TArray<TSharedPtr<FJsonValue>>& V = P.Value->AsArray();
        if (V.Num() < 5)
            continue;
        FCrateSong N;
        N.Id = FString(P.Key);
        N.Title = Clean(V[0]->AsString());
        if (N.Title.IsEmpty())
            N.Title = TEXT("Untitled");
        N.Artist = Clean(V[1]->AsString());
        N.Bpm = V[2]->AsNumber();
        N.Key = Clean(V[3]->AsString());
        N.Seconds = V[4]->AsNumber();
        if (V.Num() > 5)
            N.Plain = V[5]->AsString();
        if (V.Num() > 11)
        {
            N.Day = V[6]->AsString();
            N.Stars = FMath::Clamp(int32(V[7]->AsNumber()), 0, 5);
            N.Genre = Clean(V[8]->AsString());
            N.Note = Clean(V[9]->AsString());
            N.ByArtist = V[10]->AsString();
            for (const auto& M : V[11]->AsArray())
            {
                const auto& Q = M->AsArray();
                if (Q.Num() > 1)
                    N.Marks.Add(FIntPoint(Q[0]->AsNumber(), Q[1]->AsNumber()));
            }
        }
        if (N.Plain.IsEmpty())
            N.Plain = N.Title + TEXT(" ") + N.Artist;
        if (N.ByArtist.IsEmpty())
            N.ByArtist = N.Artist;
        N.Wheel = WheelOf(N.Key);
        const uint64 Num = FCString::Strtoui64(*N.Id, nullptr, 10);
        if (const int32* W = Wv.Find(Num))
            N.Wave = *W;
        if (const int32* A = Ar.Find(Num))
            N.Art = *A;
        ById.Add(N.Id, Songs.Num());
        Songs.Add(MoveTemp(N)); // in this order: moving the song away first would leave its id empty
    }
    TArray<int32> Moved;
    for (const auto& P :
         *L) // Moved: a playlist whose songs are all gone is left out, so the numbers after it move up
    {
        const TSharedPtr<FJsonObject> O = P->AsObject();
        if (!O)
        {
            Moved.Add(-1);
            continue;
        }
        FCrateList N;
        N.Name = O->GetStringField(TEXT("name"));
        const TArray<TSharedPtr<FJsonValue>>* No = nullptr;
        O->TryGetArrayField(TEXT("no"), No);
        const auto& Ids = O->GetArrayField(TEXT("ids"));
        for (int32 K = 0; K < Ids.Num(); ++K)
            if (const int32* I = ById.Find(Ids[K]->AsString()))
            {
                N.Songs.Add(*I);
                if (No && No->IsValidIndex(K))
                    N.No.Add((*No)[K]->AsNumber());
            }
        Moved.Add(N.Songs.Num() || (Lists.Num() && J->HasField(TEXT("lookup"))) ? Lists.Add(MoveTemp(N)) : -1);
    }
    if (!Lists.Num())
    {
        UE_LOG(LogBooth, Warning, TEXT("Crate: %d songs but no playlist in it"), Songs.Num());
        return false;
    }
    for (int32 K = 0; K < Lists[0].Songs.Num(); ++K)
        Songs[Lists[0].Songs[K]].Age = K;
    const auto Grow = [this](const FString& Name, int32 Depth, int32 Kind, int32 At) {
        FCrateNode N;
        N.Name = Clean(Name);
        N.Depth = Depth;
        N.Kind = Kind;
        N.List = At;
        for (int32 K = Tree.Num() - 1; K >= 0 && N.Up < 0 && Depth > 0; --K)
            if (Tree[K].Kind == 1 && Tree[K].Depth < Depth)
                N.Up = K;
        N.Path = (N.Up >= 0 ? Tree[N.Up].Path : FString()) + TEXT("/") + (Depth ? Name : FString()) +
                 (Kind == 3 ? TEXT("*") : TEXT(""));
        Tree.Add(N);
    };
    Grow(TEXT("Collection"), 0, 3, 0);
    Grow(TEXT("Playlists"), 0, 1, -1);
    const TArray<TSharedPtr<FJsonValue>>* T;
    if (J->TryGetArrayField(TEXT("tree"), T))
    {
        for (const auto& P : *T)
        {
            const auto& V = P->AsArray();
            if (V.Num() < 4)
                continue;
            const int32 At = V[3]->AsNumber();
            Grow(V[0]->AsString(), 1 + FMath::Clamp(int32(V[1]->AsNumber()), 0, 20),
                 FMath::Clamp(int32(V[2]->AsNumber()), 0, 2), Moved.IsValidIndex(At) ? Moved[At] : -1);
        }
    }
    else
        for (int32 K = 1; K < Lists.Num(); ++K)
            Grow(Lists[K].Name, 1, 0, K); // an older file without folders
    bReady = true;
    return true;
}

std::atomic<bool> FBoothCrate::bLeaving{false};

static bool RunExporter(const FString&)
{
    return false;
}

bool FBoothCrate::Export(const FString& Id, const FString& CheckedSession)
{
    if (CheckedSession.IsEmpty() || Id.IsEmpty())
        return false;
    for (TCHAR C : Id)
        if (!FChar::IsDigit(C))
            return false;
    return RunExporter(TEXT("checked ") + CheckedSession + TEXT(" ") + Id);
}

FString FBoothCrate::Status;
static bool bIslandScanning = false, bIslandPicking = false, bIslandScanned = false;

bool FBoothCrate::Checking()
{
    return !bIslandScanned || bIslandPicking || (bIslandScanning && !BoothMusic::bStartEarly);
}

#include "BoothMusic.inl"

// The game thread owns the gate. Neither file access nor a privacy dialog
// blocks Slate. A failed check must release the gate just like a success.
void FBoothCrate::Refresh(FString Choice, bool bUseDefaults)
{
    if (bIslandScanning || bIslandPicking || bLeaving)
        return;
    bIslandScanning = true;
    BoothMusic::bStartEarly = false;
    BoothMusic::EarlyAfter = FPlatformTime::Seconds() + 2.;
    const auto Source = BoothMusic::Pending;
    const bool bDemo = Source == IslandLibrary::Source::Demo;
    const bool bWasNative = ABoothDeck::MakerRoot().IsEmpty();
    const bool bNative = Source != IslandLibrary::Source::Rekordbox || BoothMusic::bManual ||
                         ABoothDeck::ConfiguredMakerRoot().IsEmpty();
    ABoothDeck::UseNativeLibrary(bNative);
    Async(EAsyncExecution::Thread, [Choice, bNative, bWasNative, Source, bDemo, bUseDefaults] {
        FString Summary, Token;
        bool bChanged = false, bReplace = !bNative;
#if PLATFORM_MAC || PLATFORM_WINDOWS
        if (bNative)
        {
            const auto Scan = IslandLibrary::Scan(TCHAR_TO_UTF8(*ABoothDeck::DataDir()),
                                                  TCHAR_TO_UTF8(*ABoothDeck::LibraryHome()), TCHAR_TO_UTF8(*Choice),
                                                  Source, bUseDefaults);
            Summary = UTF8_TO_TCHAR(Scan.message.c_str());
            bChanged = Scan.updated;
            bReplace = Scan.updated || Scan.invalidated;
        }
        else
#endif
        {
            Token = FGuid::NewGuid().ToString(EGuidFormats::Digits);
            bChanged = RunExporter(TEXT("playlists ") + Token);
        }
        const auto N = MakeShared<FBoothCrate, ESPMode::ThreadSafe>();
        const bool bLoaded = !bDemo && bChanged && N->Load(Token);
        // The stable internal tree path preserves expanded rows across rescans.
        if (bLoaded && N->Tree.IsValidIndex(1))
        {
            if (Source == IslandLibrary::Source::Local)
                N->Tree[1].Name = TEXT("Folders");
        }
        if (bChanged && !bLoaded)
            Summary = TEXT("NO SONGS AVAILABLE. CHECK THE DRIVE");
        if (!bNative)
        {
            if (!bChanged)
                Summary = TEXT("COULD NOT READ REKORDBOX");
            else if (N->Denied && !bLoaded)
                Summary = TEXT("NO SONG ACCESS. CHECK FILES & FOLDERS");
            else if (bLoaded)
            {
                Summary =
                    FString::Printf(TEXT("%d SONG%s"), N->Songs.Num(), N->Songs.Num() == 1 ? TEXT("") : TEXT("S"));
                if (N->Denied)
                    Summary += FString::Printf(TEXT("   %d NO ACCESS"), N->Denied);
                if (N->Skipped)
                    Summary += FString::Printf(TEXT("   %d SKIPPED"), N->Skipped);
            }
        }
        if (IsEngineExitRequested())
            return;
        AsyncTask(ENamedThreads::GameThread, [N, bReplace, bLoaded, bDemo, bWasNative, Source, Summary] {
            const bool bEarly = BoothMusic::bStartEarly;
            BoothMusic::bStartEarly = false;
            bIslandScanning = false;
            bIslandScanned = true;
            if (IsEngineExitRequested() || bLeaving)
                return;
            if (bLoaded || bDemo)
            {
                BoothMusic::Active = Source;
                BoothMusic::bPrevious = true;
                BoothMusic::Back();
                Status = bDemo ? FString(TEXT("INCLUDED TRACK"))
                               : FString(BoothMusic::Name(Source)).ToUpper() + TEXT("   ") + Summary;
                if (!BoothMusic::Remember(Source))
                    Status += TEXT("   COULD NOT SAVE CHOICE");
                if (bEarly && bLoaded)
                    ABoothHud::Tell(TEXT("Music ready. Press TAB to browse your tracks."));
            }
            else
            {
                ABoothDeck::UseNativeLibrary(bWasNative);
                BoothMusic::Problem = Summary.IsEmpty() ? TEXT("No playable tracks found") : Summary;
#if PLATFORM_MAC
                BoothMusic::bGuide = Source == IslandLibrary::Source::Rekordbox && !bEarly;
#endif
                BoothMusic::Focus = BoothMusic::bGuide ? (BoothMusic::bFromFindXML ? 0 : 1) : BoothMusic::BrowseRow;
                BoothMusic::bTrackMouse = false;
                // A late failure must not steal the controls in a live set.
                BoothMusic::bVisible = !bEarly;
                if (bEarly)
                {
                    Status = TEXT("INCLUDED TRACK   /   CHANGE MUSIC TO RETRY");
                    ABoothHud::Tell(TEXT("No songs connected. Use Change Music on the start screen."));
                }
                else if (bReplace || !Get().bReady)
                    Status = TEXT("INCLUDED TRACK");
            }
            UE_LOG(LogBooth, Display, TEXT("Local library %s, loaded=%d, picker=%d, %s"), BoothMusic::Name(Source),
                   N->Songs.Num(), int32(BoothMusic::bVisible), *Summary);
            if (!bReplace && !bDemo)
                return;
            TArray<TPair<TSharedPtr<FBoothMenu>, FString>> All;
            for (TObjectIterator<ABoothHud> H; H; ++H)
                if (H->List)
                    All.Emplace(H->List, H->List->Chosen());
            Get() = MoveTemp(*N);
            for (const auto& M : All)
                M.Key->Refound(M.Value);
            for (TObjectIterator<ABoothHud> H; H; ++H)
                if (H->List)
                    if (ABoothDeck* D = ABoothDeck::Get(*H))
                        D->LibraryRefreshed();
        });
    });
}

// ---------------------------------------------------------------- keys and clicks
FBoothMenu::FBoothMenu(ABoothHud* H) : Arcade(H), Hud(H)
{
}

bool FBoothMenu::Mine() const
{
    const ABoothHud* H = Hud.Get();
    return H && H->GetWorld() && H->GetWorld()->GetGameViewport() && !H->GetWorld()->bIsTearingDown;
}

bool FBoothMenu::Starting() const
{
    const ABoothIntro* I = Hud.IsValid() ? ABoothIntro::Get(Hud.Get()) : nullptr;
    return I && I->bShowing && !I->bFlying;
}

const TArray<int32>& FBoothMenu::Rows() const
{
    return View;
}

bool FBoothMenu::InList() const
{
    const auto& T = FBoothCrate::Get().Tree;
    return Find.IsEmpty() && T.IsValidIndex(Node) && (T[Node].Kind == 0 || T[Node].Kind == 2);
}

FString FBoothMenu::ListName() const
{
    const auto& T = FBoothCrate::Get().Tree;
    return Find.Len() ? FString(TEXT("your search")) : T.IsValidIndex(Node) ? T[Node].Name : FString();
}

FString FBoothMenu::Playing() const
{
    const ABoothDeck* B = ABoothDeck::Get(Hud.Get());
    const TSharedPtr<FBoothSong> S = B ? B->On[B->Front()] : nullptr;
    return S ? S->Id : FString();
}

void FBoothMenu::Branches() // which lines of the tree you can see
{
    const auto& T = FBoothCrate::Get().Tree;
    Shown.Reset();
    int32 Shut = MAX_int32;
    for (int32 I = 0; I < T.Num(); ++I)
    {
        if (T[I].Depth > Shut)
            continue;
        Shut = MAX_int32;
        Shown.Add(I);
        if (T[I].Kind == 1 && !Unfolded.Contains(T[I].Path))
            Shut = T[I].Depth;
    }
}

void FBoothMenu::Choose(int32 N) // another playlist, folder or the whole collection
{
    const auto& T = FBoothCrate::Get().Tree;
    if (!T.IsValidIndex(N))
        return;
    Node = N;
    Here = T[N].Path;
    List = T[N].List;
    for (int32 U = T[N].Up; U >= 0; U = T[U].Up)
        Unfolded.Add(T[U].Path);
    Branches();
    Refill();
    Land(FString());
}

void FBoothMenu::Fold(int32 N, bool bOpenIt)
{
    const auto& T = FBoothCrate::Get().Tree;
    if (!T.IsValidIndex(N) || T[N].Kind != 1)
        return;
    if (bOpenIt)
        Unfolded.Add(T[N].Path);
    else
        Unfolded.Remove(T[N].Path);
    Branches();
    if (!Shown.Contains(Node))
        Choose(N); // what you were in is folded away: you are on the folder now
}

void FBoothMenu::Refill() // the songs of where you are, in the order you want to see them
{
    const auto& C = FBoothCrate::Get();
    TArray<int32> Base;
    if (Find.Len())
        Base = Found;
    else if (C.Tree.IsValidIndex(Node))
    {
        if (C.Tree[Node].Kind != 1)
        {
            if (C.Lists.IsValidIndex(List))
                Base = C.Lists[List].Songs;
        }
        else
        {
            TBitArray<> In(false, C.Songs.Num());
            for (int32 I = Node + 1; I < C.Tree.Num() && C.Tree[I].Depth > C.Tree[Node].Depth; ++I)
                if (C.Lists.IsValidIndex(C.Tree[I].List))
                    for (int32 K : C.Lists[C.Tree[I].List].Songs)
                        if (!In[K])
                        {
                            In[K] = true;
                            Base.Add(K);
                        }
            Base.Sort([&C](int32 A, int32 B) { return C.Songs[A].Age < C.Songs[B].Age; });
        } // a folder shows everything inside it, once
    }
    Places.SetNumUninitialized(Base.Num());
    for (int32 I = 0; I < Base.Num(); ++I)
        Places[I] = I;
    const int32 Q = InList() ? 0 : 1;
    if (SortBy[Q] >= 0)
    {
        const ECol By = ECol(SortBy[Q]);
        const bool bDown = bSortDown[Q];
        const auto Song = [&](int32 I) -> const FCrateSong& {
            return C.Songs[Base[I]];
        };
        const auto None = [By](const FCrateSong& S) {
            return By == ECol::Artist  ? S.Artist.IsEmpty()
                   : By == ECol::Bpm   ? S.Bpm <= 0
                   : By == ECol::Key   ? S.Wheel < 0
                   : By == ECol::Stars ? S.Stars == 0
                   : By == ECol::Day   ? S.Day.IsEmpty()
                   : By == ECol::Genre ? S.Genre.IsEmpty()
                   : By == ECol::Note  ? S.Note.IsEmpty()
                                       : false;
        };
        const auto Way = [By](const FCrateSong& A, const FCrateSong& B) -> float {
            switch (By)
            {
            case ECol::Title:
                return A.Plain.Compare(B.Plain, ESearchCase::IgnoreCase);
            case ECol::Artist:
                return A.ByArtist.Compare(B.ByArtist, ESearchCase::IgnoreCase);
            case ECol::Bpm:
                return A.Bpm - B.Bpm;
            case ECol::Key:
                return A.Wheel != B.Wheel ? float(A.Wheel - B.Wheel) : A.Bpm - B.Bpm;
            case ECol::Stars:
                return A.Stars - B.Stars;
            case ECol::Time:
                return A.Seconds - B.Seconds;
            case ECol::Day:
                return A.Age - B.Age;
            case ECol::Genre:
                return A.Genre.Compare(B.Genre, ESearchCase::IgnoreCase);
            case ECol::Note:
                return A.Note.Compare(B.Note, ESearchCase::IgnoreCase);
            default:
                return 0;
            }
        };
        if (By == ECol::Number)
        {
            if (bDown)
                Algo::Reverse(Places);
        }
        else
            Places.StableSort([&](int32 A, int32 B) {
                const FCrateSong& X = Song(A);
                const FCrateSong& Y = Song(B);
                const bool bX = None(X), bY = None(Y);
                if (bX != bY)
                    return bY;
                if (bX)
                    return false;
                const float D = Way(X, Y);
                return bDown ? D > 0 : D < 0;
            }); // songs without a key or a tempo always go to the end. Equal ones stay in rekordbox's order
    }
    View.SetNumUninitialized(Base.Num());
    for (int32 I = 0; I < Base.Num(); ++I)
        View[I] = Base[Places[I]];
}

void FBoothMenu::Land(
    const FString& Keep) // which row you are on after the list changed: the song you had picked, or the one after
                         // the song that is playing, or the top. Draw puts it in the middle
{
    const auto& C = FBoothCrate::Get();
    Row = 0;
    bFollow = true;
    bLanded = false;
    bChose = false;
    Heard = Playing();
    const auto Seek = [&](const FString& Id) {
        const int32* I = Id.Len() ? C.ById.Find(Id) : nullptr;
        return I ? View.IndexOfByKey(*I) : INDEX_NONE;
    };
    if (const int32 K = Seek(Keep); K >= 0)
    {
        Row = K;
        bChose = true;
    }
    else if (const int32 N = Seek(Heard); N >= 0)
        Row = FMath::Min(N + 1, View.Num() - 1);
}

void FBoothMenu::SortOn(
    int32 Column) // once: smallest first. Again: the other way round. A third time: back to rekordbox's own order
{
    const int32 Q = InList() ? 0 : 1, Home = int32(Q ? ECol::Day : ECol::Number),
                Now = SortBy[Q] < 0 ? Home : SortBy[Q];
    const FString Keep = bChose ? Chosen() : FString();
    if (Column != Now)
    {
        SortBy[Q] = Column;
        bSortDown[Q] = false;
    }
    else if (!bSortDown[Q])
    {
        SortBy[Q] = Column;
        bSortDown[Q] = true;
    }
    else
    {
        SortBy[Q] = -1;
        bSortDown[Q] = false;
    }
    if (SortBy[Q] == Home && !bSortDown[Q])
        SortBy[Q] = -1;
    Refill();
    Land(Keep);
}

void FBoothMenu::Refound(const FString& Keep)
{
    Cuts.Reset();
    Pics.Reset();
    if (Here.IsEmpty())
    {
        if (bOpen)
        {
            bOpen = false;
            Open(true);
        }
        return;
    }
    const auto& C = FBoothCrate::Get();
    const bool bHad = bChose;
    int32 N = C.Tree.IndexOfByPredicate([this](const FCrateNode& T) { return T.Path == Here; });
    Node = N < 0 ? 0 : N;
    Here = C.Tree.IsValidIndex(Node) ? C.Tree[Node].Path : FString();
    List = C.Tree.IsValidIndex(Node) ? C.Tree[Node].List : 0;
    Branches();
    const float Was = TopTo;
    const int32 R = Row;
    if (Find.Len())
        Search();
    else
        Refill();
    Land(bHad ? Keep : FString());
    if (View.IsValidIndex(R) && C.Songs[View[R]].Id == Keep)
    {
        Row = R;
        bChose = bHad;
        bLanded = true;
        Top = TopTo = Was;
        bFollow = false;
    } // nothing changed: nothing moves
    bSongs = bSongs && View.Num() > 0;
}

void FBoothMenu::Open(bool bOn)
{
    if (bOn)
    {
        CancelAllHolds();
        if (ABoothDeck* D = ABoothDeck::Get(Hud.Get()))
            D->ReleaseRoll();
    }
    if (!Mixing())
        bQueue = bOn;
    if (bOn == bOpen)
        return;
    bOpen = bOn;
    Drag = 0;
    if (!bOn)
        return;
    bFollow = true;
    auto& C = FBoothCrate::Get();
    if (Here.IsEmpty())
    {
        const ABoothDeck* B = ABoothDeck::Get(Hud.Get());
        int32 At = 0;
        if (B)
            for (int32 I = 0; I < C.Tree.Num(); ++I)
                if (C.Lists.IsValidIndex(C.Tree[I].List) && C.Lists[C.Tree[I].List].Name == B->BagName)
                    At = I;
        Choose(At);
    } // the first time: the playlist the music is coming from
    else if (Find.Len())
    {
        Find.Reset();
        bSongs = false;
        Choose(Node);
    }
    else if (Playing() != Heard)
        Land(FString());
    bSongs = bSongs && Rows().Num();
}

void FBoothMenu::Side(int32 To)
{
    if (!bOpen)
    {
        Open(true);
        return;
    }
    bFollow = true;
    const auto& T = FBoothCrate::Get().Tree;
    const bool bFolder = Find.IsEmpty() && T.IsValidIndex(Node) && T[Node].Kind == 1,
               bShut = bFolder && !Unfolded.Contains(T[Node].Path);
    if (To > 0)
    {
        if (!bSongs && bShut)
            Fold(Node, true);
        else
            bSongs = Rows().Num() > 0;
    }
    else if (bSongs)
    {
        bSongs = false;
        if (Find.Len())
        {
            Find.Reset();
            Choose(Node);
        }
    }
    else if (bFolder && !bShut)
        Fold(Node, false);
    else if (T.IsValidIndex(Node) && T[Node].Up >= 0)
        Choose(T[Node].Up);
}

void FBoothMenu::Move(int32 By)
{
    if (!bOpen)
    {
        Open(true);
        return;
    }
    bFollow = true;
    if (bSongs)
    {
        const int32 Was = Row;
        Row = FMath::Clamp(Row + By, 0, FMath::Max(0, Rows().Num() - 1));
        bChose |= Row != Was;
        return;
    }
    if (Shown.Num())
    {
        const int32 At = FMath::Max(0, Shown.IndexOfByKey(Node)),
                    N = Shown[FMath::Clamp(At + By, 0, Shown.Num() - 1)];
        if (N != Node)
            Choose(N);
    }
}

void FBoothMenu::Search()
{
    Found.Reset();
    if (Find.Len())
    {
        TArray<FString> Words;
        Find.ParseIntoArrayWS(Words);
        const auto& C = FBoothCrate::Get();
        if (!C.Lists.Num())
        {
            View.Reset();
            Places.Reset();
            return;
        }
        for (int32 I : C.Lists[0].Songs)
        {
            const FCrateSong& S = C.Songs[I];
            bool bAll = true;
            for (const FString& W : Words)
                bAll &= S.Title.Contains(W) || S.Artist.Contains(W) || S.Plain.Contains(W);
            if (bAll)
                Found.Add(I);
        }
        bSongs = true;
    }
    Refill();
    Land(FString());
    if (Find.Len())
    {
        Row = 0;
        bLanded = false;
    }
}

FString FBoothMenu::Chosen() const
{
    const auto& R = Rows();
    return R.IsValidIndex(Row) ? FBoothCrate::Get().Songs[R[Row]].Id : FString();
}

void FBoothMenu::Enter(int32 D)
{
    if (!bOpen)
    {
        Open(true);
        return;
    }
    if (!bSongs && D < 0)
    {
        Side(1);
        return;
    }
    const FString Id = Chosen();
    ABoothDeck* B = ABoothDeck::Get(Hud.Get());
    if (Id.IsEmpty() || !B)
        return;
    const FCrateSong& S = FBoothCrate::Get().Songs[Rows()[Row]];
    if (B->Mode == 1)
    {
        const bool bUsedPending = D < 0 && ConsoleUI.PendingLoadDeck >= 0;
        if (bUsedPending)
            D = ConsoleUI.PendingLoadDeck;
        if (D < 0)
            D = B->Audio->Deck[1 - B->Audio->Lead].bRun ? -1 : 1 - B->Audio->Lead;
        if (D < 0 || (B->Audio->Deck[D].Reaches() > .1f && B->Audio->Lead == D))
        {
            ABoothHud::Tell(D < 0 ? TEXT("Both decks are playing. Stop one first.")
                                  : FString::Printf(TEXT("Deck %d is playing. Stop it first."), D + 1));
            return;
        }
        if (bUsedPending)
            ConsoleUI.PendingLoadDeck = -1;
        B->Load(Id, D);
        ABoothHud::Tell(FString::Printf(TEXT("Deck %d: %s"), D + 1, *S.Title.Left(44)));
        Open(false);
        return;
    }
    TArray<FString> After;
    const auto& R =
        Rows(); // the songs after it follow in the order you see: sort by key or BPM and the queue does the same
    for (int32 I = Row + 1; I < R.Num() && After.Num() < 400; ++I)
        After.Add(FBoothCrate::Get().Songs[R[I]].Id);
    for (int32 I = 0; I < Row && After.Num() < 400; ++I)
        After.Add(FBoothCrate::Get().Songs[R[I]].Id);
    const int32 O = 1 - B->Front();
    if (B->Blending() && B->On[O] && B->On[O]->Id == Id)
    {
        Next();
        return;
    }
    if (B->Line.Num() && B->Line[0].Id == Id)
    {
        if (B->Blending())
            ABoothHud::Tell(TEXT("Next: ") + S.Title.Left(48));
        else
            Next();
        return;
    }
    B->Pick(Id, After, ListName());
    ABoothHud::Tell(TEXT("Next: ") + S.Title.Left(32) +
                    TEXT("    RETURN again to mix")); // choosing it once more mixes it in on a phrase boundary
}

void FBoothMenu::Next()
{
    ABoothDeck* B = ABoothDeck::Get(Hud.Get());
    if (!B || B->Mode != 0)
        return;
    const bool bReady = B->HasNext(), bBlend = B->Blending();
    if (!bReady && !bBlend && B->NothingToMix())
    {
        ABoothHud::Tell(TEXT("Add songs to mix"));
        return;
    }
    const FString T = bReady ? B->On[1 - B->Front()]->Title.Left(48) : FString();
    B->Skip();
    if (!bBlend)
        ABoothHud::Tell(
            !bReady ? FString(TEXT("Getting the next song ready"))
                    : (B->Hurrying() ? TEXT("Next 16  /  ") : TEXT("Next phrase  /  ")) +
                          T); // it waits for its beat, the bar at the top counts down. Once more allows the next 16
}

void FBoothMenu::Mute()
{
    if (ABoothDeck* B = ABoothDeck::Get(Hud.Get()))
        if (B->Mode == 0)
            B->Mute();
}

bool FBoothMenu::Mixing() const
{
    const ABoothDeck* B = ABoothDeck::Get(Hud.Get());
    return B && B->Mode == 1;
}

void FBoothMenu::Zoom(int32 By)
{
    if (ABoothScreens* S = ABoothScreens::Get(Hud.Get()))
        S->Zoom(By);
}

void FBoothMenu::Go()
{
    if (FBoothCrate::Checking() || Going >= 0)
        return;
    FBoothSettings::Get().Load();
    Mode = FBoothSettings::Get().Data.MixMode;
    Next_ = Arcade.Elsewhere(Hud.Get());
    if (!Next_.IsNone())
    {
        Going = 0;
        FBoothVenues::Arriving = Mode;
        FBoothVenues::Bound = Arcade.Pick;
        if (ABoothDeck* B = ABoothDeck::Get(Hud.Get()))
        {
            B->ExitBooth();
            if (!FBoothCarry::Take(B))
                B->Audio->bMute = true;
        }
        return;
    }
    if (ABoothDeck* B = ABoothDeck::Get(Hud.Get()))
        B->Mode = Mode;
    if (ABoothIntro* I = ABoothIntro::Get(Hud.Get()))
    {
        Arcade.bArrival = true;
        I->Enter();
    }
}

FString FBoothMenu::State() const
{
    const auto& C = FBoothCrate::Get();
    return FString::Printf(
        TEXT(
            "open %d songs %d mode %d list %d '%s' row %d find '%s' rows %d chosen %s sort %d %d top %.1f of %d lines in the tree"),
        bOpen, bSongs, Mode, List, C.Tree.IsValidIndex(Node) ? *C.Tree[Node].Path : TEXT(""), Row, *Find,
        Rows().Num(), *Chosen(), SortBy[InList() ? 0 : 1], bSortDown[InList() ? 0 : 1], Top, Shown.Num());
}

static int32 RollPadButton(const FKey& K)
{
    static const FKey PadKeys[] = {EKeys::R,    EKeys::One, EKeys::Two,   EKeys::Three, EKeys::Four,
                                   EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::T,     EKeys::Zero};
    for (int32 J = 0; J < UE_ARRAY_COUNT(PadKeys); ++J)
        if (K == PadKeys[J])
            return J;
    return INDEX_NONE;
}

bool FBoothMenu::HandleKeyUpEvent(FSlateApplication&, const FKeyEvent& E)
{
    const FKey K = E.GetKey();
    if (bCueKeyHeld && K == EKeys::C && Hud.IsValid())
    {
        bCueKeyHeld = false;
        if (ABoothDeck* D = ABoothDeck::Get(Hud.Get()))
            D->Cue(CueKeyDeck, false);
        return true;
    }
    if (bRollKeyHeld && K == EKeys::R && Hud.IsValid())
    {
        bRollKeyHeld = false;
        if (ABoothDeck* D = ABoothDeck::Get(Hud.Get()))
            D->LoopRoll(RollKeyDeck, RollKeyBeats, false);
        return true;
    }
    if (bBendKeyHeld && (K == EKeys::Comma || K == EKeys::Period) && Hud.IsValid())
    {
        bBendKeyHeld = false;
        if (ABoothDeck* D = ABoothDeck::Get(Hud.Get()))
            D->SetPitchBendHold(BendKeyDeck, 0);
        return true;
    }
    const int32 J = RollPadButton(K);
    if (J >= 6 && Hud.IsValid())
        if (ABoothDeck* D = ABoothDeck::Get(Hud.Get()))
            D->Roll.KeyUp(J);
    return false;
}

bool FBoothMenu::HandleKeyDownEvent(FSlateApplication&, const FKeyEvent& E)
{
    if (!Mine() || E.IsControlDown() || E.IsCommandDown())
        return false;
#if PLATFORM_MAC
    BoothMacGraphics::TitleRate.Input(FPlatformTime::Seconds());
#endif
    if (Going >= 0 || bIslandPicking)
        return true;
    const FKey K = E.GetKey() == EKeys::Gamepad_Special_Right ? EKeys::Escape : E.GetKey();
    if (SettingsUI.bOpen)
    {
        if (!E.IsRepeat())
            SettingsUI.HandleKeyDown(Hud.Get(), K, E.IsShiftDown());
        return true;
    }
    if (bAsk)
    {
        if (E.IsRepeat())
            return true;
        if (K == EKeys::O)
        {
            Ask(false);
            OpenSettings();
            return true;
        }
        if (K == EKeys::Escape || K == EKeys::Gamepad_FaceButton_Right)
            Ask(false);
        else if (K == EKeys::Left || K == EKeys::Up || K == EKeys::A || K == EKeys::Gamepad_DPad_Left ||
                 K == EKeys::Gamepad_DPad_Up)
            AskAt = 0;
        else if (K == EKeys::Right || K == EKeys::Down || K == EKeys::D || K == EKeys::Gamepad_DPad_Right ||
                 K == EKeys::Gamepad_DPad_Down)
            AskAt = 1;
        else if (K == EKeys::Tab)
            AskAt = 1 - AskAt;
        else if (K == EKeys::Enter || K == EKeys::E || K == EKeys::Gamepad_FaceButton_Bottom)
        {
            if (AskAt)
                Leave();
            else
                Ask(false);
        }
        return true; // Keep space, the mixer and movement keys out of gameplay while deciding.
    }
#if PLATFORM_MAC
    if (K == EKeys::K && !bOpen && !bQueue && !E.IsAltDown() && !E.IsShiftDown())
    {
        if (!E.IsRepeat())
        {
            BoothMacGraphics::LowPower = !BoothMacGraphics::LowPower;
            ABoothHud::Tell(BoothMacGraphics::LowPower ? TEXT("Low power   /   30 FPS")
                                                       : TEXT("Standard   /   60 FPS"));
        }
        return true;
    }
#endif
    if (Starting())
    {
        if (K == EKeys::O)
        {
            if (!E.IsRepeat())
                OpenSettings();
            return true;
        }
        if (K == EKeys::I && Arcade.Page == 0)
        {
            if (!E.IsRepeat())
                FBoothCrate::Connect();
            return true;
        }
        if (K == EKeys::F)
        {
            if (!E.IsRepeat())
            {
                ABoothShow::SetFlashing(!ABoothShow::Flashing());
                ABoothHud::Tell(ABoothShow::Flashing() ? TEXT("Flashing lights: full show")
                                                       : TEXT("Flashing lights: turned down"));
            }
            return true;
        } // on the start screen too, before anything flashes
        if (E.IsRepeat())
            return true;
        const EArcade Do = Arcade.Key(Hud.Get(), K, Mode);
        if (Do == EArcade::Fly)
            Go();
        else if (Do == EArcade::Connect)
            FBoothCrate::Connect();
        else if (Do == EArcade::Quit)
            Ask(true);
        return true;
    }
    const ABoothIntro* I = ABoothIntro::Get(Hud.Get());
    if (I && I->bShowing)
    {
        if (K != EKeys::Escape)
            return false;
        if (!E.IsRepeat())
            Ask(true);
        return true;
    }
    // Use the Slate preprocessor before the drink keys reach Enhanced Input.
    // Text entry, the venue picker and controller mode keep their own mappings.
    if (!bOpen && Going < 0 && !E.IsAltDown())
    {
        const ABoothDeck* PreDeck = ABoothDeck::Get(Hud.Get());
        const ABoothPlayer* PrePlayer =
            Hud.IsValid() ? Cast<ABoothPlayer>(UGameplayStatics::GetPlayerPawn(Hud.Get(), 0)) : nullptr;
        const bool bBentManual = PreDeck && PreDeck->Mode == 1 && PrePlayer && PrePlayer->IsBentIn();
        if (K == EKeys::V && !bQueue && !bBentManual && !E.IsCommandDown() && !E.IsControlDown())
        {
            if (!E.IsRepeat())
                ABoothHud::Tell(BoothLens::ToggleWide() ? TEXT("Inverse lens") : TEXT("Classic lens"));
            return true;
        }
        const int32 J = RollPadButton(K);
        if (J != INDEX_NONE)
        {
            ABoothDeck* D = ABoothDeck::Get(Hud.Get());
            if (D && D->Mode == 0 && (!J || D->Roll.bArmed) && !(D->Roll.bKick && J >= FBoothRoll::Strike))
                if (E.IsRepeat() || D->UseRoll(J))
                    return true;
        }
        if (K == EKeys::Escape && !bQueue)
            if (ABoothDeck* D = ABoothDeck::Get(Hud.Get()))
                D->ReleaseRoll();
    }
    if (!bOpen)
    {
        if (K == EKeys::O && !E.IsRepeat())
        {
            OpenSettings();
            return true;
        }
        ABoothDeck* Deck = ABoothDeck::Get(Hud.Get());
        ABoothPlayer* Player =
            Hud.IsValid() ? Cast<ABoothPlayer>(UGameplayStatics::GetPlayerPawn(Hud.Get(), 0)) : nullptr;
        const bool bManual = Deck && Deck->Mode == 1;
        const bool bBent = Player && Player->IsBentIn();

        // Manual Mix: F bends into / stands up from the DJ console; ESC unwinds Cheatsheet -> Bend-In
        if (bManual && K == EKeys::F && !E.IsAltDown())
        {
            if (!E.IsRepeat() && Player)
            {
                if (Player->IsBentIn())
                {
                    CancelAllHolds();
                    Since = 0.f;
                }
                Player->ToggleBentIn();
            }
            return true;
        }
        if (bBent && K == EKeys::Escape)
        {
            if (!E.IsRepeat())
            {
                if (ConsoleUI.bShowHelp)
                {
                    ConsoleUI.bShowHelp = false;
                    return true;
                }
                if (Player)
                {
                    CancelAllHolds();
                    Since = 0.f;
                    Player->SetBentIn(false);
                }
            }
            return true;
        }
        // Quick focus presets while bent in: Tab (cycle) and Alt+1/2/3/4/5 (direct unit focus)
        if (bManual && bBent && Player && !bQueue)
        {
            if (K == EKeys::Tab && !E.IsAltDown())
            {
                if (!E.IsRepeat())
                    Player->CycleConsoleFocus(E.IsShiftDown() ? -1 : 1);
                return true;
            }
            if (E.IsAltDown())
            {
                const FKey FocusKeys[5] = {EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five};
                for (int32 FIdx = 0; FIdx < 5; ++FIdx)
                {
                    if (K == FocusKeys[FIdx])
                    {
                        if (!E.IsRepeat())
                            Player->SetConsoleFocus(static_cast<BoothConsoleMath::EConsoleFocus>(FIdx));
                        return true;
                    }
                }
            }
        }

        // Manual Mix ergonomic keyboard shortcuts (non-colliding with WASD when standing; consume repeats cleanly)
        if (bManual && Deck && Deck->Audio && !bQueue)
        {
            const int32 D = Deck->ActiveDeck & 1;
            const bool bShift = E.IsShiftDown();
            const bool bRep = E.IsRepeat();
            if (bBent && (K == EKeys::Slash || (K == EKeys::H && bShift)))
            {
                if (!bRep)
                    ConsoleUI.ToggleHelp();
                return true;
            }
            if (bBent && K == EKeys::D)
            {
                if (!bRep)
                    Deck->InstantDouble(D);
                return true;
            }
            if (bBent && K == EKeys::Q)
            {
                if (!bRep)
                {
                    Deck->ActiveDeck = 1 - D;
                    ABoothHud::Tell(FString::Printf(TEXT("Active Deck: Deck %d"), Deck->ActiveDeck + 1), 2.f);
                }
                return true;
            }
            if (K == EKeys::P || (bBent && K == EKeys::SpaceBar))
            {
                if (!bRep)
                {
                    Deck->Touched();
                    Deck->Play(D);
                }
                return true;
            }
            if (K == EKeys::C)
            {
                if (!bRep)
                {
                    Deck->Touched();
                    Deck->Cue(D, true);
                    bCueKeyHeld = true;
                    CueKeyDeck = D;
                }
                return true;
            }
            if (K == EKeys::R)
            {
                if (!bRep)
                {
                    RollKeyBeats = FMath::Clamp(Deck->LoopBeats[D], 0.125f, 4.f);
                    Deck->LoopRoll(D, RollKeyBeats, true);
                    bRollKeyHeld = true;
                    RollKeyDeck = D;
                }
                return true;
            }
            if (K == EKeys::Comma || K == EKeys::Period)
            {
                if (!bRep)
                {
                    Deck->SetPitchBendHold(D, K == EKeys::Comma ? -1 : 1);
                    bBendKeyHeld = true;
                    BendKeyDeck = D;
                }
                return true;
            }
            if (K == EKeys::Y)
            {
                if (!bRep)
                {
                    Deck->Touched();
                    Deck->Sync(D);
                }
                return true;
            }
            if (K == EKeys::L)
            {
                if (!bRep)
                    Deck->LoopToggle(D);
                return true;
            }
            if (K == EKeys::LeftBracket)
            {
                if (!bRep)
                    Deck->LoopHalve(D);
                return true;
            }
            if (K == EKeys::RightBracket)
            {
                if (!bRep)
                    Deck->LoopDouble(D);
                return true;
            }
            if (K == EKeys::I)
            {
                if (!bRep)
                    Deck->LoopIn(D);
                return true;
            }
            if (K == EKeys::J)
            {
                if (!bRep)
                    Deck->LoopOut(D);
                return true;
            }
            if (K == EKeys::H)
            {
                if (!bRep)
                    Deck->SetCuePfl(D, !Deck->Audio->Deck[D].bCuePfl.load());
                return true;
            }
            if (K == EKeys::M)
            {
                if (!bRep)
                    Deck->SetKeyLock(D, !Deck->Audio->Deck[D].bKeyLock.load());
                return true;
            }
            if (K == EKeys::G)
            {
                if (!bRep)
                    Deck->SetSlip(D, !Deck->Audio->Deck[D].bSlipMode.load());
                return true;
            }
            if (K == EKeys::U)
            {
                if (!bRep)
                    Deck->SetQuantize(D, !Deck->bQuantize[D]);
                return true;
            }
            if (K == EKeys::B)
            {
                if (!bRep)
                    Deck->ToggleBeatFx();
                return true;
            }
            if (K == EKeys::Zero)
            {
                if (!bRep)
                    Deck->Turn(D, "filter", 0.5f);
                return true;
            }
            if (bBent && K == EKeys::Left)
            {
                if (!bRep)
                    Deck->Beatjump(D, -Deck->BeatjumpBeats[D]);
                return true;
            }
            if (bBent && K == EKeys::Right)
            {
                if (!bRep)
                    Deck->Beatjump(D, Deck->BeatjumpBeats[D]);
                return true;
            }
            if (bBent && K == EKeys::Z)
            {
                if (!bRep)
                    Deck->SetEqKill(D, 0, !Deck->Audio->Deck[D].bKillLow.load());
                return true;
            }
            if (bBent && K == EKeys::X)
            {
                if (!bRep)
                    Deck->SetEqKill(D, 1, !Deck->Audio->Deck[D].bKillMid.load());
                return true;
            }
            if (bBent && K == EKeys::V)
            {
                if (!bRep)
                    Deck->SetEqKill(D, 2, !Deck->Audio->Deck[D].bKillHigh.load());
                return true;
            }
            // Hot Cues 1-8 via F1-F8 (always in Manual Mix) or 1-8 (when bent in)
            static const FKey FKeys[8] = {EKeys::F1, EKeys::F2, EKeys::F3, EKeys::F4,
                                          EKeys::F5, EKeys::F6, EKeys::F7, EKeys::F8};
            static const FKey NKeys[8] = {EKeys::One,  EKeys::Two, EKeys::Three, EKeys::Four,
                                          EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight};
            for (int32 Slot = 0; Slot < 8; ++Slot)
            {
                if (K == FKeys[Slot] || (bBent && K == NKeys[Slot]))
                {
                    if (!bRep)
                    {
                        if (bShift)
                            Deck->ClearHotCue(D, Slot);
                        else
                            Deck->TriggerHotCue(D, Slot);
                    }
                    return true;
                }
            }
            // Repeat-friendly Color FX sweep
            if (K == EKeys::Hyphen)
            {
                const float Cur = Deck->Audio->Deck[D].Color.load() * 0.5f + 0.5f;
                Deck->Turn(D, "filter", FMath::Clamp(Cur - 0.06f, 0.f, 1.f));
                return true;
            }
            if (K == EKeys::Equals)
            {
                const float Cur = Deck->Audio->Deck[D].Color.load() * 0.5f + 0.5f;
                Deck->Turn(D, "filter", FMath::Clamp(Cur + 0.06f, 0.f, 1.f));
                return true;
            }
        }

        if (K == EKeys::F)
        {
            if (!E.IsRepeat())
            {
                ABoothShow::SetFlashing(!ABoothShow::Flashing());
                ABoothHud::Tell(ABoothShow::Flashing() ? TEXT("Flashing lights: full show")
                                                       : TEXT("Flashing lights: turned down"));
            }
            return true;
        }
        if (K == EKeys::Tab && !E.IsRepeat())
        {
            Open(true);
            return true;
        }
        if (K == EKeys::N && !E.IsRepeat())
        {
            Next();
            return true;
        }
        if (K == EKeys::M && !E.IsRepeat())
        {
            Mute();
            return true;
        }
        if (!Mixing() && K == EKeys::B && !E.IsRepeat())
        {
            if (ABoothDeck* B = ABoothDeck::Get(Hud.Get()))
                B->Back();
            return true;
        }
        if (!Mixing() && K == EKeys::Q)
        {
            const AShotsTable* T = AShotsTable::Get(Hud.Get());
            if (T && T->Menu > .5f && !bQueue)
                return false;
            if (!E.IsRepeat())
            {
                bQueue = !bQueue;
                Drag = 0;
            }
            return true;
        }
        if (K == EKeys::Escape)
        {
            if (E.IsRepeat())
                return true;
            if (bQueue)
            {
                bQueue = false;
                Drag = 0;
            }
            else
                Ask(true);
            return true;
        } // at the bar Q still swaps the bottle
        if (K == EKeys::H && !E.IsRepeat())
        {
            if (Hud.IsValid())
                Hud->bClean = !Hud->bClean;
            return true;
        }
        if (Mixing() && (K == EKeys::Hyphen || K == EKeys::Subtract))
        {
            Zoom(-1);
            return true;
        }
        if (Mixing() && (K == EKeys::Equals || K == EKeys::Add))
        {
            Zoom(1);
            return true;
        }
        return false;
    }
    if (K == EKeys::Tab)
    {
        if (!E.IsRepeat())
            Open(false);
    }
    else if (K == EKeys::Escape)
    {
        if (E.IsRepeat())
            return true;
        if (Find.Len())
        {
            Find.Reset();
            Search();
        }
        else
            Open(false);
    }
    else if (K == EKeys::Up)
        Move(-1);
    else if (K == EKeys::Down)
        Move(1);
    else if (K == EKeys::PageUp)
        Move(-Lines);
    else if (K == EKeys::PageDown)
        Move(Lines);
    else if (K == EKeys::Home)
        Move(-1000000);
    else if (K == EKeys::End)
        Move(1000000);
    else if (K == EKeys::Left)
        Side(-1);
    else if (K == EKeys::Right)
        Side(1);
    else if (K == EKeys::Enter)
    {
        ABoothDeck* B = ABoothDeck::Get(Hud.Get());
        if (E.IsRepeat())
            return true;
        if (E.IsShiftDown() && bSongs && B && B->Mode == 0)
        {
            const FString Id = Chosen();
            if (Id.Len())
            {
                B->Add(Id);
                ABoothHud::Tell(TEXT("Added to the queue"));
            }
        }
        else
            Enter();
    }
    else if (K == EKeys::BackSpace)
    {
        if (Find.Len())
        {
            Find.LeftChopInline(1);
            Search();
        }
    }
    else if (const TCHAR C = TCHAR(E.GetCharacter());
             C > 32 && C < 0xF700 && C != 127 && !E.IsControlDown() && !E.IsCommandDown())
    {
        Find.AppendChar(FChar::ToLower(C));
        Search();
    }
    else if (K == EKeys::SpaceBar && Find.Len())
    {
        Find.AppendChar(TEXT(' '));
        Search();
    }
    else
        return K == EKeys::SpaceBar ? false : !E.IsCommandDown(); // smoke still works with the list open
    return true;
}

FVector2D FBoothMenu::Mouse() const
{
    if (Fake.X >= 0)
        return Fake * Size;
    const FVector2D Outside(-1, -1);
    if (!Mine() || (!Pointing() && !Starting()))
        return Outside;
    UGameViewportClient* V = Hud->GetWorld()->GetGameViewport();
    FSlateApplication& App = FSlateApplication::Get();
    if (!App.IsActive())
        return Outside;
    if (PointerFrame != GFrameCounter)
    {
        PointerFrame = GFrameCounter;
        bool bLocal = false;
#if PLATFORM_MAC
        // In standalone the HUD fills the client view. An embedded editor viewport only covers part of it.
        if (!GIsEditor)
        {
            const TSharedPtr<SWindow> Window = V->GetWindow();
            if (Window)
                if (const TSharedPtr<FGenericWindow> Native = Window->GetNativeWindow())
                {
                    EIslandPointerSample Sample = EIslandPointerSample::Hover;
                    if (PointerEvent && PointerEvent->GetEffectingButton() == EKeys::LeftMouseButton)
                        Sample = bMenuPress ? EIslandPointerSample::Press : EIslandPointerSample::Release;
                    bLocal = IslandWindowPointer(Native->GetOSWindowHandle(), Sample, PointerUV.X, PointerUV.Y);
                }
        }
#endif
        if (!bLocal)
        {
            PointerUV = Outside;
            if (const TSharedPtr<SViewport> Pane = V->GetGameViewportWidget())
            {
                const FGeometry& G = Pane->GetCachedGeometry();
                const FVector2D S(G.GetLocalSize());
                const FVector2D Screen = PointerEvent ? FVector2D(PointerEvent->GetScreenSpacePosition())
                                                      : FVector2D(App.GetCursorPos());
                if (S.X > 0 && S.Y > 0)
                    PointerUV = FVector2D(G.AbsoluteToLocal(Screen)) / S;
            }
        }
    }
    return PointerUV.X >= 0 && PointerUV.X <= 1 && PointerUV.Y >= 0 && PointerUV.Y <= 1 ? PointerUV * Size
                                                                                        : Outside;
}

void FBoothMenu::Tick(const float Dt, FSlateApplication& App, TSharedRef<ICursor> Cursor)
{
    Since += Dt;
    RetryLook -= Dt;
    ABoothHud* H = Hud.Get();
    if (!H)
        return;
    const bool bOurInput = Mine();
    if (ABoothDeck* Deck = ABoothDeck::Get(H); Deck && Deck->Roll.bArmed)
    {
        bool bFocus = App.IsActive();
#if !UE_BUILD_SHIPPING
        // Offscreen scripts have a viewport but never own keyboard focus.
        static const bool bProbe = FParse::Param(FCommandLine::Get(), TEXT("BoothPadProbe"));
        bFocus |= bProbe;
#endif
        if (!bOurInput || !bFocus || bOpen || bAsk || Going >= 0 || !Deck->AtDecks())
            Deck->ReleaseRoll();
        else if (Deck->Roll.Hands())
            Deck->GlideRoll(Dt);
    }
    if (!bOurInput)
    {
        CancelAllHolds();
        return;
    }
    if (ABoothDeck* Deck = ABoothDeck::Get(H); !Deck || Deck->Mode != 1 || bOpen || bAsk || SettingsUI.bOpen || Going >= 0)
        CancelAllHolds();
    APlayerController* PC = H->GetOwningPlayerController();
    UGameViewportClient* V = H->GetWorld()->GetGameViewport();
    const TSharedPtr<SViewport> Pane = V->GetGameViewportWidget();
    if (!PC || !Pane)
    {
        CancelAllHolds();
        return;
    }
    const bool bHasViewportFocus = V->Viewport && V->Viewport->HasFocus();
    if (bHadViewportFocus && !bHasViewportFocus)
        CancelAllHolds();
    bHadViewportFocus = bHasViewportFocus;
    const TSharedPtr<SWindow> Window = V->GetWindow();
    if (!App.IsActive() || (!GIsEditor && Window && App.GetActiveTopLevelWindow() && !Window->IsActive()) ||
        (GIsEditor && Window && !Window->IsActive()))
    {
        CancelAllHolds();
        bRefreshInput = true;
        Drag = 0;
        bMenuPress = false;
        return;
    }
    const bool bWant = FBoothCrate::Checking() || Starting() || Pointing(), bTurned = bWant != bFree;
    const bool bStuck =
        bWant && (App.IsUsingHighPrecisionMouseMovment() || Pane->HasMouseCapture() ||
                  !PC->ShouldShowMouseCursor() || V->GetMouseCaptureMode() != EMouseCaptureMode::NoCapture);
    // Re-enter relative look after a focus/display change even when no menu was toggled.
    const bool bLostLook =
        !bWant && !GIsEditor && RetryLook <= 0 && Window && Window->IsActive() &&
        (!Pane->HasMouseCapture() || !App.IsUsingHighPrecisionMouseMovment() || PC->ShouldShowMouseCursor());
    if (!bTurned && !bStuck && !bRefreshInput && !bLostLook)
        return;
    if (bTurned || bRefreshInput)
        Since = 0;
    bRefreshInput = false;
    bFree = bWant;
#if PLATFORM_MAC
    if (bTurned && !bWant && !GIsEditor)
        IslandStopWindowPointer();
#endif
    RetryLook = .6f;
    PointerFrame = MAX_uint64;
    PC->SetShowMouseCursor(bWant);
    if (bWant)
    {
        FInputModeGameAndUI M;
        M.SetHideCursorDuringCapture(false);
        M.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        PC->SetInputMode(M);
        V->SetMouseCaptureMode(EMouseCaptureMode::NoCapture);
        App.ReleaseAllPointerCapture();
        if (App.IsUsingHighPrecisionMouseMovment())
            App.GetPlatformApplication()->SetHighPrecisionMouseMode(false, nullptr);
        Cursor->Lock(nullptr);
        Cursor->Show(true);
        Cursor->SetType(EMouseCursor::Default);
        // Only after releasing capture on the active menu. Never on map travel.
        if (!bIslandScanned && !bIslandScanning)
            BoothMusic::Begin(Starting());
        // Leave a visible pointer in place. Only bring it into the game if it was on another screen.
        if (bTurned && !FBoothCrate::Checking() && Mouse().X < 0)
        {
            const FGeometry& G = Pane->GetCachedGeometry();
            if (G.GetLocalSize().X > 0 && G.GetLocalSize().Y > 0)
                App.SetCursorPos(FVector2D(G.LocalToAbsolute(G.GetLocalSize() * .5f)));
            PointerFrame = MAX_uint64;
        }
    }
    else
        PC->SetInputMode(FInputModeGameOnly()); // raw mouse deltas, independent of desktop origin
}

bool FBoothMenu::HandleMouseButtonDoubleClickEvent(FSlateApplication&, const FPointerEvent& E)
{
    if (!Mine() || E.GetEffectingButton() != EKeys::LeftMouseButton)
        return false;
    if (ConsoleUI.bVisible && !bOpen && !bAsk && !SettingsUI.bOpen)
    {
        PointerFrame = MAX_uint64;
        TGuardValue<const FPointerEvent*> Event(PointerEvent, &E);
        const FVector2D M = Mouse();
        if (M.X >= 0 && ConsoleUI.HandleMouseDown(Hud.Get(), M, false, E.IsShiftDown(), true))
            return true;
    }
    return HandleMouseButtonDownEvent(FSlateApplication::Get(), E);
}

bool FBoothMenu::HandleMouseButtonDownEvent(FSlateApplication&, const FPointerEvent& E)
{
    const bool bRight = E.GetEffectingButton() == EKeys::RightMouseButton;
    const bool bLeft = E.GetEffectingButton() == EKeys::LeftMouseButton;
    if (!Mine() || (!bLeft && !bRight) || (!Starting() && !Pointing()))
        return false;
    PointerFrame = MAX_uint64;
    TGuardValue<const FPointerEvent*> Event(PointerEvent, &E);
    const FVector2D M = Mouse();
    if (SettingsUI.bOpen)
    {
        bMenuPress = true;
        if (bLeft && M.X >= 0)
            SettingsUI.HandleMouseDown(Hud.Get(), M);
        return true;
    }
    if (ConsoleUI.bVisible && !bOpen && !bAsk)
    {
        bMenuPress = true;
        if (M.X >= 0 && ConsoleUI.HandleMouseDown(Hud.Get(), M, bRight, E.IsShiftDown(), false))
            return true;
        if (bRight && M.X >= 0)
        {
            bRightFocusDrag = true;
            RightFocusLast = M;
        }
        return true;
    }
    if (!bLeft)
        return false;
    bMenuPress = true;
    if (M.X >= 0)
        Grab(true);
    return true; // even an outside press cannot bypass START or trigger a drink under an open menu
}

bool FBoothMenu::HandleMouseMoveEvent(FSlateApplication&, const FPointerEvent& E)
{
    if (Mine() && SettingsUI.bOpen)
    {
        PointerFrame = MAX_uint64;
        TGuardValue<const FPointerEvent*> Event(PointerEvent, &E);
        SettingsUI.HandleMouseMove(Hud.Get(), Mouse());
        return false;
    }
    if (Mine() && ConsoleUI.bVisible && !bOpen && !bAsk)
    {
        PointerFrame = MAX_uint64;
        TGuardValue<const FPointerEvent*> Event(PointerEvent, &E);
        const FVector2D M = Mouse();
        if (bRightFocusDrag)
        {
            const FVector2D Delta = M - RightFocusLast;
            RightFocusLast = M;
            if (ABoothPlayer* Player = Cast<ABoothPlayer>(UGameplayStatics::GetPlayerPawn(Hud.Get(), 0)))
                Player->AddFocusPan(Delta / FMath::Max(1.0, Size.X));
            return false;
        }
        ConsoleUI.HandleMouseMove(Hud.Get(), M, E.IsShiftDown());
        return false;
    }
    if (Drag && Mine())
    {
        TGuardValue<const FPointerEvent*> Event(PointerEvent, &E);
        Slide();
    }
    return false;
}

bool FBoothMenu::HandleMouseButtonUpEvent(FSlateApplication& App, const FPointerEvent& E)
{
    if (Mine() && SettingsUI.bOpen && E.GetEffectingButton() == EKeys::LeftMouseButton)
    {
        bMenuPress = false;
        SettingsUI.HandleMouseUp(Hud.Get());
        return true;
    }
    if (Mine() && ConsoleUI.bVisible && !bOpen && !bAsk &&
        (E.GetEffectingButton() == EKeys::LeftMouseButton || E.GetEffectingButton() == EKeys::RightMouseButton))
    {
        bMenuPress = false;
        if (E.GetEffectingButton() == EKeys::RightMouseButton)
            bRightFocusDrag = false;
        ConsoleUI.HandleMouseUp(Hud.Get());
        return true;
    }
    if (E.GetEffectingButton() != EKeys::LeftMouseButton)
        return false;
    if (!bMenuPress && !Drag)
    {
#if PLATFORM_MAC
        // macOS may classify a click as a window-edge press using a later
        // desktop position and forward only the release. Recover the original
        // window-local press once. No fallback to hover, drags or gameplay.
        if (!GIsEditor && Fake.X < 0 && App.IsActive() && Mine() && (Starting() || bAsk || bOpen) && Going < 0 &&
            !FBoothCrate::Checking())
        {
            const auto Window = Hud->GetWorld()->GetGameViewport()->GetWindow();
            if (Window)
                if (const auto Native = Window->GetNativeWindow())
                {
                    FVector2D Press;
                    if (IslandWindowPointer(Native->GetOSWindowHandle(), EIslandPointerSample::MissedClick, Press.X,
                                            Press.Y) &&
                        Press.X >= 0 && Press.X <= 1 && Press.Y >= 0 && Press.Y <= 1)
                    {
                        TGuardValue<uint64> Frame(PointerFrame, GFrameCounter);
                        TGuardValue<FVector2D> Point(PointerUV, Press);
                        if (bOpen && !bAsk && !Starting())
                        {
                            // Recover selection only. Never replay a seek, reorder, or drop.
                            const FVector2D At = Press * Size;
                            const int32 Hit =
                                Spots.FindLastByPredicate([&](const FSpot& Spot) { return Spot.Box.IsInside(At); });
                            if (Hit == INDEX_NONE)
                                return false;
                            const int32 Kind = Spots[Hit].Kind;
                            if (Kind != 1 && Kind != 2 && Kind != 18)
                                return false;
                        }
                        Grab(true);
                        if (Drag == 2)
                            Grab(false); // a song queues on release
                        return true;
                    }
                }
        }
#endif
        return false;
    }
    bMenuPress = false;
    if (Drag && Mine())
    {
        PointerFrame = MAX_uint64;
        TGuardValue<const FPointerEvent*> Event(PointerEvent, &E);
        if (Mouse().X >= 0)
            Grab(false);
        else
            Drag = 0;
    }
    return true;
}

void FBoothMenu::Slide()
{
    const FVector2D M = Mouse();
    if (Drag == 2 || Drag == 10)
    {
        bMoved |= FVector2D::Distance(M, PressAt) > Size.Y * .008f;
        return;
    }
    if (M.X < 0 || M.Y < 0)
        return; // outside the window: it stays where it was
    if (Drag == 15)
    {
        bFollow = false;
        TopTo = FMath::Clamp((M.Y - Grip - Held.Min.Y) / FMath::Max(1.0, Held.GetSize().Y - ThumbTall), 0.0, 1.0) *
                FMath::Max(0.f, Rows().Num() - SongRows);
        Top = TopTo;
        return;
    }
    DragAt = FMath::Clamp((M.X - Held.Min.X) / FMath::Max(1.0, Held.GetSize().X), 0.0, 1.0);
    ABoothDeck* B = ABoothDeck::Get(Hud.Get());
    if (B && Drag == 4 && B->HasNext())
        B->SetCue(DragAt * B->On[1 - B->Front()]->Seconds);
}

int32 FBoothMenu::DropAt() const
{
    const FVector2D M = Mouse();
    if (!bQueue || !Tray.IsInside(M))
        return -1;
    int32 At = FMath::RoundToInt(QTop);
    for (const FVector2D& Q : QRows)
    {
        if (M.Y < Q.X + Q.Y / 2)
            return At;
        ++At;
    }
    return At;
}

void FBoothMenu::Grab(bool bDown)
{
    if (Going >= 0 || bIslandPicking)
        return;
    ABoothDeck* B = ABoothDeck::Get(Hud.Get());
    const FVector2D M = Mouse();
    if (!bDown)
    {
        Slide();
        const int32 Was = Drag, At = bMoved ? DropAt() : -1;
        Drag = 0;
        if (!B)
            return;
        if (Was == 3 && B->On[B->Front()])
            B->Scrub(DragAt * B->On[B->Front()]->Seconds);
        if (Was == 2)
        {
            if (!bMoved)
                Enter();
            else if (At >= 0)
                B->Add(Carry, At);
        }
        if (Was == 10 && At >= 0)
        {
            int32 F = CarryFrom;
            while (F >= 0 && !(B->Line.IsValidIndex(F) && B->Line[F].Id == Carry))
                --F;
            if (F >= 0)
                B->Reorder(F, At);
        }
        return; // a mix may have started meanwhile and taken the first row
    }
    if (!bAsk && Starting())
    {
        const EArcade Do = Arcade.Press(Hud.Get(), M, Mode);
        if (Do == EArcade::Fly)
            Go();
        else if (Do == EArcade::Connect)
            FBoothCrate::Connect();
        else if (Do == EArcade::Quit)
            Ask(true);
        else if (Do == EArcade::Settings)
            OpenSettings();
        return;
    }
    for (int32 N = Spots.Num() - 1; N >= 0; --N)
        if (Spots[N].Box.IsInside(M))
        {
            const FSpot S = Spots[N];
            PressAt = M;
            bMoved = false;
            if (S.Kind == 0)
            {
                Mode = S.Index;
                Go();
            }
            else if (S.Kind == 1)
            {
                const auto& T = FBoothCrate::Get().Tree;
                if (!T.IsValidIndex(S.Index))
                    return;
                const bool bSame = Node == S.Index && Find.IsEmpty(), bFolder = T[S.Index].Kind == 1,
                           bShut = bFolder && !Unfolded.Contains(T[S.Index].Path);
                Find.Reset();
                bSongs = false;
                Choose(S.Index);
                if (!bFolder)
                    Side(1);
                else if (bShut)
                    Fold(S.Index, true);
                else if (bSame)
                    Fold(S.Index, false);
            }
            else if (S.Kind == 17)
                SortOn(S.Index);
            else if (S.Kind == 18)
            {
                const auto& T = FBoothCrate::Get().Tree;
                if (T.IsValidIndex(S.Index))
                    Fold(S.Index, !Unfolded.Contains(T[S.Index].Path));
            }
            else if (S.Kind == 19)
            {
                Find.Reset();
                Search();
            }
            else if (S.Kind == 2)
            {
                Row = S.Index;
                bSongs = bChose = true;
                bFollow = false;
                Carry = Chosen();
                Drag = Mixing() ? 0 : 2;
                if (Mixing())
                    Enter();
            }
            else if (S.Kind == 10 && B && B->Line.IsValidIndex(S.Index))
            {
                Carry = B->Line[S.Index].Id;
                CarryFrom = S.Index;
                Drag = 10;
            }
            else if (S.Kind == 3 || S.Kind == 4 || S.Kind == 15)
            {
                Drag = S.Kind;
                Held = S.Box;
                Grip = M.Y >= ThumbAt && M.Y <= ThumbAt + ThumbTall ? M.Y - ThumbAt : ThumbTall / 2;
                Slide();
            }
            else if (S.Kind == 5)
                Mute();
            else if (S.Kind == 6)
                Next();
            else if (S.Kind == 7 && B)
                B->Back();
            else if (S.Kind == 8)
                bQueue = !bQueue;
            else if (S.Kind == 11 && B)
                B->Remove(S.Index);
            else if (S.Kind == 12)
                Open(true);
            else if (S.Kind == 13)
                Ask(false);
            else if (S.Kind == 14)
                Leave();
            else if (S.Kind == 16)
                Ask(true);
            else if (S.Kind == 19)
            {
                Ask(false);
                OpenSettings();
            }
            return; // 9 is a panel itself: nothing happens
        }
    if (bAsk)
    {
        Ask(false);
        return;
    }
    if (!Starting())
    {
        Open(false);
        bQueue = false;
    }
}

bool FBoothMenu::HandleMouseWheelOrGestureEvent(FSlateApplication&, const FPointerEvent& W, const FPointerEvent* G)
{
    const float D = W.GetWheelDelta();
    const auto Steps = [&](float& Roll, float Per) {
        if (!G)
            return D == 0 ? 0 : int32(FMath::Sign(D)) * FMath::Max(1, FMath::RoundToInt(FMath::Abs(D) * Per));
        Roll += D * Per;
        const int32 N = FMath::TruncToInt(Roll);
        Roll -= N;
        return N;
    }; // a trackpad sends many small moves: add them up
    if (Mine() && SettingsUI.bOpen)
        return true;
    if (Mine() && ConsoleUI.bVisible && !bOpen && !bAsk)
    {
        PointerFrame = MAX_uint64;
        TGuardValue<const FPointerEvent*> Event(PointerEvent, &W);
        if (ConsoleUI.HandleWheel(Hud.Get(), Mouse(), D, W.IsShiftDown()))
            return true;
    }
    if (Mine() && bAsk)
        return true;
    if (Mine() && Starting() && Arcade.Page == 1)
    {
        if (Going >= 0 || FBoothVenues::Arriving >= 0)
            return true;
        if (G && G->GetGestureType() != EGestureEvent::Scroll)
            return false;
#if PLATFORM_MAC
        BoothMacGraphics::TitleRate.Input(FPlatformTime::Seconds());
#endif
        // macOS gives precise horizontal and vertical trackpad motion in points.
        if (G)
        {
            const auto& Pan = G->GetGestureDelta();
            Arcade.Scroll(FMath::Abs(Pan.X) > FMath::Abs(Pan.Y) ? Pan.X : Pan.Y, true);
        }
        else
            Arcade.Scroll(D, false);
        return true;
    }
    if (Mine() && bQueue && Tray.IsInside(Mouse()))
    {
        const ABoothDeck* B = ABoothDeck::Get(Hud.Get());
        if (B)
            QTop = FMath::Clamp(QTop - Steps(RollQ, 2), 0.f,
                                float(FMath::Max(0, B->Line.Num() - FMath::Max(1, QRows.Num()))));
        return true;
    }
    if (!Mine())
        return false;
    if (!bOpen)
    {
        const AShotsTable* T = AShotsTable::Get(Hud.Get());
        if (!Mixing() || Starting() || (T && T->Menu > .5f))
            return false;
        if (const int32 Z = G ? Steps(RollZ, .5f) : int32(FMath::Sign(D)))
            Zoom(Z);
        return true;
    } // at the bar the wheel still picks the bottle
    const bool bLeft = TreeBox.IsInside(Mouse());
    bFollow = false;
    float& T = bLeft ? ListTo : TopTo;
    const float Roll = G ? D * 3 : FMath::Sign(D) * FMath::Max(1, FMath::RoundToInt(FMath::Abs(D) * 3));
    T = FMath::Clamp(T - Roll, 0.f, FMath::Max(0.f, bLeft ? Shown.Num() - TreeRows : Rows().Num() - SongRows));
    return true; // the list slides under the pointer, what you picked stays picked
}

// ---------------------------------------------------------------- pictures
static FLinearColor Fade(FLinearColor C, float A)
{
    C.A *= A;
    return C;
}

static const FLinearColor Ink(1, .985f, .95f), Red(.80f, .02f, .035f);

void FBoothMenu::DrawStart(float W, float H, float T)
{
    Size = FVector2D(W, H);
    ABoothHud* P = Hud.Get();
    if (!P)
        return;
    Spots.Reset();
    const UBoothMidi* Midi = P->GetWorld()->GetSubsystem<UBoothMidi>();
    const auto& C = FBoothCrate::Get();
    const ABoothIntro* In = ABoothIntro::Get(P);
#if PLATFORM_MAC
    if (In && In->bShowing && !In->bFlying && !Arcade.bArrival && FBoothVenues::Arriving < 0 && Going < 0)
    {
        BoothMacGraphics::TitleRate.Drawn = true;
        BoothMacGraphics::TitleRate.Input(FSlateApplication::Get().GetLastUserInteractionTime());
    }
#endif
    if (Arcade.bArrival)
    {
        Arcade.DrawSelection(P->Paper(), FBoothVenues::Here(P), In ? In->Clock : 1.f);
        return;
    }
    if (FBoothVenues::Arriving >= 0)
    {
        if (Going < 0 && FBoothVenues::Here(P) == FBoothVenues::Bound)
        {
            Arcade.DrawSelection(P->Paper(), FBoothVenues::Bound, 0.f);
            if (Arcade.Landed(P))
            {
                Mode = FBoothVenues::Arriving;
                FBoothVenues::Arriving = -1;
                Go();
            }
            return;
        }
        // Keep the carousel behind the selection until the destination is
        // drawable. Revealing the outgoing room here produced a false cut.
        T *= Going < 0 ? .30f : 1.f - .70f * FMath::SmoothStep(0.f, .39f, Going);
    }
    // A clean installation has a playable opener even with no external library.
    // Keep actual XML diagnostics on the connection screen.
    FString Collection;
    if (C.bReady && C.Songs.Num())
    {
        Collection =
            FString::Printf(TEXT("%d playlist%s, %s song%s"), FMath::Max(0, C.Lists.Num() - 1),
                            C.Lists.Num() == 2 ? TEXT("") : TEXT("s"), *FText::AsNumber(C.Songs.Num()).ToString(),
                            C.Songs.Num() == 1 ? TEXT("") : TEXT("s"));
    }
    else if (const ABoothDeck* Deck = ABoothDeck::Get(P); Deck && Deck->bOpening && Deck->Song)
    {
        const FBoothSong& Record = *Deck->Song;
        Collection = FString::Printf(TEXT("INCLUDED TRACK   %.0f BPM"), Record.Bpm);
    }
    else
        Collection = TEXT("No songs found yet");
    Arcade.Draw(P, P->Paper(), T,
                bAsk || bIslandPicking || (Fake.X < 0 && !FSlateApplication::Get().IsActive()) ? FVector2D(-1, -1)
                                                                                               : Mouse(),
                Mode, Collection, Midi ? Midi->Found : FString(), !bAsk && Going < 0 && Starting());
}

// ---------------------------------------------------------------- the library
/** Boxes and triangles of one colour, drawn in one go. */
struct FStrokes
{
    TArray<FCanvasUVTri> T;

    void Tri(FVector2D P, FVector2D Q, FVector2D R, const FLinearColor& C)
    {
        FCanvasUVTri A;
        A.V0_Color = A.V1_Color = A.V2_Color = C;
        A.V0_UV = A.V1_UV = A.V2_UV = FVector2D(.5, .5);
        A.V0_Pos = P;
        A.V1_Pos = Q;
        A.V2_Pos = R;
        T.Add(A);
    }

    void Box(float X, float Y, float W, float H, const FLinearColor& C)
    {
        if (W <= 0 || H <= 0)
            return;
        Tri(FVector2D(X, Y), FVector2D(X + W, Y), FVector2D(X + W, Y + H), C);
        Tri(FVector2D(X, Y), FVector2D(X + W, Y + H), FVector2D(X, Y + H), C);
    }

    void Ring(FVector2D M, float R0, float R1, const FLinearColor& C)
    {
        for (int32 I = 0; I < 20; ++I)
        {
            const auto P = [&](int32 K, float R) {
                const float A = K * PI / 10;
                return M + FVector2D(FMath::Sin(A), -FMath::Cos(A)) * R;
            };
            Tri(P(I, R0), P(I, R1), P(I + 1, R1), C);
            if (R0 > 0)
                Tri(P(I, R0), P(I + 1, R1), P(I + 1, R0), C);
        }
    }

    void Picture(float X, float Y, float W, float H, FVector2D U0, FVector2D U1, float A)
    {
        FCanvasUVTri V;
        V.V0_Color = V.V1_Color = V.V2_Color = FLinearColor(1, 1, 1, A);
        V.V0_Pos = FVector2D(X, Y);
        V.V0_UV = U0;
        V.V1_Pos = FVector2D(X + W, Y);
        V.V1_UV = FVector2D(U1.X, U0.Y);
        V.V2_Pos = FVector2D(X + W, Y + H);
        V.V2_UV = U1;
        T.Add(V);
        V.V1_Pos = V.V2_Pos;
        V.V1_UV = U1;
        V.V2_Pos = FVector2D(X, Y + H);
        V.V2_UV = FVector2D(U0.X, U1.Y);
        T.Add(V);
    }

    void Flush(FCanvas* C, const FTexture* With = nullptr)
    {
        if (T.Num())
        {
            FCanvasTriangleItem I(T, With ? With : GWhiteTexture);
            I.BlendMode = SE_BLEND_Translucent;
            C->DrawItem(I);
        }
        T.Reset();
    }
};

/** The small waveform and the piece of artwork of every row you can see, kept in one texture. A row is painted
 * once, when it comes into view: scrolling through thousands costs nothing. */
struct FRowPics
{
    static constexpr int32
        WaveW = FBoothCrate::WaveCols * 2,
        WaveH = 40, Bass = 27, Gap = 4, W = WaveW + Gap * 2 + FBoothCrate::ArtW, H = WaveH + 2,
        Slots = 48; // Bass: how much of the height the waveform gets, the rest is for the hot cues above it
    TStrongObjectPtr<UTexture2D> Tex;
    TMap<int32, int32> Has;
    int32 Song[Slots];
    uint32 Seen[Slots] = {}, Now = 1;

    FRowPics()
    {
        for (int32& S : Song)
            S = -1;
        UTexture2D* T = UTexture2D::CreateTransient(W, H * Slots, PF_B8G8R8A8);
        if (!T)
            return;
        T->SRGB = true;
        T->Filter = TF_Bilinear;
        T->AddressX = T->AddressY = TA_Clamp;
        T->NeverStream = true;
        T->LODGroup = TEXTUREGROUP_UI;
        T->UpdateResource();
        Tex.Reset(T);
    }

    int32 Get(int32 S) // the slot this song is painted in
    {
        if (const int32* A = Has.Find(S))
        {
            Seen[*A] = Now;
            return *A;
        }
        int32 Old = 0;
        for (int32 I = 1; I < Slots; ++I)
            if (Seen[I] < Seen[Old])
                Old = I;
        if (Seen[Old] == Now)
            return -1; // more rows than slots: never happens on a real screen
        if (Song[Old] >= 0)
            Has.Remove(Song[Old]);
        Song[Old] = S;
        Seen[Old] = Now;
        Has.Add(S, Old);
        Paint(S, Old);
        return Old;
    }

    void Paint(int32 Index, int32 Slot)
    {
        const FBoothCrate& C = FBoothCrate::Get();
        const FCrateSong& S = C.Songs[Index];
        uint32* D = static_cast<uint32*>(FMemory::MallocZeroed(W * H * 4));
        const auto Col = [](uint32 X) {
            return 0xFF000000u | X;
        };
        if (S.Wave >= 0)
            for (int32 X = 0; X < FBoothCrate::WaveCols; ++X)
            {
                const uint8* V = &C.Waves[S.Wave + X * 3];
                const float K = Bass / FShelf::WavePeak;
                int32 Y = 0;
                const uint32 Hue[3] = {Col(FShelf::WaveLow), Col(FShelf::WaveMid), Col(FShelf::WaveHigh)};
                const float Part[3] = {V[2] * K * FShelf::BandLow, V[0] * K * FShelf::BandMid,
                                       V[1] * K * FShelf::BandHigh};
                float Sum = 0; // bass at the bottom, the middle on top of it, then the highs
                for (int32 B = 0; B < 3; ++B)
                {
                    Sum += Part[B];
                    for (const int32 To = FMath::Min(WaveH, FMath::RoundToInt(Sum)); Y < To; ++Y)
                        for (int32 Q = 0; Q < 2; ++Q)
                            D[(WaveH - 1 - Y) * W + X * 2 + Q] = Hue[B];
                }
            }
        static const uint8 Letters[8][7] = {
            {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30}, {14, 17, 16, 16, 16, 17, 14},
            {30, 17, 17, 17, 17, 17, 30}, {31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16},
            {14, 17, 16, 23, 17, 17, 15}, {17, 17, 17, 31, 17, 17, 17}}; // A to H, five dots wide
        for (const FIntPoint& M : S.Marks)
            if (M.X >= 0 && M.X < 8)
            {
                const int32 X0 = FMath::Clamp(M.Y * WaveW / 1000 - 1, 0, WaveW - 11);
                for (int32 Y = 0; Y < 11; ++Y)
                    for (int32 X = 0; X < 11; ++X)
                    {
                        const bool bInk = Y > 1 && Y < 9 && X > 2 && X < 8 && (Letters[M.X][Y - 2] >> (7 - X) & 1);
                        D[Y * W + X0 + X] = Col(bInk ? 0x000000 : FShelf::Mark);
                    }
            }
        if (S.Art >= 0)
            for (int32 Y = 0; Y < FBoothCrate::ArtH; ++Y)
                for (int32 X = 0; X < FBoothCrate::ArtW; ++X)
                {
                    const uint8* V = &C.Arts[S.Art + (Y * FBoothCrate::ArtW + X) * 2];
                    const uint32 P = V[0] | V[1] << 8, R = P >> 11, G = P >> 5 & 63, B = P & 31;
                    D[Y * W + WaveW + Gap + X] =
                        0xFF000000u | (R << 3 | R >> 2) << 16 | (G << 2 | G >> 4) << 8 | (B << 3 | B >> 2);
                }
        Tex->UpdateTextureRegions(0, 1, new FUpdateTextureRegion2D(0, Slot * H, 0, 0, W, H), W * 4, 4,
                                  reinterpret_cast<uint8*>(D), [](uint8* Data, const FUpdateTextureRegion2D* R) {
                                      FMemory::Free(Data);
                                      delete R;
                                  });
    }

    static FVector2D At(int32 Slot, float X, float Y) { return FVector2D(X / W, (Slot * H + Y) / (H * Slots)); }
};

FSlateFontInfo FBoothMenu::Font(float Px, bool bBold) const
{
    return FSlateFontInfo(Type[bBold], Px * .75f);
}

void FBoothMenu::Write(const FString& T, float X, float Mid, float Px, const FLinearColor& C, float Align,
                       bool bBold)
{
    if (C.A < .004f || T.IsEmpty() || !Type[bBold])
        return;
    const FSlateFontInfo F = Font(Px, bBold);
    const auto M = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
    if (Align > 0)
        X -= M->Measure(T, F).X * Align;
    FCanvasTextItem I(
        FVector2D(FMath::RoundToFloat(X), FMath::RoundToFloat(Mid - M->GetMaxCharacterHeight(F) * .5f)),
        FText::FromString(T), F, C);
    I.BlendMode = SE_BLEND_Translucent;
    I.Font = GEngine->GetSmallFont();
    Hud->Paper()->DrawItem(I);
}

const FBoothMenu::FCut& FBoothMenu::Cut(
    uint64 Key, const FString& Full, float Most, float Px,
    bool bBold) // cut short with dots if it is too wide. Worked out once and remembered
{
    if (const FCut* H = Cuts.Find(Key))
        return *H;
    if (Cuts.Num() > 6000)
        Cuts.Reset();
    const FSlateFontInfo F = Font(Px, bBold);
    const auto M = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
    FCut N;
    N.Text = Full;
    N.Wide = M->Measure(Full, F).X;
    if (N.Wide > Most)
    {
        const float Dots = M->Measure(TEXT("…"), F).X;
        const int32 At = M->FindLastWholeCharacterIndexBeforeOffset(Full, F, FMath::Max(1, int32(Most - Dots)));
        N.Text = Most <= Dots ? FString() : Full.Left(FMath::Max(0, At + 1)).TrimEnd() + TEXT("…");
        N.Wide = Most;
    }
    return Cuts.Add(Key, MoveTemp(N));
}

void FBoothMenu::Draw(float W, float H, float Dt)
{
    Show += ((bOpen ? 1.f : 0.f) - Show) * FMath::Min(1.f, Dt * 16);
    ABoothHud* P = Hud.Get();
    if (Show < .01f || !P)
    {
        if (!bOpen && !Starting())
            Spots.Reset();
        return;
    }
    using L = FShelf;
    if (!Type[0])
        for (int32 I = 0; I < 2;
             ++I) // the plain letters every DJ program uses. If the file is missing, the game's own
        {
            const FString D = ABoothDeck::ShipDir() / TEXT("fonts"),
                          F = D / (I ? TEXT("Arimo-Bold.ttf") : TEXT("Arimo-Regular.ttf"));
            if (!IFileManager::Get().FileExists(*F))
            {
                Type[I] = P->Face[I];
                continue;
            }
            const TSharedRef<FStandaloneCompositeFont> Cf = MakeShared<FStandaloneCompositeFont>(
                NAME_None, F, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
            Cf->FallbackTypeface.Typeface.AppendFont(TEXT("Rest"), D / TEXT("DroidSansFallback.ttf"),
                                                     EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
            Type[I] = Cf;
        }
    const auto& C = FBoothCrate::Get();
    const float U = FMath::Min(H / 1080.f, W / 1620.f), A = Show;
    const bool bMix = Mixing();
    FCanvas* Paper = P->Paper()->Canvas;
    const FVector2D M = Mouse();
    const ABoothDeck* B = ABoothDeck::Get(P);
    FStrokes S;
    Spots.Reset();
    const auto Px = [](float V) {
        return FMath::RoundToFloat(V);
    };
    const float Pw = Px(bMix ? FMath::Min(L::MixWide * U, W * .94f) : W - (452 + L::Gap + L::Left) * U),
                Ph = Px((bMix ? L::MixTall : L::Tall) * U), X = Px(bMix ? (W - Pw) / 2 : L::Left * U),
                Y = Px((bMix ? L::MixTop : L::Top) * U + (1 - A) * 26 * U);
    const float Bar = Px(L::Bar * U), Head = Px(L::Head * U), Rh = Px(L::Row * U), Foot = Px(L::Foot * U),
                Tw = Px(L::Tree * U), Sb = Px(L::Slider * U), Pad = L::Pad * U, One = FMath::Max(1.f, Px(U)),
                Y0 = Y + Bar + Head, Y1 = Y + Ph - Foot, Sx = X + Tw + One * 2, Sw = Pw - Tw - One * 2 - Sb,
                Mid = Px(Rh / 2);
    const TArray<int32>& R = View;
    const float Yt = Y + Bar;
    SongRows = FMath::Max(1.f, (Y1 - Y0) / Rh);
    TreeRows = FMath::Max(1.f, (Y1 - Yt) / Rh);
    Lines = FMath::Max(1, FMath::FloorToInt(SongRows) - 1);
    TreeBox = FBox2D(FVector2D(X, Yt), FVector2D(X + Tw, Y1));
    const FBox2D Table(FVector2D(Sx, Y0), FVector2D(Sx + Sw, Y1));
    const auto Clip = [](FBox2D Q, const FBox2D& In) {
        Q.Min.Y = FMath::Max(Q.Min.Y, In.Min.Y);
        Q.Max.Y = FMath::Min(Q.Max.Y, In.Max.Y);
        return Q;
    };
    // where the lists stand
    if (!bLanded)
    {
        bLanded = true;
        Top = TopTo =
            FMath::Clamp(FMath::RoundToFloat(Row - SongRows / 2), 0.f, FMath::Max(0.f, R.Num() - SongRows));
    }
    const auto Keep = [&](float& T, float& To, int32 At, int32 N, float Fit) {
        if (bFollow)
            To = FMath::Clamp(To, float(At + 1) - Fit, float(At));
        To = FMath::Clamp(To, 0.f, FMath::Max(0.f, N - Fit));
        T += (To - T) * FMath::Min(1.f, Dt * 20);
        if (FMath::Abs(To - T) > Fit || FMath::Abs(To - T) < .01f)
            T = To;
    };
    Keep(ListTop, ListTo, FMath::Max(0, Shown.IndexOfByKey(Node)), Shown.Num(), TreeRows);
    Keep(Top, TopTo, Row, R.Num(), SongRows);

    // which columns fit
    struct FPlace
    {
        const FShelfColumn* C;
        float X, W;
    };

    TArray<FPlace, TInlineAllocator<16>> Cols;
    const bool bNumbers = InList();
    {
        // The native file reader has no cached artwork or preview until
        // it opens a record. Give those columns to title and artist instead.
        const auto Visible = [&](ECol What) {
            if (What == ECol::Number)
                return bNumbers;
            if (What == ECol::Preview)
                return C.Waves.Num() > 0;
            if (What == ECol::Art)
                return C.Arts.Num() > 0;
            if (BoothMusic::Active == IslandLibrary::Source::Local)
                return What != ECol::Stars && What != ECol::Day && What != ECol::Note && What != ECol::Key;
            return true;
        };
        float Room = Sw / U, Grow = 0;
        for (const FShelfColumn& Q : Columns)
            if (Visible(Q.What))
            {
                Grow += Q.Grow;
                if (!Q.Spare)
                    Room -= Q.Wide;
            }
        int32 Most = 0;
        for (int32 K = 1; K < 9; ++K)
        {
            float Need = 0;
            for (const FShelfColumn& Q : Columns)
                if (Q.Spare == K && Visible(Q.What))
                    Need += Q.Wide;
            if (Need <= 0 || Room - Need < L::TitleRoom)
                break;
            Room -= Need;
            Most = K;
        }
        float At = Sx;
        for (const FShelfColumn& Q : Columns)
        {
            if (Q.Spare > Most || !Visible(Q.What))
                continue;
            const float Wd = Px((Q.Wide + (Grow > 0 ? Room * Q.Grow / Grow : 0)) * U);
            Cols.Add({&Q, At, Wd});
            At += Wd;
        }
        if (Cols.Num())
            Cols.Last().W = Sx + Sw - Cols.Last().X;
        uint32 Fits = HashCombine(GetTypeHash(int32(Tw)), GetTypeHash(int32(Rh)));
        for (const FPlace& Z : Cols)
            Fits = HashCombine(Fits, uint32(Z.C->What) << 16 | uint32(FMath::Max(0.f, Z.W)));
        if (Fits != CutFor)
        {
            CutFor = Fits;
            Cuts.Reset();
        } // other widths: the names are cut again
    }
    if (bOpen)
        Spots.Add({FBox2D(FVector2D(X, Y), FVector2D(X + Pw, Y + Ph)), 9, 0});
    P->Box(X - One, Y - One, Pw + One * 2, Ph + One * 2, Hex(L::Line, A), L::Edge * U);
    S.Box(X, Y, Tw, Ph, Hex(L::Grey, A));
    S.Box(X + Tw, Y, One * 2, Ph, Hex(L::Dark, A));
    S.Box(Sx, Y, Pw - Tw - One * 2, Ph, Hex(L::Night, A));
    // the tree, the rows and everything in them that isn't text
    const int32 T0 = FMath::Max(0, FMath::FloorToInt(ListTop)), R0 = FMath::Max(0, FMath::FloorToInt(Top));
    const float Ty = Px(Yt - ListTop * Rh), Ry = Px(Y0 - Top * Rh);
    const int32 T1 = FMath::Min(Shown.Num(), FMath::CeilToInt(ListTop + TreeRows)),
                R1 = FMath::Min(R.Num(), FMath::CeilToInt(Top + SongRows));
    const FLinearColor Words = Hex(L::Words, A), Quiet = Hex(L::Quiet, A);
    const FString Id = Playing();
    const int32* PlayingAt = Id.Len() ? C.ById.Find(Id) : nullptr;
    const int32 On = PlayingAt ? *PlayingAt : -1, Wheel = On >= 0 ? C.Songs[On].Wheel : -1;
    const bool bNext = B && B->Mode == 0 && B->HasNext();
    const int32* NextAt = bNext ? C.ById.Find(B->On[1 - B->Front()]->Id) : nullptr;
    const int32 Soon = NextAt ? *NextAt : -1;
    for (int32 K = T0; K < T1; ++K)
    {
        const FCrateNode& N = C.Tree[Shown[K]];
        const float Q = Ty + K * Rh, Cy = Q + Mid;
        const FBox2D Bx = Clip(FBox2D(FVector2D(X, Q), FVector2D(X + Tw, Q + Rh)), TreeBox);
        const bool bSel = Shown[K] == Node && Find.IsEmpty();
        if (bOpen)
            Spots.Add({Bx, 1, Shown[K]});
        if (bSel)
            S.Box(X, Q, Tw, Rh, Hex(bSongs ? L::PickedTree : L::Blue, A));
        else if (Bx.IsInside(M))
            S.Box(X, Q, Tw, Rh, Hex(L::Over, A));
        const float Ix = X + (8 + N.Depth * L::Indent) * U;
        const FLinearColor Ic = bSel ? Words : Hex(0xC4C4C4, A);
        if (N.Kind == 1)
        {
            const float G = 4.2f * U, Ax = Ix + 5 * U;
            if (Unfolded.Contains(N.Path))
                S.Tri(FVector2D(Ax - G, Cy - G * .55f), FVector2D(Ax + G, Cy - G * .55f),
                      FVector2D(Ax, Cy + G * .8f), Ic);
            else
                S.Tri(FVector2D(Ax - G * .55f, Cy - G), FVector2D(Ax + G * .8f, Cy),
                      FVector2D(Ax - G * .55f, Cy + G), Ic);
            if (bOpen)
                Spots.Add({Clip(FBox2D(FVector2D(Ix - 6 * U, Q), FVector2D(Ix + 14 * U, Q + Rh)), TreeBox), 18,
                           Shown[K]});
        }
        const float Gx = Ix + 16 * U, G = L::Icon * U,
                    Gy = Cy - G / 2; // our own little signs: a record for the collection, a folder, a list
        if (N.Kind == 3)
        {
            S.Ring(FVector2D(Gx + G / 2, Cy), G * .20f, G * .52f, Ic);
            S.Ring(FVector2D(Gx + G / 2, Cy), 0, G * .08f, Ic);
        }
        else if (N.Kind == 1)
        {
            S.Box(Gx, Gy + G * .10f, G * .46f, G * .2f, Ic);
            S.Box(Gx, Gy + G * .26f, G, G * .62f, Ic);
        }
        else
        {
            for (int32 I = 0; I < 3; ++I)
            {
                const float Ly = Gy + G * (.12f + I * .31f);
                S.Box(Gx, Ly, G * .16f, G * .15f, Ic);
                S.Box(Gx + G * .28f, Ly, G * (N.Kind == 2 && I == 2 ? .3f : .72f), G * .15f, Ic);
            }
            if (N.Kind == 2)
                S.Ring(FVector2D(Gx + G * .86f, Gy + G * .82f), G * .08f, G * .24f, Ic);
        }
    }
    for (int32 I = R0; I < R1; ++I)
    {
        const FCrateSong& Q = C.Songs[R[I]];
        const float Qy = Ry + I * Rh, Cy = Qy + Mid;
        const FBox2D Bx = Clip(FBox2D(FVector2D(Sx, Qy), FVector2D(Sx + Sw, Qy + Rh)), Table);
        if (bOpen)
            Spots.Add({Bx, 2, I});
        const bool bSel = bSongs && I == Row;
        S.Box(Sx, Qy, Sw, Rh,
              Hex(bSel                      ? L::Picked
                  : Bx.IsInside(M) && !Drag ? L::Over
                  : I % 2                   ? L::Grey
                                            : L::Night,
                  A));
        for (const FPlace& Z : Cols)
        {
            if (Z.C->What == ECol::Key && Mixes(Wheel, Q.Wheel))
                S.Box(Z.X, Qy, Z.W, Rh, Hex(L::Fits, A));
            else if (Z.C->What == ECol::Preview)
                S.Box(Z.X, Qy, Z.W, Rh, Hex(L::Night, A * (bSel ? .55f : 1)));
            else if (Z.C->What == ECol::Playing && (R[I] == On || R[I] == Soon))
            {
                const float G = 5 * U, Gx = Z.X + Z.W / 2;
                S.Tri(FVector2D(Gx - G * .7f, Cy - G), FVector2D(Gx + G, Cy), FVector2D(Gx - G * .7f, Cy + G),
                      Hex(R[I] == On ? L::Loaded : L::Coming, A));
            }
            S.Box(Z.X + Z.W - One, Qy, One, Rh, Hex(L::Line, A * .8f));
        }
    }
    S.Flush(Paper);
    if (!Pics && (C.Waves.Num() || C.Arts.Num()))
        Pics = MakeShared<FRowPics>();
    if (Pics && Pics->Tex)
    {
        FRowPics& Q = *Pics;
        ++Q.Now;
        for (int32 I = R0; I < R1; ++I)
            if (const FCrateSong& N = C.Songs[R[I]]; N.Wave >= 0 || N.Art >= 0)
                if (const int32 Slot = Q.Get(R[I]); Slot >= 0)
                    for (const FPlace& Z : Cols)
                    {
                        const float Qy = Ry + I * Rh;
                        if (Z.C->What == ECol::Preview && N.Wave >= 0)
                            S.Picture(Z.X + Px(5 * U), Qy + One, Z.W - Px(11 * U), Rh - One * 2,
                                      FRowPics::At(Slot, .5f, .5f),
                                      FRowPics::At(Slot, FRowPics::WaveW - .5f, FRowPics::WaveH - .5f), A);
                        else if (Z.C->What == ECol::Art && N.Art >= 0)
                            S.Picture(Z.X, Qy, Z.W - One, Rh,
                                      FRowPics::At(Slot, FRowPics::WaveW + FRowPics::Gap + .5f, .5f),
                                      FRowPics::At(Slot, FRowPics::WaveW + FRowPics::Gap + FBoothCrate::ArtW - .5f,
                                                   FBoothCrate::ArtH - .5f),
                                      A);
                    }
        S.Flush(Paper, Q.Tex->GetResource());
    }
    // the text
    const float Tx = L::Text * U;
    static const TCHAR* Star[6] = {TEXT("☆☆☆☆☆"), TEXT("★☆☆☆☆"), TEXT("★★☆☆☆"),
                                   TEXT("★★★☆☆"), TEXT("★★★★☆"), TEXT("★★★★★")};
    for (int32 K = T0; K < T1; ++K)
    {
        const FCrateNode& N = C.Tree[Shown[K]];
        const float Ix = X + (8 + N.Depth * L::Indent + 16 + L::Icon + 7) * U;
        Write(Cut(uint64(1) << 40 | Shown[K], N.Name, X + Tw - Ix - Pad, Tx, false).Text, Ix, Ty + K * Rh + Mid, Tx,
              Words);
    }
    for (int32 I = R0; I < R1; ++I)
    {
        const FCrateSong& Q = C.Songs[R[I]];
        const float Cy = Ry + I * Rh + Mid;
        const bool bOn = R[I] == On;
        const FLinearColor Say = bOn ? Hex(L::Loaded, A) : R[I] == Soon ? Hex(L::Coming, A) : Words;
        for (const FPlace& Z : Cols)
        {
            const auto Put = [&](const FString& T, const FLinearColor& Hue) {
                if (T.IsEmpty())
                    return;
                const FCut& N = Cut(uint64(R[I]) << 8 | uint64(Z.C->What), T, Z.W - Pad * 2, Tx, false);
                Write(N.Text, Z.C->Align > 0 ? Z.X + Z.W - Pad - N.Wide : Z.X + Pad, Cy, Tx, Hue);
            };
            switch (Z.C->What)
            {
            case ECol::Number: {
                const int32 At = Places[I];
                const TArray<int32>* No = C.Lists.IsValidIndex(List) ? &C.Lists[List].No : nullptr;
                Write(FString::FromInt(No && No->IsValidIndex(At) ? (*No)[At] : At + 1), Z.X + Pad, Cy, Tx, Say);
                break;
            }
            case ECol::Title:
                Put(Q.Title, Say);
                break;
            case ECol::Artist:
                Put(Q.Artist, Say);
                break;
            case ECol::Genre:
                Put(Q.Genre, Say);
                break;
            case ECol::Note:
                Put(Q.Note, Say);
                break;
            case ECol::Day:
                Put(Q.Day, Say);
                break;
            case ECol::Bpm:
                if (Q.Bpm > 0)
                    Put(FString::Printf(TEXT("%.2f"), Q.Bpm), Say);
                break;
            case ECol::Key:
                Put(Q.Key, Mixes(Wheel, Q.Wheel) ? Hex(L::FitsWords, A) : Say);
                break;
            case ECol::Time:
                Put(FString::Printf(TEXT("%02d:%02d"), Q.Seconds / 60, Q.Seconds % 60), Say);
                break;
            case ECol::Stars:
                Write(Star[Q.Stars], Z.X + Pad * .7f, Cy, L::Text * .94f * U, Q.Stars ? Say : Hex(L::Faint, A));
                break;
            default:
                break;
            }
        }
    }
    // the bars above and below. They also hide the rows that are only half in
    S.Box(X, Y, Tw, Bar, Hex(L::Strip, A));
    S.Box(Sx, Y, Pw - Tw - One * 2, Bar, Hex(L::Strip, A));
    S.Box(Sx, Y + Bar, Pw - Tw - One * 2, Head, Hex(L::HeadGrey, A));
    S.Box(X, Y1, Pw, Foot, Hex(L::Strip, A));
    S.Box(X, Y + Bar - One, Pw, One, Hex(L::Dark, A));
    S.Box(X, Y1, Pw, One, Hex(L::Dark, A));
    S.Box(X + Tw, Y, One * 2, Ph - Foot, Hex(L::Dark, A));
    const int32 Which = bNumbers ? 0 : 1;
    const ECol By = SortBy[Which] >= 0 ? ECol(SortBy[Which]) : bNumbers ? ECol::Number : ECol::Day;
    const float Hy = Y + Bar + Px(Head / 2), By0 = Y + Px(Bar / 2);
    for (const FPlace& Z : Cols)
    {
        const FBox2D Bx(FVector2D(Z.X, Y + Bar), FVector2D(Z.X + Z.W, Y0));
        if (bOpen && Z.C->bSort)
            Spots.Add({Bx, 17, int32(Z.C->What)});
        if (Z.C->bSort && Bx.IsInside(M))
            S.Box(Z.X, Y + Bar, Z.W - One, Head, Hex(L::Over, A));
        S.Box(Z.X + Z.W - One, Y + Bar, One, Head, Hex(L::Dark, A));
        if (Z.C->What == By)
        {
            const float G = 4 * U, Gx = Z.C->What == ECol::Number ? Z.X + Z.W / 2 : Z.X + Z.W - 10 * U,
                        Dir = bSortDown[Which] ? -1 : 1;
            const FLinearColor Hue = Hex(L::Blue, A);
            S.Tri(FVector2D(Gx - G, Hy - Dir * G * .2f), FVector2D(Gx, Hy - Dir * G * 1.5f),
                  FVector2D(Gx + G, Hy - Dir * G * .2f), Hue);
            S.Box(Gx - U * .8f, Hy - G * 1.3f, U * 1.6f, G * 2.8f, Hue);
        }
    }
    const float Fw = L::Search * U, Fh = Px(L::SearchTall * U), Fx = X + Pw - Fw - 8 * U,
                Fy = Px(Y + (Bar - Fh) / 2);
    S.Box(Fx - One, Fy - One, Fw + One * 2, Fh + One * 2, Hex(Find.Len() ? L::Blue : 0x3A3A3A, A));
    S.Box(Fx, Fy, Fw, Fh, Hex(L::Night, A));
    {
        const FVector2D Lens(Fx + 12 * U, By0 - U);
        S.Ring(Lens, 3.4f * U, 4.9f * U, Quiet);
        S.Tri(Lens + FVector2D(2.6f, 4) * U, Lens + FVector2D(4, 2.6f) * U, Lens + FVector2D(8, 7.4f) * U, Quiet);
        S.Tri(Lens + FVector2D(2.6f, 4) * U, Lens + FVector2D(8, 7.4f) * U, Lens + FVector2D(6.8f, 8.4f) * U,
              Quiet);
    }
    if (R.Num() > SongRows) // a scroll bar you can grab
    {
        const float Bx = Sx + Sw, Bh = Y1 - Y0, Th = FMath::Max(40 * U, Bh * SongRows / R.Num()),
                    Q = Y0 + (Bh - Th) * FMath::Clamp(Top / FMath::Max(1.f, R.Num() - SongRows), 0.f, 1.f);
        ThumbAt = Q;
        ThumbTall = Th;
        const FBox2D Track(FVector2D(Bx, Y0), FVector2D(Bx + Sb, Y1));
        if (bOpen)
            Spots.Add({Track, 15, 0});
        S.Box(Bx, Y0, Sb, Bh, Hex(L::Dark, A));
        S.Box(Bx + One, Q, Sb - One * 2, Th, Hex(Drag == 15 || Track.IsInside(M) ? L::ThumbOver : L::Thumb, A));
    }
    if (Find.Len())
    {
        const FBox2D Z(FVector2D(Fx + Fw - 24 * U, Fy), FVector2D(Fx + Fw, Fy + Fh));
        if (Z.IsInside(M))
            S.Box(Z.Min.X, Fy, Z.GetSize().X, Fh, Hex(L::Over, A));
        if (bOpen)
            Spots.Add({Z, 19, 0});
    }
    S.Flush(Paper);
    const float Ht = L::HeadText * U;
    for (const FPlace& Z : Cols)
        if (Z.C->Name[0] && !(Z.C->What == ECol::Number && By == ECol::Number))
        {
            const bool bBy = Z.C->What == By;
            const FCut& N = Cut(uint64(2) << 40 | uint64(Z.C->What) << 1 | uint64(bBy), Z.C->Name,
                                Z.W - Pad * 2 - (bBy ? 9 * U : 0), Ht, false);
            Write(N.Text, Z.C->Align == 1 && !bBy ? Z.X + Z.W - Pad - N.Wide : Z.X + Pad, Hy, Ht, Words);
        }
    Write(TEXT("My Music"), X + 12 * U, By0, L::BarText * U, Words, 0, true);
    {
        const FString Name = Find.Len() ? FString(TEXT("Search")) : ListName(),
                      Many =
                          FString::Printf(TEXT(" (%d %s)"), R.Num(), R.Num() == 1 ? TEXT("Track") : TEXT("Tracks"));
        const FCut& N = Cut(uint64(3) << 40 | uint64(Find.Len() ? 0xFFFF : Node), Name, Fx - Sx - 170 * U,
                            L::BarText * U, false);
        Write(N.Text + Many, Sx + 10 * U, By0, L::BarText * U, Words);
    }
    {
        const float Q = L::Text * U;
        if (Find.Len())
        {
            const FSlateFontInfo F = Font(Q, false);
            const auto Me = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
            FString T = Find;
            while (T.Len() > 1 && Me->Measure(T, F).X > Fw - 56 * U)
                T.RightChopInline(1);
            Write(T + (FMath::Frac(P->GetWorld()->GetRealTimeSeconds()) < .5f ? TEXT("|") : TEXT("")), Fx + 25 * U,
                  By0, Q, Words);
            if (P->Buttons.IsValidIndex(5))
                P->Pic(P->Buttons[5], Fx + Fw - 19 * U, By0 - 7 * U, 14 * U, 14 * U, A * .8f);
        }
        else
            Write(TEXT("Type to search every song"), Fx + 25 * U, By0, Q, Hex(L::Faint, A));
    } // a long search shows its end
    const FString Empty = !C.bReady    ? TEXT("No songs found yet")
                          : R.Num()    ? TEXT("")
                          : Find.Len() ? TEXT("Nothing matches that")
                                       : TEXT("No songs in here");
    Write(Empty, Sx + Sw / 2, Y + Ph / 2, 20 * U, Quiet, .5f);
    Write(
        bMix
            ? TEXT(
                  "CLICK  load to the free deck      COLUMN NAME  sort, again to turn round, a third time for your own order      TAB  close")
            : TEXT(
                  "CLICK  play it next      AGAIN  mix it in      DRAG  into the queue      COLUMN NAME  sort, a third click brings your own order back      TAB  close"),
        X + 12 * U, Y1 + Px(Foot / 2), L::FootText * U,
        Hex(L::Quiet, A * FMath::Clamp(1 - ABoothHud::NoteFor * 4, 0.f, 1.f)));
}

// Warp the anchors with the gear. Text and hit targets stay in canvas space.
static FVector ProjectGear(ABoothHud* HUD, const FVector& Anchor, float W, float H)
{
    const FVector Point = HUD->Project(Anchor);
    const ABoothPlayer* Player = Cast<ABoothPlayer>(HUD->GetOwningPawn());
    const APlayerController* PC = HUD->GetOwningPlayerController();
    return Player && PC && PC->GetViewTarget() == Player ? Player->LensPoint(Point, W, H) : Point;
}

// The idle prompt and the open RMX share the same translucent keycaps.
// Project the top lip through the player's lens every frame. Leave the gear
// and the waveform in place as the player switches between the two states.
static const FLinearColor GearGlass(.005f, .004f, .006f, .30f);
static const FLinearColor GearKey(1.f, .985f, .95f, .49f);
static const FLinearColor GearPrint(.009f, .008f, .009f, .82f);

static void DrawRollPad(ABoothHud* HUD, const FBoothRoll& Roll, const FBoothRollLights::FFrame& Lamps,
                        const TOptional<FVector>& Anchor, float W, float H, float WaveBottom, bool bLoaded)
{
    const float View = FMath::Min(H / 1080.f, W / 1620.f);
    const float U = View * .66f;
    if (U <= 0)
        return;
    const FVector Gear = Anchor.IsSet() ? ProjectGear(HUD, Anchor.GetValue(), W, H) : FVector::ZeroVector;
    const float Half = 229 * U, Height = (bLoaded ? 164.f : 201.f) * U;
    const float Center = FMath::Clamp(Gear.Z > 0 ? float(Gear.X) : W * .5f, Half + 14 * U, W - Half - 14 * U);
    const float Lip = Gear.Z > 0 ? float(Gear.Y) : H * .61f;
    const float X = Center - Half;
    const float Top = FMath::Clamp(Lip - Height - 6 * View, WaveBottom + 12 * View, H - Height - 136 * View);
    const FLinearColor Milk(1.f, .985f, .95f, .83f), Amber(1.f, .63f, .18f, .95f);
    const FLinearColor Cyan(.44f, .84f, 1.f, .90f), Soft(1.f, .98f, .96f, .19f);
    HUD->Box(X, Top, 458 * U, Height, GearGlass, 19 * U);
    const auto Label = [&](const FString& Text, float At, float Row, float Size, FLinearColor Tint) {
        HUD->Say(Text, X + At * U, Top + Row * U, Size * U, Tint, false);
    };
    const auto Cap = [&](const TCHAR* Key, float At, float Row, FLinearColor Tint) {
        HUD->Box(X + (At - 15) * U, Top + (Row - 15) * U, 30 * U, 30 * U, Tint, 7 * U);
        Label(Key, At, Row, 21, GearPrint);
    };
    // Opening the RMX is silent. Give Play the strongest contrast until
    // a beat division or the play key actually starts the roll.
    Label(TEXT("RMX"), 54, 30, 23, Milk);
    Cap(TEXT("5"), 168, 30, Roll.bPlaying ? GearKey : Amber);
    Label(Roll.bPlaying ? TEXT("Stop roll") : TEXT("Play roll"), 240, 30, 22, Roll.bPlaying ? Milk : Amber);
    Cap(TEXT("R"), 362, 30, GearKey);
    Label(TEXT("Close"), 411, 30, 19, Milk);
    const TCHAR* Keys[] = {TEXT("1"), TEXT("2"), TEXT("3"), TEXT("4")};
    const TCHAR* Beats[] = {TEXT("1/8"), TEXT("1/4"), TEXT("1/2"), TEXT("1/1")};
    for (int32 I = 0; I < 4; ++I)
    {
        const float At = 39.f + I * 111.f;
        const bool Selected = Roll.Division == I + 1;
        Cap(Keys[I], At, 77, Selected && Roll.bPlaying ? Amber : GearKey);
        Label(Beats[I], At + 48, 77, 21, Selected ? Amber : Milk);
        if (Selected)
            HUD->Box(X + (At + 26) * U, Top + 92 * U, 44 * U, FMath::Max(1.f, 1.55f * U), Amber, .75f * U);
    }
    Cap(TEXT("T"), 35, 124, GearKey);
    Label(Roll.bKick ? TEXT("Kick") : TEXT("Snare"), 89, 124, 19, Milk);
    if (!Roll.bKick)
    {
        Cap(TEXT("0"), 148, 124, GearKey);
        Label(TEXT("Tap"), 190, 124, 19, Cyan);
    }
    Cap(TEXT("6"), 247, 124, GearKey);
    Label(TEXT("-"), 274, 124, 22, Milk);
    Label(FString::Printf(TEXT("%+.1f st"), Roll.Pitch()), 335, 124, 19, Roll.Pitch() != 0.f ? Amber : Milk);
    Label(TEXT("+"), 392, 124, 20, Milk);
    Cap(TEXT("7"), 421, 124, GearKey);
    for (int32 I = 0; I < 8; ++I)
    {
        const float Light = Lamps.Bank[I];
        HUD->Box(X + (21 + 53 * I) * U, Top + 150 * U, 45 * U, FMath::Max(1.f, 2.35f * U),
                 FMath::Lerp(Soft, Light < 0 ? Amber : Cyan, FMath::Abs(Light)), U);
    }
    if (!bLoaded)
        Label(TEXT("Load a track to hear the RMX"), 229, 177, 19, Milk);
}

// Project from the actual gear, including each venue's recessed player stands.
static void DrawDeckHint(ABoothHud* HUD, const FVector& Anchor, float W, float H, const TCHAR* Key, float KeyW,
                         float WaveBottom)
{
    const FVector Pos = ProjectGear(HUD, Anchor, W, H);
    if (Pos.Z <= 0 || Pos.X < 0 || Pos.X > W || Pos.Y < 0 || Pos.Y > H)
        return;
    const float U = FMath::Min(H / 1080.f, W / 1620.f);
    const float X = Pos.X, Width = (68 + KeyW) * U;
    float Y = Pos.Y - 26 * U;
    // Keep labels clear of the waveform as the view pitches down.
    if (WaveBottom > 0 && FMath::Abs(X - W * .5f) < 456 * U + Width * .5f)
    {
        if (Pos.Y < WaveBottom - 55 * U)
            return;
        Y = FMath::Max(Y, WaveBottom + 23 * U);
    }
    const FLinearColor Milk = GearKey;
    HUD->Box(X - Width / 2, Y - 18 * U, Width, 36 * U, GearGlass, 12 * U);
    HUD->Say(TEXT("click"), X - (1 + KeyW / 2) * U, Y, 19 * U, Milk, false);
    HUD->Box(X + (28 - KeyW / 2) * U, Y - 13 * U, KeyW * U, 26 * U, Milk, 6 * U);
    HUD->Say(Key, X + 28 * U, Y, (KeyW > 26 ? 16 : 18) * U, GearPrint, true);
}

void FBoothMenu::DrawBar(float W, float H)
{
    ABoothHud* P = Hud.Get();
    const ABoothDeck* B = ABoothDeck::Get(P);
    const ABoothScreens* S = ABoothScreens::Get(P);
    Size = FVector2D(W, H);
    if (!P || !B || !S || B->Mode != 0)
        return;
    const int32 F = B->Front(), N = 1 - F;
    if (!Pointing() && B->AtDecks())
    {
        const float WaveBottom = B->On[F] ? 204.f * TopSize * FMath::Min(H / 1080.f, W / 1620.f) : 0.f;
        if (B->Roll.bArmed)
        {
            DrawRollPad(P, B->Roll, B->PadLights, S->RollAnchor, W, H, WaveBottom, B->On[F].IsValid());
        }
        else
        {
            if (S->RollAnchor.IsSet())
                DrawDeckHint(P, S->RollAnchor.GetValue(), W, H, TEXT("R"), 26, WaveBottom);
            for (const auto& Anchor : S->PlayerAnchor)
                if (Anchor.IsSet())
                    DrawDeckHint(P, Anchor.GetValue(), W, H, TEXT("TAB"), 46, WaveBottom);
        }
    }
    if (!B->On[F])
        return;
    FCanvas* C = P->Paper()->Canvas;
    const float U = FMath::Min(H / 1080.f, W / 1620.f) * TopSize, Bw = 880 * U, X = (W - Bw) / 2, Y = 26.f * U,
                H1 = 58 * U, H2 = 34 * U, Y1 = Y + 28 * U, Y2 = Y1 + H1 + 42 * U;
    const FVector2D M = Mouse();
    const auto Clock = [](double T) {
        const int32 Q = FMath::Max(0, int32(T));
        return FString::Printf(TEXT("%d:%02d"), Q / 60, Q % 60);
    };
    // With no library and no second record the second lane is empty.
    // The pointer shield always follows the visible waveform panel.
    const bool bSecondLane = B->HasNext() || B->Blending() || !B->NothingToMix();
    const float PanelBottom = (bSecondLane ? Y2 + H2 : Y1 + H1) + 16 * U;
    const FBox2D All(FVector2D(X - 16 * U, Y - 12 * U), FVector2D(X + Bw + 16 * U, PanelBottom));
    P->Box(All.Min.X, All.Min.Y, All.GetSize().X, All.GetSize().Y, FLinearColor(.004f, .003f, .003f, .62f), 18 * U);
    if (Pointing())
        Spots.Add({All, 9, 0});
    // playing now
    const FBoothSong& Q = *B->On[F];
    const bool bMute = B->Audio->bMute;
    P->Box(X, Y + 5 * U, 11 * U, 11 * U, bMute ? FLinearColor(.35f, .22f, .03f) : FLinearColor(.06f, .7f, .12f),
           5.5f * U);
    if (!Q.bIncluded)
        P->Say(P->Fit(Q.Artist.IsEmpty() ? Q.Title : Q.Title + TEXT("  ·  ") + Q.Artist, 20 * U, Bw * .66f, true),
               X + 21 * U, Y + 10 * U, 20 * U, Ink, true, 0);
    P->Say(FString::Printf(TEXT("%.0f BPM   %s   %s / %s"), Q.Bpm, *Q.Key, *Clock(B->Heard(F)), *Clock(Q.Seconds)),
           X + Bw, Y + 10 * U, 19 * U, Fade(Ink, .85f), false, 1);
    S->Whole(C, F, X, Y1, Bw, H1, U, true);
    const FBox2D B1(FVector2D(X, Y1), FVector2D(X + Bw, Y1 + H1));
    if (Pointing() && !B->Blending())
        Spots.Add({B1, 3, 0});
    if ((Drag == 3 || (Pointing() && !Drag && B1.IsInside(M))) && !B->Blending())
    {
        const float At = Drag == 3 ? DragAt : (M.X - X) / Bw, Px = X + At * Bw;
        P->Box(Px - 1.5f * U, Y1 - 4 * U, 3 * U, H1 + 8 * U, Red, 1.5f * U);
        P->Box(Px - 34 * U, Y1 + H1 + 4 * U, 68 * U, 27 * U, Red, 9 * U);
        P->Say(Clock(At * Q.Seconds), Px, Y1 + H1 + 17 * U, 18 * U, Ink, true);
    }
    // comes next
    const bool bNext = B->HasNext(), bBlend = B->Blending();
    const float Ty = Y2 - 16 * U, Wait = B->WaitsFor();
    const bool bWait = Wait >= 0;
    if (bNext || bBlend)
    {
        const FBoothSong& Z = *B->On[N];
        P->Say(bWait ? FString::Printf(TEXT("NEXT IN %d"), FMath::CeilToInt32(Wait))
                     : FString(bBlend ? TEXT("MIXING IN") : TEXT("NEXT")),
               X, Ty, 16 * U, bWait ? FLinearColor(.95f, .36f, .012f) : Fade(Ink, .55f), true, 0, 60);
        if (!Z.bIncluded)
            P->Say(
                P->Fit(Z.Artist.IsEmpty() ? Z.Title : Z.Title + TEXT("  ·  ") + Z.Artist, 19 * U, Bw * .56f, false),
                X + (bWait    ? 108
                     : bBlend ? 104
                              : 58) *
                        U,
                Ty, 19 * U, Fade(Ink, .92f), false, 0);
        P->Say(FString::Printf(TEXT("%.0f BPM   %s   %s"), Z.Bpm, *Z.Key,
                               bBlend            ? *Clock(B->Heard(N))
                               : bWait && !bOpen ? (B->Hurrying() ? TEXT("B: stay") : TEXT("N: next 16   B: stay"))
                                                 : *(TEXT("comes in at ") + Clock(B->CuePoint(N)))),
               X + Bw, Ty, 18 * U, Fade(Ink, .75f), false, 1);
        S->Whole(C, N, X, Y2, Bw, H2, U, false);
        if (Pointing() && bNext)
            Spots.Add({FBox2D(FVector2D(X, Y2), FVector2D(X + Bw, Y2 + H2)), 4, 0});
    }
    else if (!B->NothingToMix())
    {
        P->Say(TEXT("NEXT"), X, Ty, 16 * U, Fade(Ink, .55f), true, 0, 60);
        P->Say(TEXT("getting it ready"), X + 58 * U, Ty, 19 * U, Fade(Ink, .6f), false, 0);
        P->Box(X, Y2, Bw, H2, FLinearColor(.0035f, .0035f, .0045f, .47f), 4 * U);
    }
}

void FBoothMenu::DrawQueue(float W, float H, float Dt)
{
    ABoothHud* P = Hud.Get();
    const ABoothDeck* B = ABoothDeck::Get(P);
    if (!P || !B || B->Mode != 0 || !B->On[B->Front()])
        return;
    Unfold += ((bQueue ? 1.f : 0.f) - Unfold) * FMath::Min(1.f, Dt * 16);
    const float U = FMath::Min(H / 1080.f, W / 1620.f), Y = H - 78 * U;
    const FVector2D M = Mouse();
    const float Wait = B->WaitsFor();
    const bool bMute = B->Audio->bMute, bHot = Pointing();
    const auto Icon = [&](int32 I, float Cx, float Cy, float S, float A) {
        if (P->Buttons.IsValidIndex(I) && P->Buttons[I])
            P->Pic(P->Buttons[I], Cx - S / 2, Cy - S / 2, S, S, A);
    };

    // Track the mixer's lower edge. If the view crops the front of the board,
    // follow its centreline to the bottom of the visible portion instead.
    auto Transport = [&](float X, float Cy) {
        const TCHAR* Keys[] = {TEXT("B"), TEXT("M"), TEXT("N"), TEXT("Q")};
        const int32 Kinds[] = {7, 5, 6, 8};
        const int32 TransportPics[] = {0, bMute ? 2 : 1, 3, 4};
        for (int32 I = 0; I < 4; ++I)
        {
            const float Cx = X + (I - 1.5f) * 74 * U;
            const FBox2D R(FVector2D(Cx - 35 * U, Cy - 18 * U), FVector2D(Cx + 35 * U, Cy + 18 * U));
            const bool bOver = bHot && !Drag && R.IsInside(M);
            const bool bNext = I == 2 && Wait >= 0;
            const float A = bOver ? 1.f : (bHot ? .83f : .49f);
            FLinearColor Cap(1.f, .985f, .95f, A);
            if (I == 1 && bMute)
                Cap = FLinearColor(1.f, .14f, .12f, .93f);
            if (bNext || (I == 3 && bQueue))
                Cap = FLinearColor(1.f, .57f, .1f, .94f);
            P->Box(R.Min.X, R.Min.Y, 70 * U, 36 * U,
                   FLinearColor(.005f, .004f, .006f, bOver ? .8f : (bHot ? .62f : .30f)), 12 * U);
            if (bNext)
                P->Say(FString::FromInt(FMath::CeilToInt32(Wait)), Cx - 14 * U, Cy, 16 * U, Cap, true);
            else
                Icon(TransportPics[I], Cx - 14 * U, Cy, 21 * U, A);
            P->Box(Cx + 3 * U, Cy - 13 * U, 26 * U, 26 * U, Cap, 6 * U);
            P->Say(Keys[I], Cx + 16 * U, Cy, 18 * U, FLinearColor(.009f, .008f, .009f, .82f), true);
            if (bHot)
                Spots.Add({R, Kinds[I], 0});
        }
    };
    if (!bAsk)
    {
        // In the full library there is no visible mixer. Keep the mouse
        // actions accessible in the queue panel below the song list.
        if (bOpen)
            Transport(W - 242 * U, H - 54 * U);
        else if (const ABoothScreens* Gear = ABoothScreens::Get(P); Gear && Gear->MixerEdge.IsSet())
        {
            const FVector Front = ProjectGear(P, Gear->MixerEdge.GetValue(), W, H);
            const FVector Back = ProjectGear(P, Gear->MixerTop, W, H);
            if (Back.Z > 0 && Back.Y < H && Front.Z > 0 && Front.Y > 0)
            {
                const float Bottom = FMath::Min(float(Front.Y), H - 58 * U);
                const float T =
                    Front.Y > Back.Y ? FMath::Clamp(float((Bottom - Back.Y) / (Front.Y - Back.Y)), 0.f, 1.f) : 1.f;
                const float Centre = FMath::Lerp(float(Back.X), float(Front.X), T);
                if (Centre > 0 && Centre < W)
                {
                    const float MaxX = bQueue ? W - 612 * U : W - 148 * U;
                    Transport(FMath::Clamp(Centre, 148 * U, MaxX), Bottom + 26 * U);
                }
                else if (bQueue)
                    Transport(W * .5f, H - 48 * U);
            }
            else if (bQueue)
                Transport(W * .5f, H - 48 * U);
        }
    }
    if (Unfold > .01f)
    {
        const float A = Unfold, Qw = 420 * U, Qx = W - 32 * U - Qw, Qy = 226 * U + (1 - A) * 40 * U,
                    Qh = Y - 14 * U - Qy, Rh = 53 * U;
        Tray = FBox2D(FVector2D(Qx, Qy), FVector2D(Qx + Qw, Qy + Qh));
        P->Box(Qx, Qy, Qw, Qh, bOpen ? Hex(FShelf::Grey, A) : FLinearColor(.006f, .004f, .005f, .90f * A),
               (bOpen ? FShelf::Edge : 22) * U);
        if (bQueue)
            Spots.Add({Tray, 9, 0});
        P->Say(TEXT("QUEUE"), Qx + 26 * U, Qy + 38 * U, 25 * U, Fade(Ink, A), true, 0, 60);
        if (!bOpen)
        {
            const FBox2D R(FVector2D(Qx + Qw - 160 * U, Qy + 18 * U), FVector2D(Qx + Qw - 20 * U, Qy + 58 * U));
            P->Box(R.Min.X, R.Min.Y, 140 * U, 40 * U, FLinearColor(R.IsInside(M) ? .10f : .05f, .042f, .043f, A),
                   12 * U);
            P->Say(TEXT("Add songs"), R.GetCenter().X, R.GetCenter().Y, 19 * U, Fade(Ink, A * .9f), false);
            if (bQueue)
                Spots.Add({R, 12, 0});
        }
        else
            P->Say(TEXT("Drag songs in here"), Qx + Qw - 24 * U, Qy + 38 * U, 18 * U, Fade(Ink, A * .55f), false,
                   1);
        const auto& C = FBoothCrate::Get();
        float Ry = Qy + 72 * U;
        const bool bCarry = (Drag == 2 || Drag == 10) && bMoved;
        const int32 To = bCarry ? DropAt() : -1;
        if (QRows.Num())
            QTop = FMath::Clamp(QTop, 0.f, float(FMath::Max(0, B->Line.Num() - QRows.Num())));
        QRows.Reset();
        float Mark = -1;
        bool bSaid = false;
        for (int32 I = FMath::RoundToInt(QTop); I <= B->Line.Num(); ++I)
        {
            if (I < B->Line.Num() && !B->Line[I].bMine && !bSaid && I > 0)
            {
                bSaid = true;
                if (Ry + 34 * U + Rh > Qy + Qh - 8 * U)
                    break;
                P->Say(P->Fit(TEXT("THEN, FROM ") + B->BagName.ToUpper(), 15 * U, Qw - 52 * U, true), Qx + 26 * U,
                       Ry + 19 * U, 15 * U, Fade(Ink, A * .45f), true, 0, 40);
                if (I == To)
                    Mark = Ry;
                Ry += 34 * U;
            }
            if (I == To && Mark < 0)
                Mark = Ry;
            if (I == B->Line.Num() || Ry + Rh > Qy + Qh - 8 * U)
                break;
            const FQueued& Q = B->Line[I];
            const int32* K = C.ById.Find(Q.Id);
            const FBox2D R(FVector2D(Qx + 12 * U, Ry), FVector2D(Qx + Qw - 12 * U, Ry + Rh));
            const bool bOver = bQueue && !Drag && R.IsInside(M), bGone = bCarry && Drag == 10 && CarryFrom == I;
            const float Q1 = A * (bGone ? .25f : I == 0 || Q.bMine ? 1.f : .68f);
            if (bOver || I == 0)
                P->Box(R.Min.X, Ry + 2 * U, R.GetSize().X, Rh - 4 * U,
                       FLinearColor(bOver ? .075f : .042f, bOver ? .062f : .034f, bOver ? .064f : .035f, A),
                       11 * U);
            if (I == 0)
                P->Box(Qx + 12 * U, Ry + 12 * U, 4 * U, Rh - 24 * U, Fade(FLinearColor(.95f, .36f, .012f), A),
                       2 * U);
            if (K)
            {
                const FCrateSong& S = C.Songs[*K];
                const float Tw = Qw - 150 * U;
                P->Say(P->Fit(S.Title, 20 * U, Tw, false), Qx + 28 * U, Ry + (S.Artist.Len() ? 18 : 26) * U, 20 * U,
                       Fade(Ink, Q1), false, 0);
                if (S.Artist.Len())
                    P->Say(P->Fit(S.Artist, 15 * U, Tw, false), Qx + 28 * U, Ry + 38 * U, 15 * U,
                           Fade(Ink, Q1 * .6f), false, 0);
                if (!bOver)
                    P->Say(FString::Printf(TEXT("%.0f   %s"), S.Bpm, *S.Key), Qx + Qw - 26 * U, Ry + Rh / 2, 17 * U,
                           Fade(Ink, Q1 * .7f), false, 1);
            }
            else if (B)
                for (const auto& S : B->On)
                    if (S && !S->bIncluded && S->Id == Q.Id)
                    {
                        P->Say(P->Fit(S->Title, 20 * U, Qw - 150 * U, false), Qx + 28 * U, Ry + 18 * U, 20 * U,
                               Fade(Ink, Q1), false, 0);
                        P->Say(P->Fit(S->Artist, 15 * U, Qw - 150 * U, false), Qx + 28 * U, Ry + 38 * U, 15 * U,
                               Fade(Ink, Q1 * .6f), false, 0);
                        break;
                    } // the opening song isn't in your library
            if (bQueue)
                Spots.Add({R, 10, I});
            if (bOver)
            {
                const FBox2D Z(FVector2D(Qx + Qw - 56 * U, Ry + 8 * U),
                               FVector2D(Qx + Qw - 18 * U, Ry + Rh - 8 * U));
                if (Z.IsInside(M))
                    P->Box(Z.Min.X, Z.Min.Y, Z.GetSize().X, Z.GetSize().Y, Red, 10 * U);
                Icon(5, Z.GetCenter().X, Z.GetCenter().Y, 20 * U, .95f);
                Spots.Add({Z, 11, I});
            }
            QRows.Add(FVector2D(Ry, Rh));
            Ry += Rh;
        }
        if (Mark >= 0)
            P->Box(Qx + 16 * U, Mark - 2 * U, Qw - 32 * U, 4 * U, Red, 2 * U);
        if (bCarry)
            if (const int32* K = C.ById.Find(Carry))
            {
                const FString T = P->Fit(C.Songs[*K].Title, 20 * U, 290 * U, true);
                const float Lx = FMath::Min(M.X + 14 * U, W - 344 * U);
                P->Box(Lx, M.Y - 21 * U, 330 * U, 42 * U, To >= 0 ? Red : FLinearColor(.10f, .083f, .085f, .97f),
                       13 * U);
                P->Say(T, Lx + 20 * U, M.Y, 20 * U, Ink, true, 0);
            }
    }
}

void FBoothMenu::Leave() // Quit from Start, or return to the club picker from a flight or booth.
{
    ABoothHud* P = Hud.Get();
    if (!P)
        return;
    if (Starting())
    {
        UKismetSystemLibrary::QuitGame(P, P->GetOwningPlayerController(), EQuitPreference::Quit, false);
        return;
    }
    if (Going < 0)
    {
        Going = 0;
        if (ABoothDeck* B = ABoothDeck::Get(P))
        {
            B->ExitBooth();
            B->Audio->bMute = true;
        }
    } // the picture and the music fade, then the club starts fresh
}

void FBoothMenu::DrawFade(float W, float H, float Dt)
{
    ABoothHud* P = Hud.Get();
    if (!P)
        return;
    if (Going >= 0)
        Going += Dt;
    Dawn = FMath::Max(0.f, Dawn - Dt * 1.6f);
    if (FBoothVenues::Arriving >= 0)
    {
        Dawn = 0;
        if (FBoothVenues::Here(P) != FBoothVenues::Bound)
            Arcade.DrawSelection(P->Paper(), FBoothVenues::Bound, 0.f);
    }
    else
    {
        const float A = FMath::Max(Dawn, Going < 0 ? 0.f : FMath::SmoothStep(0.f, .4f, Going));
        if (A > .003f)
            P->Box(0, 0, W, H, FLinearColor(0, 0, 0, FMath::Min(1.f, A)), 0);
    }
    // The choice cue belongs to the old world. Let the whole 390 ms cue
    // finish while its neighbours recede, even with no active deck relay.
    if (Going > (FBoothVenues::Arriving >= 0 ? .43f : .50f) && (Going > 1.6f || FBoothCarry::Safe()))
    {
        Going = -1e6f;
        if (Next_.IsNone())
            UGameplayStatics::OpenLevel(P, FName(*UGameplayStatics::GetCurrentLevelName(P)), true,
                                        FBoothVenues::PickerOption);
        else
            UGameplayStatics::OpenLevel(P, Next_);
    }
}

void FBoothMenu::OpenSettings()
{
    CancelAllHolds();
    SettingsUI.Open(Hud.Get());
}

void FBoothMenu::CancelAllHolds()
{
    ABoothHud* H = Hud.Get();
    ABoothDeck* D = H ? ABoothDeck::Get(H) : nullptr;
    if (bCueKeyHeld)
    {
        bCueKeyHeld = false;
        if (D)
            D->Cue(CueKeyDeck, false);
    }
    if (bRollKeyHeld)
    {
        bRollKeyHeld = false;
        if (D)
            D->LoopRoll(RollKeyDeck, RollKeyBeats, false);
    }
    if (bBendKeyHeld)
    {
        bBendKeyHeld = false;
        if (D)
            D->SetPitchBendHold(BendKeyDeck, 0);
    }
    bRightFocusDrag = false;
    ConsoleUI.ReleaseAllHolds(H);
}

void FBoothMenu::DrawOverlay(float W, float H, float Dt)
{
    ABoothHud* P = Hud.Get();
    if (!P)
        return;
    const ABoothPlayer* Player = Cast<ABoothPlayer>(UGameplayStatics::GetPlayerPawn(P, 0));
    const float BendAlpha = Player ? Player->GetBendAlpha() : 0.f;
    const bool bWasVisible = ConsoleUI.bVisible;
    ConsoleUI.bVisible = Player && Player->IsBentIn() && !Starting() && !bOpen && !bAsk && !SettingsUI.bOpen;
    if (bWasVisible && !ConsoleUI.bVisible)
    {
        CancelAllHolds();
        if (!bOpen && !bAsk && !SettingsUI.bOpen)
            Since = 0.f;
    }
    if (!bOpen && ConsoleUI.PendingLoadDeck >= 0)
        ConsoleUI.PendingLoadDeck = -1;
    if (BendAlpha > 0.02f && !Starting() && !bOpen && !bAsk && !SettingsUI.bOpen)
        ConsoleUI.Draw(P, W, H, BendAlpha, Mouse());
    if (SettingsUI.bOpen)
        SettingsUI.Draw(P, W, H, Dt, Mouse());
}

void FBoothMenu::DrawAsk(float W, float H, float Dt)
{
    AskShow += ((bAsk ? 1.f : 0.f) - AskShow) * FMath::Min(1.f, Dt * 18);
    ABoothHud* P = Hud.Get();
    if (AskShow < .01f || !P || !P->Paper())
        return;
    FBox2D Buttons[2];
    const FVector2D M = Mouse();
    Arcade.Confirm(P->Paper(), AskShow, Starting(), bAsk && !M.Equals(LastAskMouse, 1), M, AskAt, Buttons);
    LastAskMouse = M;
    const float U = FMath::Min(H / 1080.f, W / 1620.f);
    const float SW = 240 * U, SH = 38 * U;
    const float SX = W * 0.5f - SW * 0.5f;
    const float SY = FMath::Max(Buttons[0].Max.Y, Buttons[1].Max.Y) + 56 * U;
    const FBox2D SettingsBox(FVector2D(SX, SY), FVector2D(SX + SW, SY + SH));
    const bool bOverSettings = SettingsBox.IsInside(M);
    P->Box(SX, SY, SW, SH, Hex(bOverSettings ? 0x2558E0 : 0x1A1E30, 0.94f * AskShow), 6 * U);
    P->Say(TEXT("O   SETTINGS"), SX + SW * 0.5f, SY + SH * 0.5f, 15 * U, Hex(0xF4F2FF, AskShow), true, 0.5f);
    if (bAsk)
    {
        Spots.Reset();
        for (int32 I = 0; I < 2; ++I)
            Spots.Add({Buttons[I], 13 + I, 0});
        Spots.Add({SettingsBox, 19, 0});
    }
}

#if !UE_BUILD_SHIPPING
// Presses a key the way a real keyboard does, all the way through the window system. For testing: Booth.Press Tab,
// Booth.Press W 0.5 (seconds held), Booth.Type disclosure
static void Tap(FKey K, uint32 C, float Hold)
{
    const FKeyEvent E(K, FModifierKeysState(), 0, false, C, 0);
    FSlateApplication::Get().ProcessKeyDownEvent(E);
    if (Hold <= 0)
    {
        FSlateApplication::Get().ProcessKeyUpEvent(E);
        return;
    }
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([E](float) {
                                             FSlateApplication::Get().ProcessKeyUpEvent(E);
                                             return false;
                                         }),
                                         Hold);
}

static FAutoConsoleCommand PressCmd(TEXT("Booth.Press"), TEXT("Presses a key: name, seconds"),
                                    FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
                                        if (A.Num())
                                        {
                                            const FKey K(*A[0]);
                                            Tap(K, A[0].Len() == 1 ? FChar::ToUpper(A[0][0]) : 0,
                                                A.Num() > 1 ? FCString::Atof(*A[1]) : .05f);
                                        }
                                    }));
static FAutoConsoleCommand TypeCmd(TEXT("Booth.Type"), TEXT("Types a word"),
                                   FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) {
                                       for (const FString& W : A)
                                           for (TCHAR C : W)
                                               Tap(FKey(*FString::Chr(FChar::ToUpper(C))), C, 0);
                                   }));
// Presses, drags and lets go of the mouse, for testing: Booth.Drag fromX fromY toX toY (0 to 1 across the screen).
// The same place twice is a click
static FAutoConsoleCommandWithWorldAndArgs DragCmd(
    TEXT("Booth.Drag"), TEXT("Drags the mouse: from x y, to x y"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
        FBoothMenu* M = ABoothHud::Menu(W);
        if (!M || A.Num() < 4)
            return;
        const FVector2D P(FCString::Atof(*A[0]), FCString::Atof(*A[1])),
            Q(FCString::Atof(*A[2]), FCString::Atof(*A[3]));
        FBoothMenu::Fake = P;
        TWeakPtr<FBoothMenu> Weak = M->AsShared();
        FTSTicker::GetCoreTicker().AddTicker(
            FTickerDelegate::CreateLambda([Weak, P, Q, T = -.3f, bDown = false](float Dt) mutable {
                const auto S = Weak.Pin();
                T += Dt;
                if (!S)
                {
                    FBoothMenu::Fake = FVector2D(-1, -1);
                    return false;
                }
                if (T < 0)
                    return true;
                if (!bDown)
                {
                    bDown = true;
                    S->Grab(true);
                }
                FBoothMenu::Fake = FMath::Lerp(P, Q, FMath::Min(1.f, T / .8f));
                S->Slide();
                if (T < 1.4f)
                    return true;
                S->Grab(false);
                FBoothMenu::Fake = FVector2D(-1, -1);
                return false;
            }));
    }));
#endif
