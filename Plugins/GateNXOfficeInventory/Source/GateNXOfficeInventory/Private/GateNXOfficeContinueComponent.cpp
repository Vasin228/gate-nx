#include "GateNXOfficeContinueComponent.h"
#include "GateNXOfficeSlotFiles.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Misc/PackageName.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "CoreGlobals.h"
#include "UObject/Package.h"

namespace {
namespace oc=gatenx::office_continue;
namespace bench=office::bench;
using oc::Snapshot;
bool IsOfficeLevel(const UWorld* W) {
    if(!W || !oc::HasLocalOfficeWorld)return false;
    FString N=W->GetMapName();N.RemoveFromStart(W->StreamingLevelsPrefix);
    return N==TEXT("Facility_Office1")&&FPackageName::GetLongPackagePath(W->GetOutermost()->GetName())==TEXT("/Game/GateNX/Office1");
}
FVector Cm(bench::V P){return FVector(P.x*100.,P.y*100.,P.z*100.);}
bench::V Metres(FVector P){return {P.X*.01,P.Y*.01,P.Z*.01};}
FName SourceTag(const TCHAR* Kind,unsigned Id){
    return FName(*FString::Printf(TEXT("GateNX.Office1.%s.%u"),Kind,Id));
}
uint32 SourceComponent(const UPrimitiveComponent* C){
    if(!IsValid(C))return 0;
    const FString Prefix(TEXT("GateNX.Office1.Component."));uint32 Result=0;
    for(const FName& Tag:C->ComponentTags){
        FString S=Tag.ToString();if(!S.RemoveFromStart(Prefix))continue;
        if(S.IsEmpty()||S.Len()>8||Result!=0)return 0;
        int32 Number=0;for(TCHAR Ch:S){if(Ch<'0'||Ch>'9')return 0;Number=Number*10+(Ch-'0');}
        if(Number<=0||S!=FString::FromInt(Number))return 0;
        Result=uint32(Number);
    }
    return Result;
}
using OutletMap=TMap<int32,TWeakObjectPtr<UPrimitiveComponent>>;
bool SameBasis(const UPrimitiveComponent* C,const bench::power::Socket& S){
    const auto D=bench::power::front(S);const FVector Front=C->GetForwardVector(),Up=C->GetUpVector();
    return FVector::DistSquared(Front,FVector(D.x,D.y,D.z))<.000025&&FVector::DistSquared(Up,FVector::UpVector)<.000025&&
        FVector::DistSquared(C->GetComponentTransform().GetScale3D(),FVector::OneVector)<.000025;
}
bool IsSocket(UWorld* W,const UPrimitiveComponent* C,const bench::power::Socket& S){
    if(!IsValid(C)||C->GetWorld()!=W||!C->ComponentHasTag(SourceTag(TEXT("Actor"),S.id))||SourceComponent(C)!=S.mesh)return false;
    return SameBasis(C,S)&&FVector::Dist(C->GetComponentLocation(),Cm(S.origin))<=.25;
}
struct Pair {uint32 Socket,Plug;};
#if __has_include("OfficeSocketPairs.private.inl")
#include "OfficeSocketPairs.private.inl"
#else
constexpr std::array<Pair,0> VerifiedPairs{};
#endif

bool IsPlug(UWorld* W,const UPrimitiveComponent* C,const bench::power::Socket& S){
    if(!IsValid(C)||C->GetWorld()!=W||!C->ComponentHasTag(SourceTag(TEXT("Actor"),S.id))||!SameBasis(C,S)||FVector::Dist(C->GetComponentLocation(),Cm(S.origin))>.25)return false;
    for(const auto& P:VerifiedPairs)if(P.Socket==S.mesh)return P.Plug==SourceComponent(C);
    return false;
}
bool ValidReceiver(UWorld* W,const UPrimitiveComponent* C,const bench::Anchor& A){
    if(!IsValid(C)||!A.support||C->GetWorld()!=W||!C->IsRegistered()||!C->IsVisible()||
        !C->ComponentHasTag(FName(TEXT("GateNX.Office1.PlayerWorkbench"))))return false;
    const auto P=A.pose;
    return FVector::Dist(C->GetComponentLocation(),Cm(P.floor))<=.3&&
        FVector::DistSquared(C->GetForwardVector(),FVector(std::cos(P.yaw),std::sin(P.yaw),0))<.000025&&
        FVector::DistSquared(C->GetUpVector(),FVector::UpVector)<.000025;
}
struct RealScene {
    UWorld* World;
    AActor* Owner;
    const gate_nx::office_doors::Bundle& Doors;
    const OutletMap& Outlets;
    const OutletMap& Plugs;
    bool West=false;
    UPrimitiveComponent* Receiver=nullptr;
    bench::Anchor ActiveAnchor{};
    bool receiverReady(const bench::Anchor& A)const{return ValidReceiver(World,Receiver,A);}
    bool registered(const bench::power::Socket& S)const {
        auto O=Outlets.Find(int32(S.id));auto P=Plugs.Find(int32(S.id));
        return O&&P&&IsSocket(World,O->Get(),S)&&IsPlug(World,P->Get(),S);
    }
    bool receiverSight(bench::V A,bench::V B)const {
        auto Q=Query();if(!receiverReady(ActiveAnchor))return false;
        Q.AddIgnoredComponent(Receiver);FHitResult H;
        return !World->LineTraceSingleByChannel(H,Cm(A),Cm(B),ECC_Visibility,Q)||(!H.bStartPenetrating&&H.Time>.985f);
    }
    FCollisionQueryParams Query()const {return FCollisionQueryParams(FName(TEXT("GateNXOfficeContinue")),true,Owner);}
    bool atriumFloor(double X,double Y,double Low,double High,double& Z)const {
        if(!IsOfficeLevel(World))return false;
        FHitResult H;if(!World->LineTraceSingleByChannel(H,Cm({X,Y,High}),Cm({X,Y,Low}),ECC_Pawn,Query())||
            H.bStartPenetrating||H.ImpactNormal.Z<=.5f||!SourceComponent(H.GetComponent()))return false;
        Z=H.ImpactPoint.Z*.01;return std::isfinite(Z);
    }
    bool poseFits(double X,double Y,double Z,bool Crouched)const {
        double Floor=0.;if(!atriumFloor(X,Y,Z-.055,Z+.055,Floor)||std::abs(Floor-Z)>.055)return false;
        const double H=Crouched?.93:1.76;
        // Test an actual Unreal pawn capsule, with a small ground clearance on the just-verified contact surface.
        constexpr double Eps=.012;
        return !World->OverlapBlockingTestByChannel(Cm({X,Y,Floor+H*.5+Eps}),FQuat::Identity,ECC_Pawn,
            FCollisionShape::MakeCapsule(28.5f,float((H*.5-Eps)*100.)),Query());
    }
    bool allowed(bench::Pose P)const {
#if __has_include("OfficeSupportEdge.private.inl")
#include "OfficeSupportEdge.private.inl"
#else
        (void)P;return false;
#endif
    }
    bool blocked(bench::Pose P)const {
        if(!World)return true;
        constexpr double Lo=bench::FloorTolerance+.003,Hi=2*bench::HalfZ,Mid=(Lo+Hi)*.5;
        const FVector Center=Cm(P.floor+bench::V{0,0,Mid});
        const FVector Ext((bench::HalfX+bench::AccessClearance)*100.,(bench::HalfY+bench::AccessClearance)*100.,(Hi-Lo)*50.);
        const auto Shape=FCollisionShape::MakeBox(Ext);
        return World->OverlapBlockingTestByChannel(Center,FQuat(FVector::UpVector,P.yaw),ECC_Visibility,Shape,Query());
    }
    bench::Hit trace(bench::V A,bench::V B)const {
        if(!World)return {};
        FHitResult H;
        if(!World->LineTraceSingleByChannel(H,Cm(A),Cm(B),ECC_Visibility,Query())||H.bStartPenetrating)return {};
        auto Id=SourceComponent(H.GetComponent());if(!Id)return {};
        return {Metres(H.ImpactPoint),{H.ImpactNormal.X,H.ImpactNormal.Y,H.ImpactNormal.Z},true,Id};
    }
    bool socketSegment(bench::V A,bench::V B,unsigned Mesh,float Minimum,bool bIgnoreReceiver)const {
        if(!IsOfficeLevel(World))return false;
        const bench::power::Socket* S=nullptr;
        for(const auto& P:bench::power::pinned::Active)if(P.mesh==Mesh){S=&P;break;}
        if(!S)return false;
        const auto* Found=Outlets.Find(int32(S->id));
        UPrimitiveComponent* C=Found?Found->Get():nullptr;
        auto Plug=Plugs.Find(int32(S->id));auto* P=Plug?Plug->Get():nullptr;
        if(!IsSocket(World,C,*S)||!IsPlug(World,P,*S))return false;
        // The socket and the authored removable plug are separate imported components of this exact outlet.
        // Never ignore an entire actor, a generic plug mesh, a wall or a neighboring socket.
        auto Q=Query();Q.AddIgnoredComponent(C);Q.AddIgnoredComponent(P);
        if(bIgnoreReceiver&&receiverReady(ActiveAnchor))Q.AddIgnoredComponent(Receiver);
        FHitResult H;return !World->LineTraceSingleByChannel(H,Cm(A),Cm(B),ECC_Visibility,Q)||
            (!H.bStartPenetrating&&H.Time>Minimum);
    }
    bool cable(bench::V A,bench::V B,unsigned Mesh)const {return socketSegment(A,B,Mesh,.992f,true);}
    bool outletSight(bench::V A,bench::V B,unsigned Mesh)const {return socketSegment(A,B,Mesh,.99f,false);}
};
oc::SlotFiles FileSlots(const FString& Dir){
#if PLATFORM_WINDOWS
    return oc::SlotFiles(std::filesystem::path(*Dir));
#else
    return oc::SlotFiles(std::filesystem::path(TCHAR_TO_UTF8(*Dir)));
#endif
}
EGateNXOfficeSlotResult ToResult(oc::Status S){return static_cast<EGateNXOfficeSlotResult>(S);}
bool ControllerAim(UWorld* World,AActor* Owner,APlayerController* PC,gatenx::office_cable::Aim& Out){
    if(!IsOfficeLevel(World)||!IsValid(PC)||PC->GetWorld()!=World||!PC->IsLocalController()||World->IsPaused())return false;
    auto* C=Cast<ACharacter>(PC->GetPawn());if(!IsValid(C)||(Owner!=C&&Owner!=PC)||PC->GetViewTarget()!=C)return false;
    const auto* M=C->GetCharacterMovement();if(!IsValid(M))return false;
    FVector Eye;FRotator View;PC->GetPlayerViewPoint(Eye,View);if(Eye.ContainsNaN()||View.ContainsNaN())return false;
    const auto D=View.Vector();Out={Metres(Eye),{D.X,D.Y,D.Z},M->IsMovingOnGround(),!M->IsCrouching()};return true;
}
void ClearModal(UGateNXOfficeWorkbenchComponent* Station,UGateNXOfficeInventoryComponent* Inv){
    if(IsValid(Station)){Station->BindOfficeInventory(nullptr);Station->BindOfficeInventory(Inv);}
}
}
UGateNXOfficeContinueComponent::UGateNXOfficeContinueComponent(){PrimaryComponentTick.bCanEverTick=false;}
void UGateNXOfficeContinueComponent::BindOfficeComponents(UGateNXOfficeInventoryComponent* Inv,UGateNXOfficeWorkbenchComponent* Bench){
    if(Items.Get()==Inv&&Station.Get()==Bench)return;
    if(IsValid(Station.Get()))Station->BindOfficeInventory(nullptr);
    Items=Inv;Station=Bench;State={};CableInput.clear();BenchReceiver.Reset();LastPowerInputFrame=LastRecipeInputFrame=LastRecipeOpenedFrame=LastClockFrame=MAX_uint64;bReady=bPoseSaveable=bLastAtrium=false;Outlets.Reset();Plugs.Reset();
    if(IsValid(Station.Get()))Station->BindOfficeInventory(Inv);
}
bool UGateNXOfficeContinueComponent::BeginOfficeRun(int32 CareerWord,EGateNXOfficeWorldRule WorldRule,int64 SessionSeed,FVector Feet,FRotator View){
    if(!IsValid(Items.Get())||!IsValid(Station.Get())||!IsOfficeLevel(GetWorld())||Feet.ContainsNaN()||View.ContainsNaN())return false;
    Snapshot Next{};gatenx::gear::Inventory NextInv;
    if(!oc::begin(Next,uint32(CareerWord),static_cast<gatenx::gear::WorldRule>(WorldRule),uint64(SessionSeed),
          float(Feet.X*.01),float(Feet.Y*.01),float(Feet.Z*.01),float(View.Yaw),float(View.Pitch))||!oc::rebuild(Next,NextInv))return false;
    ClearModal(Station.Get(),Items.Get());Items->Projection=NextInv;State=Next;
    CableInput.clear();BenchReceiver.Reset();LastPowerInputFrame=LastRecipeInputFrame=LastRecipeOpenedFrame=LastClockFrame=MAX_uint64;
    bReady=true;bPoseSaveable=bLastAtrium=false;return true; // require a fresh grounded, clear pose witness at save time
}
bool UGateNXOfficeContinueComponent::SyncOfficeSources(const FGateNXOfficeSourceHistory& S,const FGateNXOfficePlacement& P){
    if(!bReady||!IsValid(Items.Get())||S.VentBits<0||S.VentBits>15||S.WorkshopPicks<0||S.WorkshopPicks>31||
       S.Desktop0Strikes<0||S.Desktop1Strikes<0||S.Desktop0Fans<0||S.Desktop1Fans<0||
       S.FirstPipeRoll<0||S.SecondPipeRoll<0||S.SecondPipePhase<0||S.SecondPipePhase>3||
       P.SupportComponentId<0||P.SocketActorId<0||P.FloorCm.ContainsNaN()||!FMath::IsFinite(P.YawDegrees))return false;
    auto Old=oc::sources(State);
    oc::Sources Next{uint32(S.VentBits),uint8(S.WorkshopPicks),S.bWorkshopBandage,
        {{unsigned(S.Desktop0Strikes),S.bDesktop0Claimed,unsigned(S.Desktop0Fans)},
         {unsigned(S.Desktop1Strikes),S.bDesktop1Claimed,unsigned(S.Desktop1Fans)}},
        S.bScrewdriverEquipped,Old.annex,{unsigned(S.FirstPipeRoll),S.bFirstPipeHarvested,S.bWorkbenchOwned},
        {static_cast<oc::ps::PipePhase>(S.SecondPipePhase),unsigned(S.SecondPipeRoll)},S.bExtraClothPicked,S.bExtraClothBandage};
    oc::bs::State Placement{{{Metres(P.FloorCm),FMath::DegreesToRadians(P.YawDegrees)},uint32(P.SupportComponentId)},uint32(P.SocketActorId)};
    if(P.SocketActorId&&!oc::findSocket(uint32(P.SocketActorId)))return false;
    // Physical ownership cannot teleport/unplug a currently carried/connected bench on a stale tracked-world update.
    if((State.bench.socket||CableInput.carrying())&&(State.bench.anchor.support!=Placement.anchor.support||
       bench::dot(State.bench.anchor.pose.floor-Placement.anchor.pose.floor,State.bench.anchor.pose.floor-Placement.anchor.pose.floor)>1.e-14||
       std::abs(State.bench.anchor.pose.yaw-Placement.anchor.pose.yaw)>1.e-9))return false;
    // Once a controller is routing power, the connected ID comes only from Use/unplug, not a stale actor snapshot.
    if(LastPowerInputFrame!=MAX_uint64&&State.bench.socket!=Placement.socket)return false;
    Snapshot New{};gatenx::gear::Inventory Restored;
    const auto Time=(LastClockFrame==MAX_uint64)?office::worldclock::Snapshot{P.WorldSeconds}:State.clock;
    if(!oc::refreshSources(State,Items->Projection,Next,Placement,Time,New,Restored))return false;
    State=New;Items->Projection=Restored;return true;
}
bool UGateNXOfficeContinueComponent::ReadOfficeSources(FGateNXOfficeSourceHistory& S,FGateNXOfficePlacement& P)const{
    S={};P={};if(!bReady)return false;const auto V=oc::sources(State);
    S.VentBits=int32(V.vent);S.WorkshopPicks=V.picks;S.bWorkshopBandage=V.bandage;
    S.Desktop0Strikes=int32(V.desktops[0].strikes);S.Desktop1Strikes=int32(V.desktops[1].strikes);
    S.bDesktop0Claimed=V.desktops[0].claimed;S.bDesktop1Claimed=V.desktops[1].claimed;
    S.Desktop0Fans=int32(V.desktops[0].fans);S.Desktop1Fans=int32(V.desktops[1].fans);
    S.bScrewdriverEquipped=V.toolEquipped;S.FirstPipeRoll=int32(V.first.metal);S.bFirstPipeHarvested=V.first.harvested;
    S.bWorkbenchOwned=V.first.bench;S.SecondPipePhase=int32(V.second.phase);S.SecondPipeRoll=int32(V.second.metal);
    S.bExtraClothPicked=V.extraCloth;S.bExtraClothBandage=V.extraBandage;
    P.SupportComponentId=int32(State.bench.anchor.support);P.SocketActorId=int32(State.bench.socket);
    P.FloorCm=Cm(State.bench.anchor.pose.floor);P.YawDegrees=FMath::RadiansToDegrees(State.bench.anchor.pose.yaw);
    P.WorldSeconds=State.clock.seconds;return true;
}
int32 UGateNXOfficeContinueComponent::GetOfficeCareerWord()const{
    return bReady&&State.base.careerStatePresent()?int32(State.base.careerWord()):0;
}
bool UGateNXOfficeContinueComponent::SetOfficeCareerWord(int32 Word){
    return bReady&&oc::setCareerWord(State,uint32(Word));
}
EGateNXOfficeWorldRule UGateNXOfficeContinueComponent::GetSavedOfficeWorldRule()const{
    return bReady?static_cast<EGateNXOfficeWorldRule>(State.base.worldRule()):EGateNXOfficeWorldRule::LegacyUnknown;
}
bool UGateNXOfficeContinueComponent::UpdateOfficeCheckpointPose(FVector Feet,FRotator View,int32 Preset,bool Door,bool Crouched,bool Grounded,bool Clear){
    bPoseSaveable=false;if(!bReady||Feet.ContainsNaN()||View.ContainsNaN())return false;
    auto Temp=State;bPoseSaveable=oc::pose(Temp,float(Feet.X*.01),float(Feet.Y*.01),float(Feet.Z*.01),float(View.Yaw),float(View.Pitch),
        Preset,Door,Crouched,Grounded,Clear);if(bPoseSaveable){State=Temp;PoseWitnessFrame=GFrameCounter;}return bPoseSaveable;
}
bool UGateNXOfficeContinueComponent::ReadOfficePose(FVector& Feet,FRotator& View,int32& Preset,bool& Door,bool& Crouched)const{
    Feet=FVector::ZeroVector;View=FRotator::ZeroRotator;Preset=0;Door=Crouched=false;if(!bReady)return false;
    Feet=Cm({State.base.x,State.base.y,State.base.z});View=FRotator(State.base.pitch,State.base.yaw,0);
    Preset=int32(State.base.preset);Door=State.base.door!=0;Crouched=State.base.ventState().crouch();return true;
}
bool UGateNXOfficeContinueComponent::SetOfficeDoorBundle(const TArray<uint8>& Bytes,bool West){
    bWest=false;const bool Ok=Doors.read(Bytes.GetData(),size_t(Bytes.Num()))==gate_nx::office_doors::Status::Ready;
    if(Ok){bWest=West;}
    return Ok;
}
bool UGateNXOfficeContinueComponent::RegisterOfficeOutlet(int32 Id,UPrimitiveComponent* C,UPrimitiveComponent* P){
    auto* S=oc::findSocket(uint32(Id));if(!S||!IsOfficeLevel(GetWorld())||!IsSocket(GetWorld(),C,*S)||!IsPlug(GetWorld(),P,*S))return false;
    if(const auto* Old=Outlets.Find(Id);Old&&Old->IsValid()&&Old->Get()!=C)return false;
    if(const auto* Old=Plugs.Find(Id);Old&&Old->IsValid()&&Old->Get()!=P)return false;
    Outlets.Add(Id,C);Plugs.Add(Id,P);return true;
}
EGateNXOfficeSlotResult UGateNXOfficeContinueComponent::SaveOffice(const FString& Dir){
    if(!bReady||!bPoseSaveable||PoseWitnessFrame!=GFrameCounter||!IsValid(Items.Get())||!IsValid(Station.Get())||!IsOfficeLevel(GetWorld()))return EGateNXOfficeSlotResult::Refused;
    // A witness is consumed even if disk fails. The controller obtains a current pose on every Save press.
    bPoseSaveable=false;auto Disk=FileSlots(Dir);auto Now=State;
    if(!oc::capture(State,Items->Projection,Now))return EGateNXOfficeSlotResult::Refused;
    RealScene Scene{GetWorld(),GetOwner(),Doors,Outlets,Plugs,bWest,BenchReceiver.Get(),State.bench.anchor};
    if(!Scene.poseFits(Now.base.x,Now.base.y,Now.base.z,Now.base.ventState().crouch()))return EGateNXOfficeSlotResult::Refused;
    if(Now.bench.socket){
        if(oc::route(Now.bench,Now.bench.socket,[&](auto A,auto B,unsigned Id){return Scene.cable(A,B,Id);})!=bench::power::Route::Ready)Now.bench.socket=0;
    }
    const auto R=oc::save(Disk,Now,Items->Projection);if(R==oc::Status::Ready)State=Now;
    return ToResult(R);
}
EGateNXOfficeSlotResult UGateNXOfficeContinueComponent::ContinueOffice(const FString& Dir,EGateNXRestoredBench& BenchResult){
    return ContinueOfficeCoordinated(Dir,BenchResult,[](int32){return true;});
}
EGateNXOfficeSlotResult UGateNXOfficeContinueComponent::ContinueOfficeCoordinated(const FString& Dir,EGateNXRestoredBench& BenchResult,TFunctionRef<bool(int32)> AdoptCareer){
    return ContinueOfficeWithPose(Dir,BenchResult,[&](int32 W,FVector,FRotator,int32,bool,bool){return AdoptCareer(W);});
}
EGateNXOfficeSlotResult UGateNXOfficeContinueComponent::ContinueOfficeWithPose(const FString& Dir,EGateNXRestoredBench& BenchResult,TFunctionRef<bool(int32,FVector,FRotator,int32,bool,bool)> Adopt){
    return LoadOfficePair(Dir,nullptr,BenchResult,Adopt);
}
EGateNXOfficeSlotResult UGateNXOfficeContinueComponent::ImportCP215Office(const FString& Dir,const FString& SessionLabel,EGateNXRestoredBench& BenchResult){
    return LoadOfficePair(Dir,&SessionLabel,BenchResult,[](int32,FVector,FRotator,int32,bool,bool){return true;});
}
EGateNXOfficeSlotResult UGateNXOfficeContinueComponent::LoadOfficePair(const FString& Dir,const FString* LegacySession,EGateNXRestoredBench& BenchResult,TFunctionRef<bool(int32,FVector,FRotator,int32,bool,bool)> Adopt){
    BenchResult=EGateNXRestoredBench::Packed;
    if(!IsValid(Items.Get())||!IsValid(Station.Get())||!IsOfficeLevel(GetWorld()))return EGateNXOfficeSlotResult::Refused;
    RealScene Scene{GetWorld(),GetOwner(),Doors,Outlets,Plugs,bWest,nullptr,{}};auto Disk=FileSlots(Dir);oc::Resumed Next;
    if(LegacySession&&!Disk.selectOriginalReadOnly(std::string(TCHAR_TO_UTF8(**LegacySession))))return EGateNXOfficeSlotResult::Refused;
    const auto R=oc::resume(Disk,Scene,Next);if(R!=oc::Status::Ready)return ToResult(R);
    const int32 CareerWord=Next.state.base.careerStatePresent()?int32(Next.state.base.careerWord()):0;
    const auto& R0=Next.state.base;
    if(!Adopt(CareerWord,Cm({R0.x,R0.y,R0.z}),FRotator(R0.pitch,R0.yaw,0),int32(R0.preset),R0.door!=0,R0.ventState().crouch()))return EGateNXOfficeSlotResult::Refused;
    CableInput.clear();BenchReceiver.Reset();LastPowerInputFrame=LastRecipeInputFrame=LastRecipeOpenedFrame=LastClockFrame=MAX_uint64;
    ClearModal(Station.Get(),Items.Get());State=Next.state;Items->Projection=Next.inventory;bReady=true;bPoseSaveable=false;
    bLastAtrium=Next.pawn==oc::PawnResume::AtriumFallback;BenchResult=static_cast<EGateNXRestoredBench>(Next.placement);OnOfficeResumed.Broadcast(BenchResult);return EGateNXOfficeSlotResult::Ready;
}
EGateNXWorkbenchPower UGateNXOfficeContinueComponent::GetVerifiedWorkbenchPower()const{
    if(!bReady)return EGateNXWorkbenchPower::Unpowered;
    RealScene Scene{GetWorld(),GetOwner(),Doors,Outlets,Plugs,bWest,BenchReceiver.Get(),State.bench.anchor};
    return static_cast<EGateNXWorkbenchPower>(oc::linkState(State,[&](auto A,auto B,unsigned Id){return Scene.cable(A,B,Id);}));
}

