using UnrealBuildTool;
public class GateNXOfficeCareerBridge : ModuleRules
{
    public GateNXOfficeCareerBridge(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage=PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard=CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.AddRange(new[] {"Slate","SlateCore"});
        PublicDependencyModuleNames.AddRange(new[] {"Core","CoreUObject","Engine","UMG","GateNXCareer","GateNXOfficeInventory"});
    }
}
