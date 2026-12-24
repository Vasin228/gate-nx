#if WITH_DEV_AUTOMATION_TESTS
#include "GateNXOfficeCareerComponent.h"
#include "Misc/AutomationTest.h"
#include "UObject/UObjectGlobals.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGateNXOfficeCareerTest, "GateNX.Office.Career.ReviewCancelNeeds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGateNXOfficeCareerTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    auto* C=NewObject<UGateNXOfficeCareerComponent>();
    if(!TestNotNull(TEXT("Career component"),C))return false;
    FGateNXCareerInput Yes;Yes.bAccept=true;
    FGateNXCareerInput Back;Back.bBack=true;
    TestTrue(TEXT("World Setup Next"),C->BeginCareer());
    TestTrue(TEXT("Select Intern"),C->FocusCareerRow(1));
    C->SubmitCareerInput(Yes);
    TestTrue(TEXT("Trait page"),C->GetCareerView().Page==EGateNXCareerPage::Traits);
    C->FocusCareerRow(0);C->SubmitCareerInput(Yes);
    C->FocusCareerRow(3);C->SubmitCareerInput(Yes);
    TestTrue(TEXT("Mutually exclusive; no spend"),C->GetCareerView().Error==EGateNXCareerError::Conflict && C->GetCareerView().RemainingPoints==9);
    C->FocusCareerRow(2);C->SubmitCareerInput(Yes);
    TestTrue(TEXT("No player melee"),C->GetCareerView().Error==EGateNXCareerError::Unsupported&&C->GetCareerView().RemainingPoints==9);
    C->FocusCareerRow(5);C->SubmitCareerInput(Yes);
    TestTrue(TEXT("First Finish is only Review"),C->GetCareerView().Page==EGateNXCareerPage::Review);
    int32 Word=0;TestFalse(TEXT("Not committed"),C->GetCommittedOfficeCareerWord(Word));
    C->SubmitCareerInput(Back);TestEqual(TEXT("Back selects Finish"),C->GetCareerView().Cursor,5);
    C->SubmitCareerInput(Yes);
    TestTrue(TEXT("Request actual Office start"),C->SubmitCareerInput(Yes)==EGateNXCareerEvent::StartRequested);
    TestTrue(TEXT("Correct CP215 wire value"),C->GetPendingOfficeCareerWord(Word)&&Word==0x4a000041);
    TestTrue(TEXT("Rejected Office start restores Review"),C->ResolveOfficeStart(false)&&C->GetCareerView().Page==EGateNXCareerPage::Review);
    C->SubmitCareerInput(Yes);TestTrue(TEXT("Commit"),C->ResolveOfficeStart(true));
    int32 F=0,W=0;TestTrue(TEXT("One stationary tick"),C->AdvanceOfficeNeedTick(true,false,F,W)&&F==0&&W==1);
    TestTrue(TEXT("Remainder in save word"),C->GetCommittedOfficeCareerWord(Word)&&Word==0x4a000441);
    auto* Fresh=NewObject<UGateNXOfficeCareerComponent>();
    TestTrue(TEXT("Fresh controller Continue"),Fresh->RestoreOfficeCareerWord(Word));
    TestTrue(TEXT("Next tick matches fractional state"),Fresh->AdvanceOfficeNeedTick(false,false,F,W)&&F==1&&W==1);
    TestFalse(TEXT("Refuses combined raw world-rule word"),Fresh->RestoreOfficeCareerWord(Word|0x4000));
    TestEqual(TEXT("Catalog job count"),Fresh->GetReferenceJobs().Num(),2);
    TestEqual(TEXT("Catalog trait count"),Fresh->GetReferenceTraits().Num(),5);
    return true;
}
#endif
