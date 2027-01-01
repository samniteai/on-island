#include "BoothCarry.h"
#include "BoothCueAudio.h"
#include "BoothDeck.h"
#include "BoothVenues.h"
#include "IslandCore.h"
#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundWaveProcedural.h"

/** Lets this file into the sound engine's own rooms. */
struct FBoothCarrier
{
    UBoothAudio* Core = nullptr;
    USoundWaveProcedural* Wave = nullptr;
    UAudioComponent* Voice = nullptr;
    TSharedPtr<FBoothRelay> In, Out;
    TSharedPtr<FBoothSong> Song;
    bool bOpening = false;
    bool bInClaimed = false;
    bool bOutClaimed = false;
    double Given = 0;
    TArray<float> Mix;
    TArray<int16> Pcm;

    /** The slow hands of the mix, so the new engine doesn't have to find them again. */
    static void Copy(UBoothAudio& To, UBoothAudio& From)
    {
        // Destination playback has not started. Only the live source needs
        // locking. Never hold both engines' locks during a handoff.
        FScopeLock Snapshot(&From.Lock);
        To.bMute = From.bMute.load();
        To.Open = From.Open;
        To.Perspective = From.Perspective;
        To.Street = From.Street;
        To.Wet = From.Wet;
        To.Vol2 = From.Vol2;
        To.Mon = From.Mon;
        To.Muf = From.Muf;
        To.Flat = From.Flat;
        To.Monitor = From.Monitor.load();
        To.Volume = From.Volume.load();
        To.Master = From.Master.load();
        To.Outside = From.Outside.load();
        FBoothVoice& V = To.Deck[To.Lead];
        const FBoothVoice& Q = From.Deck[From.Lead];
        V.Tempo = Q.Tempo.load();
        V.Trim = Q.Trim.load();
        V.High = Q.High.load();
        V.Mid = Q.Mid.load();
        V.Low = Q.Low.load();
        V.Color = Q.Color.load();
        V.Fader = Q.Fader.load();
        V.Cross = Q.Cross.load();
        V.Opening = Q.Opening;
    }

    static void Listen(UBoothAudio& To, UBoothAudio& From, const TSharedPtr<FBoothRelay>& R)
    {
        {
            FScopeLock L(&To.Lock);
            To.Takes = R;
            To.Waited = 0;
            To.RelayClock = -1.;
            To.RelayPhase = 0.f;
        }
        {
            FScopeLock L(&From.Lock);
            From.Gives = R;
        }
    }

    void Fill(USoundWaveProcedural* W, int32 Need) // the engine asks for more, on its sound thread
    {
        Mix.SetNumUninitialized(Need, EAllowShrinking::No);
        Pcm.SetNumUninitialized(Need, EAllowShrinking::No);
        Core->OnGenerateAudio(Mix.GetData(), Need);
        for (int32 I = 0; I < Need; ++I)
            Pcm[I] = int16(FMath::Clamp(FMath::RoundToInt(Mix[I] * 32767.f), -32768, 32767));
        W->QueueAudio((const uint8*)Pcm.GetData(), Need * sizeof(int16));
    }

