#include "GateNXOfficeContinueComponent.h"
#include "Engine/World.h"
#include "Misc/PackageName.h"

namespace {
bool IsOfficeVitalsWorld(const UWorld* W){
    if(!W||W->GetNetMode()!=NM_Standalone)return false;
    FString N=W->GetMapName();N.RemoveFromStart(W->StreamingLevelsPrefix);
    return N==TEXT("Facility_Office1")&&FPackageName::GetLongPackagePath(W->GetOutermost()->GetName())==TEXT("/Game/GateNX/Office1");
}
}
bool UGateNXOfficeContinueComponent::ReadOfficeVitalsCP215(gatenx::office_vitals::View& Out)const{
    return bReady&&IsOfficeVitalsWorld(GetWorld())&&gatenx::office_vitals::view(State,Out);
}
bool UGateNXOfficeContinueComponent::ChangeOfficeVitalsCP215(gatenx::office_vitals::Action Action,uint32 Ticks,bool bMovingSprint,int32 ExpectedCareerWord,
    gatenx::office_vitals::View& Out,TFunctionRef<bool(int32)> AdoptCareer){
    if(!bReady||!IsOfficeVitalsWorld(GetWorld()))return false;
    return gatenx::office_vitals::change(State,Action,Ticks,bMovingSprint,uint32(ExpectedCareerWord),Out,
        [&](uint32 W){return AdoptCareer(int32(W));});
}
