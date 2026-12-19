using UnrealBuildTool;

public class SDTerrain : ModuleRules
{
    public SDTerrain(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] { "Chaos", "RHI", "RenderCore" });
        if (Target.Type != TargetType.Server)
        {
            PrivateDependencyModuleNames.Add("GeometryCache");
        }
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "SDRuntime", "SDCore", "GeometryCore", "GeometryFramework", "PhysicsCore", "NavigationSystem", "SDNet", "InputCore" });
    }
}
