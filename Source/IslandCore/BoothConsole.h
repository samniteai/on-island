// Interactive DJ Console UI for "Bend into the Console" mode:
// - Direct 3D raycast interaction over BostromPlayer / BostromMixer / BostromFX with diegetic highlight & tooltip
//   (auto-enabled when Booth.ConsoleMode == 0 and hardware bounds are valid, or forced via Booth.ConsoleMode == 1).
// - Full 2D fallback console panel preserved automatically when meshes are missing or Booth.ConsoleMode == 2.
// - Visual calibration overlay via Booth.ConsoleZones 1 + live ConsoleLayout.json reload via Booth.ConsoleReload.
#pragma once

#include "CoreMinimal.h"
#include "BoothConsoleMath.h"
#include "InputCoreTypes.h"

class ABoothDeck;
class ABoothHud;
class ABoothScreens;
class UObject;

class FBoothConsole
{
public:
    bool bVisible = false;
    bool bShowHelp = false;
    int32 PendingLoadDeck = -1; // When user clicks LOAD on Deck 1 or 2, browser targets this deck

    void ToggleHelp() { bShowHelp = !bShowHelp; }
    bool IsUsing3D(const UObject* World) const;
    static int32 GetConsoleModeCVar();
    static void SetConsoleModeCVar(int32 Mode);
    static bool GetShowZonesCVar();
    static void SetShowZonesCVar(bool bShow);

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
        int32 Deck = -1;
        int32 Arg = 0;
        float Value = 0.f;
        float DefaultValue = 0.5f;
    };

    struct F3DRayHit
    {
        bool bSurfaceHit = false;
        bool bZoneHit = false;
        BoothConsoleMath::EHardwareUnit Unit = BoothConsoleMath::EHardwareUnit::LeftCdj;
        double SurfaceU = 0.0;
        double SurfaceV = 0.0;
        double DistanceT = 0.0;
        BoothConsoleMath::FVec3 WorldHit;
        BoothConsoleMath::FZoneHit Zone;
    };

    TArray<FControlHit> Controls;
    FControlHit ActiveDrag;
    FVector2D DragStartMouse = FVector2D::ZeroVector;
    FVector2D LastMouse = FVector2D::ZeroVector;
    float DragAccumValue = 0.f;
    bool bDragging3D = false;
    F3DRayHit ActiveDrag3D;
    BoothConsoleMath::FConsoleHoldState Holds;

    bool Raycast3D(const UObject* World, FVector2D ScreenPos, F3DRayHit& OutHit) const;
    FControlHit MakeControlHitFrom3D(const ABoothDeck* Deck, const BoothConsoleMath::FZoneHit& Z) const;
    void Draw3D(ABoothHud* Hud, ABoothDeck* Deck, float W, float H, float Alpha, FVector2D Mouse);
    void Draw2D(ABoothHud* Hud, ABoothDeck* Deck, float W, float H, float Alpha, FVector2D Mouse);
    void DrawCalibrationZones(ABoothHud* Hud, const ABoothScreens* Sc, const F3DRayHit& Hover, float W, float H,
                              float U, float Alpha) const;
    void DrawHelpOverlay(ABoothHud* Hud, float W, float H, float U, float Alpha) const;
    void ApplyContinuous(const UObject* World, const FControlHit& C, float Norm);
    void TriggerButton(const UObject* World, const FControlHit& C, bool bRightButton, bool bShift);
    FString FormatReadout(const ABoothDeck* Deck, const FControlHit& C) const;
    FString FormatDiegeticTooltip(const ABoothDeck* Deck, const BoothConsoleMath::FZoneHit& Z) const;
};
