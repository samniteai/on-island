// Interactive diegetic DJ Console UI for "Bend into the Console" mode (CDJ Deck 1 + Center Mixer/FX + CDJ Deck 2).
// Features stacked live beat-aligned waveforms, two-zone scratch/nudge jog wheels, true hold-and-release transport,
// Shift+drag 4x fine precision, live numeric parameter readouts, Crossfader Curve, Instant Doubles, Resonance,
// and a toggleable keyboard shortcut cheatsheet.
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

class ABoothHud;
class UObject;

class FBoothConsole
{
public:
    bool bVisible = false;
    bool bShowHelp = false;
    int32 PendingLoadDeck = -1; // When user clicks LOAD on Deck 1 or 2, browser targets this deck

    void ToggleHelp() { bShowHelp = !bShowHelp; }
    void Draw(ABoothHud* Hud, float W, float H, float Alpha, FVector2D Mouse);
    bool HandleMouseDown(const UObject* World, FVector2D Mouse, bool bRightButton, bool bShift, bool bDoubleClick);
    bool HandleMouseMove(const UObject* World, FVector2D Mouse, bool bShift);
    bool HandleMouseUp(const UObject* World);
    bool HandleWheel(const UObject* World, FVector2D Mouse, float Delta, bool bShift);
    void ReleaseAllHolds(const UObject* World);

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
    float DragAccumValue = 0.f;
    bool bHoldCue = false;
    int32 HoldCueDeck = 0;
    bool bHoldRoll = false;
    int32 HoldRollDeck = 0;
    float HoldRollBeats = 0.5f;
    bool bHoldBend = false;
    int32 HoldBendDeck = 0;
    bool bHoldJogTop = false;
    int32 HoldJogDeck = 0;

    void ApplyContinuous(const UObject* World, const FControlHit& C, float Norm);
    void TriggerButton(const UObject* World, const FControlHit& C, bool bRightButton, bool bShift);
    FString FormatReadout(const class ABoothDeck* Deck, const FControlHit& C) const;
};
