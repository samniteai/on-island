// Test versions only: Booth.Hear records, Booth.Bed tries a number of crowd.txt without a restart
#include "BoothHear.h"
#if !UE_BUILD_SHIPPING
#include "BoothCrowd.h"
#include "IslandCore.h"
#include "AudioDevice.h"
#include "Containers/Ticker.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "ISubmixBufferListener.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Sound/SoundSubmix.h"
static FAutoConsoleCommandWithWorldAndArgs GBed(
    TEXT("Booth.Bed"),
    TEXT(
        "Booth.Bed name value: murmur, murmur_build, murmur_break, murmur_drop, groove_whistles, groove_woos or groove_shouts, until you quit"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
        if (A.Num() < 2)
            return;
        for (TActorIterator<ABoothCrowd> C(W); C; ++C)
        {
            FCrowdNumbers& Is = C->Voice->Is;
            const TPair<const TCHAR*, float*> All[] = {{TEXT("murmur"), &Is.Murmur},
                                                       {TEXT("murmur_build"), &Is.MurmurBuild},
                                                       {TEXT("murmur_break"), &Is.MurmurBreak},
                                                       {TEXT("murmur_drop"), &Is.MurmurDrop},
                                                       {TEXT("groove_whistles"), &Is.GrooveWhistles},
                                                       {TEXT("groove_woos"), &Is.GrooveWoos},
                                                       {TEXT("groove_shouts"), &Is.GrooveShouts}};
            for (const auto& N : All)
                if (A[0] == N.Key)
                {
                    *N.Value = FCString::Atof(*A[1]);
                    UE_LOG(LogBooth, Display, TEXT("Bed: %s %s"), *A[0], *A[1]);
                }
        }
    }));

/** The finished sound in stereo, right behind the limiter, and next to it the music, the crowd, the lines and the
 * echo of the lines alone, before they are mixed. */
struct FBoothMasterEar : ISubmixBufferListener
{
    FCriticalSection L;
    TArray<float> Heard;
    int32 Hz = 48000;

    virtual void OnNewSubmixBuffer(const USoundSubmix*, float* D, int32 N, int32 Ch, const int32 Rate,
                                   double) override
    {
        FScopeLock K(&L);
        Hz = Rate;
        for (int32 I = 0; I + 1 < N; I += Ch)
        {
            Heard.Add(D[I]);
            Heard.Add(D[Ch > 1 ? I + 1 : I]);
        }
    }

    virtual const FString& GetListenerName() const override
    {
        static FString N = TEXT("BoothHear");
        return N;
    }
};

static TSharedPtr<FBoothMasterEar> GMasterEar;
static FAutoConsoleCommandWithWorldAndArgs GHear(
    TEXT("Booth.Hear"), TEXT("Booth.Hear seconds name: records to Saved/Hear"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W) {
        FAudioDevice* D = W ? W->GetAudioDeviceRaw() : nullptr;
        if (!D || GMasterEar || A.Num() < 2)
            return;
        GMasterEar = MakeShared<FBoothMasterEar>();
        {
            FScopeLock K(&FBoothHear::Lock);
            for (TArray<float>& P : FBoothHear::Part)
                P.Reset();
        }
        FBoothHear::bOn = true;
        D->RegisterSubmixBufferListener(GMasterEar.ToSharedRef(), D->GetMainSubmixObject());
        const FString Name = A[1];
        UE_LOG(LogBooth, Display, TEXT("Hear: %s starts"), *Name);
        FTSTicker::GetCoreTicker().AddTicker(
            FTickerDelegate::CreateLambda([Name, D](float) {
                FBoothHear::bOn = false;
                D->UnregisterSubmixBufferListener(GMasterEar.ToSharedRef(), D->GetMainSubmixObject());
                const FString Dir = FPaths::ProjectSavedDir() / TEXT("Hear");
                const auto Save = [&](const TArray<float>& X, const TCHAR* What) {
                    FFileHelper::SaveArrayToFile(TArrayView<const uint8>((const uint8*)X.GetData(), X.Num() * 4),
                                                 *(Dir / Name + TEXT("_") + What + TEXT(".f32")));
                };
                {
                    FScopeLock K(&GMasterEar->L);
                    Save(GMasterEar->Heard, TEXT("all"));
                }
                {
                    FScopeLock K(&FBoothHear::Lock);
                    static const TCHAR* What[] = {TEXT("music"), TEXT("crowd"), TEXT("voice"), TEXT("echo")};
                    for (int32 P = 0; P < FBoothHear::Parts; ++P)
                        Save(FBoothHear::Part[P], What[P]);
                }
                UE_LOG(LogBooth, Display, TEXT("Hear: %s saved, %d Hz, %d frames"), *Name, GMasterEar->Hz,
                       GMasterEar->Heard.Num() / 2);
                GMasterEar.Reset();
                return false;
            }),
            FCString::Atof(*A[0]));
    }));
#endif
