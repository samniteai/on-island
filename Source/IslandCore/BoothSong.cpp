#include "BoothSong.h"
#if PLATFORM_MAC || PLATFORM_WINDOWS
#include "IslandLibrary.h"
#include "IslandAudio.h"
#include "IslandTempo.h"
#endif
#include "BoothArc.h"
#include "BoothPattern.h"
#include "BoothDeck.h"
#include "IslandCore.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Serialization/Archive.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Algo/BinarySearch.h"
static bool LoadCancelled()
{
#if PLATFORM_MAC
    return IslandAudio::FLoadQueue::Cancelled();
#else
    return false;
#endif
}

static ESongPart PartFrom(const FString& Kind)
{
    if (Kind == TEXT("intro"))
        return ESongPart::Intro;
    if (Kind == TEXT("up"))
        return ESongPart::Build;
    if (Kind == TEXT("down") || Kind == TEXT("bridge"))
        return ESongPart::Breakdown;
    if (Kind == TEXT("chorus"))
        return ESongPart::Drop;
    if (Kind == TEXT("outro"))
        return ESongPart::Outro;
    return ESongPart::Groove;
}

TSharedPtr<FBoothSong> FBoothSong::Load(const FString& JsonPath, FString& Error, bool bWithAudio)
{
    FString Text;
    TSharedPtr<FJsonObject> J;
    const bool bBundled = ABoothDeck::IsOpeningFile(JsonPath);
    bool bLocal = false;
#if PLATFORM_MAC || PLATFORM_WINDOWS
    const FString LocalId = FPaths::GetBaseFilename(JsonPath);
    if (!bBundled && LocalId.Len() == 19 && LocalId.StartsWith(TEXT("7")) && ABoothDeck::MakerRoot().IsEmpty())
    {
        const auto Data = IslandLibrary::Track(TCHAR_TO_UTF8(*ABoothDeck::DataDir()), TCHAR_TO_UTF8(*LocalId));
        if (Data.empty())
        {
            Error = TEXT("track no longer in this collection");
            return nullptr;
        }
        Text = UTF8_TO_TCHAR(Data.c_str());
        bLocal = true;
    }
#endif
    if (!bLocal && !FFileHelper::LoadFileToString(Text, *JsonPath))
    {
        Error = TEXT("can't read ") + JsonPath;
        return nullptr;
    }
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) || !J)
    {
        Error = TEXT("bad song data");
        return nullptr;
    }
    TSharedPtr<FBoothSong> S = MakeShared<FBoothSong>();
    S->bIncluded = bBundled;
    S->Id = J->GetStringField(TEXT("id"));
    S->Title = J->GetStringField(TEXT("title"));
    S->Artist = J->GetStringField(TEXT("artist"));
    S->Key = J->GetStringField(TEXT("key"));
    S->Bpm = J->GetNumberField(TEXT("bpm"));
    S->Seconds = J->GetNumberField(TEXT("seconds"));
    for (const TSharedPtr<FJsonValue>& V : J->GetArrayField(TEXT("beats")))
    {
        const TArray<TSharedPtr<FJsonValue>>& B = V->AsArray();
        if (B.Num() < 2)
            continue;
        S->BeatNumber.Add((uint8)B[0]->AsNumber());
        S->Beats.Add(B[1]->AsNumber());
    }
    const TSharedPtr<FJsonObject>* W;
    if (J->TryGetObjectField(TEXT("wave"), W))
    {
        S->WavePerSecond = (*W)->GetIntegerField(TEXT("per_second"));
        FBase64::Decode((*W)->GetStringField(TEXT("b64")), S->Wave);
    }
    const FString Beside = FPaths::ChangeExtension(
        JsonPath, TEXT("wav")); // songs that come with the game have their sound next to them
