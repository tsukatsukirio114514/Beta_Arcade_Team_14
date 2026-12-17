using UnrealBuildTool;

public class IronRampage : ModuleRules
{
    public IronRampage(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "NavigationSystem", "AIModule" });
    }
}
