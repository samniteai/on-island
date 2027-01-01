#include "BoothVenues.h"
#include "BoothShots.h"
#include "BoothMenu.h"
#include "BoothMusic.h"
#include "BoothFx.h"
#include "BoothDeck.h"
#include "BoothIntro.h"
#include "IslandCore.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Fonts/CompositeFont.h"
#include "Framework/Application/SlateApplication.h"
#include "ImageUtils.h"
#include "TextureResource.h"
#include "Kismet/GameplayStatics.h"

static FLinearColor Hex(const TCHAR* H, float A = 1)
{
    FLinearColor C = FLinearColor::FromSRGBColor(FColor::FromHex(H));
    C.A = A;
    return C;
}

static constexpr float CardW = 104, CardH = 152;
static constexpr int32 Frames = 4;

const TArray<FVenue>& FBoothVenues::All()
{
    static const TArray<FVenue> V = {{TEXT("ROOM ONE"), "IslandCore", TEXT("card_islandcore"), Hex(TEXT("ff4050"))},
                                     {TEXT("ROOM TWO"), "Fugue", TEXT("card_fugue"), Hex(TEXT("48e0ff"))},
                                     {TEXT("ROOM THREE"), "Wyrd", TEXT("card_wyrd"), Hex(TEXT("ffa03c"))},
                                     {TEXT("ROOM FOUR"), "Motley", TEXT("card_motley"), Hex(TEXT("ff2a1e"))},
                                     {TEXT("ROOM FIVE"), "Orrery", TEXT("card_orrery"), Hex(TEXT("5cff9c"))},
                                     {TEXT("ROOM SIX"), "Loft", TEXT("card_loft"), Hex(TEXT("3aeaff"))},
                                     {TEXT("ROOM SEVEN"), "Hillside", TEXT("card_hillside"), Hex(TEXT("66f8c8"))}};
    return V;
}

int32 FBoothVenues::Here(const UObject* W)
{
    const FName L(*UGameplayStatics::GetCurrentLevelName(W));
    const int32 I = All().IndexOfByPredicate([&](const FVenue& V) { return V.Level == L; });
    return FMath::Max(0, I);
}

FName FBoothVenues::Elsewhere(const UObject* W) const
{
    return Pick < 0 || Pick == Here(W) ? FName() : All()[Pick].Level;
}

// ---------------------------------------------------------------- sound
int32 UArcadeBeep::OnGenerateAudio(float* Out, int32 Num)
{
    struct FNote
    {
        float Hz, Len;
    };

    static const FNote Tunes[4][5] = {{{587, .035f}, {0, 0}},
                                      {{392, .06f}, {494, .06f}, {587, .06f}, {784, .16f}, {0, 0}},
                                      {{784, .05f}, {587, .05f}, {988, .05f}, {1175, .24f}, {0, 0}},
                                      {{440, .05f}, {294, .08f}, {0, 0}}};
    if (const int32 N = Asked; N != Seen)
    {
        Seen = N;
        Tune = FMath::Clamp(Want.load(), 0, 3);
        Sample = 0;
        Phase = 0;
    }
    for (int32 I = 0; I < Num; ++I)
    {
        float V = 0;
        if (Tune >= 0)
        {
            float T = float(Sample++) / Rate;
            int32 K = 0;
            while (K < 4 && Tunes[Tune][K].Len > 0 && T >= Tunes[Tune][K].Len)
                T -= Tunes[Tune][K++].Len;
            const FNote& N = Tunes[Tune][K];
            if (N.Len <= 0)
                Tune = -1;
            else
            {
                Phase = FMath::Frac(Phase + N.Hz / Rate);
                V = (Phase < .25 ? 1.f : -1.f) * .055f * FMath::Min(1.f, T * 900) *
                    FMath::Min(1.f, (N.Len - T) * 260) * (N.Len > .1f ? 1 - .7f * T / N.Len : 1);
            }
        }
        Out[I] = V;
    }
    return Num;
}

void FBoothVenues::Beep(const UObject* W, int32 T) const
{
    if (const ABoothIntro* I = ABoothIntro::Get(W))
        if (I->Beeper)
            I->Beeper->Play(T);
}