#if PLATFORM_MAC || PLATFORM_WINDOWS
    if (bWithAudio && bLocal)
    {
        std::vector<uint8_t> Columns;
        const FString File = J->GetStringField(TEXT("localFile"));
#if PLATFORM_MAC
        const auto Append = [](void* Out, const int16_t* Samples, size_t Count, size_t Reserve) -> const int16_t* {
            auto& PCM = *static_cast<TArray<int16>*>(Out);
            PCM.Reserve(int32(Reserve));
            PCM.Append(Samples, int32(Count));
            return PCM.GetData();
        };
        if (!IslandAudio::DecodeInto(TCHAR_TO_UTF8(*File), &S->Pcm, Append, Columns))
        {
            Error = TEXT("local audio offline, unsupported, or longer than 30 minutes");
            return nullptr;
        }
#else
        std::vector<int16_t> Stereo;
        if (!IslandAudio::Decode(TCHAR_TO_UTF8(*File), Stereo, Columns))
        {
            Error = TEXT("local audio offline, unsupported, or longer than 30 minutes");
            return nullptr;
        }
        S->Pcm.Append(Stereo.data(), int32(Stereo.size()));
#endif
        if (LoadCancelled())
            return nullptr;
        S->Wave.Append(Columns.data(), int32(Columns.size()));
        const double Duration = double(S->Pcm.Num()) / 88200.;
        while (S->Beats.Num() && S->Beats.Last() >= Duration)
        {
            S->Beats.Pop(EAllowShrinking::No);
            S->BeatNumber.Pop(EAllowShrinking::No);
        }
        // Untagged local music is analysed only when this deck needs it.
        // Keep exported and variable grids intact, including their first beat.
        if (S->Beats.Num() < 2 && Duration > 1.)
        {
            const auto Estimate = IslandTempo::Estimate(S->Pcm.GetData(), S->Pcm.Num() / 2);
            const bool bTimed = Estimate.Bpm > 0.;
            S->bMeasuredTempo = bTimed;
            if (!(S->Bpm >= 30 && S->Bpm <= 350))
                S->Bpm = bTimed ? float(Estimate.Bpm) : 120.f;
            const double First = bTimed ? Estimate.Offset : 0.;
            const double Interval = 60. / S->Bpm;
            S->Beats.Reset();
            S->BeatNumber.Reset();
            for (int32 I = 0; First + I * Interval < Duration && I < 11000; ++I)
            {
                S->Beats.Add(First + I * Interval);
                S->BeatNumber.Add(uint8(1 + I % 4));
            }
        }
        if (S->Beats.Num() < 2)
        {
            Error = TEXT("no usable beat grid");
            return nullptr;
        }
    }
#endif
    if (bWithAudio && !bLocal)
    {
        FString Wav = Beside;
        if (!bBundled)
        {
            const FString Mine = ABoothDeck::CacheDir() / FPaths::GetBaseFilename(JsonPath) + TEXT(".wav");
            if (IFileManager::Get().FileExists(*Mine))
                Wav = Mine;
            else if (!IFileManager::Get().FileExists(*Beside))
                Wav = J->GetStringField(TEXT("audio"));
        }
        if (!S->LoadWav(Wav, Error))
            return nullptr;
    }
    if (bWithAudio)
    {
        S->Seconds = double(S->Pcm.Num() / S->Channels) / S->SampleRate;
        TArray<float> Loud;
        const int64 Block = int64(S->SampleRate * .4) * S->Channels;
        for (int64 A = 0; A + Block <= S->Pcm.Num(); A += Block)
        {
            double Sum = 0;
            int32 Count = 0;
            for (int64 K = A; K < A + Block; K += 7)
            {
                const float X = S->Pcm[K] / 32768.f;
                Sum += X * X;
                ++Count;
            }
            Loud.Add(Sum / FMath::Max(1, Count));
        }
        Loud.Sort();
        double Sum = 0;
        int32 Count = 0;
        for (int32 K = Loud.Num() / 2; K < Loud.Num() * 95 / 100; ++K)
        {
            Sum += Loud[K];
            ++Count;
        } // its fuller half, without the few loudest moments
        if (Count)
            S->Even = FMath::Clamp(
                FMath::Pow(10.f, (-9.f - 10 * FMath::LogX(10.f, float(Sum / Count) + 1e-9f)) / 20), .72f, 1.3f);
    }
    TArray<FSongPhrase> Labels;
    for (const TSharedPtr<FJsonValue>& V : J->GetArrayField(TEXT("phrases")))
    {
        const TSharedPtr<FJsonObject> P = V->AsObject();
        const double At = P->GetNumberField(TEXT("at"));
        if (Labels.Num())
            Labels.Last().End = At;
        Labels.Add({PartFrom(P->GetStringField(TEXT("kind"))), At, S->Seconds});
        if (S->Beats.Num())
        {
            int32 I = Algo::LowerBound(S->Beats, At);
            if (I >= S->Beats.Num() || (I > 0 && At - S->Beats[I - 1] <= S->Beats[I] - At))
                --I;
            S->Borders.AddUnique(I);
        }
    }
    if (LoadCancelled())
        return nullptr;
    S->FindArc();
    if (!S->Phrases.Num())
        S->PhrasesFromLabels(Labels);
    return S;
}