    bool Start(ABoothDeck* D)
    {
        FAudioDevice* Dev = D->GetWorld()->GetAudioDeviceRaw();
        const int32 L = D->Audio->Lead;
        Song = D->On[L];
        if (!Dev || !Song || !D->Audio->Deck[L].bRun)
            return false;
        int32 Hz = Dev->GetSampleRate();
        Core = NewObject<UBoothAudio>(GetTransientPackage());
        Core->AddToRoot();
        Core->bIsCarrier = true;
        // The confirmation chooses the destination, before its level loads.
        // Prepare the new return off the render thread. The previous menu
        // return keeps its tail during the transition into the chosen one.
        if (FBoothVenues::Arriving >= 0 && FBoothVenues::Bound >= 0)
        {
            const FBoothAcoustics Chosen = FBoothAcoustics::Venue(FBoothVenues::Bound);
            Core->TravelSky = FBoothAcoustics::TravelSky(FBoothVenues::Bound);
            FBoothRoom Destination;
            Destination.Init(Hz, Chosen.Decay, Chosen.SkyScale, Chosen.bLoft, Core->TravelSky);
            FScopeLock Change(&D->Audio->Lock);
            Swap(D->Audio->Room, Destination);
            D->Audio->Acoustics = Chosen;
            D->Audio->FlightLanding = 0.f;
            Core->FlightLanding = 0.f;
        }
        Core->Acoustics = D->Audio->Acoustics;
        Core->Init(Hz);
        Core->Clocked = Dev;
        Core->ReadBus(ABoothDeck::ShipDir() / TEXT("sound/drumbus.txt"));
        Core->SetSong(Song, 0);
        Copy(*Core, *D->Audio);
        Core->SeekTo(D->Audio->Position(L), 0);
        Core->Deck[0].bRun = true;
        Wave = NewObject<USoundWaveProcedural>(GetTransientPackage());
        Wave->AddToRoot();
        Wave->SetSampleRate(Hz);
        Wave->NumChannels = 2;
        Wave->Duration = INDEFINITELY_LOOPING_DURATION;
        Wave->bLooping = true;
        Wave->VirtualizationMode = EVirtualizationMode::PlayWhenSilent;
        Wave->OnSoundWaveProceduralUnderflow = FOnSoundWaveProceduralUnderflow::CreateLambda(
            [this](USoundWaveProcedural* W, int32 Need) { Fill(W, Need); });
        Voice = UGameplayStatics::CreateSound2D(D, Wave, 1, 1, 0, nullptr, true, false);
        if (!Voice)
            return false;
        Voice->AddToRoot();
        In = MakeShared<FBoothRelay>();
        Listen(*Core, *D->Audio, In);
        Voice->Play();
        return true;
    }

    void Free()
    {
        if (Wave)
            Wave->OnSoundWaveProceduralUnderflow.Unbind();
        for (UObject* O : {(UObject*)Voice, (UObject*)Wave, (UObject*)Core})
            if (O)
                O->RemoveFromRoot();
    }
};

static TUniquePtr<FBoothCarrier> GCarrier;
static TArray<TPair<double, TUniquePtr<FBoothCarrier>>>
    GSpent; // GSpent: stopped, but the sound thread may still be in there for a moment

bool FBoothCarry::Busy()
{
    return GCarrier.IsValid();
}

bool FBoothCarry::Safe()
{
    if (!GCarrier || !GCarrier->In || !GCarrier->Core || !GCarrier->Core->Clocked)
        return true;
    double Swap;
    {
        FScopeLock L(&GCarrier->In->Lock);
        Swap = GCarrier->In->Swap;
    }
    const double Clock = GCarrier->Core->Clocked->GetAudioClock();
    if (!GCarrier->bInClaimed && Swap >= 0 && Clock >= Swap)
    {
        GCarrier->bInClaimed = true;
        BoothCueAudio::ClaimProducer(GCarrier->Core);
    }
    return Swap >= 0 && Clock > Swap + .09;
}

void FBoothCarry::Drop()
{
    if (!GCarrier)
        return;
    if (GCarrier->Core)
        BoothCueAudio::ReleaseProducer(GCarrier->Core);
    if (GCarrier->Voice)
        GCarrier->Voice->Stop();
    GSpent.Emplace(FPlatformTime::Seconds(), MoveTemp(GCarrier));
}

