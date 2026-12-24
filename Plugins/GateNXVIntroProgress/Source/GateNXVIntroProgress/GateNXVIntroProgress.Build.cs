using UnrealBuildTool;
public class GateNXVIntroProgress : ModuleRules {
 public GateNXVIntroProgress(ReadOnlyTargetRules Target) : base(Target) { PCHUsage=PCHUsageMode.UseExplicitOrSharedPCHs; CppStandard=CppStandardVersion.Cpp20; PublicDependencyModuleNames.AddRange(new[] {"Core","CoreUObject","Engine","InputCore"}); }
}
