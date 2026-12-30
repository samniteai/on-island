// Who in the crowd says what, and when. The sound of it is in BoothTalk.h
#include "BoothTalk.h"
#include "BoothCrowd.h"
#include "BoothMenu.h"
#include "BoothShots.h"
#include "BoothDeck.h"
#include "BoothIntro.h"
#include "BoothVenues.h"
#include "IslandCore.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"

void ABoothCrowd::LoadTalk()
{
    FBoothTalk& T = Voice->Talk;
    const FString Folder = ABoothDeck::ShipDir() / TEXT("sound/dialogue"),
                  Club = UGameplayStatics::GetCurrentLevelName(this);
    T.Club = FBoothAcoustics::Venue(FBoothVenues::Here(this));
    FBoothDip::Want = 0;

    // from the new take. Loft has exactly this one voice, even if other
    // venue files are present. Its room has the short low-roof reflections.
    TArray<FString> Rows, Own, Extra;
    FFileHelper::LoadFileToStringArray(Rows, *(Folder / TEXT("dialogue.txt")));
    if (Club != TEXT("Loft"))
        FFileHelper::LoadFileToStringArray(Own, *(Folder / TEXT("venue_") + Club + TEXT(".txt")));
    if (Club == TEXT("Hillside"))
        T.Is.Reverb = .70f;
    if (Club == TEXT("Loft"))
        T.Is.Reverb = .54f;
    Rows.Append(Own);
    for (const FString& Row : Rows)
    {
        FString Name, Value;
        if (Row.Split(TEXT(" "), &Name, &Value))
            if (float* N = T.Is.Find(Name))
                *N = FCString::Atof(*Value);
    }
    if (FTalkOrder::IncludesNeck(Club))
    {
        FFileHelper::LoadFileToStringArray(Extra, *(Folder / TEXT("neck.txt")));
        for (const FString& Row : Extra)
            if (Row.StartsWith(TEXT("line Neck | neck.wav |")))
                Own.Add(Row);
    }
    const float Often = FMath::Max(.01f, T.Is.HowOften);
    T.Is.GapMin /= Often;
    T.Is.GapMax /= Often;
    T.Is.Most *= Often;
    for (const FString& Row : Own)
    {
        TArray<FString> P;
        if (!Row.StartsWith(TEXT("line ")) || Row.Mid(5).ParseIntoArray(P, TEXT("|"), false) < 7)
            continue;
        for (FString& S : P)
            S.TrimStartAndEndInline();
        FBoothSong W;
        FString E;
        if (!W.LoadWav(Folder / P[1], E) || W.Channels != 1)
        {
            UE_LOG(LogBooth, Warning, TEXT("Talk: %s can't be used. %s"), *P[1], *E);
            continue;
        }
        FTalkLine L;
        L.Name = P[0];
        L.bWoman = P[2] == TEXT("w");
        L.After = P[3];
        L.Trim = FCString::Atof(*P[5]);
        L.Weight = FCString::Atof(*P[6]);
        TArray<FString> W2;
        P[4].ParseIntoArrayWS(W2);
        L.By = W2.Num() ? W2[0] : TEXT("any");
        if (W2.Num() > 3)
            L.At = FVector(FCString::Atod(*W2[1]), FCString::Atod(*W2[2]), FCString::Atod(*W2[3]));
        if (W2.Num() > 4)
            L.Reach = FCString::Atof(*W2[4]);
        if (P.Num() > 7)
            L.Mood = FCString::Atoi(*P[7]);
        L.bLoud = P.Num() > 8 && P[8] == TEXT("loud");
        L.Seconds = float(W.Pcm.Num()) / W.SampleRate;
        L.Clip = T.Clips.Num();
        FBoothTalk::FClip& C = T.Clips.AddDefaulted_GetRef();
        C.Pcm = MoveTemp(W.Pcm);
        C.Hz = W.SampleRate;
        {
            FBoothBand B;
            TArray<float> P20;
            TArray<float> A20;
            float Sum = 0, Wide = 0, WasAll = 0, Top = 0;
            int32 N = 0;
            const int32 Block = C.Hz / 10;
            float Was = 0;
            for (int32 I = 0; I < C.Pcm.Num(); ++I)
            {
                const float V = C.Pcm[I] / 32768.f;
                B.Power = B.All = 0;
                B.Add(V, V, C.Hz);
                WasAll += B.All * 1.5f * C.Hz;
                Was += B.Power * 1.5f * C.Hz;
                if (++N == Block)
                {
                    P20.Add(Was / N);
                    A20.Add(WasAll / N);
                    WasAll = 0;
                    Top = FMath::Max(Top, Was / N);
                    Was = 0;
                    N = 0;
                }
            }
            int32 K = 0;
            for (int32 I = 0; I < P20.Num(); ++I)
                if (P20[I] > Top * .02f)
                {
                    Sum += P20[I];
                    Wide += A20[I];
                    ++K;
                }
            C.Full = FMath::Sqrt(Wide / FMath::Max(1, K));
            C.Band = FMath::Sqrt(Sum / FMath::Max(1, K));
        }
        Chat.Lines.Add(L); // pauses don't count
    }
    Chat.Start(T.Is, int32(FDateTime::Now().GetTicks() ^ (int64(FPlatformTime::Cycles64()) * 2654435761)));
    UE_LOG(LogBooth, Display, TEXT("Talk: %d lines in %s"), Chat.Lines.Num(), *Club);
    Chat.Side = Chat.Dice.RandRange(0, 1) ? 1 : -1;
    const bool bTable = Club == TEXT("IslandCore");
    const auto FindLine = [&](const TCHAR* Name) {
        return Chat.Lines.IndexOfByPredicate([&](const FTalkLine& L) { return L.Name == Name; });
    };
    Chat.Cue = FindLine(bTable ? TEXT("11") : TEXT("Two phones 1"));
    Chat.Reply = FindLine(bTable ? TEXT("5") : TEXT("Two phones 2"));
    TArray<FString> Captions;
    FFileHelper::LoadFileToStringArray(Captions, *(Folder / TEXT("captions.txt")));
    for (const FString& Row : Extra)
        if (Row.StartsWith(TEXT("Neck|")))
            Captions.Add(Row);
    for (const FString& Row : Captions)
    {
        TArray<FString> P;
        if (Row.StartsWith(TEXT("#")) || Row.ParseIntoArray(P, TEXT("|"), false) != 3)
            continue;
        const int32 I = FindLine(*P[0]);
        if (I >= 0)
            Chat.Lines[I].Cues.Add(FTalkCue{FCString::Atof(*P[1]), P[2]});
    }
}

