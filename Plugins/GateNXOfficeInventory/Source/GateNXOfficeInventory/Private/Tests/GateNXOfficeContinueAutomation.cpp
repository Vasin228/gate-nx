#include "GateNXOfficeContinueComponent.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UObject/UObjectGlobals.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGateNXOfficeProtocolAutomation,"GateNX.Office.Continue.SlotProtocol",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FGateNXOfficeProtocolAutomation::RunTest(const FString& Parameters){
    namespace oc=gatenx::office_continue;
    static_cast<void>(Parameters);
    oc::Snapshot S;TestTrue(TEXT("Begin verified-format career"),oc::begin(S,0x4a000020u,gatenx::gear::WorldRule::NightOff,22,1.f,2.f,0.f,0.f,0.f));
    oc::Bytes B{};TestTrue(TEXT("Encode real Office v13"),oc::encode(S,17,B));oc::Snapshot R;
    TestTrue(TEXT("Exact slot decodes"),oc::decode(B,R)==oc::Status::Ready&&R.base.generation==17);
    B.back()^=1u;TestTrue(TEXT("Bad receipt never updates prior generation"),oc::decode(B,R)==oc::Status::Corrupt&&R.base.generation==17);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGateNXOfficeContinueScopeAutomation,"GateNX.Office.Continue.RejectUnboundWorld",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FGateNXOfficeContinueScopeAutomation::RunTest(const FString& Parameters){
    static_cast<void>(Parameters);
    auto* C=NewObject<UGateNXOfficeContinueComponent>(GetTransientPackage());EGateNXRestoredBench Bench;
    TestTrue(TEXT("Refuses before disk I/O, no Office world or bound items"),C->ContinueOffice(TEXT(""),Bench)==EGateNXOfficeSlotResult::Refused);
    TestEqual(TEXT("No invented career on failure"),C->GetOfficeCareerWord(),0);
    return true;
}
#endif
