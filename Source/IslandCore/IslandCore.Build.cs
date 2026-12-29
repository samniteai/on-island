using UnrealBuildTool;

public class IslandCore : ModuleRules
{
    public IslandCore(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore",
                                                            "EnhancedInput", "AudioMixer", "SignalProcessing",
                                                            "Json", "Slate", "SlateCore", "UMG", "RenderCore",
                                                            "RHI", "MIDIDevice" });
        // UE 5.9 exposes its per-view lens distortion hook in Renderer/Internal.
        PrivateDependencyModuleNames.AddRange(
            new string[] { "Renderer", "MeshDescription", "StaticMeshDescription" });
        PrivateIncludePaths.Add(System.IO.Path.Combine(EngineDirectory, "Source/Runtime/Renderer/Internal"));
        if (Target.Platform == UnrealTargetPlatform.Mac)
            PublicFrameworks.AddRange(new string[] { "CoreAudio", "AudioToolbox", "Foundation", "AppKit",
                                                     "UniformTypeIdentifiers", "GameController", "CoreHaptics" });
        if (Target.Platform == UnrealTargetPlatform.Mac)
            PublicSystemLibraries.Add("sqlite3");
        PublicIncludePaths.Add("IslandCore");
    }
}