bool ABoothCrowd::Caption(FString& Text, float& Alpha) const
{
    const FBoothTalk& T = Voice->Talk;
    if (!T.Talking() || !Chat.Lines.IsValidIndex(Chat.Line) || T.Is.Subtitles <= 0)
        return false;
    const float Sec = T.AudibleSeconds.load();
    const FTalkLine& L = Chat.Lines[Chat.Line];
    for (int32 I = L.Cues.Num() - 1; I >= 0; --I)
    {
        if (Sec < L.Cues[I].Start)
            continue;
        Text = L.Cues[I].Words;
        Alpha = FMath::Clamp(T.Is.Subtitles, 0.f, 1.f) * FMath::SmoothStep(0.f, .10f, Sec) *
                FMath::SmoothStep(0.f, .15f, L.Seconds - Sec);
        return Alpha > .005f;
    }
    return false;
}

// Guests fill both rear quarters of the booth. Pick a real mouth on the
// intended side at the start of each line, then leave it fixed in the room.
// A turn of the head should move the sound across the ears, not drag it along.
int32 ABoothCrowd::Speaker(const FTalkLine& L, int32 First)
{
    const FBooth8D::FHead Head;
    const FVector Booth(-52, 0, 168);
    const bool bAtDecks = FVector::Dist2D(FVector(Head.At), Booth) < 175.;
    const FVector Ear = bAtDecks ? FVector(Head.At) : Booth;
    const FVector Ahead = bAtDecks ? FVector(Head.Ahead).GetSafeNormal2D() : FVector::ForwardVector;
    const FVector Right(-Ahead.Y, Ahead.X, 0);
    const int32 Side = First >= 0 ? -Chat.Side : Chat.Side;
    const FVector Want = Ear - Ahead * 270. + Right * (Side * 165.);
    int32 Best = INDEX_NONE;
    double Least = MAX_dbl;
    for (int32 I = 0; I < People.Num(); ++I)
    {
        const FPerson& P = People[I];
        if (I == First || P.bFan || P.bGuestA || P.bTwoPhones || P.bGuard || P.bGuestF || P.bGuestD || I == Filmer ||
            !Looks.IsValidIndex(P.Look) || Looks[P.Look].Face == TEXT("GuestC") || Looks[P.Look].bWoman != L.bWoman)
            continue;
        const FVector At = Mouth(P);
        if (At.X > -30 || FVector::Dist2D(At, Booth) > 615. || P.Home.Z > 65 || P.Home.Z < -40)
            continue;
        const FVector Delta = At - Ear;
        const double Distance = Delta.Size2D();
        if (Distance < 95.)
            continue;
        const double Back = -(Ahead | Delta) / Distance;
        const double Across = Side * (Right | Delta) / Distance;
        double Bad = FVector::Dist(At, Want);
        Bad += 1100. * FMath::Max(0., .65 - Back) + 1150. * FMath::Max(0., .36 - Across);
        // Use the venue's casting mark to break ties in the same quarter.
        if (L.By == TEXT("near"))
            Bad += .12 * FVector::Dist(At, L.At);
        if (Bad < Least)
        {
            Least = Bad;
            Best = I;
        }
    }
    return Best;
}

