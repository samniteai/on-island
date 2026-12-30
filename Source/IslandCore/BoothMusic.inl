// Included with the crate implementation to share its input and scan gates.
namespace BoothMusic
{
    static FString Preference()
    {
        return ABoothDeck::MusicSettingsDir() / TEXT("music-source.txt");
    }

    static bool Remember(Source S)
    {
        const TCHAR* Key = S == Source::Local  ? TEXT("local")
                           : S == Source::Demo ? TEXT("included")
                           : bManual           ? TEXT("xml")
                                               : TEXT("rekordbox");
        IFileManager& Files = IFileManager::Get();
        const FString Path = Preference(), Temp = Path + TEXT(".tmp");
        return Files.MakeDirectory(*ABoothDeck::MusicSettingsDir(), true) &&
               FFileHelper::SaveStringToFile(Key, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) &&
               Files.Move(*Path, *Temp, true);
    }
    static void Look(const IslandLibrary::Detected& Now)
    {
        Found = Now;
        Found.rekordbox |= !ABoothDeck::ConfiguredMakerRoot().IsEmpty();
        Linked = FString(UTF8_TO_TCHAR(Now.linked.c_str()));
        Advice = FString(UTF8_TO_TCHAR(Now.advice.c_str()));
    }

    static void Open()
    {
        Problem.Reset();
        bGuide = bFromFindXML = false;
        Pending = Active;
        bTrackMouse = false;
        Focus = RowFor(bPrevious ? Active : Source::Rekordbox);
        bVisible = true;
        UE_LOG(LogBooth, Display, TEXT("Music picker ready. rekordbox=%d focus=%d"), int32(Found.rekordbox), Focus);
    }

    void Begin(bool bAtTitle)
    {
        if (bIslandScanned || bIslandScanning)
            return;
        bIslandScanned = true;
        const bool bStudio = !ABoothDeck::ConfiguredMakerRoot().IsEmpty();
        FString Key;
        FFileHelper::LoadFileToString(Key, *Preference(), FFileHelper::EHashOptions::None, FILEREAD_Silent);
        Key.TrimStartAndEndInline();
        // A cached index alone identifies neither a source nor consent.
        if (Key.IsEmpty() && bStudio)
            Key = TEXT("rekordbox");
        bManual = Key == TEXT("xml");
        bPrevious = bManual || Key == TEXT("rekordbox") || Key == TEXT("local") || Key == TEXT("included");
        Active = Key == TEXT("local")                    ? Source::Local
                 : !bPrevious || Key == TEXT("included") ? Source::Demo
                                                         : Source::Rekordbox;
        Pending = Active;
#if PLATFORM_MAC || PLATFORM_WINDOWS
        // Detect checks known locations and XML files directly in Music. Audio files wait for consent.
        Look(IslandLibrary::Detect(TCHAR_TO_UTF8(*ABoothDeck::LibraryHome())));
#else
        Found.rekordbox |= bStudio;
#endif
        if (!bPrevious && bAtTitle)
        {
            Open();
            return;
        }
        if (Active == Source::Demo)
        {
            FBoothCrate::Status = TEXT("INCLUDED TRACK");
            return;
        }
        FBoothCrate::Refresh();
    }

    void Back()
    {
        bVisible = false;
        Problem.Reset();
        bGuide = bFromFindXML = false;
        Pending = Active;
    }

    void Cancel()
    {
        if (bGuide)
        {
            Open();
            Focus = RowFor(Source::Rekordbox);
        }
        else
            Back();
    }

    bool CanStartEarly()
    {
        return bIslandScanning && !bIslandPicking && !bStartEarly && FPlatformTime::Seconds() >= EarlyAfter;
    }

    void StartEarly()
    {
        if (!CanStartEarly())
            return;
        bStartEarly = true;
        // Keep the pending source and a single worker. Never let an old index
        // start a song from a different drive during a reconnect.
        bGuide = bVisible = bFromFindXML = false;
        Problem.Reset();
        FBoothCrate::Status = TEXT("FINDING SONGS   /   PLAY WITH THE INCLUDED TRACK");
        if (FBoothCrate::Get().bReady)
        {
            FBoothCrate::Get() = FBoothCrate();
            for (TObjectIterator<ABoothHud> H; H; ++H)
            {
                if (H->List)
                    H->List->Refound(FString());
                if (ABoothDeck* D = ABoothDeck::Get(*H))
                    D->LibraryRefreshed();
            }
        }
    }

