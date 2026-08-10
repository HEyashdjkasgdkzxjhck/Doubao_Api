using UnrealBuildTool;

public class DoubaoRealtime : ModuleRules
{
    public DoubaoRealtime(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;

        PublicDependencyModuleNames.AddRange(new[]
        {
            "Core",
            "CoreUObject",
            "Engine",
            "DeveloperSettings"
        });

        PrivateDependencyModuleNames.AddRange(new[]
        {
            "WebSockets",
            "AudioCapture",
            "AudioCaptureCore",
            "Json"
        });
    }
}
