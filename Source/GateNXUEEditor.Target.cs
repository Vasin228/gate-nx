using UnrealBuildTool;
public class GateNXUEEditorTarget : TargetRules
{
    public GateNXUEEditorTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.V5;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_4;
        ExtraModuleNames.Add("GateNXUE");
    }
}
