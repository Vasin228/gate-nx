#if WITH_DEV_AUTOMATION_TESTS
#include "GateNXOfficeVitalsComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGateNXOfficeVitalsLiveTest,"GateNX.Office.Vitals.PIELiveReadout",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FGateNXOfficeVitalsLiveTest::RunTest(const FString& Parameters){
    (void)Parameters;
    if(!GEngine){AddError(TEXT("Requires a real local Facility_Office1 PIE session."));return false;}
    for(const auto& C:GEngine->GetWorldContexts()){
        UWorld* W=C.World();if(!W||W->WorldType!=EWorldType::PIE||W->GetNetMode()!=NM_Standalone)continue;
        FString Map=W->GetMapName();Map.RemoveFromStart(W->StreamingLevelsPrefix);if(Map!=TEXT("Facility_Office1"))continue;
        for(TActorIterator<AActor> It(W);It;++It){
            auto* V=It->FindComponentByClass<UGateNXOfficeVitalsComponent>();if(!V)continue;
            FGateNXOfficeVitals Before,After;if(!V->GetOfficeVitals(Before))continue;
            TestTrue(TEXT("Validated meter ranges"),Before.Food>=0&&Before.Food<=100&&Before.Water>=0&&Before.Water<=100&&Before.Health>=0&&Before.Health<=100);
            const bool Existing=V->IsOfficeVitalsHudVisible();
            TestTrue(TEXT("Actual local UMG HUD can be attached"),V->ShowOfficeVitalsHud(W->GetFirstPlayerController())&&V->IsOfficeVitalsHudVisible());
            if(!Existing)V->HideOfficeVitalsHud();
            TestTrue(TEXT("HUD must not consume stocks or advance gameplay"),V->GetOfficeVitals(After)&&Before.Food==After.Food&&Before.Water==After.Water&&Before.Health==After.Health&&Before.Rations==After.Rations&&Before.Bottles==After.Bottles);
            return true;
        }
    }
    AddError(TEXT("Requires the existing Facility_Office1 PIE map, a live career, local ACharacter and bound vitals component. No substitute world was created."));return false;
}
#endif
