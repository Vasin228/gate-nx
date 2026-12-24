using UnrealBuildTool;
public class GateNXUETarget : TargetRules
{
    public GateNXUETarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.V5;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_4;
        ExtraModuleNames.Add("GateNXUE");
    }
}
