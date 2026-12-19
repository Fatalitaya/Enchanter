using UnrealBuildTool;

public class SDStructure : ModuleRules
{
    public SDStructure(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "SDRuntime", "GeometryCollectionEngine", "ChaosSolverEngine" });
    }
}
