#include "GateNXOfficeInventoryComponent.h"

namespace cg = gatenx::gear;
namespace cc = office::cells209;
static_assert(static_cast<uint8>(EGateNXOfficeItem::Pack) == static_cast<uint8>(cc::Item::Pack));

UGateNXOfficeInventoryComponent::UGateNXOfficeInventoryComponent() { PrimaryComponentTick.bCanEverTick = false; }

bool UGateNXOfficeInventoryComponent::SyncFromOfficeLedger(const TArray<int32>& Units, bool bBackpackEquipped, EGateNXOfficeWorldRule WorldRule)
{
    cg::Counts Values{};
    if (Units.Num() != static_cast<int32>(Values.size())) return false;
    for (int32 I=0; I<Units.Num(); ++I) Values[I] = Units[I];
    return Projection.sync(Values, bBackpackEquipped, static_cast<cg::WorldRule>(WorldRule));
}
void UGateNXOfficeInventoryComponent::ClearOfficeLedger() { Projection.clear(); }
EGateNXBackpackResult UGateNXOfficeInventoryComponent::TryToggleBackpack(bool bInventoryOpen, bool bIsPaused, bool bRecipePanelOpen)
{
    switch (Projection.toggle(bInventoryOpen, bIsPaused, bRecipePanelOpen)) {
    case cc::Gear::Equipped: OnBackpackChanged.Broadcast(true); return EGateNXBackpackResult::Equipped;
    case cc::Gear::Removed: OnBackpackChanged.Broadcast(false); return EGateNXBackpackResult::Removed;
    case cc::Gear::None: return EGateNXBackpackResult::NoPack;
    case cc::Gear::OccupiedTail: return EGateNXBackpackResult::OccupiedTail;
    default: return EGateNXBackpackResult::Unavailable;
    }
}
bool UGateNXOfficeInventoryComponent::CanFitLedgerChange(EGateNXOfficeItem Item, int32 Delta) const { return Projection.canFit(static_cast<cc::Item>(Item),Delta); }
int32 UGateNXOfficeInventoryComponent::GetOfficeCapacity() const { return static_cast<int32>(Projection.view().size); }
int32 UGateNXOfficeInventoryComponent::GetUsedCells() const { return static_cast<int32>(Projection.view().used); }
bool UGateNXOfficeInventoryComponent::IsBackpackEquipped() const { return Projection.view().worn; }
int32 UGateNXOfficeInventoryComponent::GetOwnedQuantity(EGateNXOfficeItem Item) const { return static_cast<int32>(Projection.count(static_cast<cc::Item>(Item))); }
bool UGateNXOfficeInventoryComponent::ReadOccupiedCell(int32 CellIndex, EGateNXOfficeItem& Item, int32& Quantity) const
{
    Item = EGateNXOfficeItem::Tape; Quantity = 0;
    const auto Grid = Projection.view();
    if (CellIndex < 0 || static_cast<unsigned>(CellIndex) >= Grid.used) return false;
    const auto& Cell = Grid.cells[CellIndex];
    Item = static_cast<EGateNXOfficeItem>(Cell.item); Quantity=static_cast<int32>(Cell.quantity);
    return true;
}