bool FBoothSong::LoadWav(const FString& Path, FString& Error)
{
    // The supplied theme, crowd and effects use plain PCM WAVs. Read their payload
    // into its final storage. Leave extended formats and other layouts to the chunk parser.
    {
        TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Path, FILEREAD_Silent));
        const int64 Size = Reader ? Reader->TotalSize() : 0;
        if (Size > 44 && Size <= MAX_int32 - 2)
        {
            uint8 H[44] = {};
            Reader->Serialize(H, sizeof(H));
            const auto Read16 = [&H](int32 I) {
                uint16 V;
                FMemory::Memcpy(&V, H + I, sizeof(V));
                return V;
            };
            const auto Read32 = [&H](int32 I) {
                uint32 V;
                FMemory::Memcpy(&V, H + I, sizeof(V));
                return V;
            };
            const int32 Ch = Read16(22);
            const uint32 Rate = Read32(24);
            const int32 Bytes = int32(Size - 44);
            if (!Reader->IsError() && !FMemory::Memcmp(H, "RIFF", 4) && Read32(4) == uint32(Size - 8) &&
                !FMemory::Memcmp(H + 8, "WAVEfmt ", 8) && Read32(16) == 16 && Read16(20) == 1 &&
                (Ch == 1 || Ch == 2) && Rate >= 8000 && Rate <= 384000 && Read16(34) == 16 &&
                Read16(32) == Ch * 2 && Read32(28) == Rate * uint32(Ch * 2) &&
                !FMemory::Memcmp(H + 36, "data", 4) && Read32(40) == uint32(Bytes) && Bytes % (2 * Ch) == 0)
            {
                Pcm.SetNumUninitialized(Bytes / 2);
                Reader->Serialize(Pcm.GetData(), Bytes);
                if (!Reader->Close() || Reader->IsError())
                {
                    Pcm.Empty();
                    Error = TEXT("no playable audio at ") + Path;
                    return false;
                }
                Channels = Ch;
                SampleRate = int32(Rate);
                return true;
            }
        }
    }
    TArray<uint8> F;
    if (!FFileHelper::LoadFileToArray(F, *Path) || F.Num() < 44 || FMemory::Memcmp(F.GetData(), "RIFF", 4))
    {
        Error = TEXT("no playable audio at ") + Path;
        return false;
    }
    auto U32 = [&](int64 O) {
        uint32 V;
        FMemory::Memcpy(&V, F.GetData() + O, 4);
        return V;
    };
    auto U16 = [&](int64 O) {
        uint16 V;
        FMemory::Memcpy(&V, F.GetData() + O, 2);
        return V;
    };
    int32 Bits = 0;
    for (int64 O = 12; O + 8 <= F.Num();)
    {
        const int64 N = U32(O + 4);
        if (!FMemory::Memcmp(F.GetData() + O, "fmt ", 4) && O + 24 <= F.Num())
        {
            Channels = U16(O + 10);
            SampleRate = U32(O + 12);
            Bits = U16(O + 22);
        }
        if (!FMemory::Memcmp(F.GetData() + O, "data", 4))
        {
            if (Bits != 16 || Channels < 1 || SampleRate < 8000)
            {
                Error = TEXT("audio is not 16-bit, or its sample rate is wrong");
                return false;
            }
            const int64 Bytes = FMath::Min<int64>(N, F.Num() - O - 8);
            Pcm.SetNumUninitialized(Bytes / 2 / Channels * Channels);
            FMemory::Memcpy(Pcm.GetData(), F.GetData() + O + 8, Pcm.Num() * sizeof(int16));
            return Pcm.Num() > 0;
        }
        O += 8 + N + (N & 1);
    }
    Error = TEXT("no audio in file");
    return false;
}

void FBoothSong::Column(int32 I, float& Low, float& Mid, float& High) const
{
    Low = Mid = High = 0;
    if (I < 0 || I * 3 + 2 >= Wave.Num())
        return;
    Low = Wave[I * 3] / 127.f;
    Mid = Wave[I * 3 + 1] / 127.f;
    High = Wave[I * 3 + 2] /
           127.f; // low, mid, high, whatever the "order" in the file says: checked against the audio of 68 songs
}

