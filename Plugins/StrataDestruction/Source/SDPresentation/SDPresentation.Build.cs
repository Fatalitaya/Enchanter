using UnrealBuildTool;

public class SDPresentation : ModuleRules
{
    public SDPresentation(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "SDRuntime", "Niagara" });
    }
}