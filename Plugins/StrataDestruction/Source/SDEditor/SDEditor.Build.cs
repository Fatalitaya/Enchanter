using UnrealBuildTool;

public class SDEditor : ModuleRules
{
    public SDEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] { "GeometryCache", "AssetRegistry", "Niagara" });
        PrivateDependencyModuleNames.AddRange(new[] { "GeometryCollectionEngine", "Chaos" });
        PrivateDependencyModuleNames.AddRange(new[] { "Slate", "SlateCore", "PropertyEditor", "WorkspaceMenuStructure", "InputCore" });
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "Landscape", "SDRuntime" });
        PrivateDependencyModuleNames.AddRange(new[] { "UnrealEd", "Foliage", "SDTerrain", "SDCore", "SDStructure" });
    }
}