static float GazePause(FTalkOrder& Order, int32 Cue)
{
    return Order.Lines[Cue].Name == TEXT("11") ? Order.Dice.FRandRange(1.5f, 2.6f) : .52f;
}

void ABoothCrowd::LookForTalk(float Dt)
{
    if (Chat.bSeen || Chat.Cue < 0 || Chat.Reply < 0)
        return;
    if (Chat.Target < 0)
    {
        const bool bTable = Chat.Lines[Chat.Cue].Name == TEXT("11");
        Chat.Target = People.IndexOfByPredicate([&](const FPerson& P) { return bTable ? P.bGuestF : P.bTwoPhones; });
        if (Chat.Target < 0)
            return;
    }
    const FBoothMenu* Menu = ABoothHud::Menu(this);
    if (Menu && Menu->Pointing())
    {
        Chat.Focus = 0;
        return;
    }
    const FBooth8D::FHead Head;
    const FPerson& P = People[Chat.Target];
    // Include the face and upper chest so a close look at the phones counts.
    const FVector Delta = Mouth(P) - FVector(Head.At);
    const FVector Aim(Head.Ahead);
    const double Forward = Aim | Delta;
    const FVector Offset = Delta - Aim * Forward;
    const bool bFocused = Forward > 30 && Forward < 425 && Offset.Size2D() < 21. + .059 * Forward &&
                          Offset.Z > -20. - .05 * Forward && Offset.Z < 56. + .05 * Forward;
    Chat.Focus = bFocused ? Chat.Focus + FMath::Min(Dt, .075f) : 0;
    if (Chat.Focus < .32f)
        return;
    Chat.bSeen = true;
    // If the shuffled line got there first, let it finish. Guest F's
    // ambient response is different, even if it has already started.
    if (Chat.Last == Chat.Cue && (Voice->Talk.Talking() || Chat.Answer >= 0 || Chat.Quiet < Voice->Talk.Is.GapMin))
    {
        if (Chat.Line != Chat.Reply)
        {
            Chat.Answer = Chat.Reply;
            Chat.Quiet = 0;
            Chat.Pause = GazePause(Chat, Chat.Cue);
        }
        Chat.bProtected = true;
        return;
    }
    Chat.bPending = true;
}

