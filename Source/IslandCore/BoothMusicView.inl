// The first visit and the title's Change music button share one screen.
// Use the island wordmark and pixel art, with the ordinary library typeface for choices.
if (Page == 0 && BoothMusic::bVisible && !FBoothCrate::Checking())
{
    ABoothHud* Hud = const_cast<ABoothHud*>(Cast<ABoothHud>(W));
    if (!Hud)
        return;
    const float S = FMath::Min(H / 800.f, Wd / 800.f);
    const float Y = H * .5f - 400 * S;
    const float Left = Cx - 314 * S, Right = Cx + 314 * S;
    const FLinearColor Night = Hex(TEXT("100b24"), A), Muted = Hex(TEXT("beb7df"), A);
    Fill(C, 0, 0, Wd, H, Hex(TEXT("07051a"), .80f * A));
    Tile(C, Mark.Get(), Cx - 25 * S, Y + 41 * S, 50 * S, 50 * S, FVector2D(0, 0), FVector2D(1, 1),
         FLinearColor(1, 1, 1, A));
    Say(C, TEXT("ON ISLAND"), Cx, Y + 124 * S, 24 * S, Ink, .5f, 3 * S, Blue);
    const bool bError = !BoothMusic::Problem.IsEmpty();
    const auto TrackFocus = [&](int32 Hover) {
        // A stationary mouse must not override the default or a key press.
        if (BoothMusic::bTrackMouse && Hover >= 0 && M != BoothMusic::LastMouse)
            BoothMusic::Focus = Hover;
        BoothMusic::LastMouse = M;
        BoothMusic::bTrackMouse = M.X >= 0;
    };
    if (BoothMusic::bGuide)
    {
        const FLinearColor Aqua = Hex(TEXT("64efff"), A);
        const bool bSaved = BoothMusic::HasSavedRekordbox();
        Hud->Say(TEXT("Connect rekordbox"), Cx, Y + 184 * S, 40 * S, Ink, true);
        const bool FindError = bError && BoothMusic::bFromFindXML;
        const bool OtherError = bError && !FindError;
        const bool Advise = !bError && !BoothMusic::Advice.IsEmpty();
        const FString Intro =
            OtherError ? BoothMusic::Problem
            : Advise   ? BoothMusic::Advice
            : !BoothMusic::Linked.IsEmpty()
                ? FString(TEXT("Connected: ")) + BoothMusic::Linked
                : FString(BoothMusic::Found.xml
                              ? TEXT("Already exported? Select Find XML to import your playlists.")
                              : TEXT("Already have an XML file? Skip to Find XML."));
        Hud->Say(Hud->Fit(Intro, 19 * S, 690 * S, false), Cx, Y + 228 * S, 19 * S,
                 OtherError || Advise ? Gold : Muted, false);
        Hud->Say(TEXT("1.  Open rekordbox and choose"), Cx, Y + 288 * S, 21 * S, Ink, true);
        Hud->Say(TEXT("File  >  Export Collection in xml format"), Cx, Y + 325 * S, 24 * S, Aqua, true);
        Hud->Say(TEXT("2.  Save the file in Music, then come back here."), Cx, Y + 368 * S, 21 * S, Ink, true);
        const FBox2D Areas[] = {FBox2D(FVector2D(Left, Y + 404 * S), FVector2D(Right, Y + 496 * S)),
                                FBox2D(FVector2D(Left, Y + 510 * S), FVector2D(Cx - 7 * S, Y + 571 * S)),
                                FBox2D(FVector2D(Cx + 7 * S, Y + 510 * S), FVector2D(Right, Y + 571 * S)),
                                FBox2D(FVector2D(Left, Y + 585 * S), FVector2D(Cx - 7 * S, Y + 646 * S)),
                                FBox2D(FVector2D(Cx + 7 * S, Y + 585 * S), FVector2D(Right, Y + 646 * S))};
        const TCHAR* Options[] = {TEXT("Find XML"), TEXT("Choose XML manually"),
                                  bSaved ? TEXT("Reconnect saved library") : TEXT("Use analyzed tracks"),
                                  TEXT("Choose rekordbox USB"), TEXT("Back")};
        int32 Hover = -1;
        for (int32 I = 0; I < BoothMusic::GuideActions; ++I)
        {
            if (Areas[I].IsInside(M))
                Hover = I;
            if (bLive)
                Hits.Add({Areas[I], 6, I});
        }
        TrackFocus(Hover);
        for (int32 I = 0; I < BoothMusic::GuideActions; ++I)
        {
            const bool Selected = BoothMusic::Focus == I;
            const auto& Box = Areas[I];
            const float X = Box.Min.X, Top = Box.Min.Y, Width = Box.GetSize().X, Height = Box.GetSize().Y;
            const float Mid = Top + Height / 2;
            Fill(C, X, Top, Width, Height, Selected ? Hex(TEXT("302052"), A) : Night);
            Frame(C, X, Top, Width, Height, FMath::Max(1.f, (Selected ? 3 : 2) * S),
                  Selected ? Gold : Hex(TEXT("514384"), A));
            if (I == 0)
            {
                Hud->Say(Options[I], Cx, Mid - 15 * S, 27 * S, Selected ? Gold : Ink, true);
                if (FindError)
                    Hud->Say(Hud->Fit(BoothMusic::Problem, 18 * S, Width - 32 * S, true), Cx, Mid + 16 * S, 18 * S,
                             Hex(TEXT("ff7777"), A), true);
                else
                    Hud->Say(TEXT("Finds your newest XML. If macOS asks, choose Allow."), Cx, Mid + 16 * S, 17 * S,
                             Muted, false);
            }
            else
            {
                Hud->Say(Options[I], X + Width / 2, Mid, 19 * S, Selected ? Gold : Ink, true);
            }
        }
        Hud->Say(TEXT("Use downloaded songs and keep your music drive connected."), Cx, Y + 691 * S, 18 * S, Muted,
                 false);
        Say(C, TEXT("ENTER  SELECT     ESC  BACK"), Cx, Y + 743 * S, 11 * S, Dim);
        return;
    }
    Hud->Say(TEXT("Choose your music library"), Cx, Y + 196 * S, 40 * S, Ink, true);
    const bool Advise = !bError && !BoothMusic::Advice.IsEmpty();
    const FString Help = bError ? BoothMusic::Problem
                         : Advise
                             ? BoothMusic::Advice
                             : FString(BoothMusic::Found.xml
                                           ? TEXT("Your rekordbox export is ready to connect.")
                                           : TEXT("Need a rekordbox XML? Choose rekordbox for step-by-step help."));
    Hud->Say(Hud->Fit(Help, 19 * S, 650 * S, false), Cx, Y + 243 * S, 19 * S, bError || Advise ? Gold : Muted,
             false);
    const auto Browse = BoothMusic::BrowseSource();
    const TCHAR* BrowseLabel =
        Browse == BoothMusic::Source::Rekordbox ? TEXT("Choose rekordbox XML") : TEXT("Choose another folder");
    const FBox2D Areas[] = {FBox2D(FVector2D(Left, Y + 286 * S), FVector2D(Right, Y + 394 * S)),
                            FBox2D(FVector2D(Left, Y + 410 * S), FVector2D(Right, Y + 518 * S)),
                            FBox2D(FVector2D(Left, Y + 542 * S), FVector2D(Cx - 7 * S, Y + 611 * S)),
                            FBox2D(FVector2D(Cx + 7 * S, Y + 542 * S), FVector2D(Right, Y + 611 * S))};
    int32 Hover = -1;
    for (int32 I = 0; I < BoothMusic::LibraryActions; ++I)
    {
        if (Areas[I].IsInside(M))
            Hover = I;
        if (bLive)
            Hits.Add({Areas[I], 6, I});
    }
    TrackFocus(Hover);
    for (int32 I = 0; I < BoothMusic::LibraryActions; ++I)
    {
        const bool Selected = I == BoothMusic::Focus;
        const FBox2D& Box = Areas[I];
        const float X = Box.Min.X, Top = Box.Min.Y, Width = Box.GetSize().X, Height = Box.GetSize().Y;
        const float Mid = Top + Height / 2;
        const auto Edge = Selected ? Gold : Hex(TEXT("453872"), A);
        Fill(C, X, Top, Width, Height, Selected ? Hex(TEXT("302052"), A) : Night);
        Frame(C, X, Top, Width, Height, FMath::Max(1.f, (Selected ? 3 : 2) * S), Edge);
        if (I >= BoothMusic::BrowseRow)
        {
            Hud->Say(I == BoothMusic::BrowseRow ? BrowseLabel : TEXT("Use the included track"), X + Width / 2, Mid,
                     19 * S, Selected ? Gold : Ink, true);
            continue;
        }
        const bool IsRekordbox = BoothMusic::SourceAt(I) == BoothMusic::Source::Rekordbox;
        const auto Col = IsRekordbox ? Hex(TEXT("64efff"), A) : Gold;
        const float Ix = X + 46 * S;
        if (IsRekordbox)
        {
            const float Bar[] = {8, 17, 29, 14, 36, 22, 9};
            for (int32 J = 0; J < 7; ++J)
                Fill(C, Ix + (J * 6 - 20) * S, Mid - Bar[J] * S / 2, 4 * S, Bar[J] * S, Col);
        }
        else
        {
            Fill(C, Ix - 19 * S, Mid - 15 * S, 16 * S, 5 * S, Col);
            Fill(C, Ix - 19 * S, Mid - 11 * S, 38 * S, 25 * S, Col);
            Fill(C, Ix - 15 * S, Mid - 7 * S, 30 * S, 4 * S, Night);
        }
        Hud->Say(IsRekordbox ? TEXT("rekordbox") : TEXT("General"), X + 88 * S, Mid - 14 * S, 25 * S, Ink, true, 0);
        const FString Line = !IsRekordbox                   ? FString(TEXT("Find songs in your Music folder"))
                             : BoothMusic::Linked.IsEmpty() ? FString(TEXT("Import tracks and playlists from XML"))
                                                            : Hud->Fit(BoothMusic::Linked, 17 * S, 400 * S, false);
        Hud->Say(Line, X + 88 * S, Mid + 17 * S, 17 * S, Muted, false, 0);
        const bool Current =
            BoothMusic::bPrevious && BoothMusic::SourceAt(I) == BoothMusic::Active && FBoothCrate::Get().bReady;
        if (Current || (IsRekordbox && (BoothMusic::Found.xml || BoothMusic::Found.analysis)))
            Hud->Say(Current                 ? TEXT("Selected")
                     : BoothMusic::Found.xml ? TEXT("XML found")
                                             : TEXT("Found"),
                     Right - 50 * S, Mid, 17 * S, Col, true, 1);
        for (int32 J = 0; J < 5; ++J)
            Fill(C, Right - (24 + FMath::Abs(2 - J) * 3) * S, Mid + (J * 3 - 7) * S, 4 * S, 4 * S,
                 Selected ? Gold : Muted);
    }
    Hud->Say(TEXT("Your music stays on your Mac.   K   Low power on / off"), Cx, Y + 666 * S, 18 * S, Muted, false);
    Say(C, TEXT("ENTER  SELECT     ESC  BACK"), Cx, Y + 722 * S, 11 * S, Dim);
    return;
}
