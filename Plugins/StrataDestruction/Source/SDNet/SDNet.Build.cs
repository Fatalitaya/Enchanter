using UnrealBuildTool;

public class SDNet : ModuleRules
{
    public SDNet(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "SDRuntime", "NetCore", "SDCore" });
    }
}