/** What rekordbox calls the parts, taken as it is. Its labels are often wrong for house, so this is only for a song
 * we can neither hear nor see. */
void FBoothSong::PhrasesFromLabels(const TArray<FSongPhrase>& Labels)
{
    BassIn = Beats.Num() ? Beats[0] : 0;
    MixOut = Seconds;
    if (!Labels.Num())
    {
        Phrases.Add({ESongPart::Groove, 0, Seconds});
        return;
    }
    const double PerBeat = Bpm > 0 ? 60.0 / Bpm : 0.48;
    for (const FSongPhrase& P : Labels)
        if (Phrases.Num() && Phrases.Last().Part == P.Part)
            Phrases.Last().End = P.End;
        else
            Phrases.Add(P); // rekordbox splits long sections; join them
    for (int32 I = 0; I < Phrases.Num(); ++I)
        if (Phrases[I].Part == ESongPart::Drop)
        {
            const double From = I ? Phrases[I - 1].Start : 0;
            Phrases[I].Size = .5f;
            Drops.Add(
                {From, From, Phrases[I].Start, Phrases[I].End, .5f, float((Phrases[I].Start - From) / PerBeat)});
        }
}

void FBoothSong::FindArc()
{
    const int32 N = Beats.Num();
    const bool bHear = Pcm.Num() > 0;
    if (N < 32 || (!bHear && Wave.Num() < 3 * WavePerSecond * 10))
        return;
    const std::vector<double> At(Beats.GetData(), Beats.GetData() + N);
    const std::vector<int> Edge(Borders.GetData(), Borders.GetData() + Borders.Num());
    const BoothArc::FArc R =
        BoothArc::Find(bHear ? BoothArc::Slices(Pcm.GetData(), Pcm.Num() / Channels, Channels, SampleRate, At)
                             : BoothArc::Slices(Wave.GetData(), Wave.Num() / 3, WavePerSecond, At),
                       BeatNumber[0], Edge);
    Plays.SetNumUninitialized(N);
    Full.SetNumUninitialized(N);
    for (int32 I = 0; I < N; ++I)
    {
        Plays[I] = R.Kick[I] | R.Bass[I] << 1;
        Full[I] = R.Energy[I];
    }
    const auto Sec = [&](int32 B) {
        return B >= N ? Seconds : Beats[FMath::Max(0, B)];
    };
    const auto Bar = [&](int32 B) {
        for (int32 K : {0, -1, 1, -2, 2})
            if (BeatNumber.IsValidIndex(B + K) && BeatNumber[B + K] == 1)
                return B + K;
        return B;
    }; // the nearest bar line
    const int32 In = R.BassIn < 0 ? 0 : Bar(R.BassIn),
                Out = R.MixOut < 0 || R.MixOut > N - 8 ? N : FMath::Max(In + 1, Bar(R.MixOut));
    BassIn = Sec(In);
    MixOut = Sec(Out);
    // the parts, in order: what isn't a break, a build-up or a drop is groove, before the first bassline intro,
    // after the last one outro
    const auto Put = [&](ESongPart Part, int32 From, int32 To, float Size = 0) {
        if (To <= From)
            return;
        if (Phrases.Num() && Phrases.Last().Part == Part && Part != ESongPart::Drop)
        {
            Phrases.Last().End = Sec(To);
            return;
        }
        Phrases.Add({Part, Phrases.Num() ? Sec(From) : 0, Sec(To), Size});
    };
    const auto Rest = [&](int32 From, int32 To) {
        Put(ESongPart::Intro, From, FMath::Min(To, In));
        Put(ESongPart::Groove, FMath::Max(From, In), FMath::Min(To, Out));
        Put(ESongPart::Outro, FMath::Max3(From, In, Out), To);
    };
    int32 Done = 0;
    for (const BoothArc::FDrop& D : R.Drops)
    {
        Rest(Done, D.Break);
        Put(D.Break < 8 ? ESongPart::Intro : ESongPart::Breakdown, D.Break,
            D.Build); // a song that starts without a kick is still in its intro
        Put(ESongPart::Build, D.Build, D.Beat);
        Put(ESongPart::Drop, D.Beat, D.End, D.Size);
        Done = D.End;
        Drops.Add({Sec(D.Break), Sec(D.Build), Sec(D.Beat), Sec(D.End), D.Size, float(D.Beat - D.Break)});
    }
    Rest(Done, N);
    if (Phrases.Num())
        Phrases.Last().End = Seconds;
    if (!LoadCancelled())
        FindPattern(R);
}