EGateNXOfficeStoryResult UGateNXOfficeContinueComponent::CommitOfficeStoryEvent(EGateNXOfficeStoryEvent Event,int32 Source){
    if(!bReady||Source<0||!IsOfficeLevel(GetWorld()))return EGateNXOfficeStoryResult::Invalid;
    return static_cast<EGateNXOfficeStoryResult>(oc::story(State,uint32(Event),uint32(Source)));
}
int32 UGateNXOfficeContinueComponent::GetTrackedOfficeQuest()const{return bReady?int32(State.base.trackedQuest):0;}
int32 UGateNXOfficeContinueComponent::GetOfficeQuestStatus(int32 QuestId)const{
    if(!bReady||QuestId<=0||!oc::wire::prog::State::findQuest(uint32(QuestId)))return -1;
    return State.base.progression.quests[QuestId];
}

bool UGateNXOfficeContinueComponent::DidContinueUseAtrium()const{return bReady&&bLastAtrium;}

bool UGateNXOfficeContinueComponent::RegisterOfficeBenchReceiver(UPrimitiveComponent* Receiver){
    if(!Receiver){BenchReceiver.Reset();return true;}
    if(!bReady||!State.base.pipeState().bench||!IsOfficeLevel(GetWorld())||!ValidReceiver(GetWorld(),Receiver,State.bench.anchor))return false;
    if(BenchReceiver.IsValid()&&BenchReceiver.Get()!=Receiver)return false;
    BenchReceiver=Receiver;return true;
}
int32 UGateNXOfficeContinueComponent::GetHeldOfficeOutlet()const{return int32(CableInput.held());}
int32 UGateNXOfficeContinueComponent::GetConnectedOfficeOutlet()const{return bReady?int32(State.bench.socket):0;}
EGateNXOfficeCableAction UGateNXOfficeContinueComponent::RouteOfficePowerEdges(APlayerController* PC,bool Use,bool Cancel,bool OtherModal,bool HigherPriority){
    using E=gatenx::office_cable::Event;using R=EGateNXOfficeCableAction;
    if(LastPowerInputFrame==GFrameCounter)return R::NoTarget;
    gatenx::office_cable::Aim Aim{};
    if(!bReady||!IsValid(Items.Get())||!IsValid(Station.Get())||!ControllerAim(GetWorld(),GetOwner(),PC,Aim)){
        CableInput.clear();return R::NoTarget;
    }
    LastPowerInputFrame=GFrameCounter;
    RealScene Scene{GetWorld(),GetOwner(),Doors,Outlets,Plugs,bWest,BenchReceiver.Get(),State.bench.anchor};
    const auto R0=CableInput.press(State,Aim,Scene,Use,Cancel,!OtherModal&&!Station->IsRecipeOpen(),HigherPriority);
    if(R0.event==E::AimAtRecipe){
        FGateNXWorkbenchConditions G;G.bTargetIsPlacedBench=true;G.Power=GetVerifiedWorkbenchPower();
        G.bPowerRouteStillValid=G.Power==EGateNXWorkbenchPower::LinkedDay||G.Power==EGateNXWorkbenchPower::LinkedNight;
        oc::Snapshot Captured{};G.bRecipeResourcesReady=oc::capture(State,Items->Projection,Captured);
        const auto Opened=Station->OpenRecipe(G);
        if(Opened==EGateNXWorkbenchResult::Opened){LastRecipeOpenedFrame=GFrameCounter;return R::RecipeOpened;}
        if(Opened==EGateNXWorkbenchResult::Unpowered)return R::RecipeUnpowered;
        if(Opened==EGateNXWorkbenchResult::PowerUnknown)return R::RecipePowerUnknown;
        return R::RecipeUnavailable;
    }
    return static_cast<R>(R0.event);
}
EGateNXOfficeCableAction UGateNXOfficeContinueComponent::PollOfficePowerKeys(APlayerController* PC,FKey Use,FKey Cancel,bool Busy,bool Claimed){
    if(!IsValid(PC)||!Use.IsValid()||!Cancel.IsValid()||Use==Cancel){CableInput.clear();return EGateNXOfficeCableAction::NoTarget;}
    return RouteOfficePowerEdges(PC,PC->WasInputKeyJustPressed(Use),PC->WasInputKeyJustPressed(Cancel),Busy,Claimed);
}
EGateNXWorkbenchResult UGateNXOfficeContinueComponent::RouteBoundOfficeRecipe(APlayerController* PC,bool Cancel,bool EscapeHeld,bool EscapePressed,bool Confirm,bool GameplayActive){
    if(LastRecipeInputFrame==GFrameCounter)return EGateNXWorkbenchResult::Closed;
    if(!bReady||!IsValid(Items.Get())||!IsValid(Station.Get()))return EGateNXWorkbenchResult::Unavailable;
    LastRecipeInputFrame=GFrameCounter;
    gatenx::office_cable::Aim Aim{};const bool Active=GameplayActive&&ControllerAim(GetWorld(),GetOwner(),PC,Aim);
    RealScene Scene{GetWorld(),GetOwner(),Doors,Outlets,Plugs,bWest,BenchReceiver.Get(),State.bench.anchor};
    FGateNXWorkbenchConditions G;G.bTargetIsPlacedBench=Active&&gatenx::office_cable::aimedAtBench(State,Aim,Scene);
    G.bCarryingPowerCable=CableInput.carrying();G.Power=GetVerifiedWorkbenchPower();
    G.bPowerRouteStillValid=G.Power==EGateNXWorkbenchPower::LinkedDay||G.Power==EGateNXWorkbenchPower::LinkedNight;
    oc::Snapshot Captured{};G.bRecipeResourcesReady=oc::capture(State,Items->Projection,Captured);
    const auto Result=Station->RouteRecipeInput(G,State.gear.extraPicked,State.gear.extraBandage,Cancel||!Active,EscapeHeld,EscapePressed,Confirm&&Active&&LastRecipeOpenedFrame!=GFrameCounter);
    if(Result==EGateNXWorkbenchResult::Crafted){
        // The v3 transaction owns both debits and the output; do not make a second manual exchange.
        oc::Snapshot After{};if(oc::capture(State,Items->Projection,After))State=After;
    }
    return Result;
}

void UGateNXOfficeContinueComponent::CancelOfficeTransientInput(){
    CableInput.clear();
    if(IsValid(Items.Get())&&IsValid(Station.Get()))ClearModal(Station.Get(),Items.Get());
}
bool UGateNXOfficeContinueComponent::AdvanceVerifiedOfficeClock(APlayerController* PC,double Dt,bool Focused){
    if(!bReady||LastClockFrame==GFrameCounter||!Focused||!FMath::IsFinite(Dt)||Dt<=0||State.base.progress.hp==0)return false;
    gatenx::office_cable::Aim Unused{};if(!ControllerAim(GetWorld(),GetOwner(),PC,Unused))return false;
    bench::power::FreshClock Clock;if(!Clock.restore(State.clock))return false;
    Clock.advance(Dt,true,true,false,true);State.clock=Clock.snapshot();LastClockFrame=GFrameCounter;return true;
}
