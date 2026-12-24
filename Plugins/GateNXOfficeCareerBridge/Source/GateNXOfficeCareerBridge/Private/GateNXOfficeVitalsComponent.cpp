#include "GateNXOfficeVitalsComponent.h"
#include "GateNXOfficeVitalsHud.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "CoreGlobals.h"
#include "Engine/World.h"

namespace {
using Action=gatenx::office_vitals::Action;
struct VitalsBusy {bool& Flag;explicit VitalsBusy(bool& B):Flag(B){Flag=true;}~VitalsBusy(){Flag=false;}};
bool SameVisible(const FGateNXOfficeVitals& A,const FGateNXOfficeVitals& B){
    return A.Food==B.Food&&A.Water==B.Water&&A.Health==B.Health&&A.Rations==B.Rations&&A.Bottles==B.Bottles;
}
}
UGateNXOfficeVitalsComponent::UGateNXOfficeVitalsComponent(){PrimaryComponentTick.bCanEverTick=false;}
void UGateNXOfficeVitalsComponent::BeginPlay(){Super::BeginPlay();BindOfficeVitalsOnOwner();}
bool UGateNXOfficeVitalsComponent::BindOfficeVitals(UGateNXOfficeCareerComponent* C,UGateNXOfficeContinueComponent* O,UGateNXOfficeCareerBridgeComponent* B){
    if(!IsValid(C)||!IsValid(O)||!IsValid(B)||!GetWorld()||GetWorld()->GetNetMode()!=NM_Standalone||
       C->GetWorld()!=GetWorld()||O->GetWorld()!=GetWorld()||B->GetWorld()!=GetWorld())return false;
    // This convenience survival loop is for one player's co-owned Office flow. Don't accidentally bind a different session.
    AActor* Owner=B->GetOwner();
    if(!IsValid(Owner)||C->GetOwner()!=Owner||O->GetOwner()!=Owner||
       Owner->FindComponentByClass<UGateNXOfficeCareerComponent>()!=C||
       Owner->FindComponentByClass<UGateNXOfficeContinueComponent>()!=O||
       Owner->FindComponentByClass<UGateNXOfficeCareerBridgeComponent>()!=B)return false;
    if(Career||Office||Bridge)return Career.Get()==C&&Office.Get()==O&&Bridge.Get()==B;
    Career=C;Office=O;Bridge=B;
    Bridge->OnCareerOfficeStarted.AddUniqueDynamic(this,&UGateNXOfficeVitalsComponent::ResetAfterNewGame);
    Office->OnOfficeResumed.AddUniqueDynamic(this,&UGateNXOfficeVitalsComponent::ResetAfterContinue);
    ResetAfterNewGame();return true;
}
bool UGateNXOfficeVitalsComponent::BindOfficeVitalsOnOwner(){
    auto* A=GetOwner();return IsValid(A)&&BindOfficeVitals(A->FindComponentByClass<UGateNXOfficeCareerComponent>(),
        A->FindComponentByClass<UGateNXOfficeContinueComponent>(),A->FindComponentByClass<UGateNXOfficeCareerBridgeComponent>());
}
bool UGateNXOfficeVitalsComponent::GetOfficeVitals(FGateNXOfficeVitals& V)const{
    V={};gatenx::office_vitals::View R;
    if(!IsValid(Office.Get())||!Office->ReadOfficeVitalsCP215(R))return false;
    V.Food=int32(R.food);V.Water=int32(R.water);V.Health=int32(R.hp);V.Rations=int32(R.rations);V.Bottles=int32(R.bottles);
    return true;
}
bool UGateNXOfficeVitalsComponent::ReadyPlayer(APlayerController* PC)const{
    return IsValid(Career.Get())&&IsValid(Office.Get())&&IsValid(Bridge.Get())&&IsValid(PC)&&GetWorld()&&
        GetWorld()->GetNetMode()==NM_Standalone&&PC->IsLocalController()&&PC->GetWorld()==GetWorld()&&IsValid(Cast<ACharacter>(PC->GetPawn()));
}
void UGateNXOfficeVitalsComponent::ResetAfterNewGame(){Timer={};LastFrame=LastBagFrame=MAX_uint64;bPublished=false;Publish(true);}
void UGateNXOfficeVitalsComponent::ResetAfterContinue(EGateNXRestoredBench /*BenchResult*/){ResetAfterNewGame();}
void UGateNXOfficeVitalsComponent::Publish(bool bForce){
    FGateNXOfficeVitals V;
    if(GetOfficeVitals(V)&&(!bPublished||bForce||!SameVisible(LastDisplayed,V))){
        LastDisplayed=V;bPublished=true;OnOfficeVitalsChanged.Broadcast(V);
    }
}
bool UGateNXOfficeVitalsComponent::Transact(Action A,unsigned Count,bool Sprint){
    if(Career->GetCareerView().Page!=EGateNXCareerPage::Closed)return false;
    int32 Expected=0;const bool HasCareer=Career->GetCommittedOfficeCareerWord(Expected);
    gatenx::office_vitals::View R;
    return Office->ChangeOfficeVitalsCP215(A,Count,Sprint,HasCareer?Expected:0,R,[&](int32 W){
        if(!W)return !HasCareer;
        return HasCareer&&(W==Expected||Career->RestoreOfficeCareerWord(W));
    });
}
bool UGateNXOfficeVitalsComponent::AdvanceOfficeVitalsFromGameplay(APlayerController* PC,const FGateNXOfficeNeedsInput& I){
    if(!ReadyPlayer(PC)||bBusy||LastFrame==GFrameCounter)return false;
    FGateNXOfficeVitals V;if(!GetOfficeVitals(V))return false;
    VitalsBusy Lock(bBusy);
    const bool Blocked=V.Health==0||UGameplayStatics::IsGamePaused(this)||I.bPauseInputThisFrame||I.bPlayerPaused||I.bInventoryOpen||
        I.bBuildingOpen||I.bJournalOpen||I.bDialogueOpen||Career->GetCareerView().Page!=EGateNXCareerPage::Closed;
    const bool Ok=Timer.frame(GetWorld()->GetDeltaSeconds(),Blocked,[&](unsigned N){return Transact(Action::Ticks,N,I.bSprintHeld&&I.bForwardOrStrafeInput);});
    if(Ok){LastFrame=GFrameCounter;Publish(false);}return Ok;
}
bool UGateNXOfficeVitalsComponent::ConsumeFromOfficeBag(APlayerController* PC,const FGateNXOfficeNeedsInput& I,bool Eat,bool Drink){
    if(!ReadyPlayer(PC)||bBusy||LastBagFrame==GFrameCounter||!I.bInventoryOpen||I.bPlayerPaused||I.bPauseInputThisFrame||
       I.bBuildingOpen||I.bJournalOpen||I.bDialogueOpen||UGameplayStatics::IsGamePaused(this)||(!Eat&&!Drink))return false;
    VitalsBusy Lock(bBusy);LastBagFrame=GFrameCounter;
    const bool Ok=Transact(Eat?Action::Eat:Action::Drink,0,false);if(Ok)Publish(false);return Ok;
}
bool UGateNXOfficeVitalsComponent::ShowOfficeVitalsHud(APlayerController* PC){
    FGateNXOfficeVitals V;if(!ReadyPlayer(PC)||!GetOfficeVitals(V))return false;
    if(IsValid(Hud.Get())&&Hud->IsInViewport())return Hud->GetOwningPlayer()==PC;
    Hud=CreateWidget<UGateNXOfficeVitalsHud>(PC,UGateNXOfficeVitalsHud::StaticClass());
    if(!Hud||!Hud->SetVitalsSource(this)||!Hud->AddToPlayerScreen(1)){Hud=nullptr;return false;}
    return true;
}
bool UGateNXOfficeVitalsComponent::IsOfficeVitalsHudVisible()const{return IsValid(Hud.Get())&&Hud->IsInViewport();}
void UGateNXOfficeVitalsComponent::HideOfficeVitalsHud(){
    if(IsValid(Hud.Get())){Hud->SetVitalsSource(nullptr);Hud->RemoveFromParent();}
    Hud=nullptr;
}
void UGateNXOfficeVitalsComponent::EndPlay(const EEndPlayReason::Type Reason){
    HideOfficeVitalsHud();
    if(IsValid(Bridge.Get()))Bridge->OnCareerOfficeStarted.RemoveDynamic(this,&UGateNXOfficeVitalsComponent::ResetAfterNewGame);
    if(IsValid(Office.Get()))Office->OnOfficeResumed.RemoveDynamic(this,&UGateNXOfficeVitalsComponent::ResetAfterContinue);
    Super::EndPlay(Reason);
}
