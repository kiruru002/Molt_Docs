using UnrealBuildTool;

public class MoltSpeedTest : ModuleRules
{
    public MoltSpeedTest(ReadOnlyTargetRules Target) : base(Target)
    {
        if (Target.bBuildEditor)
        {
            PrivateDependencyModuleNames.AddRange(new[] { "UnrealEd", "BlueprintGraph" });
        }
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
    }
}
