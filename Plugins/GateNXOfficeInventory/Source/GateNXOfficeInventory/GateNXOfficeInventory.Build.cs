using UnrealBuildTool;
public class GateNXOfficeInventory : ModuleRules
{
    public GateNXOfficeInventory(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        PrivateDependencyModuleNames.Add("PhysicsCore"); // FCollisionShape in the Continue adapter
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "InputCore" });
    }
}
