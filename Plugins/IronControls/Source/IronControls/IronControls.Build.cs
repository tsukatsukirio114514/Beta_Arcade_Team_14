using UnrealBuildTool;

public class IronControls : ModuleRules
{
    public IronControls(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "UMG", "SlateCore", "InputCore" });
        PrivateDependencyModuleNames.AddRange(new[] { "Slate" });
    }
}