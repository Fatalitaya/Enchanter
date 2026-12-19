using UnrealBuildTool;

public class SDTerrain : ModuleRules
{
    public SDTerrain(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "SDRuntime", "SDCore", "GeometryCore", "GeometryFramework", "PhysicsCore", "NavigationSystem" });
    }
}
