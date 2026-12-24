using UnrealBuildTool;
public class GateNXUE : ModuleRules
{
    public GateNXUE(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "GateNXVIntroProgress", "GateNXOfficeInventory", "GateNXCareer", "GateNXOfficeCareerBridge"
        });
    }
}
