#include "GateNXOfficeCareerComponent.h"

namespace
{
FName NameOf(const char* Utf8) { return (*Utf8) ? FName(UTF8_TO_TCHAR(Utf8)) : NAME_None; }

EGateNXCareerPage UiPage(gatenx::career::Page Value)
{
    using P=gatenx::career::Page;
    switch(Value){
        case P::Job: return EGateNXCareerPage::Job;
        case P::Traits: return EGateNXCareerPage::Traits;
        case P::Review: return EGateNXCareerPage::Review;
        case P::AwaitOffice: return EGateNXCareerPage::AwaitOffice;
        default: return EGateNXCareerPage::Closed;
    }
}
EGateNXCareerError UiError(gatenx::career_wire::Error Value)
{
    using E=gatenx::career_wire::Error;
    switch(Value){
        case E::Conflict: return EGateNXCareerError::Conflict;
        case E::Budget: return EGateNXCareerError::Budget;
        case E::Unsupported: return EGateNXCareerError::Unsupported;
        default: return EGateNXCareerError::NoError;
    }
}
EGateNXCareerUse UiUse(gatenx::career_catalog::Availability Value)
{
    using A=gatenx::career_catalog::Availability;
    switch(Value){
        case A::OfficePlayable: return EGateNXCareerUse::OfficePlayable;
        case A::NoOfficeMelee: return EGateNXCareerUse::NoOfficeMelee;
        case A::TestOnly: return EGateNXCareerUse::TestOnly;
        default: return EGateNXCareerUse::ReferenceOnly;
    }
}
}
UGateNXOfficeCareerComponent::UGateNXOfficeCareerComponent(){PrimaryComponentTick.bCanEverTick=false;}
bool UGateNXOfficeCareerComponent::BeginCareer(int32 InitialStickY) { return Model.begin(InitialStickY); }
EGateNXCareerEvent UGateNXOfficeCareerComponent::SubmitCareerInput(const FGateNXCareerInput& I)
{
    switch(Model.input({I.bUp,I.bDown,I.bLeft,I.bRight,I.bAccept,I.bBack,I.bFocused,I.StickY})){
        case gatenx::career::Event::ReturnedToWorldSetup: return EGateNXCareerEvent::ReturnedToWorldSetup;
        case gatenx::career::Event::StartRequested: return EGateNXCareerEvent::StartRequested;
        default: return EGateNXCareerEvent::NoAction;
    }
}
bool UGateNXOfficeCareerComponent::FocusCareerRow(int32 Row) { return Model.focusRow(Row); }
bool UGateNXOfficeCareerComponent::CancelUncommittedCareer() { return Model.abandonDraft(); }
FGateNXCareerView UGateNXOfficeCareerComponent::GetCareerView() const
{
    FGateNXCareerView V;
    V.Page=UiPage(Model.page()); V.Error=UiError(Model.error()); V.Cursor=Model.cursor();
    if(const auto* D=Model.draft()){
        const auto* J=gatenx::career_wire::lookup(D->job);
        if(J) V.DraftJobId=NameOf(J->nativeKey);
        for(unsigned I=0;I<gatenx::career_wire::Traits;++I)
            if(D->has(gatenx::career_wire::Trait(I))) V.DraftTraits.Add(NameOf(gatenx::career_wire::Rows[I].nativeKey));
        V.RemainingPoints=D->points();
    }
    return V;
}
TArray<FGateNXCareerJobRow> UGateNXOfficeCareerComponent::GetReferenceJobs() const
{
    TArray<FGateNXCareerJobRow> Ret;
    for(const auto& J:gatenx::career_catalog::Jobs){
        FGateNXCareerJobRow R; R.Id=NameOf(J.id);R.Title=UTF8_TO_TCHAR(J.label);R.OfficeRow=J.officeSlot;
        R.bStartingPointsKnown=J.hasPoints;R.StartingPoints=J.points;R.bOriginalStartKnown=J.hasOriginalStart;R.bOriginalStart=J.originalStart;
        Ret.Add(MoveTemp(R));
    }
    return Ret;
}
TArray<FGateNXCareerTraitRow> UGateNXOfficeCareerComponent::GetReferenceTraits() const
{
    TArray<FGateNXCareerTraitRow> Ret;
    for(const auto& T:gatenx::career_catalog::Traits){
        FGateNXCareerTraitRow R; R.Id=NameOf(T.id);R.Title=UTF8_TO_TCHAR(T.label);R.OfficeRow=T.officeSlot;
        R.Use=UiUse(T.availability);R.bPointCostKnown=T.hasPoints;R.PointCost=T.points;R.AttestedOppositeId=NameOf(T.opposite);
        R.PrimarySourceModifier=NameOf(T.stat);R.RawSourceModifier=T.rawModifier;Ret.Add(MoveTemp(R));
    }
    return Ret;
}
bool UGateNXOfficeCareerComponent::GetPendingOfficeCareerWord(int32& Word) const
{
    uint32_t W=0; const bool Ok=Model.pendingWord(W);Word=static_cast<int32>(W);return Ok;
}
bool UGateNXOfficeCareerComponent::ResolveOfficeStart(bool bOfficeAccepted) { return Model.resolveStart(bOfficeAccepted); }
bool UGateNXOfficeCareerComponent::GetCommittedOfficeCareerWord(int32& Word) const
{
    uint32_t W=0; const bool Ok=Model.liveWord(W);Word=static_cast<int32>(W);return Ok;
}
bool UGateNXOfficeCareerComponent::RestoreOfficeCareerWord(int32 Word) { return Model.restore(static_cast<uint32_t>(Word)); }
bool UGateNXOfficeCareerComponent::ClearForVerifiedLegacyContinue(){return Model.clearForVerifiedLegacyContinue();}
bool UGateNXOfficeCareerComponent::AdvanceOfficeNeedTick(bool bSprintHeld,bool bHasMovementInput,int32& FoodCounterDelta,int32& WaterCounterDelta)
{
    uint32_t F=0,W=0;const bool Ok=Model.needTick(bSprintHeld,bHasMovementInput,F,W);
    FoodCounterDelta=static_cast<int32>(F);WaterCounterDelta=static_cast<int32>(W);return Ok;
}
