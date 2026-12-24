#include "GateNXOfficeInventoryComponent.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UObject/UObjectGlobals.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGateNXOfficeComponentSmoke, "GateNX.Office.Inventory.Backpack",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGateNXOfficeComponentSmoke::RunTest(const FString& Parameters)
{
    UGateNXOfficeInventoryComponent* C = NewObject<UGateNXOfficeInventoryComponent>(GetTransientPackage());
    TArray<int32> Stock; Stock.Init(0,10); Stock[0]=1; Stock[9]=1;
    TestTrue(TEXT("Trusted Office snapshot"), C->SyncFromOfficeLedger(Stock,false,EGateNXOfficeWorldRule::NightOff));
    TestEqual(TEXT("12 slots"), C->GetOfficeCapacity(),12);
    TestTrue(TEXT("Equips"), C->TryToggleBackpack(true,false,false)==EGateNXBackpackResult::Equipped);
    TestEqual(TEXT("15 slots"), C->GetOfficeCapacity(),15);
    TestEqual(TEXT("Owned pack preserved"), C->GetOwnedQuantity(EGateNXOfficeItem::Pack),1);
    TestTrue(TEXT("Unequips"), C->TryToggleBackpack(true,false,false)==EGateNXBackpackResult::Removed);
    TestEqual(TEXT("12 again"), C->GetOfficeCapacity(),12);
    Stock[0]=15*64;
    TestTrue(TEXT("Full equipped ledger"), C->SyncFromOfficeLedger(Stock,true,EGateNXOfficeWorldRule::NightOn));
    TestFalse(TEXT("Full refuses pickup"), C->CanFitLedgerChange(EGateNXOfficeItem::Gauge,1));
    TestTrue(TEXT("Removal blocked"), C->TryToggleBackpack(true,false,false)==EGateNXBackpackResult::OccupiedTail);
    TestTrue(TEXT("Still worn"), C->IsBackpackEquipped());
    return true;
}
#endif
