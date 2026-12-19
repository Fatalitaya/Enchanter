using UnrealBuildTool;

public class SDRuntime : ModuleRules
{
    public SDRuntime(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "SDCore", "PhysicsCore" });
    }
}