bool FBoothCarry::Take(ABoothDeck* D)
{
    Drop();
    if (!D)
        return false;
    if (D->Blending())
    {
        FScopeLock L(&D->Audio->Lock);
        const int32 O = int32(D->AutoFrom), N = 1 - O;
        D->Audio->Deck[O].bRun = false;
        D->Flat(N);
        D->LeadTo(N);
        D->AutoStep = 0;
        D->PlanFor[0] = 0;
    } // only one song can come along: the new one, with everything open
    GCarrier = MakeUnique<FBoothCarrier>();
    GCarrier->bOpening = D->bOpening;
    if (GCarrier->Start(D))
    {
        UE_LOG(LogBooth, Display, TEXT("The song goes along to the next club, from %.2f s"), D->Audio->Position());
        return true;
    }
    Drop();
    return false;
}

bool FBoothCarry::Give(ABoothDeck* D)
{
    if (!GCarrier || !GCarrier->Song)
        return false;
    FBoothCarrier& C = *GCarrier;
    UBoothAudio& A = *D->Audio;
    const double At = C.Core->Position();
    C.Out = MakeShared<FBoothRelay>();
    C.Given = FPlatformTime::Seconds();
    // The previous level has gone. A clock reset on the new level must not
    // send the carrier back into the first handoff's silent preroll.
    {
        FScopeLock L(&C.Core->Lock);
        C.Core->Takes.Reset();
    }
    if (!C.bInClaimed)
    {
        C.bInClaimed = true;
        BoothCueAudio::ClaimProducer(C.Core);
    }
    FBoothCarrier::Listen(A, *C.Core, C.Out);
    D->Put(C.Song, ++D->LoadTicket[0], At, 0, true);
    FBoothCarrier::Copy(A, *C.Core);
    D->bOpening = C.bOpening;
    UE_LOG(LogBooth, Display, TEXT("The song is here, at %.2f s"), At);
    return true;
}

void FBoothCarry::Settle(const ABoothDeck* D)
{
    const double Now = FPlatformTime::Seconds();
    GSpent.RemoveAll([&](TPair<double, TUniquePtr<FBoothCarrier>>& S) {
        if (Now - S.Key < 3)
            return false;
        S.Value->Free();
        return true;
    });
    if (!GCarrier)
        return;
    if (!GCarrier->Out)
    {
        if (GCarrier->In && !GCarrier->bInClaimed && GCarrier->Core && GCarrier->Core->Clocked)
        {
            double InSwap;
            {
                FScopeLock L(&GCarrier->In->Lock);
                InSwap = GCarrier->In->Swap;
            }
            if (InSwap >= 0 && GCarrier->Core->Clocked->GetAudioClock() >= InSwap)
            {
                GCarrier->bInClaimed = true;
                BoothCueAudio::ClaimProducer(GCarrier->Core);
            }
        }
        return;
    }
    if (!D || !D->Audio || !D->Audio->Clocked)
        return;
    double Swap;
    {
        FScopeLock L(&GCarrier->Out->Lock);
        Swap = GCarrier->Out->Swap;
    }
    const double Clock = D->Audio->Clocked->GetAudioClock();
    // Transfer external audio ownership as soon as Out takes over audio, preserving the relay fade.
    if (!GCarrier->bOutClaimed && Swap >= 0 && Clock >= Swap)
    {
        GCarrier->bOutClaimed = true;
        BoothCueAudio::ClaimProducer(D->Audio);
    }
    const bool bDone = Swap >= 0 && Clock > Swap + .5;
    if (!bDone && Now - GCarrier->Given <= 8)
        return;
    if (bDone)
    {
        UE_LOG(LogBooth, Display, TEXT("The deck has the song, at %.2f s"), D->Audio->Position());
    }
    else
    {
        UE_LOG(LogBooth, Warning, TEXT("The deck never took the song over"));
    }
    // Release the relay lock before taking the audio lock, as in Safe().
    {
        FScopeLock L(&D->Audio->Lock);
        D->Audio->Takes.Reset();
    }
    if (!GCarrier->bOutClaimed)
    {
        GCarrier->bOutClaimed = true;
        BoothCueAudio::ClaimProducer(D->Audio);
    }
    Drop();
}