// ---------------------------------------------------------------- choosing
FBoothVenues::FBoothVenues(const UObject* W)
{
    // Only a confirmed exit reloads the current room with this option.
    // Arm the normal double-click guard without playing the Start cue.
    const UWorld* World = W ? W->GetWorld() : nullptr;
    if (World && World->URL.HasOption(PickerOption))
    {
        Page = 1;
        Pick = Here(W);
        Turned = FPlatformTime::Seconds();
    }
}

void FBoothVenues::Turn(const UObject* W, int32 To)
{
    Beep(W, To > Page ? 1 : 3);
    Page = To;
    Turned = FPlatformTime::Seconds();
    Hits.Reset();
    if (Pick < 0)
        Pick = Here(W);
    Travel = Direction = 0;
    SlideTime = Wheel = 0;
    LastStep = LastRoll = -1;
}

void FBoothVenues::Move(int32 By)
{
    const int32 Limit = All().Num() - 1;
    Travel = FMath::Clamp(Travel + By, -Limit, Limit);
    if (Direction == 0 && Travel != 0)
    {
        Direction = Travel > 0 ? 1 : -1;
        SlideTime = 0;
    }
}

float FBoothVenues::Advance(const UObject* W, double Seconds)
{
    constexpr double Duration = .55;
    if (!Direction)
        return 0;
    SlideTime += Seconds;
    while (Direction && SlideTime >= Duration)
    {
        SlideTime -= Duration;
        Pick = (Pick + Direction + All().Num()) % All().Num();
        Travel -= Direction;
        Direction = Travel == 0 ? 0 : (Travel > 0 ? 1 : -1);
        Beep(W, 0);
    }
    return Direction * FMath::SmoothStep(0.f, 1.f, float(SlideTime / Duration));
}

void FBoothVenues::Scroll(float Delta, bool bTrackpad)
{
    if (Page != 1 || Arriving >= 0 || FMath::IsNearlyZero(Delta))
        return;
    const double Now = FPlatformTime::Seconds();
    if (Now - LastRoll > .20 || Wheel * Delta < 0)
        Wheel = 0;
    LastRoll = Now;
    // Drop momentum during the current slide. A large event still moves just one club.
    if (Direction || Now - LastStep < .65)
    {
        Wheel = 0;
        return;
    }
    Wheel += Delta;
    if (FMath::Abs(Wheel) < (bTrackpad ? 88.f : 1.f))
        return;
    Move(Wheel < 0 ? 1 : -1);
    LastStep = Now;
    Wheel = 0;
}

EArcade FBoothVenues::Key(const UObject* W, const FKey& K, int32& Mode)
{
    if (Arriving >= 0)
        return EArcade::Nothing;
    const bool bGo =
        K == EKeys::Enter || K == EKeys::SpaceBar || K == EKeys::E || K == EKeys::Gamepad_FaceButton_Bottom;
    const bool bEsc = K == EKeys::Escape || K == EKeys::Gamepad_FaceButton_Right;
    if (Page == 0 && bGo && BoothMusic::CanStartEarly())
    {
        BoothMusic::StartEarly();
        Turn(W, 1);
        return EArcade::Nothing;
    }
    if (Page == 0 && BoothMusic::bVisible && !FBoothCrate::Checking())
    {
        if (bEsc || K == EKeys::BackSpace)
            BoothMusic::Cancel();
        else if (bGo)
            BoothMusic::Activate(BoothMusic::Focus);
        else
        {
            const bool Up = K == EKeys::Up || K == EKeys::Left || K == EKeys::W || K == EKeys::A ||
                            K == EKeys::Gamepad_DPad_Up || K == EKeys::Gamepad_DPad_Left;
            const bool Down = K == EKeys::Down || K == EKeys::Right || K == EKeys::S || K == EKeys::D ||
                              K == EKeys::Gamepad_DPad_Down || K == EKeys::Tab;
            if (Up || Down)
                BoothMusic::Focus =
                    (BoothMusic::Focus + (Up ? BoothMusic::Actions() - 1 : 1)) % BoothMusic::Actions();
        }
        return EArcade::Nothing;
    }
    if (Page == 0)
    {
        if (bEsc)
            return EArcade::Quit;
        if (bGo && !FBoothCrate::Checking())
            Turn(W, 1);
        return EArcade::Nothing;
    }
    if (bEsc || K == EKeys::BackSpace)
        Turn(W, 0);
    else if (K == EKeys::Left || K == EKeys::A || K == EKeys::Gamepad_DPad_Left)
        Move(-1);
    else if (K == EKeys::Right || K == EKeys::D || K == EKeys::Gamepad_DPad_Right)
        Move(1);
    else if (bGo && !Direction && FPlatformTime::Seconds() - Turned > .25)
    {
        Beep(W, 2);
        return EArcade::Fly;
    }
    return EArcade::Nothing;
}

