#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GateNXOfficeContinueComponent.h"
#include "GateNXOfficeCareerPanel.h"
#include "GateNXOfficeCareerBridgeComponent.generated.h"

class APlayerController;
UENUM(BlueprintType)
enum class EGateNXOfficeCareerIssue : uint8 { NoIssue, NotBound, WrongWorld, Busy, NoLocalCharacter, NeedStanding, NeedCrouching, UnverifiedFloor, Obstructed, InvalidPose, CareerMismatch, OfficeRefused };
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FGateNXOfficeCareerFlowChanged);

UCLASS(ClassGroup=(GateNX),meta=(BlueprintSpawnableComponent))
class GATENXOFFICECAREERBRIDGE_API UGateNXOfficeCareerBridgeComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UGateNXOfficeCareerBridgeComponent();
    /** Call once on the verified Facility_Office1 world. Identical repeated calls are safe; different live bindings are refused. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office Flow")
    bool BindOfficeFlow(UGateNXOfficeCareerComponent* InCareer,UGateNXOfficeContinueComponent* InOffice,UGateNXOfficeInventoryComponent* InInventory,UGateNXOfficeWorkbenchComponent* InWorkbench);
    /** Convenience for placing all five components on the same actor. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office Flow") bool BindOfficeFlowOnOwner();
    /** World Setup -> Next; only explicit new-world modes. Does not write disk. Local standalone only. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office Flow") bool OpenNewOfficeCareer(APlayerController* LocalPC,EGateNXOfficeWorldRule WorldRule,int64 SessionSeed,int32 InitialStickY=0);
    /** Actual Save button. Supply the live door and verified spawn preset from the map owner, not a guessed value. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office Flow") EGateNXOfficeSlotResult SaveOfficeCareer(APlayerController* LocalPC,const FString& AbsoluteSlotDirectory,int32 SpawnPreset,bool bDoorOpen);
    /** Loads the validated slot and checks the real local pawn's destination before accepting either career or Office. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office Flow") EGateNXOfficeSlotResult ContinueOfficeCareer(APlayerController* LocalPC,const FString& AbsoluteSlotDirectory,EGateNXRestoredBench& BenchResult);
    UFUNCTION(BlueprintPure,Category="Gate NX|Office Flow") EGateNXOfficeCareerIssue GetLastOfficeFlowIssue() const { return LastIssue; }
    UPROPERTY(BlueprintAssignable,Category="Gate NX|Office Flow") FGateNXOfficeCareerFlowChanged OnCareerOfficeStarted;
    UPROPERTY(BlueprintAssignable,Category="Gate NX|Office Flow") FGateNXOfficeCareerFlowChanged OnCareerBackToWorldSetup;
protected:
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
    bool Bound() const;
    bool IsTargetWorld() const;
    void ClosePresentation();
    UFUNCTION() void HandleStart(int32 CareerWord);
    UFUNCTION() void HandleReturn();
    UPROPERTY(Transient) TObjectPtr<UGateNXOfficeCareerComponent> Career;
    UPROPERTY(Transient) TObjectPtr<UGateNXOfficeContinueComponent> Office;
    UPROPERTY(Transient) TObjectPtr<UGateNXOfficeInventoryComponent> Items;
    UPROPERTY(Transient) TObjectPtr<UGateNXOfficeWorkbenchComponent> Bench;
    UPROPERTY(Transient) TObjectPtr<UGateNXOfficeCareerPanel> Panel;
    UPROPERTY(Transient) TObjectPtr<APlayerController> MenuPlayer;
    int64 Seed=0;
    EGateNXOfficeWorldRule Rule=EGateNXOfficeWorldRule::NightOff;
    EGateNXOfficeCareerIssue LastIssue=EGateNXOfficeCareerIssue::NoIssue;
    bool bBusy=false, bOldMouse=false;
};