FVector ABoothCrowd::Mouth(const FPerson& P)
{
    return P.Home + FVector(P.Off, 158 * P.Scale);
}

bool ABoothCrowd::Say(int32 Line, int32 Who)
{
    const FTalkLine& L = Chat.Lines[Line];
    const bool bNobody = L.By == TEXT("at");
    if (!bNobody && !People.IsValidIndex(Who))
        return false;
    FVector At = bNobody ? L.At : Mouth(People[Who]);
    Chat.VoiceOffset = FVector::ZeroVector;
    const FBooth8D::FHead Head;
    if (!bNobody && FVector::Dist2D(FVector(Head.At), FVector(-52, 0, 168)) < 175.)
    {
        // If that quarter only has a guest right beside the player,
        // place the voice one row back. Latch once so turning or walking
        // past the speaker still works throughout the line.
        const FVector Facing = FVector(Head.Ahead).GetSafeNormal2D();
        const FVector Side = FVector(-Facing.Y, Facing.X, 0) * Chat.Side;
        const FVector Offset = At - FVector(Head.At);
        const FVector Delta = Offset.GetSafeNormal2D();
        if (Offset.Size2D() < 210. || (Facing | Delta) > -.56 || (Side | Delta) < .28)
        {
            const FVector Edge = FVector(Head.At) - Facing * 242. + Side * 149.;
            Chat.VoiceOffset = FVector(Edge.X - At.X, Edge.Y - At.Y, 0);
            At += Chat.VoiceOffset;
        }
    }
    FBoothTalk& T = Voice->Talk;
    T.X = At.X;
    T.Y = At.Y;
    T.Z = At.Z;
    T.Trim = FMath::Pow(10.f, (L.Trim + T.Is.LinesDb) / 20);
    T.AudibleSeconds = -1;
    Chat.Side *= -1;
    T.Clip = L.Clip;
    T.Ask = T.Ask + 1;
    Chat.Who = Who;
    Chat.Line = Line;
    Chat.Since = 0;
#if !UE_BUILD_SHIPPING
    const FVector D = At - FVector(FBooth8D::X, FBooth8D::Y, FBooth8D::Z);
    const ABoothDeck* B = ABoothDeck::Get(this);
    const FSongMoment M = B ? B->Now() : FSongMoment();
    UE_LOG(
        LogBooth, Display,
        TEXT(
            "Talk: \"%s\" person %d %s at %.0f %.0f %.0f, %.0f cm away, %.0f degrees to the right, %.1f s long, %.1f beats after a drop, %.1f before one"),
        *L.Name, Who,
        Who < 0                          ? TEXT("-")
        : Looks[People[Who].Look].bWoman ? TEXT("w")
                                         : TEXT("m"),
        At.X, At.Y, At.Z, D.Size(),
        FRotator::NormalizeAxis(D.Rotation().Yaw - FMath::RadiansToDegrees(FBooth8D::Yaw.load())), L.Seconds,
        M.BeatsSinceDrop, M.BeatsToDrop);
#endif
    return true;
}

