#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GateNXOfficeWorkbenchCore.h"
#include "GateNXOfficeWorkbenchComponent.generated.h"

class UGateNXOfficeInventoryComponent;

UENUM(BlueprintType)
enum class EGateNXWorkbenchPower : uint8 { Unpowered, LinkedDay, LinkedNight, LinkedUnknown };
UENUM(BlueprintType)
enum class EGateNXWorkbenchResult : uint8 {
    Closed, Opened, Ready, Cancelled, HeldCancelConsumed, ReturnToTitleRequested, NeedBench,
    Unpowered, PowerUnknown, Unavailable, NeedMaterials, AlreadyMade, NoRoom, Crafted
};
USTRUCT(BlueprintType)
struct GATENXOFFICEINVENTORY_API FGateNXWorkbenchConditions {
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gate NX|Workbench")
    bool bTargetIsPlacedBench=false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gate NX|Workbench")
    bool bCarryingPowerCable=false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gate NX|Workbench")
    EGateNXWorkbenchPower Power=EGateNXWorkbenchPower::Unpowered;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gate NX|Workbench")
    bool bPowerRouteStillValid=false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gate NX|Workbench")
    bool bRecipeResourcesReady=false;
};
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FGateNXOfficePackCrafted);

UCLASS(ClassGroup=(GateNX), meta=(BlueprintSpawnableComponent))
class GATENXOFFICEINVENTORY_API UGateNXOfficeWorkbenchComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UGateNXOfficeWorkbenchComponent();
    /** Bind the same player's existing v2 inventory. A different binding closes any pending modal. */
    UFUNCTION(BlueprintCallable, Category="Gate NX|Workbench")
    void BindOfficeInventory(UGateNXOfficeInventoryComponent* Inventory);
    UFUNCTION(BlueprintCallable, Category="Gate NX|Workbench")
    EGateNXWorkbenchResult OpenRecipe(const FGateNXWorkbenchConditions& Conditions);
    /** Submit input edges together once per frame, even on release. No window navigation is performed here. */
    UFUNCTION(BlueprintCallable, Category="Gate NX|Workbench")
    EGateNXWorkbenchResult RouteRecipeInput(const FGateNXWorkbenchConditions& Conditions,
        bool bExtraClothPicked, bool bExtraClothUsedForBandage, bool bCancelModal, bool bEscapeHeld,
        bool bEscapePressed, bool bConfirmPressed);
    UFUNCTION(BlueprintPure, Category="Gate NX|Workbench")
    bool IsRecipeOpen() const;
    /** Notify the authoritative persistence owner once; the inventory is already updated. Do not spend twice. */
    UPROPERTY(BlueprintAssignable, Category="Gate NX|Workbench")
    FGateNXOfficePackCrafted OnMakeshiftBackpackCrafted;
private:
    UPROPERTY(Transient)
    TObjectPtr<UGateNXOfficeInventoryComponent> BoundInventory;
    gatenx::craft::Session Session;
};