EArcade FBoothVenues::Press(const UObject* W, FVector2D M, int32& Mode)
{
    if (Arriving >= 0 || FPlatformTime::Seconds() - Turned < .35)
        return EArcade::Nothing; // the second half of a double click on START must not pick a club
    for (int32 N = Hits.Num() - 1; N >= 0; --N)
        if (Hits[N].Box.IsInside(M))
        {
            const FHit H = Hits[N];
            if (H.Kind == 6)
            {
                BoothMusic::Activate(H.Index);
                Turned = FPlatformTime::Seconds();
            }
            else if (H.Kind == 7 && BoothMusic::CanStartEarly())
            {
                BoothMusic::StartEarly();
                Turn(W, 1);
            }
            else if (H.Kind == 0 && !BoothMusic::bVisible && !FBoothCrate::Checking())
                Turn(W, 1);
            else if (H.Kind == 1 && !Direction)
            {
                // Poster hits store their signed position relative to the centre.
                if (H.Index != 0)
                    Move(H.Index);
                else
                {
                    Beep(W, 2);
                    return EArcade::Fly;
                }
            }
            else if (H.Kind == 3)
                Turn(W, 0);
            else if (H.Kind == 5)
                return EArcade::Connect;
            else if (H.Kind == 4)
                return EArcade::Quit;
            else if (H.Kind == 8)
                return EArcade::Settings;
            break;
        }
    return EArcade::Nothing;
}

bool FBoothVenues::Landed(const UObject* W)
{
    if (Arriving < 0 || Here(W) != Bound)
        return false;
    const ABoothDeck* D = ABoothDeck::Get(W);
    const ABoothIntro* I = ABoothIntro::Get(W);
    if (!I || !I->bShowing)
    {
        Arriving = -1;
        return false;
    }
    if (I->Clock < .10f || (D && !D->FirstSong.IsEmpty() && !D->Song && I->Clock < 8))
        return false;
    Pick = Here(W);
    return true; // the first song has to be in memory, or the flight can't land on its drop
}

// ---------------------------------------------------------------- pictures
// ImportFileAsTexture2D publishes the texture before we can select point sampling.
// Keep the stock decoder and fill one transient mip before its first resource update.
static UTexture2D* MakeArcadePicture(const FString& File, bool bWrap)
{
    FImage Image;
    if (!FImageUtils::LoadImage(*File, Image))
        return nullptr;
    UTexture2D* Texture = nullptr;
    if (Image.Format == ERawImageFormat::BGRA8 && Image.GammaSpace == EGammaSpace::sRGB && Image.NumSlices == 1 &&
        Image.SizeX > 0 && Image.SizeY > 0 && Image.RawData.Num() == Image.GetImageSizeBytes())
    {
        Texture = UTexture2D::CreateTransient(Image.SizeX, Image.SizeY, PF_B8G8R8A8);
        if (!Texture)
            return nullptr;
        Texture->bNotOfflineProcessed = true;
        auto& Bulk = Texture->GetPlatformData()->Mips[0].BulkData;
        if (Bulk.GetBulkDataSize() != Image.RawData.Num())
            return nullptr;
        void* Dest = Bulk.Lock(LOCK_READ_WRITE);
        if (Dest)
            FMemory::Memcpy(Dest, Image.RawData.GetData(), Image.RawData.Num());
        Bulk.Unlock();
        if (!Dest)
            return nullptr;
    }
    else
    {
        // Let the engine convert other formats exactly as the original importer did.
        Texture = FImageUtils::CreateTexture2DFromImage(Image);
        if (!Texture)
            return nullptr;
    }
    Texture->Filter = TF_Nearest;
    if (bWrap)
        Texture->AddressX = Texture->AddressY = TA_Wrap;
    Texture->UpdateResource();
    return Texture;
}

