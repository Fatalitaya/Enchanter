using UnrealBuildTool;

public class SDStructure : ModuleRules
{
    public SDStructure(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.Add("PhysicsCore");
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "SDRuntime", "SDNet", "SDCore", "GeometryCollectionEngine", "ChaosSolverEngine" });
    }
}
