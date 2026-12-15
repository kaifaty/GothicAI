using UnrealBuildTool;

public class Forest59EditorTarget : TargetRules
{
    public Forest59EditorTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
        ExtraModuleNames.Add("Forest59");
    }
}