void FBoothVenues::Ready()
{
    if (bReady)
        return;
    bReady = true;
    const FString D = ABoothDeck::ShipDir();
    const FString Dir = D / TEXT("ui");
    const auto Get = [&](const FString& N, bool bWrap = false) {
        UTexture2D* Texture = MakeArcadePicture(Dir / (N + TEXT(".png")), bWrap);
        if (!Texture)
            UE_LOG(LogBooth, Warning, TEXT("No picture %s"), *N);
        return TStrongObjectPtr<UTexture2D>(Texture);
    };
    for (const FVenue& V : All())
        Cards.Add(Get(V.Card));
    Mark = Get(TEXT("arcade_island"));
    Lines = Get(TEXT("arcade_lines"), true);
    Face = MakeShared<FStandaloneCompositeFont>(NAME_None, D / TEXT("fonts/PressStart2P-Regular.ttf"),
                                                EFontHinting::None, EFontLoadingPolicy::LazyLoad);
    Was = FPlatformTime::Seconds();
}

void FBoothVenues::Fill(UCanvas* C, float X, float Y, float W, float H, const FLinearColor& Col) const
{
    if (Col.A < .004f)
        return;
    FCanvasTileItem T(FVector2D(FMath::RoundToFloat(X), FMath::RoundToFloat(Y)),
                      FVector2D(FMath::RoundToFloat(W), FMath::RoundToFloat(H)), Col);
    T.BlendMode = SE_BLEND_Translucent;
    C->DrawItem(T);
}

void FBoothVenues::Tile(UCanvas* C, UTexture2D* T, float X, float Y, float W, float H, FVector2D U0, FVector2D U1,
                        const FLinearColor& Col) const
{
    if (!T || Col.A < .004f)
        return;
    FCanvasTileItem I(FVector2D(FMath::RoundToFloat(X), FMath::RoundToFloat(Y)), T->GetResource(), FVector2D(W, H),
                      U0, U1, Col);
    I.BlendMode = SE_BLEND_Translucent;
    C->DrawItem(I);
}

float FBoothVenues::Say(UCanvas* C, const FString& T, float X, float Y, float Px, const FLinearColor& Col,
                        float Align, float Shadow, const FLinearColor& Shade) const
{
    if (!Face)
        return 0;
    Px = FMath::Max(8.f, FMath::RoundToFloat(Px / 8) * 8);
    const FSlateFontInfo F(Face, Px * .75f);
    const float Wd = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(T, F).X;
    if (Col.A < .004f)
        return Wd; // letters are drawn on an 8 by 8 grid: only multiples of 8 stay sharp
    const FVector2D At(FMath::RoundToFloat(X - Wd * Align), FMath::RoundToFloat(Y - Px / 2));
    const auto Put = [&](FVector2D P, const FLinearColor& Q) {
        FCanvasTextItem I(P, FText::FromString(T), F, Q);
        I.BlendMode = SE_BLEND_Translucent;
        I.Font = GEngine->GetSmallFont();
        C->DrawItem(I);
    };
    if (Shadow > 0)
        for (float S = Shadow; S > 0; S -= FMath::Max(1.f, Px / 8))
        {
            FLinearColor Q = Shade;
            Q.A *= Col.A;
            Put(At + FVector2D(S, S), Q);
        }
    Put(At, Col);
    return Wd;
}

