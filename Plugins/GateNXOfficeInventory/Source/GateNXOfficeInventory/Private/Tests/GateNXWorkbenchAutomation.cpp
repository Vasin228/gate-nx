#include "GateNXOfficeWorkbenchComponent.h"
#include "GateNXOfficeInventoryComponent.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UObject/UObjectGlobals.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGateNXWorkbenchCraftSmoke, "GateNX.Office.Workbench.MakeshiftBackpack",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGateNXWorkbenchCraftSmoke::RunTest(const FString& Parameters)
{
    auto* I=NewObject<UGateNXOfficeInventoryComponent>(GetTransientPackage());
    auto* W=NewObject<UGateNXOfficeWorkbenchComponent>(GetTransientPackage());
    W->BindOfficeInventory(I);TArray<int32> Stock;Stock.Init(0,10);Stock[1]=2;Stock[3]=1;
    TestTrue(TEXT("Input ledger"),I->SyncFromOfficeLedger(Stock,false,EGateNXOfficeWorldRule::NightOff));
    FGateNXWorkbenchConditions G;G.bTargetIsPlacedBench=true;G.Power=EGateNXWorkbenchPower::LinkedDay;G.bPowerRouteStillValid=true;G.bRecipeResourcesReady=true;
    TestTrue(TEXT("Opens"),W->OpenRecipe(G)==EGateNXWorkbenchResult::Opened);
    TestTrue(TEXT("Simultaneous cancel wins"),W->RouteRecipeInput(G,true,false,true,false,false,true)==EGateNXWorkbenchResult::Cancelled);
    TestEqual(TEXT("No cloth lost"),I->GetOwnedQuantity(EGateNXOfficeItem::Cloth),2);
    TestTrue(TEXT("Reopens"),W->OpenRecipe(G)==EGateNXWorkbenchResult::Opened);
    TestTrue(TEXT("Crafts"),W->RouteRecipeInput(G,true,false,false,false,false,true)==EGateNXWorkbenchResult::Crafted);
    TestEqual(TEXT("Consumes both cloth"),I->GetOwnedQuantity(EGateNXOfficeItem::Cloth),0);
    TestEqual(TEXT("Consumes pipe"),I->GetOwnedQuantity(EGateNXOfficeItem::Pipe),0);
    TestEqual(TEXT("Credits pack once"),I->GetOwnedQuantity(EGateNXOfficeItem::Pack),1);
    TestTrue(TEXT("No duplicate"),W->RouteRecipeInput(G,true,false,false,false,false,true)==EGateNXWorkbenchResult::AlreadyMade);
    return true;
}
#endif
