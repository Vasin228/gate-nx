#include "GateNXOfficeWorkbenchComponent.h"
#include "GateNXOfficeInventoryComponent.h"
namespace {
namespace wb=gatenx::craft;
wb::Context ToContext(const FGateNXWorkbenchConditions& C) {
    return { C.bTargetIsPlacedBench, C.bCarryingPowerCable, static_cast<wb::Link>(C.Power),
             C.bPowerRouteStillValid, C.bRecipeResourcesReady };
}
EGateNXWorkbenchResult ToUE(wb::Result r) {
#define GNX_WB_CASE(x) case wb::Result::x: return EGateNXWorkbenchResult::x
    switch(r) {
        GNX_WB_CASE(Closed); GNX_WB_CASE(Opened); GNX_WB_CASE(Ready); GNX_WB_CASE(Cancelled);
        GNX_WB_CASE(HeldCancelConsumed); GNX_WB_CASE(ReturnToTitleRequested); GNX_WB_CASE(NeedBench);
        GNX_WB_CASE(Unpowered); GNX_WB_CASE(PowerUnknown); GNX_WB_CASE(Unavailable);
        GNX_WB_CASE(NeedMaterials); GNX_WB_CASE(AlreadyMade); GNX_WB_CASE(NoRoom); GNX_WB_CASE(Crafted);
    }
#undef GNX_WB_CASE
    return EGateNXWorkbenchResult::Unavailable;
}
}
UGateNXOfficeWorkbenchComponent::UGateNXOfficeWorkbenchComponent() { PrimaryComponentTick.bCanEverTick=false; }
void UGateNXOfficeWorkbenchComponent::BindOfficeInventory(UGateNXOfficeInventoryComponent* Inventory) {
    if(Inventory!=BoundInventory.Get()){ Session.reset(); BoundInventory=Inventory; }
}
EGateNXWorkbenchResult UGateNXOfficeWorkbenchComponent::OpenRecipe(const FGateNXWorkbenchConditions& C) {
    if(!IsValid(BoundInventory.Get())){ Session.reset(); return EGateNXWorkbenchResult::Unavailable; }
    return ToUE(Session.enter(BoundInventory->Projection,ToContext(C)));
}
EGateNXWorkbenchResult UGateNXOfficeWorkbenchComponent::RouteRecipeInput(const FGateNXWorkbenchConditions& C,
    bool bExtraClothPicked, bool bExtraClothUsedForBandage, bool bCancelModal, bool bEscapeHeld, bool bEscapePressed, bool bConfirmPressed) {
    if(!IsValid(BoundInventory.Get())){ Session.reset(); return EGateNXWorkbenchResult::Unavailable; }
    auto r=Session.input(BoundInventory->Projection,ToContext(C),{bExtraClothPicked,bExtraClothUsedForBandage},
                         bCancelModal,bEscapeHeld,bEscapePressed,bConfirmPressed);
    if(r==gatenx::craft::Result::Crafted) OnMakeshiftBackpackCrafted.Broadcast();
    return ToUE(r);
}
bool UGateNXOfficeWorkbenchComponent::IsRecipeOpen() const { return Session.open(); }