void ABoothCrowd::Chatter(const FSongMoment& M, float Dt)
{
    const ABoothDeck* B = ABoothDeck::Get(this);
    FBoothTalk& T = Voice->Talk;
    const FTalkNumbers& Is = T.Is;
    if (!B || !Chat.Lines.Num())
        return;
    T.Turned = B->Audio->Volume * B->Audio->Master;
    const ABoothIntro* In = ABoothIntro::Get(this);
    const bool bIn = !(In && In->bShowing) && FBoothVenues::Arriving < 0;
    if (!bIn || Is.On <= 0)
    {
        if (In && In->bFlying)
            Chat.Flight += Dt;
        if (T.Talking())
            ++T.Cut;
        Chat.Answer = INDEX_NONE;
        Chat.bPending = false;
        FBoothDip::Want = 0;
        return;
    }
    // Include a played fly-in in the minute, exclude any time on the title.
    if (Chat.Flight > 0)
    {
        Chat.Entered = FMath::Min(20.f, Chat.Flight);
        Chat.Flight = 0;
        Chat.Clock = Chat.Dice.FRandRange(FMath::Min(Is.FirstMax, Is.FirstMin + Chat.Entered), Is.FirstMax);
    }
    Chat.Since += Dt;
    Chat.Entered += Dt;
    Chat.Dropped += Dt;
    LookForTalk(Dt);
    if (const int32 D = Voice->Drops; D != Chat.SeenDrop)
    {
        Chat.SeenDrop = D;
        Chat.Dropped = 0;
        if (!Chat.bProtected)
        {
            Chat.Answer = INDEX_NONE;
            ++T.Cut;
        }
    }
    FBoothDip::Want = T.Talking() ? 1 - FMath::Pow(10.f, -Is.MusicDip / 20) : 0.f;
    if (T.Talking())
    {
        const FVector At = Chat.Who < 0 ? Chat.Lines[Chat.Line].At : Mouth(People[Chat.Who]) + Chat.VoiceOffset;
        T.X = At.X;
        T.Y = At.Y;
        T.Z = At.Z;
        Chat.Quiet = 0;
        return;
    }
    Chat.Quiet += Dt;
    if (Chat.Answer >= 0)
    {
        if (Chat.Quiet < Chat.Pause)
            return;
        const int32 A = Chat.Answer;
        Chat.Answer = INDEX_NONE;
        Say(A, Speaker(Chat.Lines[A]));
        return;
    }
    Chat.bProtected = false;
    const double Now = FPlatformTime::Seconds();
    Chat.Turns.RemoveAll([&](double T0) { return Now - T0 > 180; });
    const auto Who = [&](int32 I) {
        return Chat.Lines[I].By == TEXT("at") ? INDEX_NONE : Speaker(Chat.Lines[I]);
    };
    if (Chat.Force >= 0)
    {
        const int32 I = Chat.Force;
        Chat.Force = INDEX_NONE;
        Chat.Clock = Is.GapMin;
        Say(I, Who(I));
        return;
    }
    if (Chat.SoloDone())
        return;
    // An intentional look cuts the wait, never a sentence. Reserve enough of
    // the opening minute for the random turn even when a guest catches your eye.
    const bool bRoomForCue =
        !Chat.bFirst || !Chat.bPending ||
        Chat.Entered + Chat.Lines[Chat.Cue].Seconds + Chat.Lines[Chat.Reply].Seconds + 4 < Is.FirstMax;
    if (Chat.bPending && bRoomForCue && Chat.Quiet >= .45f)
    {
        if (Say(Chat.Cue, Who(Chat.Cue)))
        {
            Chat.bPending = false;
            Chat.bProtected = true;
            Chat.Answer = Chat.Reply;
            Chat.Pause = GazePause(Chat, Chat.Cue);
            Chat.Bag.Remove(Chat.Cue);
            Chat.Last = Chat.Cue;
            Chat.Turns.Add(Now);
            if (!Chat.bFirst)
                Chat.Clock = Chat.Dice.FRandRange(Is.GapMin, Is.GapMax);
            else
                Chat.Clock = FMath::Min(
                    Is.FirstMax - 1.f, FMath::Max(Chat.Clock, Chat.Entered + Chat.Lines[Chat.Cue].Seconds +
                                                                  Chat.Lines[Chat.Reply].Seconds + Chat.Pause + 4));
            return;
        }
    }
    if (Chat.bFirst)
    {
        if (Chat.Entered < Chat.Clock && bRoomForCue)
            return;
    }
    else if ((Chat.Clock -= Dt) > 0 || Chat.Turns.Num() >= FMath::Max(1, FMath::RoundToInt32(Is.Most)))
        return;
    const bool bMusic = M.bPlaying && !B->Audio->bMute;
    const float PerSec = B->Song ? FMath::Max(.8f, B->Song->Bpm / 60 * B->Audio->Deck[B->Audio->Lead].Speed) : 2.f;
    const float Due = (M.BeatsToDrop - M.Ahead) / PerSec;
    Chat.Waited += Dt;
    const bool bDeadline = Chat.DueNow(Is, Chat.bFirst, Chat.Entered) || !bRoomForCue;
    if (bMusic && !bDeadline &&
        (Chat.Dropped < Is.AfterDrop || (M.BeatsSinceDrop + M.Ahead) / PerSec < Is.AfterDrop ||
         M.Part == ESongPart::Build || (M.Part == ESongPart::Breakdown && Chat.Waited < Is.BreakWait) ||
         (B->Audio->Running(0) && B->Audio->Running(1) && Chat.Waited < Is.MixWait)))
        return;
    int32 Speaks = INDEX_NONE, Second = INDEX_NONE;
    float Pause = 0;
    const int32 I = Chat.Pick(Is, [&](int32 L, int32 S, float P, float Long) {
        if (bMusic && !bDeadline && Due > 0 && Due < Long + Is.BeforeDrop)
            return false;
        if (Chat.bPending && L == Chat.Cue && Chat.Bag.Num() > 1)
            return false;
        Speaks = Who(L);
        if (Speaks < 0 && Chat.Lines[L].By != TEXT("at"))
            return false;
        if (S >= 0 && Speaker(Chat.Lines[S], Speaks) < 0)
            return false;
        Second = S;
        Pause = P;
        return true;
    });
    if (I < 0)
        return;
    if (I == Chat.Cue && Chat.bPending)
    {
        Chat.bPending = false;
        Second = Chat.Reply;
        Pause = GazePause(Chat, I);
    }
    Chat.bProtected = Chat.bFirst || Second >= 0 || bDeadline;
    Chat.bFirst = false;
    Chat.Turns.Add(Now);
    Say(I, Speaks);
    Chat.Answer = Second;
    Chat.Pause = Pause;
}

