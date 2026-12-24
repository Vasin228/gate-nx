#include "GateNXOfficeCareerBridgeComponent.h"
#include "GateNXOfficeCareerTransaction.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Misc/PackageName.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"

namespace {
using Issue=EGateNXOfficeCareerIssue;
using Slot=EGateNXOfficeSlotResult;
namespace tx=gatenx::career_bridge;
struct ScopedBusy {bool& Flag;explicit ScopedBusy(bool& F):Flag(F){Flag=true;}~ScopedBusy(){Flag=false;}};
int32 SourceTagId(const UPrimitiveComponent* C,const TCHAR* Prefix){
    if(!IsValid(C))return 0;int32 Found=0;
    for(const auto& Tag:C->ComponentTags){
        FString S=Tag.ToString();if(!S.RemoveFromStart(Prefix,ESearchCase::CaseSensitive))continue;
        int32 V=0;if(!LexTryParseString(V,*S)||V<=0||S!=FString::FromInt(V)||Found)return 0;Found=V;
    }return Found;
}
struct LocalPawn {
    APlayerController* PC=nullptr;ACharacter* Ch=nullptr;UCapsuleComponent* Capsule=nullptr;UCharacterMovementComponent* Move=nullptr;
    bool bind(UWorld* W,APlayerController* Player){
        if(!W||W->GetNetMode()!=NM_Standalone||!IsValid(Player)||Player->GetWorld()!=W||!Player->IsLocalController())return false;
        PC=Player;Ch=Cast<ACharacter>(Player->GetPawn());if(!IsValid(Ch)||Ch->GetController()!=PC)return false;
        Capsule=Ch->GetCapsuleComponent();Move=Ch->GetCharacterMovement();
        return IsValid(Capsule)&&IsValid(Move)&&Capsule->GetCollisionEnabled()!=ECollisionEnabled::NoCollision&&
            Move->UpdatedComponent==Capsule&&Capsule->GetUpVector().Z>.999;
    }
    FVector measuredFeet()const{return Capsule->GetComponentLocation()-FVector(0,0,Capsule->GetScaledCapsuleHalfHeight());}
    bool certify(FVector DesiredFeet,bool bCrouched,bool bPinnedAtrium,Issue& Reason,FVector& Floor)const{
        if(DesiredFeet.ContainsNaN()){Reason=Issue::InvalidPose;return false;}
        if(Ch->bIsCrouched!=bCrouched){Reason=bCrouched?Issue::NeedCrouching:Issue::NeedStanding;return false;}
        UWorld* W=Ch->GetWorld();FCollisionQueryParams Query;Query.AddIgnoredActor(Ch);
        FHitResult Hit;const auto From=DesiredFeet+FVector(0,0,6),To=DesiredFeet-FVector(0,0,6);
        if(!W->LineTraceSingleByChannel(Hit,From,To,ECC_Pawn,Query)||Hit.bStartPenetrating||!Move->IsWalkable(Hit)){
            Reason=Issue::UnverifiedFloor;return false;
        }
        const int32 Component=SourceTagId(Hit.GetComponent(),TEXT("GateNX.Office1.Component."));
        const int32 Actor=SourceTagId(Hit.GetComponent(),TEXT("GateNX.Office1.Actor."));
        Floor=Hit.ImpactPoint;
        if(!Component||!Actor||FMath::Abs(Floor.Z-DesiredFeet.Z)>5.5||
           (bPinnedAtrium&&(!tx::atriumFloor(uint32(Component),uint32(Actor))||FMath::Abs(Floor.Z-tx::AtriumFloorCm)>.75))){
            Reason=Issue::UnverifiedFloor;return false;
        }
        // The map's query collision must agree both with the floor identity and the actual player capsule.
        // Test the full radius/height, slightly above contact so standing on a floor isn't penetration.
        const auto H=Capsule->GetScaledCapsuleHalfHeight(),Rad=Capsule->GetScaledCapsuleRadius();
        const auto Center=DesiredFeet+FVector(0,0,H+0.2);
        if(H<=0||Rad<=0||W->OverlapBlockingTestByChannel(Center,FQuat::Identity,Capsule->GetCollisionObjectType(),
                FCollisionShape::MakeCapsule(Rad,H),Query,FCollisionResponseParams(Capsule->GetCollisionResponseToChannels()))){
            Reason=Issue::Obstructed;return false;
        }
        return true;
    }
};
struct PoseMove {
    LocalPawn& P;FTransform Old;FRotator View;FVector Velocity;EMovementMode Mode;uint8 Custom;bool Moved=false;
    explicit PoseMove(LocalPawn& In):P(In),Old(In.Ch->GetActorTransform()),View(In.PC->GetControlRotation()),
        Velocity(In.Move->Velocity),Mode(In.Move->MovementMode),Custom(In.Move->CustomMovementMode){}
    void undo(){
        if(!Moved)return;
        P.Ch->SetActorTransform(Old,false,nullptr,ETeleportType::TeleportPhysics);
        P.PC->SetControlRotation(View);P.Move->SetMovementMode(Mode,Custom);P.Move->Velocity=Velocity;Moved=false;
    }
    bool place(const FVector& Feet,const FRotator& Rotation,Issue& Reason){
        if(Feet.ContainsNaN()||Rotation.ContainsNaN()){Reason=Issue::InvalidPose;return false;}
        const FVector Center=Feet+FVector(0,0,P.Capsule->GetScaledCapsuleHalfHeight()+.2);
        // No physics sweep through the entire intervening world. Destination has just passed an actual full-capsule test.
        const FRotator Yaw(0,Rotation.Yaw,0);
        if(!P.Ch->TeleportTo(Center,Yaw,false,true)){Reason=Issue::Obstructed;return false;}
        Moved=true;
        if(!P.Ch->GetActorLocation().Equals(Center,.75)){undo();Reason=Issue::InvalidPose;return false;}
        P.Move->StopMovementImmediately();P.PC->SetControlRotation(Rotation);return true;
    }
};
}
UGateNXOfficeCareerBridgeComponent::UGateNXOfficeCareerBridgeComponent(){PrimaryComponentTick.bCanEverTick=false;}
bool UGateNXOfficeCareerBridgeComponent::IsTargetWorld()const{
    const UWorld* W=GetWorld();if(!W||W->GetNetMode()!=NM_Standalone)return false;
    FString Name=W->GetMapName();Name.RemoveFromStart(W->StreamingLevelsPrefix);
    return Name==TEXT("Facility_Office1")&&FPackageName::GetLongPackagePath(W->GetOutermost()->GetName())==TEXT("/Game/GateNX/Office1");
}
bool UGateNXOfficeCareerBridgeComponent::Bound()const{
    return IsValid(Career.Get())&&IsValid(Office.Get())&&IsValid(Items.Get())&&IsValid(Bench.Get());
}
bool UGateNXOfficeCareerBridgeComponent::BindOfficeFlow(UGateNXOfficeCareerComponent* InCareer,UGateNXOfficeContinueComponent* InOffice,
    UGateNXOfficeInventoryComponent* InItems,UGateNXOfficeWorkbenchComponent* InBench){
    if(!IsTargetWorld()){LastIssue=Issue::WrongWorld;return false;}
    if(Bound()){
        const bool Same=Career.Get()==InCareer&&Office.Get()==InOffice&&Items.Get()==InItems&&Bench.Get()==InBench;
        LastIssue=Same?Issue::NoIssue:Issue::Busy;return Same;
    }
    if(!IsValid(InCareer)||!IsValid(InOffice)||!IsValid(InItems)||!IsValid(InBench)||
       InCareer->GetWorld()!=GetWorld()||InOffice->GetWorld()!=GetWorld()||InItems->GetWorld()!=GetWorld()||InBench->GetWorld()!=GetWorld()){
        LastIssue=Issue::NotBound;return false;
    }
    Career=InCareer;Office=InOffice;Items=InItems;Bench=InBench;Office->BindOfficeComponents(InItems,InBench);LastIssue=Issue::NoIssue;return true;
}
bool UGateNXOfficeCareerBridgeComponent::BindOfficeFlowOnOwner(){
    AActor* A=GetOwner();if(!IsValid(A)){LastIssue=Issue::NotBound;return false;}
    return BindOfficeFlow(A->FindComponentByClass<UGateNXOfficeCareerComponent>(),A->FindComponentByClass<UGateNXOfficeContinueComponent>(),
        A->FindComponentByClass<UGateNXOfficeInventoryComponent>(),A->FindComponentByClass<UGateNXOfficeWorkbenchComponent>());
}
bool UGateNXOfficeCareerBridgeComponent::OpenNewOfficeCareer(APlayerController* PC,EGateNXOfficeWorldRule WorldRule,int64 SessionSeed,int32 InitialStickY){
    if(!Bound()){LastIssue=Issue::NotBound;return false;}if(!IsTargetWorld()){LastIssue=Issue::WrongWorld;return false;}
    if(bBusy||Career->GetCareerView().Page!=EGateNXCareerPage::Closed){LastIssue=Issue::Busy;return false;}
    if(WorldRule!=EGateNXOfficeWorldRule::NightOn&&WorldRule!=EGateNXOfficeWorldRule::NightOff){LastIssue=Issue::OfficeRefused;return false;}
    LocalPawn Pawn;if(!Pawn.bind(GetWorld(),PC)){LastIssue=Issue::NoLocalCharacter;return false;}
    ClosePresentation();Panel=CreateWidget<UGateNXOfficeCareerPanel>(PC,UGateNXOfficeCareerPanel::StaticClass());
    if(!Panel){LastIssue=Issue::OfficeRefused;return false;}
    MenuPlayer=PC;Rule=WorldRule;Seed=SessionSeed;bOldMouse=PC->bShowMouseCursor;
    Panel->OnOfficeStartRequested.AddDynamic(this,&UGateNXOfficeCareerBridgeComponent::HandleStart);
    Panel->OnReturnToWorldSetup.AddDynamic(this,&UGateNXOfficeCareerBridgeComponent::HandleReturn);
    if(!Panel->OpenCareerPanel(Career.Get(),InitialStickY)){ClosePresentation();LastIssue=Issue::OfficeRefused;return false;}
    PC->bShowMouseCursor=true;LastIssue=Issue::NoIssue;return true;
}
void UGateNXOfficeCareerBridgeComponent::HandleStart(int32 EventWord){
    if(!Bound()||!Panel||!IsTargetWorld()||bBusy)return;
    bool Started=false;
    {
        ScopedBusy Lock(bBusy);int32 Pending=0;const bool Has=Career->GetPendingOfficeCareerWord(Pending);
        LastIssue=Issue::NoIssue;
        Started=tx::start(Has,uint32(Pending),uint32(EventWord),[&](uint32 W){
            LocalPawn Pawn;if(!Pawn.bind(GetWorld(),MenuPlayer.Get())){LastIssue=Issue::NoLocalCharacter;return false;}
            const FVector Ground(tx::AtriumXCm,tx::AtriumYCm,tx::AtriumFloorCm);FVector Floor;
            if(!Pawn.certify(Ground,false,true,LastIssue,Floor))return false;
            PoseMove Move(Pawn);const FRotator Rotation(tx::AtriumPitch,tx::AtriumYaw,0);
            if(!Move.place(Floor,Rotation,LastIssue))return false;
            int32 StillPending=0;
            if(!Bound()||!IsValid(Panel.Get())||!Career->GetPendingOfficeCareerWord(StillPending)||uint32(StillPending)!=W){
                Move.undo();LastIssue=Issue::CareerMismatch;return false;
            }
            if(Office->BeginOfficeRun(int32(W),Rule,Seed,Floor,Rotation))return true;
            Move.undo();LastIssue=Issue::OfficeRefused;return false;
        },[&](bool Ok){return IsValid(Panel.Get())&&Panel->CompleteOfficeStart(Ok);});
    }
    if(Started){ClosePresentation();OnCareerOfficeStarted.Broadcast();}
}
void UGateNXOfficeCareerBridgeComponent::HandleReturn(){ClosePresentation();OnCareerBackToWorldSetup.Broadcast();}
void UGateNXOfficeCareerBridgeComponent::ClosePresentation(){
    if(IsValid(MenuPlayer.Get()))MenuPlayer->bShowMouseCursor=bOldMouse;
    MenuPlayer=nullptr;
    if(IsValid(Panel.Get())){
        Panel->OnOfficeStartRequested.RemoveDynamic(this,&UGateNXOfficeCareerBridgeComponent::HandleStart);
        Panel->OnReturnToWorldSetup.RemoveDynamic(this,&UGateNXOfficeCareerBridgeComponent::HandleReturn);
        if(Panel->IsInViewport())Panel->RemoveFromParent();
    }
    Panel=nullptr;
}
void UGateNXOfficeCareerBridgeComponent::EndPlay(const EEndPlayReason::Type EndReason){ClosePresentation();Super::EndPlay(EndReason);}
EGateNXOfficeSlotResult UGateNXOfficeCareerBridgeComponent::SaveOfficeCareer(APlayerController* PC,const FString& Dir,int32 Preset,bool Door){
    if(!Bound()){LastIssue=Issue::NotBound;return Slot::Refused;}if(!IsTargetWorld()){LastIssue=Issue::WrongWorld;return Slot::Refused;}
    if(bBusy||Career->GetCareerView().Page!=EGateNXCareerPage::Closed){LastIssue=Issue::Busy;return Slot::Refused;}
    LocalPawn Pawn;if(!Pawn.bind(GetWorld(),PC)){LastIssue=Issue::NoLocalCharacter;return Slot::Refused;}
    ScopedBusy Lock(bBusy);int32 Word=0;const bool Has=Career->GetCommittedOfficeCareerWord(Word);
    LastIssue=Issue::CareerMismatch;
    auto Result=tx::save(true,Has,uint32(Word),uint32(Office->GetOfficeCareerWord()),
        [&](uint32 W){return Office->SetOfficeCareerWord(int32(W));},
        [&](){const FVector Feet=Pawn.measuredFeet();FVector Contact;
            if(!Pawn.Move->IsMovingOnGround()){LastIssue=Issue::InvalidPose;return false;}
            if(!Pawn.certify(Feet,Pawn.Ch->bIsCrouched,false,LastIssue,Contact))return false;
            LastIssue=Issue::InvalidPose;return Office->UpdateOfficeCheckpointPose(Contact,PC->GetControlRotation().GetNormalized(),
                Preset,Door,Pawn.Ch->bIsCrouched,true,true);},
        [&](){LastIssue=Issue::OfficeRefused;return Office->SaveOffice(Dir);},Slot::Refused);
    if(Result==Slot::Ready)LastIssue=Issue::NoIssue;return Result;
}
EGateNXOfficeSlotResult UGateNXOfficeCareerBridgeComponent::ContinueOfficeCareer(APlayerController* PC,const FString& Dir,EGateNXRestoredBench& BenchResult){
    BenchResult=EGateNXRestoredBench::Packed;
    if(!Bound()){LastIssue=Issue::NotBound;return Slot::Refused;}if(!IsTargetWorld()){LastIssue=Issue::WrongWorld;return Slot::Refused;}
    if(bBusy||Career->GetCareerView().Page!=EGateNXCareerPage::Closed){LastIssue=Issue::Busy;return Slot::Refused;}
    LocalPawn Pawn;if(!Pawn.bind(GetWorld(),PC)){LastIssue=Issue::NoLocalCharacter;return Slot::Refused;}
    ScopedBusy Lock(bBusy);LastIssue=Issue::OfficeRefused;
    const auto Result=Office->ContinueOfficeWithPose(Dir,BenchResult,[&](int32 W,FVector Feet,FRotator View,int32 /*Preset*/,bool /*Door*/,bool Crouched){
        PoseMove Move(Pawn);
        return tx::adopt(Career->GetCareerView().Page==EGateNXCareerPage::Closed,uint32(W),[&](){
            FVector Contact;if(!Pawn.certify(Feet,Crouched,false,LastIssue,Contact))return false;
            return Move.place(Contact,View,LastIssue);
        },[&](uint32 Candidate){LastIssue=Issue::CareerMismatch;
            return Candidate?Career->RestoreOfficeCareerWord(int32(Candidate)):Career->ClearForVerifiedLegacyContinue();
        },[&](){Move.undo();});
    });
    if(Result==Slot::Ready)LastIssue=Issue::NoIssue;return Result;
}
