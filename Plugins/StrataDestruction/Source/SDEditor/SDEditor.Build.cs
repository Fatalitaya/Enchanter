using UnrealBuildTool;

public class SDEditor : ModuleRules
{
    public SDEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "UnrealEd", "Landscape", "SDRuntime", "SDTerrain" });
    }
}
