#pragma once
#include "IslandLibrary.h"

// Only the game thread changes this state. A level change retains the choice.
// The scanner receives an immutable copy of the requested source.
namespace BoothMusic
{
    using Source = IslandLibrary::Source;
    inline IslandLibrary::Detected Found;
    inline Source Active = Source::Demo, Pending = Source::Demo;
    inline bool bVisible = false, bPrevious = false, bManual = false;
    inline bool bGuide = false, bFindingXML = false, bFromFindXML = false;
    inline int32 Focus = 0;
    inline constexpr int32 BrowseRow = 2, IncludedRow = 3, LibraryActions = 4, GuideActions = 5;

    inline int32 Actions()
    {
        return bGuide ? GuideActions : LibraryActions;
    }
    inline bool HasSavedRekordbox()
    {
        return bPrevious && Active == Source::Rekordbox;
    }

    // Order on screen is independent of the stored library identifiers.
    inline Source SourceAt(int32 Row)
    {
        return Row == 0 ? Source::Rekordbox : Row == 1 ? Source::Local : Source::Demo;
    }

    inline int32 RowFor(Source S)
    {
        return S == Source::Rekordbox ? 0 : S == Source::Local ? 1 : IncludedRow;
    }

    inline FVector2D LastMouse(-1, -1);
    inline bool bTrackMouse = false;
    inline FString Problem;
    inline FString Linked, Advice;

    bool CanStartEarly();
    void StartEarly();
    inline bool bStartEarly = false;
    inline double EarlyAfter = 0.;
    void Begin(bool bAtTitle);
    void Activate(int32 Row);
    void Back();
    void Cancel();

    inline Source BrowseSource()
    {
        return !Problem.IsEmpty() ? Pending : Source::Local;
    }

    inline const TCHAR* Name(Source S)
    {
        switch (S)
        {
        case Source::Rekordbox:
            return TEXT("rekordbox");
        case Source::Local:
            return TEXT("Music folder");
        default:
            return TEXT("Included track");
        }
    }
}
