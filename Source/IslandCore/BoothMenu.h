// The start screen's two choices and the list of your own playlists and songs. Catches keys and clicks before the
// game does, but only while one of them is open.
#pragma once
#include "CoreMinimal.h"
#include <atomic>
#include "Framework/Application/IInputProcessor.h"
#include "BoothConsole.h"
#include "BoothSettings.h"
#include "BoothVenues.h"

struct FCrateSong
{
    FString Id, Title, Artist, Key;
    float Bpm = 0;
    int32 Seconds = 0;
    FString Plain; // Plain: title and artist without accents, for searching
    FString Day, Genre, Note, ByArtist;
    int32 Stars = 0, Wheel = -1, Age = 0, Wave = -1, Art = -1;
    TArray<FIntPoint> Marks;
}; // date added, comment, the artist's name for sorting, the key's place on the mixing wheel (-1 unknown), how many
   // songs were added before it, where its small pictures are, and its hot cues: letter, place in thousandths of
   // the song

struct FCrateList
{
    FString Name;
    TArray<int32> Songs, No;
}; // No: rekordbox's track numbers, only where they aren't simply 1, 2, 3

struct FCrateNode
{
    FString Name, Path;
    int32 Depth = 0, Kind = 0, List = -1, Up = -1;
}; // one line of the tree on the left. Kind: 0 a playlist, 1 a folder, 2 a playlist that fills itself, 3 the whole
   // collection. Up: the folder it is in

struct FBoothCrate
{
    static constexpr int32 WaveCols = 160, ArtW = 72, ArtH = 32; // the small pictures, as the exporter makes them
    TArray<FCrateSong> Songs;
    TArray<FCrateList> Lists;
    TMap<FString, int32> ById;
    bool bReady = false;
    TArray<FCrateNode> Tree;
    TArray<uint8> Waves, Arts; // the tree from top to bottom, and the small waveforms (3 bytes a column: mid, high,
                               // low) and pieces of artwork (2 bytes a dot)
    static FBoothCrate& Get();
    FString Session; // maker only, issued once per verified scan
    int32 Denied = 0, Skipped = 0;
    bool Load(const FString& ExpectedSession);
    static bool Checking();
    static FString Status;
    static void Connect();
    static void Refresh(FString Choice = FString(), bool bUseDefaults = false);
    static std::atomic<bool> bLeaving; // the game is closing: stop whatever is still running
    static bool Export(const FString& Id,
                       const FString& CheckedSession); // turns one song into something the game can play. Slow:
                                                       // call it off the game thread
};

class FBoothMenu : public IInputProcessor, public TSharedFromThis<FBoothMenu>
{
public:
    explicit FBoothMenu(class ABoothHud* H);
    virtual void Tick(const float Dt, FSlateApplication& App, TSharedRef<ICursor> Cursor)
        override; // gives you the pointer in the menus and takes it back in first person
    virtual bool HandleKeyUpEvent(FSlateApplication& App, const FKeyEvent& E) override;
    virtual bool HandleKeyDownEvent(FSlateApplication& App, const FKeyEvent& E) override;
    virtual bool HandleMouseButtonDownEvent(FSlateApplication& App, const FPointerEvent& E) override;

    virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication& App, const FPointerEvent& E) override;

    virtual bool HandleMouseMoveEvent(FSlateApplication& App, const FPointerEvent& E) override;
    virtual bool HandleMouseButtonUpEvent(FSlateApplication& App, const FPointerEvent& E) override;
    virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication& App, const FPointerEvent& W,
                                                const FPointerEvent* G) override;
    void Draw(float W, float H, float Dt); // the song list
    static constexpr float TopSize = .82f; // how big the waveform section at the top is, in both modes
    void DrawBar(float W, float H); // your songs: the one playing and the one that comes next, as bars you can drag
    void DrawQueue(float W, float H,
                   float Dt); // bottom right: back, mute, next, and a little arrow that opens the queue
    void DrawStart(float W, float H, float Title); // the two cards
    void Open(bool bOn);

    bool IsOpen() const { return bOpen; }

    bool Pointing() const
    {
        return bOpen || bQueue || bAsk || SettingsUI.bOpen || ConsoleUI.bVisible;
    } // the mouse is a pointer now, not your head

    void DrawOverlay(float W, float H, float Dt);
    void OpenSettings();
    void CancelAllHolds();

    bool IsConfirming() const { return bAsk; }

    bool HoldView() const
    {
        return bFree || Pointing() || Since < .3f;
    } // the pointer is out, or was a moment ago: your head stays where it was

    void Move(int32 By);
    void Side(int32 To);
    void Enter(int32 Deck = -1); // the same for keys, mouse and a controller's browse knob
    void Zoom(int32 By);
    bool Mixing() const; // the waveforms, when you mix yourself
    void DrawAsk(float W, float H, float Dt); // Escape: stay or pick a club. On the title screen: stay or quit.
    void DrawFade(float W, float H, float Dt); // out of black and into black, around the main menu

    void Ask(bool bOn)
    {
        if (bOn)
            CancelAllHolds();
        bAsk = bOn;
        Spots.Reset();
        AskAt = 0;
        if (bOn)
            LastAskMouse = Mouse();
        Drag = 0;
    }

    void Refound(
        const FString& Keep); // the songs were read again: find the way back to the same playlist and the same song
    void Next(); // on to the next song now
    void Mute();
    void Grab(bool bDown);
    void Slide(); // press or let go of the mouse, and move it
    static inline FVector2D Fake = FVector2D(-1, -1);
    FVector2D Size = FVector2D(1920, 1080); // tests put the mouse here
    FString Chosen() const;
    FString State() const;