    static void Browse(Source Pick, bool bDrive = false)
    {
#if PLATFORM_MAC || PLATFORM_WINDOWS
        bIslandPicking = true;
        auto Finished = [Pick](std::string Path) {
            AsyncTask(ENamedThreads::GameThread, [Pick, Path] {
                bIslandPicking = false;
                if (Path.empty() || FBoothCrate::bLeaving || IsEngineExitRequested())
                    return;
                Pending = Pick;
                bManual = Pick == Source::Rekordbox;
                FBoothCrate::Refresh(UTF8_TO_TCHAR(Path.c_str()));
            });
        };
#if PLATFORM_MAC
        if (bDrive)
        {
            IslandLibrary::ChooseDrive(Finished);
            return;
        }
#endif
        IslandLibrary::Choose(Finished, Pick);
#endif
    }

#if PLATFORM_MAC
    static void FindExport()
    {
        // Run only on an explicit request. macOS may ask permission to read
        // these folders, so keep discovery off the render and audio threads.
        bIslandPicking = bFindingXML = bFromFindXML = true;
        Problem.Reset();
        const FString Home = ABoothDeck::LibraryHome();
        Async(EAsyncExecution::Thread, [Home] {
            const auto Path = IslandLibrary::FindXML(TCHAR_TO_UTF8(*Home));
            const auto Now = IslandLibrary::Detect(TCHAR_TO_UTF8(*Home));
            if (IsEngineExitRequested() || FBoothCrate::bLeaving)
                return;
            AsyncTask(ENamedThreads::GameThread, [Path, Now] {
                bIslandPicking = bFindingXML = false;
                if (IsEngineExitRequested() || FBoothCrate::bLeaving)
                    return;
                Look(Now);
                if (Path.empty())
                {
                    // Never reconnect an old library in place of a missing export.
                    Problem = TEXT("No XML found. Save it in Music or choose it manually.");
                    if (!Advice.IsEmpty())
                        Problem = FString(TEXT("No XML found. ")) + Advice;
                    Focus = 0;
                    bTrackMouse = false;
                    return;
                }
                Pending = Source::Rekordbox;
                bManual = true;
                FBoothCrate::Refresh(UTF8_TO_TCHAR(Path.c_str()));
            });
        });
    }
#endif

    void Activate(int32 Row)
    {
        if (!bVisible || FBoothCrate::Checking() || Row < 0 || Row >= Actions())
            return;
        Focus = Row;
        if (bGuide)
        {
            if (Row == 4)
            {
                Cancel();
                return;
            }
#if PLATFORM_MAC
            if (Row == 0)
            {
                FindExport();
                return;
            }
#endif
            bFromFindXML = false;
            Problem.Reset();
            if (Row == 1 || Row == 3)
            {
                Browse(Source::Rekordbox, Row == 3);
                return;
            }
            Pending = Source::Rekordbox;
            bManual = false;
            FBoothCrate::Refresh(FString(), !HasSavedRekordbox());
            return;
        }
#if PLATFORM_MAC
        if (SourceAt(Row) == Source::Rekordbox)
        {
            Problem.Reset();
            bGuide = true;
            bTrackMouse = false;
            Focus = 0;
            return;
        }
#endif
        if (Row == BrowseRow)
        {
            Browse(BrowseSource());
            return;
        }
        Pending = SourceAt(Row);
        bManual = false;
        FBoothCrate::Refresh(FString(), Pending == Source::Local);
    }
}

void FBoothCrate::Connect()
{
    if (Checking() || bIslandScanning)
        return;
    if (BoothMusic::bVisible)
    {
        BoothMusic::Back();
        return;
    }
#if PLATFORM_MAC || PLATFORM_WINDOWS
    BoothMusic::Look(IslandLibrary::Detect(TCHAR_TO_UTF8(*ABoothDeck::LibraryHome())));
#endif
    BoothMusic::Open();
}
