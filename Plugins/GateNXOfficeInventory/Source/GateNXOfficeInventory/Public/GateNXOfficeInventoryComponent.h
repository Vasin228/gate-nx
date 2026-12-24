#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GateNXOfficeInventoryCore.h"
#include "GateNXOfficeInventoryComponent.generated.h"

UENUM(BlueprintType)
enum class EGateNXOfficeItem : uint8 { Tape, Cloth, Bandage, Pipe, Gauge, PowerSupply, Board, Fan, Bench, Pack };
UENUM(BlueprintType)
enum class EGateNXOfficeWorldRule : uint8 { LegacyUnknown, NightOff, NightOn };
UENUM(BlueprintType)
enum class EGateNXBackpackResult : uint8 { Unavailable, NoPack, OccupiedTail, Equipped, Removed };

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGateNXBackpackChanged, bool, bIsEquipped);

UCLASS(ClassGroup=(GateNX), meta=(BlueprintSpawnableComponent))
class GATENXOFFICEINVENTORY_API UGateNXOfficeInventoryComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UGateNXOfficeInventoryComponent();

    /** Synchronize a trusted game ledger, in EGateNXOfficeItem order. Rejected snapshots do not change state. */
    UFUNCTION(BlueprintCallable, Category="Gate NX|Inventory")
    bool SyncFromOfficeLedger(const TArray<int32>& Units, bool bBackpackEquipped, EGateNXOfficeWorldRule WorldRule);
    UFUNCTION(BlueprintCallable, Category="Gate NX|Inventory")
    void ClearOfficeLedger();

    UFUNCTION(BlueprintCallable, Category="Gate NX|Inventory")
    EGateNXBackpackResult TryToggleBackpack(bool bInventoryOpen, bool bIsPaused, bool bRecipePanelOpen);
    UFUNCTION(BlueprintPure, Category="Gate NX|Inventory")
    bool CanFitLedgerChange(EGateNXOfficeItem Item, int32 Delta=1) const;
    UFUNCTION(BlueprintPure, Category="Gate NX|Inventory")
    int32 GetOfficeCapacity() const;
    UFUNCTION(BlueprintPure, Category="Gate NX|Inventory")
    int32 GetUsedCells() const;
    UFUNCTION(BlueprintPure, Category="Gate NX|Inventory")
    bool IsBackpackEquipped() const;
    UFUNCTION(BlueprintPure, Category="Gate NX|Inventory")
    int32 GetOwnedQuantity(EGateNXOfficeItem Item) const;
    /** True for an occupied cell, false for an empty or out-of-range cell. */
    UFUNCTION(BlueprintPure, Category="Gate NX|Inventory")
    bool ReadOccupiedCell(int32 CellIndex, EGateNXOfficeItem& Item, int32& Quantity) const;
    UPROPERTY(BlueprintAssignable, Category="Gate NX|Inventory")
    FGateNXBackpackChanged OnBackpackChanged;
private:
    friend class UGateNXOfficeContinueComponent; // Joins source-ledger receipts with the actual displayed inventory.
    friend class UGateNXOfficeWorkbenchComponent; // Shares one numeric item projection; no duplicate stocks.
    // Only numeric transient game-thread state; no GC references and no second save format.
    gatenx::gear::Inventory Projection;
};
