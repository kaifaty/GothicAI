using UnrealBuildTool;

public class Forest59 : ModuleRules
{
    public Forest59(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        // The plugin's public headers include one internal header and one shared with its shaders.
        string Wind = System.IO.Path.Combine(EngineDirectory, "Plugins/Experimental/DynamicWind");
        PrivateIncludePaths.Add(System.IO.Path.Combine(Wind, "Source/DynamicWind/Internal"));
        PrivateIncludePaths.Add(System.IO.Path.Combine(Wind, "Shaders"));
        PrivateDependencyModuleNames.AddRange(new [] { "RenderCore", "RHI" });
        PublicDependencyModuleNames.AddRange(new [] { "Core", "CoreUObject", "Engine", "Json", "DynamicWind" });
    }
}
