#include "GateNXVIntroProgressComponent.h"
#include "GateNXVIntroDialogue.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "Kismet/GameplayStatics.h"
#include "CollisionQueryParams.h"
#if __has_include("GateNXVIntroContinuationPrivate.inl")
#include "GateNXVIntroContinuationPrivate.inl"
#define GATENX_FULL_PRIVATE 1
#else
#define GATENX_FULL_PRIVATE 0
#endif
#if __has_include("GateNXVIntroCaptionsPrivate.inl")
#include "GateNXVIntroCaptionsPrivate.inl"
#define GATENX_CAPTION_PRIVATE 1
#else
#define GATENX_CAPTION_PRIVATE 0
#endif
namespace {
struct FBinding {
    TWeakObjectPtr<UStaticMeshComponent> Mesh;
    FTransform Start;
    ECollisionEnabled::Type Collision=ECollisionEnabled::NoCollision;
    bool bVisible=false;
    gatevintro::abfg6::Instance Row{};
};
FVector PosCm(const gatevintro::abfg6::Instance& I){return FVector(-100.*I.m[11],100.*I.m[3],100.*I.m[7]);}
FVector PointCm(gatevintro::walk::Point P){return FVector(P.x*100.,P.y*100.,P.z*100.);}
bool ReadPose(const ACharacter* Ch,gatevintro::Pose& Out,double& Pitch){
    if(!IsValid(Ch)||!Ch->GetCapsuleComponent()||!Ch->GetCharacterMovement())return false;
    const auto* Cap=Ch->GetCapsuleComponent();FVector Foot=Cap->GetComponentLocation();Foot.Z-=Cap->GetScaledCapsuleHalfHeight();
    const auto View=Ch->GetControlRotation().GetNormalized();
    Out={Foot.X*.01,Foot.Y*.01,Foot.Z*.01,View.Yaw,Ch->GetCharacterMovement()->IsMovingOnGround(),Ch->bIsCrouched};
    Pitch=View.Pitch;return !Foot.ContainsNaN()&&FMath::IsFinite(Pitch);
}
bool NeedsMovement(unsigned Id){
    switch(Id){case ::gatenx::intro_profile::SwingMeshA:case ::gatenx::intro_profile::SwingMeshB:case ::gatenx::intro_profile::SwingMeshC:case ::gatenx::intro_profile::SwingMeshD:case ::gatenx::intro_profile::EntranceMesh:case ::gatenx::intro_profile::MovingPart:case ::gatenx::intro_profile::DummyRoot:case ::gatenx::intro_profile::DummyMesh:
               case ::gatenx::intro_profile::HeaterMesh:case ::gatenx::intro_profile::DummyJoint:case ::gatenx::intro_profile::HeaterPart:case ::gatenx::intro_profile::HeaterPlug:return true;default:return false;}
}
#if GATENX_FULL_PRIVATE
bool SameSourceFrame(const FTransform& T,const gatevintro::abfg6::Instance& R){
    if(T.ContainsNaN()||!T.GetLocation().Equals(PosCm(R),.5))return false;
    // Expected glTF -> source UE axes (-Z,X,Y). Do not animate an import with a guessed sign, scale, or shear.
    const int P[3]={2,0,1},S[3]={-1,1,1};
    for(int Col=0;Col<3;++Col){
        FVector V=FVector::ZeroVector;V[Col]=1.;
        const FVector InWorld=T.TransformVector(V);
        for(int Row=0;Row<3;++Row)if(FMath::Abs(InWorld[Row]-S[Row]*S[Col]*R.m[4*P[Row]+P[Col]])>.002)return false;
    }
    return true;
}
#endif
}
struct FGateNXVIntroState {
    gatevintro::Session Core;gatevintro::Dialogue Captions;
    TWeakObjectPtr<ACharacter> Player;
    TMap<uint32,FBinding> Bindings;
    bool bPendingLand=false;
    bool Intact()const{if(!Player.IsValid()||Bindings.Num()!=29)return false;for(const auto& Pair:Bindings)if(!Pair.Value.Mesh.IsValid())return false;return true;}
    double Ray(gatevintro::walk::Point A,gatevintro::walk::Point B,unsigned Id,unsigned Attachment)const{
        ACharacter* Ch=Player.Get();UWorld* W=Ch?Ch->GetWorld():nullptr;if(!W)return 0.;
        FCollisionQueryParams Params(SCENE_QUERY_STAT(GateNXVIntroUse),true,Ch);
        for(unsigned Skip:{Id,Attachment})if(Skip){
            const auto* Slot=Bindings.Find(Skip);if(!Slot||!Slot->Mesh.IsValid())return 0.;
            Params.AddIgnoredComponent(Slot->Mesh.Get());
        }
        FHitResult Hit;
        return W->LineTraceSingleByChannel(Hit,PointCm(A),PointCm(B),ECC_Visibility,Params)?(Hit.bStartPenetrating?0.:Hit.Time):1.;
    }
    double Floor(double X,double Y,double Lo,double Hi)const{
        ACharacter* Ch=Player.Get();UWorld* W=Ch?Ch->GetWorld():nullptr;
        if(!W||!Ch->GetCharacterMovement())return std::numeric_limits<double>::quiet_NaN();
        const FVector A(X*100.,Y*100.,Hi*100.+.1),B(X*100.,Y*100.,Lo*100.-.1);FHitResult Hit;
        FCollisionQueryParams Params(SCENE_QUERY_STAT(GateNXVIntroFloor),true,Ch);
        if(!W->LineTraceSingleByChannel(Hit,A,B,ECC_Visibility,Params)||Hit.bStartPenetrating||!Ch->GetCharacterMovement()->IsWalkable(Hit))return std::numeric_limits<double>::quiet_NaN();
        const double Z=Hit.ImpactPoint.Z*.01;return Z>=Lo&&Z<=Hi?Z:std::numeric_limits<double>::quiet_NaN();
    }
    gatevintro::walk::SceneQueries Queries(){return {this,
        [](void* C,gatevintro::walk::Point A,gatevintro::walk::Point B,unsigned I,unsigned J){return static_cast<FGateNXVIntroState*>(C)->Ray(A,B,I,J);},
        [](void* C,double X,double Y,double Lo,double Hi){return static_cast<FGateNXVIntroState*>(C)->Floor(X,Y,Lo,Hi);}};}
#if GATENX_FULL_PRIVATE
    bool Discover(UWorld* W){
        using namespace gatevintro_full_private;
        if(!W)return false;
        TMap<FName,uint32> Tags;TMap<uint32,gatevintro::abfg6::Instance> RowsById;
        for(const auto& R:Rows){Tags.Add(FName(*FString::Printf(TEXT("GateNX.V_Intro.Component.%u"),R.componentId)),R.componentId);RowsById.Add(R.componentId,R);}
        for(TActorIterator<AStaticMeshActor> It(W);It;++It){
            AStaticMeshActor* A=*It;if(!IsValid(A)||A->GetLevel()!=W->PersistentLevel)continue;
            UStaticMeshComponent* M=A->GetStaticMeshComponent();if(!M)continue;
            uint32 Id=0;
            for(FName Tag:M->ComponentTags){if(const uint32* Found=Tags.Find(Tag)){if(Id)return false;Id=*Found;}}
            if(!Id)continue;
            const auto& R=RowsById.FindChecked(Id);
            if(!M->GetStaticMesh()||!M->IsRegistered()||A->IsHidden()||Bindings.Contains(Id)||!SameSourceFrame(M->GetComponentTransform(),R)||
               (NeedsMovement(Id)&&M->Mobility!=EComponentMobility::Movable))return false;
            FBinding B;B.Mesh=M;B.Start=M->GetComponentTransform();B.Collision=M->GetCollisionEnabled();B.bVisible=M->IsVisible();B.Row=R;Bindings.Add(Id,B);
        }
        return Intact();
    }
#endif
    void Restore()const{
        for(const auto& Pair:Bindings){const FBinding& B=Pair.Value;if(auto* M=B.Mesh.Get()){
            if(NeedsMovement(Pair.Key))M->SetWorldTransform(B.Start,false,nullptr,ETeleportType::TeleportPhysics);
            M->SetVisibility(B.bVisible,false);M->SetCollisionEnabled(B.Collision);
        }}
    }
    void InitializeMeshes()const{
        for(const auto& Pair:Bindings){const FBinding& B=Pair.Value;if(auto* M=B.Mesh.Get()){
            M->SetVisibility(B.Row.flags==1,false);
            if(B.Row.flags!=1)M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        }}
    }
    double HingeDelta(unsigned Id)const{
        const auto& R=Core.early;
        for(std::size_t I=0;I<R.surface.doorCount;++I){const auto& D=R.surface.doors[I];if(D.component==Id&&R.story.opened[I])return D.yawDelta;}
        if(R.lower.gate.component==Id&&R.basement.stage>=gatevintro::intro::LowerStage::RemoveCover)return R.lower.gate.yawDelta;
        return 0.;
    }
    void Apply(const std::vector<gatevintro::abfg6::Instance>& Before){
        const auto& R=Core.early;
        for(std::size_t I=0;I<Before.size();++I){
            const auto& Old=Before[I];const auto& Now=R.effectsOnly.instances[I];
            const FBinding* B=Bindings.Find(Now.componentId);UStaticMeshComponent* M=B?B->Mesh.Get():nullptr;if(!M)continue;
            if(Old.flags!=Now.flags)M->SetVisibility(Now.flags==1,false);
            if(std::memcmp(Old.m,Now.m,sizeof(Now.m))&&NeedsMovement(Now.componentId)){
                const FVector At=B->Start.GetLocation()+(PosCm(Now)-PosCm(B->Row));
                const FQuat Rotation=FQuat(FVector::UpVector,FMath::DegreesToRadians(HingeDelta(Now.componentId)))*B->Start.GetRotation();
                M->SetWorldLocationAndRotation(At,Rotation,false,nullptr,ETeleportType::TeleportPhysics);
            }
        }
        for(unsigned Id:R.output.disabled)if(const auto* B=Bindings.Find(Id))if(auto* M=B->Mesh.Get())M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    }
};
UGateNXVIntroProgressComponent::UGateNXVIntroProgressComponent(){PrimaryComponentTick.bCanEverTick=false;}
UGateNXVIntroProgressComponent::~UGateNXVIntroProgressComponent()=default;
void UGateNXVIntroProgressComponent::EndPlay(const EEndPlayReason::Type Reason){
    ++SessionEpoch;if(State){if(Reason==EEndPlayReason::Destroyed)State->Restore();State.Reset();}Super::EndPlay(Reason);
}
bool UGateNXVIntroProgressComponent::RestartIntroduction(){
#if GATENX_FULL_PRIVATE
    auto* Ch=Cast<ACharacter>(GetOwner());auto* W=GetWorld();
    if(!::gatenx::intro_profile::Available||!Ch||!W||!W->IsGameWorld()||UGameplayStatics::GetCurrentLevelName(this,true)!=TEXT("V_Intro"))return false;
    TUniquePtr<FGateNXVIntroState> Next=MakeUnique<FGateNXVIntroState>();Next->Player=Ch;
    if(State){if(!State->Intact())return false;Next->Bindings=State->Bindings;}
    else if(!Next->Discover(W))return false;
    using namespace gatevintro_full_private;
    if(!Next->Core.configure(Spawn,Story,Lower,Net,End,Rows,UE_ARRAY_COUNT(Rows),Next->Queries()))return false;
#if GATENX_CAPTION_PRIVATE
    if(!Next->Captions.load(gatevintro_caption_private::Surface,gatevintro_caption_private::Lower,gatevintro_caption_private::End))return false;
#endif
    if(State)State->Restore();
    State=MoveTemp(Next);++SessionEpoch;State->InitializeMeshes();OnPortStageChanged.Broadcast(GetPortStage());return true;
#else
    return false;
#endif
}
bool UGateNXVIntroProgressComponent::HasVerifiedLayout()const{return State&&State->Core.early.loaded;}
int32 UGateNXVIntroProgressComponent::GetPortStage()const{return HasVerifiedLayout()?State->Core.stage():-1;}
bool UGateNXVIntroProgressComponent::HasCompletedCrateSlice()const{return HasVerifiedLayout()&&State->Core.early.done();}
FGateNXVIntroHUD UGateNXVIntroProgressComponent::ReadIntroductionHUD()const{
    FGateNXVIntroHUD H;if(!State)return H;const auto& C=State->Core;H.PortStage=C.stage();H.Cloth=int32(C.net.cloth);H.Nets=int32(C.net.nets);
    H.Bandages=int32(C.aid.bandages);H.Health=float(C.aid.health);H.bBleeding=C.aid.bleeding;H.bCraftingOpen=C.net.menu||C.aid.menu;
    H.bScrewdriver=C.finish.tool;H.bHeaterPowered=C.finish.powered;H.HeaterAssembly=float(FMath::Clamp(C.finish.buildProgress/.7,0.,1.));H.bReturnToMainMenu=C.complete();return H;
}
bool UGateNXVIntroProgressComponent::HasVerifiedCaptions()const{return State&&State->Captions.loaded;}
int32 UGateNXVIntroProgressComponent::GetCaptionGroup()const{return State?gatevintro::Dialogue::key(State->Core):-1;}
bool UGateNXVIntroProgressComponent::IsGATEPALCollected()const{return State&&State->Core.early.story.gotPal;}
bool UGateNXVIntroProgressComponent::IsHardhatCollected()const{return State&&State->Core.early.story.gotHat;}
bool UGateNXVIntroProgressComponent::IsGearOpen()const{return State&&State->Core.early.story.gear;}
bool UGateNXVIntroProgressComponent::ReadCaptionPage(int32 Page,FString& Text,int32& Count)const{
    Text.Reset();Count=0;if(!HasVerifiedCaptions())return false;
    const int K=GetCaptionGroup();Count=int32(State->Captions.pages(K));if(Page<0||Page>=Count)return false;
    const auto& Cap=State->Captions.book.item[std::size_t(K)];
    for(std::size_t I=std::size_t(Page)*3;I<Cap.count&&I<std::size_t(Page+1)*3;++I){
        if(!Text.IsEmpty())Text.AppendChar(TCHAR('\n'));
        Text+=UTF8_TO_TCHAR(Cap.lines[I].data());
    }
    return true;
}
bool UGateNXVIntroProgressComponent::SampleCharacter(int64 Seq,bool Use,bool Cancel,bool Inventory,bool Strike,bool Final,float Dt){
    // v3 reports a transition rather than every accepted idle frame. Preserve that input contract.
    const int32 Before=GetPortStage();if(!State)return false;
    const auto& S=State->Core.early;bool Pal=S.story.gotPal,Hat=S.story.gotHat,Gear=S.story.gear;auto Opened=S.story.opened;auto Impacts=S.basement.impacts;bool Ready=S.landingReady();
    const uint64 Epoch=SessionEpoch;
    const bool Accepted=SampleCharacterInputs(Seq,Use,Cancel,Inventory,Strike,false,false,Final,Dt);
    if(!Accepted||Epoch!=SessionEpoch||!State)return Accepted;
    const auto& After=State->Core.early;
    return GetPortStage()!=Before||Pal!=After.story.gotPal||Hat!=After.story.gotHat||Gear!=After.story.gear||Ready!=After.landingReady()||Opened!=After.story.opened||Impacts!=After.basement.impacts;
}
bool UGateNXVIntroProgressComponent::SampleCharacterInputs(int64 Seq,bool Use,bool Cancel,bool Inventory,bool Strike,bool Throw,bool Held,bool Final,float Dt){
    if(Seq<=0||!State||!State->Intact())return false;
    const uint64 Epoch=SessionEpoch;
    const int Old=GetPortStage();auto& C=State->Core;const bool Ready=C.early.landingReady();
    gatevintro::Pose P{};double Pitch=0.;if(!ReadPose(State->Player.Get(),P,Pitch))return false;
    const auto Before=C.early.effectsOnly.instances;
    if(!C.frame(uint64(Seq),P,Pitch,{{Use,Cancel,Inventory,Strike,Final},Throw,Held},Dt))return false;
    State->Apply(Before);
    if(State->bPendingLand&&C.early.confirmLanded(::gatenx::intro_profile::Booth,P))State->bPendingLand=false;
    const int Now=C.stage();const bool Land=!Ready&&C.early.landingReady();const bool End=C.complete();const auto Landing=C.early.surface.landing;
    const std::vector<unsigned> Disabled=C.early.output.disabled;
    double FloorZ=0.;const bool HasFloor=Land&&C.early.resolveLandingHeight(FloorZ);
    // Dynamic delegates may restart/destroy the session. Never replay effects from a stale run after a callback.
    for(unsigned Id:Disabled){OnSourceColliderDisabled.Broadcast(int32(Id));if(Epoch!=SessionEpoch||!IsValid(this))return true;}
    if(Now!=Old){OnPortStageChanged.Broadcast(Now);if(Epoch!=SessionEpoch||!IsValid(this))return true;}
    if(HasFloor){OnLowerLandingRequested.Broadcast(FVector(Landing.x*100.,Landing.y*100.,FloorZ*100.),float(Landing.yaw));
        if(Epoch!=SessionEpoch||!IsValid(this))return true;
        if(bPlaceAtVerifiedLowerLanding&&!State->bPendingLand&&State->Core.early.landingReady())PlaceAtVerifiedLowerLanding();}
    if(End)OnReturnToMainMenuRequested.Broadcast();
    return true;
}
bool UGateNXVIntroProgressComponent::PlaceAtVerifiedLowerLanding(){
    if(!State||!State->Intact()||!State->Core.early.landingReady())return false;
    auto* Ch=State->Player.Get();auto* Cap=Ch?Ch->GetCapsuleComponent():nullptr;double FloorZ=0.;
    if(!Cap||Ch->GetRootComponent()!=Cap||!State->Core.early.resolveLandingHeight(FloorZ))return false;
    const auto& L=State->Core.early.surface.landing;const FRotator Yaw(0.,L.yaw,0.);
    // Use real capsule size and checked collision. World may reject the target; never finish the lift in that case.
    const FVector Want(L.x*100.,L.y*100.,FloorZ*100.+Cap->GetScaledCapsuleHalfHeight()+2.);
    if(!Ch->TeleportTo(Want,Yaw,false,false))return false;
    Ch->GetCharacterMovement()->StopMovementImmediately();if(auto* Controller=Ch->GetController())Controller->SetControlRotation(Yaw);
    State->bPendingLand=true;return true;
}
bool UGateNXVIntroProgressComponent::ConfirmLowerLanding(int32 Id){
    gatevintro::Pose P{};double Pitch=0.;if(!State||Id!=::gatenx::intro_profile::Booth||!ReadPose(State->Player.Get(),P,Pitch)||!State->Core.early.confirmLanded(::gatenx::intro_profile::Booth,P))return false;
    State->bPendingLand=false;OnPortStageChanged.Broadcast(GetPortStage());return true;
}