#if !UE_BUILD_SHIPPING
#include "AudioDevice.h"
#include "ISubmixBufferListener.h"
#include "Sound/SoundSubmix.h"
#include "Containers/Ticker.h"
#include "Misc/Paths.h"

void ABoothCrowd::WritePeople()
{
    int32 Before = INDEX_NONE;
    const FVector Ear(FBooth8D::X, FBooth8D::Y, FBooth8D::Z);
    for (const FTalkLine& L : Chat.Lines)
    {
        const int32 W = Speaker(L, L.After.IsEmpty() ? INDEX_NONE : Before);
        Before = W;
        if (W < 0)
        {
            UE_LOG(LogBooth, Warning, TEXT("Who: \"%s\" NOBODY"), *L.Name);
            continue;
        }
        const FPerson& P = People[W];
        const FVector D = Mouth(P) - Ear;
        UE_LOG(
            LogBooth, Display,
            TEXT(
                "Who: \"%s\" %s | %s %d at %.0f %.0f %.0f, %.0f cm from the spot, %.0f cm from the ear, %.0f degrees"),
            *L.Name, *L.By, Looks[P.Look].bWoman ? TEXT("w") : TEXT("m"), W, P.Home.X, P.Home.Y, P.Home.Z,
            L.By == TEXT("near") ? FVector::Dist(P.Home, L.At) : 0., D.Size(), D.Rotation().Yaw);
    }
    FString R = TEXT("id,sex,x,y,z,where,name\n");
    for (int32 I = 0; I < People.Num(); ++I)
    {
        const FPerson& P = People[I];
        R += FString::Printf(TEXT("%d,%s,%.0f,%.0f,%.0f,%s,%s\n"), I, Looks[P.Look].bWoman ? TEXT("w") : TEXT("m"),
                             P.Home.X, P.Home.Y, P.Home.Z,
                             P.bTwoPhones          ? TEXT("twophones")
                             : P.bGuard            ? TEXT("guard")
                             : P.bGuestF || P.bGuestD ? TEXT("special")
                             : P.bMoves            ? TEXT("makes way")
                                                   : TEXT(""),
                             *Looks[P.Look].Face.ToString());
    }
    FFileHelper::SaveStringToFile(R, *(FPaths::ProjectSavedDir() / TEXT("Hear/people_") +
                                       UGameplayStatics::GetCurrentLevelName(this) + TEXT(".csv")));
}