void FBoothSong::FindPattern(const BoothArc::FArc& Arc)
{
    const std::vector<double> At(Beats.GetData(), Beats.GetData() + Beats.Num());
    const std::vector<uint8_t> Number(BeatNumber.GetData(), BeatNumber.GetData() + BeatNumber.Num());
    BoothPattern::FEar Ear = Pcm.Num() ? BoothPattern::Listen(Pcm.GetData(), Pcm.Num() / Channels, Channels,
                                                              SampleRate, At, LoadCancelled)
                                       : BoothPattern::Listen(Wave.GetData(), Wave.Num() / 3, WavePerSecond, At);
    if (LoadCancelled())
        return;
    Notes = MakeShared<BoothPattern::FPattern>(BoothPattern::Find(Ear, Number, Arc));
}

/** Reads the notes at one moment. Beat: counted from the song's first beat, 0. Two binary searches a lane, nothing
 * is allocated, and nothing is remembered from the moment before. */
void FBoothSong::PatternAt(FSongMoment& M, double Beat) const
{
    if (!Notes)
        return;
    const BoothPattern::FPattern& P = *Notes;
    const auto Fill = [Beat](FSongLane& O, const BoothPattern::FLane& L) -> const BoothPattern::FPart* {
        const auto Pt = std::upper_bound(L.Parts.begin(), L.Parts.end(), Beat,
                                         [](double B, const BoothPattern::FPart& X) { return B < X.From; });
        if (Pt == L.Parts.begin() || Beat >= Pt[-1].To)
            return nullptr;
        const BoothPattern::FPart& Q = Pt[-1];
        const int32 I = int32(std::upper_bound(L.Notes.begin(), L.Notes.end(), Beat,
                                               [](double B, const BoothPattern::FNote& X) { return B < X.Beat; }) -
                              L.Notes.begin()) -
                        1,
                    Num = int32(L.Notes.size());
        O.Bars = Q.Bars;
        O.Steps = Q.Steps;
        O.Sure = Q.Sure;
        O.Since = float(Beat - Q.Since);
        const auto Hit = [&](FSongHit& H, int32 Back, int32 Next) {
            if (Back >= 0)
            {
                H.Strong = L.Notes[Back].Strong;
                H.Ago = float(Beat - L.Notes[Back].Beat);
            }
            if (Next >= 0 && Next < Num)
            {
                H.NextStrong = L.Notes[Next].Strong;
                H.Next = float(L.Notes[Next].Beat - Beat);
            }
        };
        Hit(O.All, I, I + 1);
        for (int32 K = 0; K < 2; ++K)
            Hit(K ? O.Two : O.Five, I >= 0 ? L.Notes[I].Back[K] : -1,
                I >= 0                       ? L.Notes[I].Next[K]
                : !Num                       ? -1
                : (L.Notes[0].Keep >> K & 1) ? 0
                                             : L.Notes[0].Next[K]);
        for (int32 K = 0; K < 4 && I - K >= 0; ++K)
        {
            const BoothPattern::FNote& N = L.Notes[I - K];
            O.Past[K].Strong = N.Strong;
            O.Past[K].Ago = float(Beat - N.Beat);
            O.Past[K].Step = N.Step;
        }
        if (I >= 0)
            O.Long = L.Notes[I].Long;
        return &Q;
    };
    FSongPattern& O = M.Play;
    const BoothPattern::FPart *K = Fill(O.Kick, P.Kick), *B = Fill(O.Bass, P.Bass), *H = Fill(O.Pluck, P.Pluck),
                              *C = Fill(O.Snare, P.Snare);
    if (const BoothPattern::FPart* R = Fill(O.Roll, P.Roll))
    {
        O.RollGo = FMath::Clamp(float((Beat - R->From) / FMath::Max(.5, R->To - R->From)), 0.f, 1.f);
        O.RollRate = R->Rate(P.Roll, Beat);
    }
    O.Busy = FMath::Clamp(.4f * FMath::Max(K ? K->Loud : 0.f, M.bKick ? .8f : 0.f) + .35f * (B ? B->Loud : 0.f) +
                              .2f * (H ? H->Loud : 0.f) + .1f * (C ? C->Loud : 0.f),
                          0.f, 1.f);
}

