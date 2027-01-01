// Interactive diegetic DJ Console UI for "Bend into the Console" mode (CDJ Deck 1 + Center Mixer/FX + CDJ Deck 2).
// Every control supports click, drag, scroll-wheel fine adjust, and double-click-to-reset.
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

class ABoothHud;
class UObject;

class FBoothConsole
{
public:
    bool bVisible = false;
    int32 PendingLoadDeck = -1; // When user clicks LOAD on Deck 1 or 2, browser targets this deck

    void Draw(ABoothHud* Hud, float W, float H, float Alpha, FVector2D Mouse);
    bool HandleMouseDown(const UObject* World, FVector2D Mouse, bool bRightButton, bool bShift, bool bDoubleClick);
    bool HandleMouseMove(const UObject* World, FVector2D Mouse);
    bool HandleMouseUp(const UObject* World);
    bool HandleWheel(const UObject* World, FVector2D Mouse, float Delta);

private:
    enum class EControlKind : uint8
    {
        Button,
        Knob,
        VFader,
        HFader,
        Jog,
    };

    struct FControlHit
    {
        FBox2D Box;
        EControlKind Kind = EControlKind::Button;
        int32 Action = 0;
        int32 Deck = 0;
        int32 Arg = 0;
        float Value = 0.f;
        float DefaultValue = 0.5f;
    };

    TArray<FControlHit> Controls;
    bool bDragging = false;
    FControlHit ActiveDrag;
    FVector2D DragStartMouse = FVector2D::ZeroVector;
    FVector2D LastMouse = FVector2D::ZeroVector;
    float DragStartValue = 0.f;
    bool bHoldCue = false;
    int32 HoldCueDeck = 0;
    bool bHoldRoll = false;
    int32 HoldRollDeck = 0;
    float HoldRollBeats = 0.5f;
    bool bHoldJogTop = false;
    int32 HoldJogDeck = 0;

    void ApplyContinuous(const UObject* World, const FControlHit& C, float Norm);
    void TriggerButton(const UObject* World, const FControlHit& C, bool bRightButton, bool bShift);
};