void FBoothVenues::Frame(UCanvas* C, float X, float Y, float W, float H, float P, const FLinearColor& Col) const
{
    Fill(C, X, Y, W, P, Col);
    Fill(C, X, Y + H - P, W, P, Col);
    Fill(C, X, Y + P, P, H - 2 * P, Col);
    Fill(C, X + W - P, Y + P, P, H - 2 * P, Col);
}

void FBoothVenues::Poster(UCanvas* C, int32 V, float X, float Y, float P, int32 Step, float Bright, float A) const
{
    if (Cards.IsValidIndex(V))
        Tile(C, Cards[V].Get(), X, Y, CardW * P, CardH * P, FVector2D(float(Step) / Frames, 0),
             FVector2D(float(Step + 1) / Frames, 1), FLinearColor(Bright, Bright, Bright, A));
}

void FBoothVenues::Draw(const UObject* W, UCanvas* C, float A, FVector2D M, int32& Mode, const FString& Songs,
                        const FString& Controller, bool bChoosing)
{
    Ready();
    const double Now = FPlatformTime::Seconds(), Dt = Now - Was;
    Was = Now;
    Clock += FMath::Min(.05, Dt);
    Hits.Reset();
    if (Pick < 0)
        Pick = Here(W);
    const float Wd = C->SizeX, H = C->SizeY,
                P = FMath::Max(1.f, FMath::FloorToFloat(FMath::Min(H / 270, Wd / 440))),
                Cx = Wd / 2; // P: one fat pixel
    const FLinearColor Ink = Hex(TEXT("f4f0ff"), A), Dim = Hex(TEXT("9c90c8"), A), Gold = Hex(TEXT("ffd048"), A),
                       Pink = Hex(TEXT("ff3c8c"), A), Blue = Hex(TEXT("3c6cff"), A);
    const bool bBlink = FMath::Frac(Clock * 1.6) < .62, bLive = bChoosing && A > .8f && Arriving < 0;
    Fill(C, 0, 0, Wd, H, FLinearColor(.0020f, .0008f, .0060f, .80f * (Arriving >= 0 ? 1.f : A)));
    int32 Step = int32(Clock * 5) % Frames;
    if (const ABoothDeck* D = ABoothDeck::Get(W))
    {
        const FSongMoment N = D->Now();
        if (N.bPlaying)
            Step = int32(FMath::Max(0.f, N.Beat) * 2) % Frames;
    } // the posters move with the song you hear behind the wall
    const auto Button = [&](const FString& T, float X, float Y, float Px, float Bw, float Bh, bool bOn,
                            const FLinearColor& Edge, int32 Kind, int32 Index) {
        const FBox2D B(FVector2D(X - Bw / 2, Y - Bh / 2), FVector2D(X + Bw / 2, Y + Bh / 2));
        const bool bOver = B.IsInside(M);
        FLinearColor In = bOn || bOver ? Edge : Hex(TEXT("140c28"));
        In.A = A * (bOn || bOver ? 1.f : .85f);
        Fill(C, X - Bw / 2, Y - Bh / 2, Bw, Bh, In);
        Frame(C, X - Bw / 2, Y - Bh / 2, Bw, Bh, P, bOn || bOver ? Ink : Edge);
        Say(C, T, X + P * .5f, Y + P * .5f, Px, Ink, .5f, P, FLinearColor(0, 0, 0, .8f));
        if (bLive)
            Hits.Add({B, Kind, Index});
        return bOver;
    };
#include "BoothMusicView.inl"
    if (Page == 0)
    {
        const float Ms = 44 * P, Bob = FMath::RoundToFloat(FMath::Sin(Clock * 1.7) * 1.4f) * P;
        Tile(C, Mark.Get(), Cx - Ms / 2, H * .185f - Ms / 2 + Bob, Ms, Ms, FVector2D(0, 0), FVector2D(1, 1),
             FLinearColor(1, 1, 1, A));
        Say(C, TEXT("ON ISLAND"), Cx, H * .405f, 32 * P, Ink, .5f, 4 * P, Blue);
        const float Y = H * .615f;
        const FBox2D B(FVector2D(Cx - 74 * P, Y - 16 * P), FVector2D(Cx + 74 * P, Y + 16 * P));
        const bool bOver = B.IsInside(M);
        if (FBoothCrate::Checking())
        {
            // Match START's footprint, with no clickable region behind macOS.
            Frame(C, B.Min.X, B.Min.Y, B.GetSize().X, B.GetSize().Y, P, Blue);
            Say(C, TEXT("MUSIC"), Cx, Y - 3 * P, 9 * P, Ink);
            const int32 StepAt = int32(Clock * 12) % 24;
            for (int32 K = 0; K < 24; ++K)
                Fill(C, Cx + (K * 5 - 59) * P, Y + 7 * P, 3 * P, 2 * P, (StepAt + 24 - K) % 24 < 5 ? Gold : Blue);
            Say(C, BoothMusic::bFindingXML ? TEXT("LOOKING FOR REKORDBOX XML") : TEXT("FINDING YOUR SONGS"), Cx,
                H * .735f, 6 * P, Gold);
            if (BoothMusic::CanStartEarly())
                Button(TEXT("START WHILE SCANNING"), Cx, H * .801f, 6 * P, 232 * P, 17 * P, false, Blue, 7, 0);
            else
                Say(C, TEXT("YOUR FILES STAY ON THIS COMPUTER"), Cx, H * .801f, 5 * P, Ink);
        }
        else
        {
            Fill(C, B.Min.X, B.Min.Y, B.GetSize().X, B.GetSize().Y, bOver ? Pink : Hex(TEXT("2a0c3c"), A * .9f));
            Frame(C, B.Min.X, B.Min.Y, B.GetSize().X, B.GetSize().Y, P, bOver ? Ink : Pink);
            Say(C, TEXT("START"), Cx + P, Y + P, 16 * P,
                bOver    ? Ink
                : bBlink ? Gold
                         : Hex(TEXT("ffaf40"), A),
                .5f, 2 * P, FLinearColor(0, 0, 0, .8f));
            if (bLive)
                Hits.Add({B, 0, 0});
            const FString& Info = FBoothCrate::Status;
            const float FontSize =
                FMath::Max(8.f, 8.f * FMath::FloorToFloat((Wd - 24 * P) / (8.f * FMath::Max(1, Info.Len()))));
            Say(C, Info, Cx, H * .735f, FMath::Min(5 * P, FontSize), Ink);
            if (!BoothMusic::bStartEarly)
                Button(TEXT("I   CHANGE MUSIC"), Cx, H * .801f, 6 * P, 232 * P, 17 * P, false, Blue, 5, 0);
        }
        Say(C,
            ABoothShow::Flashing() ? TEXT("FLASHING LIGHTS: FULL SHOW. PRESS F TO TURN THEM DOWN")
                                   : TEXT("FLASHING LIGHTS: TURNED DOWN. PRESS F FOR THE FULL SHOW"),
            Cx, H * .868f, 8 * P * .75f, Dim);
        Say(C, TEXT("FLASHING LIGHTS CAN TRIGGER SEIZURES IN PEOPLE"), Cx, H * .925f, 8 * P * .5f,
            Hex(TEXT("ffb060"), A * .9f));
        Say(C, TEXT("WITH PHOTOSENSITIVE EPILEPSY. STOP IF YOU FEEL UNWELL."), Cx, H * .952f, 8 * P * .5f,
            Hex(TEXT("ffb060"), A * .9f));
        Button(TEXT("SETTINGS"), Wd - 96 * P, 16 * P, 8 * P, 76 * P, 16 * P, false, Blue, 8, 0);
        Button(TEXT("QUIT"), Wd - 30 * P, 16 * P, 8 * P, 44 * P, 16 * P, false, Hex(TEXT("5c4c90")), 4, 0);
    }
    else
    {
        const auto& Clubs = All();
        const float Shift = Advance(W, bLive ? Dt : 0.);
        ChosenFrame = Step;
        const float Big = FMath::Min(.62f * H / CardH, .52f * Wd / CardW);
        const float Stride = FMath::Max(CardW * Big * 1.04f, Wd * .248f);
        const float Cy = H * .453f;
        Say(C, TEXT("PICK A CLUB"), Cx + P, H * .052f, 14 * P, Gold, .5f, 2 * P, Pink);

        // Three posters at rest. Only the outer neighbours fade as the ring turns.
        for (int32 Slot : {-2, 2, -1, 1, 0})
        {
            const float Relative = Slot - Shift, Distance = FMath::Abs(Relative);
            if (Distance >= 1.85f)
                continue;
            const int32 I = (Pick + Slot + Clubs.Num()) % Clubs.Num();
            const float Focus = 1.f - FMath::SmoothStep(0.f, 1.f, Distance);
            const float Opacity = A * (1.f - FMath::SmoothStep(1.f, 1.85f, Distance));
            const float Z = Big * (.87f + .13f * Focus), Cw = CardW * Z, Ch = CardH * Z;
            const float X = Cx + Stride * Relative - Cw / 2, Y = Cy - Ch / 2;
            const FBox2D Box(FVector2D(X, Y), FVector2D(X + Cw, Y + Ch));
            Fill(C, X + 2 * Z, Y + 2 * Z, Cw, Ch, FLinearColor(0, 0, 0, .65f * Opacity));
            Poster(C, I, X, Y, Z, Distance < .5f ? Step : 0, .46f + .54f * Focus, Opacity);
            if (Distance < .15f)
            {
                const float Strength = A * (1.f - FMath::SmoothStep(.01f, .15f, Distance));
                FLinearColor Edge = Clubs[I].Edge, Label = Gold;
                Edge.A = Label.A = Strength;
                Frame(C, X - 2 * Z, Y - 2 * Z, Cw + 4 * Z, Ch + 4 * Z, 2 * Z, Edge);
                Fill(C, X + Z, Y + Ch - 16 * Z, Cw - 2 * Z, 15 * Z, Hex(TEXT("0c061b"), .95f * Strength));
                Say(C, TEXT("ENTER TO PLAY"), X + Cw / 2, Y + Ch - 8 * Z,
                    FMath::FloorToFloat((Cw - 6 * Z) / (13 * 8)) * 8, Label, .5f, Z * .55f);
            }
            if (bLive && !Direction)
                Hits.Add({Box, 1, Slot});
        }

        // One fixed caret, independent of the cursor and of which way the posters move.
        const float Tip = Cy - CardH * Big * .5f - (4.f + FMath::Abs(FMath::Sin(Clock * 5)) * 1.5f) * Big;
        for (int32 K = 0; K < 4; ++K)
            Fill(C, Cx - (3.5f - K) * Big, Tip - (4 - K) * Big, (7 - 2 * K) * Big, Big, Gold);
        Say(C, TEXT("AUTO MIX"), Cx, H * .832f, 8 * P, Gold, .5f, P);
        Say(C, Songs.ToUpper(), Cx, H * .89f, 5 * P, Ink);
        Say(C, TEXT("SCROLL OR LEFT/RIGHT TO CHOOSE A CLUB"), Cx, H * .958f, 4 * P, Dim);
        Button(TEXT("BACK"), 30 * P, 16 * P, 8 * P, 44 * P, 16 * P, false, Hex(TEXT("5c4c90")), 3, 0);
    }
    const float L = FMath::Max(2.f, P);
    Tile(C, Lines.Get(), 0, 0, Wd, H, FVector2D(0, 0), FVector2D(Wd / (4 * L), H / (4 * L)),
         FLinearColor(1, 1, 1, A * .6f)); // the dark lines of an old tube screen
}