private:
    // One native sample per menu frame. Press/release refresh it immediately, even within the same frame.
    mutable uint64 PointerFrame = MAX_uint64;
    mutable FVector2D PointerUV = FVector2D(-1, -1);
    const FPointerEvent* PointerEvent = nullptr;
    bool bMenuPress = false, bRefreshInput = true;
    float RetryLook = 0;
    FBoothVenues Arcade;
    FBoothSettingsUI SettingsUI;
    FBoothConsole ConsoleUI;
    bool bCueKeyHeld = false, bRollKeyHeld = false, bBendKeyHeld = false;
    bool bHadViewportFocus = false;
    bool bRightFocusDrag = false;
    FVector2D RightFocusLast = FVector2D::ZeroVector;
    int32 CueKeyDeck = 0, RollKeyDeck = 0, BendKeyDeck = 0;
    float RollKeyBeats = 0.5f;
    FName Next_; // the arcade menu, and the level to load when the club you picked is another one
    TWeakObjectPtr<class ABoothHud> Hud;
    bool bAsk = false;
    float Going = -1, Dawn = 1.2f;
    int32 AskAt = 0;
    FVector2D LastAskMouse = FVector2D(-1, -1);
    float AskShow = 0, RollZ = 0, RollL = 0, RollQ = 0;
    bool bOpen = false, bSongs = false, bQueue = false, bMoved = false, bFree = false, bFollow = true;
    int32 List = 0, Row = 0, Mode = 0, Lines = 12;
    float Top = 0, ListTop = 0, TopTo = 0, ListTo = 0, Show = 0, Since = 9;
    FString Find;
    TArray<int32> Found;

    struct FSpot
    {
        FBox2D Box;
        int32 Kind;
        int32 Index;
    };

    TArray<FSpot> Spots;
    int32 Drag = 0;
    FBox2D Held, Tray;
    float DragAt = 0, Unfold = 0, QTop = 0;
    FVector2D PressAt;
    FString Carry;
    int32 CarryFrom = -1;
    TArray<FVector2D> QRows;
    int32 DropAt() const; // what is on the screen right now, for the mouse
    // ---- the library: a tree on the left, a table on the right
    int32 Node = 0, SortBy[2] = {-1, -1};
    bool bSortDown[2] = {}, bLanded = false, bChose = false;
    TSet<FString> Unfolded = {TEXT("/")};
    TArray<int32> Shown, View, Places;
    FString Here, Heard;
    float TreeRows = 12, SongRows = 12, ThumbAt = 0, ThumbTall = 1, Grip = 0;
    uint32 CutFor = 0;
    FBox2D
        TreeBox; // Node: the line of the tree you are on (Here is its path). SortBy: a column or -1 for rekordbox's
                 // own order, one for playlists and one for the collection. Shown: lines of the tree that aren't
                 // folded away. View: the songs as you see them, Places: where each one is in the unsorted list

    struct FCut
    {
        FString Text;
        float Wide = 0;
    };

    TMap<uint64, FCut> Cuts;
    TSharedPtr<struct FRowPics> Pics;
    TSharedPtr<const struct FCompositeFont> Type[2];
    bool InList() const;
    void Branches();
    void Choose(int32 N);
    void Fold(int32 N, bool bOpenIt);
    void Refill();
    void Land(const FString& Keep);
    void SortOn(int32 Column);
    FString Playing() const;
    FString ListName() const;
    const FCut& Cut(uint64 Key, const FString& Full, float Most, float Px, bool bBold);
    void Write(const FString& T, float X, float Mid, float Px, const FLinearColor& C, float Align = 0,
               bool bBold = false);
    struct FSlateFontInfo Font(float Px, bool bBold) const;
    const TArray<int32>& Rows() const;
    void Search();
    bool Starting() const;
    void Go();
    void Leave();
    FVector2D Mouse() const;
    bool Mine() const;
};
