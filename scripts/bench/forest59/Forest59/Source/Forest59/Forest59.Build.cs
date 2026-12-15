using UnrealBuildTool;

public class Forest59 : ModuleRules
{
    public Forest59(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new [] { "RenderCore", "RHI" });
        PublicDependencyModuleNames.AddRange(new [] { "Core", "CoreUObject", "Engine", "Json" });
    }
}