void FBoothVenues::DrawSelection(UCanvas* C, int32 V, float FlightSeconds)
{
    if (!C || !All().IsValidIndex(V))
        return;
    const float Opacity = 1.f - FMath::SmoothStep(.055f, .86f, FlightSeconds);
    if (Opacity < .003f)
        return;
    Ready();
    const float W = C->SizeX, H = C->SizeY;
    // Exactly the centred poster rectangle in Draw(). No destination
    // plate, opaque mat, second title, simulated progress or freeze frame.
    const float Z = FMath::Min(.62f * H / CardH, .52f * W / CardW);
    const int32 FrameIndex = (ChosenFrame + int32(FlightSeconds * 5.f)) % Frames;
    Poster(C, V, (W - CardW * Z) * .5f, H * .453f - CardH * Z * .5f, Z, FrameIndex, 1.f, Opacity);
}

void FBoothVenues::Confirm(UCanvas* C, float A, bool bTitle, bool bMoved, FVector2D Mouse, int32& Choice,
                           FBox2D* Buttons)
{
    Ready();
    const float W = C->SizeX, H = C->SizeY;
    const float P = FMath::Max(1.f, FMath::FloorToFloat(FMath::Min(H / 270.f, W / 440.f)));
    const float X = FMath::RoundToFloat(W * .5f), Y = FMath::RoundToFloat(H * .5f + 6 * P * (1 - A));
    const FLinearColor Ink = Hex(TEXT("f4f0ff"), A), Dim = Hex(TEXT("aba0df"), A), Gold = Hex(TEXT("ffd048"), A);
    const FLinearColor Pink = Hex(TEXT("ff3c8c"), A), Blue = Hex(TEXT("3c6cff"), A), Night = Hex(TEXT("100922"), A);
    Fill(C, 0, 0, W, H, Hex(TEXT("040114"), .71f * A));
    Fill(C, X - 131 * P, Y - 56 * P, 272 * P, 122 * P, Hex(TEXT("060417"), .95f * A));
    Fill(C, X - 136 * P, Y - 61 * P, 272 * P, 122 * P, Night);
    Frame(C, X - 136 * P, Y - 61 * P, 272 * P, 122 * P, 2 * P, Blue);
    Frame(C, X - 132 * P, Y - 57 * P, 264 * P, 114 * P, P, Hex(TEXT("594795"), A));
    for (const int D : {-1, 1})
    {
        Fill(C, X + D * 95 * P - 19 * P, Y - 44 * P, 38 * P, 2 * P, Pink);
        Fill(C, X + D * 95 * P - 14 * P, Y - 40 * P, 28 * P, P, Blue);
    }
    Say(C, TEXT("ON ISLAND"), X, Y - 41 * P, 8 * P, Dim);
    Say(C, bTitle ? TEXT("QUIT GAME?") : TEXT("LEAVE CLUB?"), X, Y - 17 * P, 16 * P, Gold, .5f, 2 * P, Pink);
    for (int32 I = 0; I < 2; ++I)
    {
        const float Mid = X + (I ? 61 : -61) * P;
        Buttons[I] = FBox2D(FVector2D(Mid - 56 * P, Y + 3 * P), FVector2D(Mid + 56 * P, Y + 31 * P));
        if (bMoved && Buttons[I].IsInside(Mouse))
            Choice = I;
    }
    for (int32 I = 0; I < 2; ++I)
    {
        const auto& R = Buttons[I];
        const bool bSelected = Choice == I;
        Fill(C, R.Min.X, R.Min.Y, 112 * P, 28 * P, bSelected ? Pink : Hex(TEXT("25123f"), A));
        Frame(C, R.Min.X, R.Min.Y, 112 * P, 28 * P, P, bSelected ? Ink : Dim);
        const TCHAR* Caption =
            I ? (bTitle ? TEXT("QUIT") : TEXT("PICK A CLUB")) : (bTitle ? TEXT("STAY") : TEXT("KEEP PLAYING"));
        Say(C, Caption, R.GetCenter().X, Y + 18 * P, 8 * P, Ink, .5f, bSelected ? P : 0.f, Night);
        if (bSelected)
            Fill(C, R.Min.X + 6 * P, R.Max.Y, 100 * P, 2 * P, Gold);
    }
    Say(C, TEXT("ESC  BACK    ENTER  SELECT"), X, Y + 45 * P, 8 * P, Dim);
    if (Lines)
        Tile(C, Lines.Get(), X - 136 * P, Y - 61 * P, 272 * P, 122 * P, FVector2D(0, 0), FVector2D(1, 61),
             FLinearColor(1, 1, 1, .17f * A));
}
