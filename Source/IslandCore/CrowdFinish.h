// A close dancer uses the same pose and clothing as their ordinary instanced outfit.
// One material per distinct look for the lifetime of each level's mesh components.
#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace CrowdFinish
{
    inline void Configure(UMaterialInstanceDynamic* Finish, UMaterialInterface* Original)
    {
        // Opaque sunglasses and independently shaped accessories must stay rigid.
        const FString Name = Original->GetName();
        bool bDisable = Name.Contains(TEXT("Shades")) || Name.StartsWith(TEXT("MI_GP_"));
#if !UE_BUILD_SHIPPING
        bDisable |= FParse::Param(FCommandLine::Get(), TEXT("NoBlink"));
#endif
        if (Name.Contains(TEXT("Shades")))
            Finish->SetScalarParameterValue(TEXT("WearShades"), 1.f);
        if (bDisable)
            Finish->SetScalarParameterValue(TEXT("UseLids"), 0.f);
    }

    class FOutfits
    {
        AActor* Owner = nullptr;
        UMaterialInterface* Parent = nullptr;
        TMap<UMaterialInterface*, UMaterialInterface*> Looks;

    public:
        explicit FOutfits(AActor* InOwner) : Owner(InOwner)
        {
#if !UE_BUILD_SHIPPING
            if (FParse::Param(FCommandLine::Get(), TEXT("ClassicDancers")))
                return;
#endif
            Parent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Crowd/Nightshift/M_Dancer.M_Dancer"));
        }

        UMaterialInterface* For(UMaterialInterface* Original, int32 Detail, bool bFixed)
        {
            // Only L0 retains both eyelid loops on every body. The lower detail
            // meshes also avoid any extra work in the large, distant batches.
            if (!Parent || !Original || Detail != 0 || bFixed)
                return Original;
            if (UMaterialInterface** Found = Looks.Find(Original))
                return *Found;
            // Explicitly limit this to the ordinary shared wardrobe. Special guests
            // and any future character with a separate material keep their authoring.
            const FString Path = Original->GetPathName();
            UMaterialInterface* Result = Original;
            if (Path.StartsWith(TEXT("/Game/Crowd/MI_Female_")) || Path.StartsWith(TEXT("/Game/Crowd/MI_Male_")) ||
                Path.StartsWith(TEXT("/Game/Crowd/ClubMen/MI_GP_")))
            {
                if (UMaterialInstanceDynamic* Finish = UMaterialInstanceDynamic::Create(Parent, Owner))
                {
                    Finish->CopyMaterialUniformParameters(Original);
                    Configure(Finish, Original);
                    Result = Finish;
                }
            }
            Looks.Add(Original, Result);
            return Result;
        }
    };
}