static ABoothCrowd* TheCrowd(UWorld* W)
{
    TActorIterator<ABoothCrowd> C(W);
    return C ? *C : nullptr;
}

/** Booth.TalkSim: this club's order and timing, by the same code as in the game, for many starts of 40 minutes with
 * made-up songs (a drop every 45 to 110 s, 15 s of build-up before it, a mix now and then). */
void ABoothCrowd::Simulate(int32 Starts)
{
    const FTalkNumbers& Is = Voice->Talk.Is;
    if (!Chat.Lines.Num())
        return;
    TSet<FString> Orders;
    int32 Most3 = 0, Repeats = 0, Broken = 0, All = 0, Hist[8] = {}, Windows = 0, FirstRoundBad = 0;
    double GapSum = 0, GapLow = 1e9, GapTop = 0, FirstLow = 1e9, FirstTop = 0;
    TMap<FString, int32> Heads;
    FString Shown;
    for (int32 N = 0; N < Starts; ++N)
    {
        FTalkOrder O;
        O.Lines = Chat.Lines;
        O.Start(Is, int32(FDateTime::Now().GetTicks() ^ (int64(FPlatformTime::Cycles64()) * 2654435761)));
        FRandomStream Song(N * 7919 + 1);
        double Drop = Song.FRandRange(10, 90), Was = -1000, Mix = -1, End = 0;
        TArray<double> At;
        TArray<int32> Seq;
        for (double T = 0; T < 2400 && !O.SoloDone(); T += .1)
        {
            if (T >= Drop)
            {
                Was = Drop;
                Drop += Song.FRandRange(45, 110);
                if (Song.FRand() < .35f)
                    Mix = T + 40;
            }
            if (T < End || (At.IsEmpty() ? T < O.Clock : (O.Clock -= .1f) > 0))
                continue;
            int32 In3 = 0;
            for (const double A : At)
                In3 += T - A <= 180;
            if (In3 >= Is.Most)
                continue;
            O.Waited += .1f;
            const bool bDeadline = O.DueNow(Is, At.IsEmpty(), T);
            if (!bDeadline &&
                (T - Was < Is.AfterDrop || Drop - T < 15 || (Drop - T < 36 && O.Waited < Is.BreakWait) ||
                 (Mix > 0 && T > Mix - 30 && T < Mix && O.Waited < Is.MixWait)))
                continue;
            float Long = 0;
            const int32 I = O.Pick(Is, [&](int32, int32, float, float L) {
                Long = L;
                return bDeadline || Drop - T > L + Is.BeforeDrop;
            });
            if (I < 0)
            {
                O.Clock = .5f;
                continue;
            }
            if (At.Num())
            {
                const double G = T - End;
                GapSum += G;
                GapLow = FMath::Min(GapLow, G);
                GapTop = FMath::Max(GapTop, G);
                ++All;
            }
            else
            {
                FirstLow = FMath::Min(FirstLow, T);
                FirstTop = FMath::Max(FirstTop, T);
            }
            if (Seq.Num() && Seq.Last() == I)
                ++Repeats;
            At.Add(T);
            Seq.Add(I);
            End = T + Long;
        }
        FString First;
        TSet<int32> Seen;
        for (const int32 I : Seq)
        {
            if (Seen.Contains(I))
                break;
            Seen.Add(I);
            First += Chat.Lines[I].Name + TEXT(", ");
        }
        Orders.Add(First);
        if (N < 4)
            Shown += TEXT("\n    ") + First;
        Heads.FindOrAdd(Chat.Lines[Seq[0]].Name)++;
        for (const FTalkLine& L : Chat.Lines)
            if (L.After.IsEmpty() && L.Weight >= 1 && !Seen.Contains(int32(&L - Chat.Lines.GetData())))
                ++FirstRoundBad;
        for (const double A : At)
        {
            int32 C = 0;
            for (const double Q : At)
                C += Q >= A && Q < A + 180;
            Most3 = FMath::Max(Most3, C);
        }
        for (double W = 0; W + 240 <= 2400; W += 60)
        {
            int32 C = 0;
            for (const double A : At)
                C += A >= W && A < W + 240;
            Hist[FMath::Min(C, 7)]++;
            ++Windows;
        }
    }
    FString H;
    for (int32 K = 0; K < 8; ++K)
        if (Hist[K])
            H += FString::Printf(TEXT(" %d: %.0f%%"), K, 100.f * Hist[K] / Windows);
    FString Who;
    for (const auto& P : Heads)
        Who += FString::Printf(TEXT(" %s %d"), *P.Key, P.Value);
    double Mean = 0;
    for (int32 K = 0; K < 8; ++K)
        Mean += double(K) * Hist[K] / Windows;
    UE_LOG(
        LogBooth, Display,
        TEXT(
            "TalkSim %s: %d starts of 40 min. Turns in 4 minutes: %.2f on average (%s ). Most in any 3 min: %d. Gap end to start: %.0f to %.0f s, %.0f on average. First after %.0f to %.0f s. Same turn twice in a row: %d. Rounds with a line missing: %d. Different first rounds: %d. Starts with:%s. First four:%s"),
        *UGameplayStatics::GetCurrentLevelName(this), Starts, Mean, *H, Most3, GapLow, GapTop,
        GapSum / FMath::Max(1, All), FirstLow, FirstTop, Repeats, FirstRoundBad, Orders.Num(), *Who, *Shown);
}

