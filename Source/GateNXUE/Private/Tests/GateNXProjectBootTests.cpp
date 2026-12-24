#include "Modules/ModuleManager.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/App.h"
#include "UObject/Class.h"
#include "GateNXVIntroProgressComponent.h"
#include "GateNXOfficeContinueComponent.h"
#include "GateNXOfficeCareerComponent.h"
#include "GateNXOfficeCareerBridgeComponent.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGateNXProjectBoot, "GateNX.Boot.Project.Modules", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGateNXProjectBoot::RunTest(const FString& Parameters)
{
    static_cast<void>(Parameters);
    TestEqual(TEXT("Real project has the expected primary module"), FString(FApp::GetProjectName()), FString(TEXT("GateNXUE")));
    FModuleManager& Manager = FModuleManager::Get();
    for (const TCHAR* Module : {TEXT("GateNXUE"), TEXT("GateNXVIntroProgress"), TEXT("GateNXOfficeInventory"), TEXT("GateNXCareer"), TEXT("GateNXOfficeCareerBridge")})
    {
        TestTrue(FString::Printf(TEXT("Runtime module active: %s"), Module), Manager.IsModuleLoaded(FName(Module)));
    }
    TestEqual(TEXT("Prologue is reflected from the intended module"), UGateNXVIntroProgressComponent::StaticClass()->GetPathName(), FString(TEXT("/Script/GateNXVIntroProgress.GateNXVIntroProgressComponent")));
    TestEqual(TEXT("Office saves are reflected"), UGateNXOfficeContinueComponent::StaticClass()->GetPathName(), FString(TEXT("/Script/GateNXOfficeInventory.GateNXOfficeContinueComponent")));
    TestEqual(TEXT("Career is reflected"), UGateNXOfficeCareerComponent::StaticClass()->GetPathName(), FString(TEXT("/Script/GateNXCareer.GateNXOfficeCareerComponent")));
    TestEqual(TEXT("Career and Office bridge is reflected"), UGateNXOfficeCareerBridgeComponent::StaticClass()->GetPathName(), FString(TEXT("/Script/GateNXOfficeCareerBridge.GateNXOfficeCareerBridgeComponent")));
    return !HasAnyErrors();
}
#endif