void FBoothSong::AddAccents(FBoothAccents& Out, double Time, float Speed, float Low, float Top, bool Calm) const
{
    if (Notes)
        Notes->Accents.Read(Out, Time, Speed, Low, Top, Calm);
}

FSongMoment FBoothSong::At(double T) const
{
    FSongMoment M;
    M.Seconds = T;
    int32 B = 0;
    float In = 0;
    if (Beats.Num() > 1)
    {
        B = FMath::Clamp(Algo::UpperBound(Beats, T) - 1, 0, Beats.Num() - 2);
        In = (T - Beats[B]) / FMath::Max(0.05, Beats[B + 1] - Beats[B]);
        M.Beat = B + (BeatNumber[0] + 3) % 4 + In;
        M.BeatInBar = BeatNumber[B];
        if (Full.IsValidIndex(B + 1) && T <= Beats.Last() + 1)
        {
            M.bKick = Plays[B] & 1;
            M.bBass = (Plays[B] & 2) != 0;
            const float Next = Full[B + 1];
            M.Energy = FMath::Abs(Next - Full[B]) > .12f ? Full[B]
                                                         : FMath::Lerp(Full[B], Next, FMath::Clamp(In, 0.f, 1.f));
        } // glides from beat to beat, but a drop is a step
    }
    if (Beats.Num() > 1)
        PatternAt(M, B + (T - Beats[B]) / FMath::Max(.05, Beats[B + 1] - Beats[B]));
    const double PerBeat = Bpm > 0 ? 60.0 / Bpm : 0.48;
    int32 Before = 0;
    for (const FSongPhrase& P : Phrases)
    {
        if (T >= P.Start && T < P.End)
        {
            M.Part = P.Part;
            M.PartProgress = (T - P.Start) / FMath::Max(0.1, P.End - P.Start);
            M.Look = Before + FMath::FloorToInt((T - P.Start) / PerBeat / 32 + .002);
        }
        Before += FMath::Max(1, FMath::RoundToInt((P.End - P.Start) / PerBeat / 32));
    }
    M.Drops = Drops.Num();
    const FDrop* Due = nullptr;
    for (int32 I = 0; I < Drops.Num(); ++I)
    {
        const FDrop& D = Drops[I];
        if (T >= D.Start)
            M.BeatsSinceDrop = (T - D.Start) / PerBeat;
        else if (!Due)
        {
            Due = &D;
            M.BeatsToDrop = (D.Start - T) / PerBeat;
        }
        if (!M.DropNumber && T < D.End)
        {
            M.DropNumber = I + 1;
            M.DropSize = D.Size;
            M.BreakBeats = D.Beats;
        } // the one that is playing, else the one that is coming
    }
    if (Due) // tension: a slow climb through the break, then the last 32 beats, slow at first and steeper with
             // every bar
    {
        const float To = M.BeatsToDrop, From = .35f * FMath::Clamp((Due->Beats - 32) / 32, 0.f, 1.f);
        const float K = FMath::Clamp((32 - To) / 31, 0.f, 1.f);
        M.Tension = To > 32 ? From * FMath::Clamp((Due->Beats - To) / FMath::Max(1.f, Due->Beats - 32), 0.f, 1.f)
                            : From + (1 - From) * (.6f * K + .4f * K * K);
    }
    const int32 C = T * WavePerSecond;
    float L, Mi, H;
    for (int32 I = C; I > C - 4; --I)
    {
        Column(I, L, Mi, H);
        M.Low = FMath::Max(M.Low, L);
        M.Mid = FMath::Max(M.Mid, Mi);
        M.High = FMath::Max(M.High, H);
    }
    switch (M.Part)
    {
    case ESongPart::Intro:
        M.Hype = 0.3f;
        break;
    case ESongPart::Groove:
        M.Hype = 0.5f;
        break;
    case ESongPart::Breakdown:
        M.Hype = 0.3f;
        break;
    case ESongPart::Build:
        M.Hype = 0.4f + 0.4f * M.PartProgress;
        break;
    case ESongPart::Drop:
        M.Hype = FMath::Lerp(1.f, 0.65f, FMath::Clamp((M.BeatsSinceDrop - 32) / 32, 0.f, 1.f));
        break;
    case ESongPart::Outro:
        M.Hype = 0.35f;
        break;
    }
    return M;
}
