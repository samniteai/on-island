#pragma once
#include <string>
#include <functional>

// Local music library. Run discovery and indexing away from the audio thread.
namespace IslandLibrary
{
    // Retired source 1 must never resolve to a folder scan.
    enum class Source
    {
        Rekordbox = 0,
        Local = 2,
        Demo = 3
    };

    struct Detected
    {
        bool rekordbox = false;
        // A rekordbox installation can be present without an importable export.
        bool xml = false, analysis = false;
        std::string linked, advice;
    };

    Detected Detect(const std::string& homeOverride);
#if defined(__APPLE__)
    // Explicit Find XML action only. Run on a worker, then pass a nonempty path
    // to Scan. An empty path here means no matching export was found.
    std::string FindXML(const std::string& homeOverride);
#endif
    struct Result
    {
        std::string message;
        bool updated = false;
        // A valid source was rechecked, but no songs remain usable. The menu
        // must drop its old rows, even though the saved source can be retried.
        bool invalidated = false;
    };

    // Run on a worker while the menu owns the pointer. Opening indexed audio can
    // present macOS Files & Folders prompts. An updated scan also arms Track().
    Result Scan(const std::string& directory, const std::string& homeOverride, const std::string& chosen,
                Source source = Source::Rekordbox, bool useDefaults = false);
    // Returns empty until this process has checked the song's read access.
    std::string Track(const std::string& directory, const std::string& id);
// On Mac, keep the XML open panel file-only so Return enters a folder
// instead of trying to import the folder the user is navigating through.
#if defined(__APPLE__)
    void ChooseDrive(std::function<void(std::string)> completion);
#endif
    void Choose(std::function<void(std::string)> completion, Source source = Source::Rekordbox);
}