void ABoothCrowd::Tell(const FString& Name)
{
    if (Name.IsEmpty())
    {
        Chat.Clock = 0;
        return;
    }
    const int32 I = Chat.Lines.IndexOfByPredicate([&](const FTalkLine& L) { return L.Name == Name; });
    if (I < 0)
    {
        UE_LOG(LogBooth, Warning, TEXT("Talk: nobody says \"%s\" here"), *Name);
        return;
    }
    Chat.Force = I;
    Chat.Clock = 0;
}

static FAutoConsoleCommandWithWorldAndArgs GSay(
    TEXT("Booth.Say"),
    TEXT(
        "Booth.Say line name: somebody says it now, if this club has it. Without a name: whoever is next, as soon as the rules allow"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
        if (ABoothCrowd* C = TheCrowd(W))
            C->Tell(FString::Join(A, TEXT(" ")));
    }));
static FAutoConsoleCommandWithWorldAndArgs GSim(
    TEXT("Booth.TalkSim"), TEXT("Order and timing of the lines for this many starts"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
        if (ABoothCrowd* C = TheCrowd(W))
            C->Simulate(A.Num() ? FCString::Atoi(*A[0]) : 500);
    }));
static FAutoConsoleCommandWithWorldAndArgs GPeople(
    TEXT("Booth.People"), TEXT("Writes down where everybody stands, Saved/Hear"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W) {
        if (ABoothCrowd* C = TheCrowd(W))
            C->WritePeople();
    }));
static FAutoConsoleCommandWithWorldAndArgs GTalkSet(
    TEXT("Booth.Talk"), TEXT("Booth.Talk name value: tries a setting of dialogue.txt, until you quit"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
        ABoothCrowd* C = TheCrowd(W);
        if (!C || A.Num() < 2)
            return;
        float* N = C->Voice->Talk.Is.Find(A[0]);
        if (N)
            *N = FCString::Atof(*A[1]);
        UE_LOG(LogBooth, Display, TEXT("Talk: %s %s"), *A[0], N ? *A[1] : TEXT("is not a setting"));
    }));
#endif
