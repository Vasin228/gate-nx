#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GateNXOfficeCareerBridgeComponent.h"
#include "GateNXOfficeVitalsCore.h"
#include "GateNXOfficeVitalsComponent.generated.h"

class APlayerController;
class UGateNXOfficeVitalsHud;
USTRUCT(BlueprintType)
struct GATENXOFFICECAREERBRIDGE_API FGateNXOfficeVitals {
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly,Category="Gate NX|Vitals") int32 Food=0;
    UPROPERTY(BlueprintReadOnly,Category="Gate NX|Vitals") int32 Water=0;
    UPROPERTY(BlueprintReadOnly,Category="Gate NX|Vitals") int32 Health=0;
    UPROPERTY(BlueprintReadOnly,Category="Gate NX|Vitals") int32 Rations=0;
    UPROPERTY(BlueprintReadOnly,Category="Gate NX|Vitals") int32 Bottles=0;
};
USTRUCT(BlueprintType)
struct GATENXOFFICECAREERBRIDGE_API FGateNXOfficeNeedsInput {
    GENERATED_BODY()
    /** Existing mapped input actions, after any accessibility remapping; do not infer sprint from velocity. */
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Vitals") bool bSprintHeld=false;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Vitals") bool bForwardOrStrafeInput=false;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Vitals") bool bInventoryOpen=false;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Vitals") bool bBuildingOpen=false;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Vitals") bool bJournalOpen=false;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Vitals") bool bDialogueOpen=false;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Vitals") bool bPlayerPaused=false;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Vitals") bool bPauseInputThisFrame=false;
};
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGateNXOfficeVitalsChanged,const FGateNXOfficeVitals&,Vitals);

UCLASS(ClassGroup=(GateNX),meta=(BlueprintSpawnableComponent))
class GATENXOFFICECAREERBRIDGE_API UGateNXOfficeVitalsComponent : public UActorComponent {
    GENERATED_BODY()
public:
    UGateNXOfficeVitalsComponent();
    UFUNCTION(BlueprintCallable,Category="Gate NX|Vitals")
    bool BindOfficeVitals(UGateNXOfficeCareerComponent* InCareer,UGateNXOfficeContinueComponent* InOffice,UGateNXOfficeCareerBridgeComponent* InBridge);
    UFUNCTION(BlueprintCallable,Category="Gate NX|Vitals") bool BindOfficeVitalsOnOwner();
    /** Call once from the actual local gameplay input loop. Reads the world's frame delta. Does not double-tick if called twice. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|Vitals") bool AdvanceOfficeVitalsFromGameplay(APlayerController* LocalPC,const FGateNXOfficeNeedsInput& Input);
    /** CP215's bag uses Up/Eat before Down/Drink if both are pressed this frame. True only when stock was consumed. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|Vitals") bool ConsumeFromOfficeBag(APlayerController* LocalPC,const FGateNXOfficeNeedsInput& Input,bool bEatPressed,bool bDrinkPressed);
    /** False for an unbound/unstarted Office, never returns invented default meters. */
    UFUNCTION(BlueprintPure,Category="Gate NX|Vitals") bool GetOfficeVitals(FGateNXOfficeVitals& Vitals) const;
    /** Optional live readout using the real component data. Hidden when there is no verified Office session. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|Vitals") bool ShowOfficeVitalsHud(APlayerController* LocalPC);
    UFUNCTION(BlueprintCallable,Category="Gate NX|Vitals") void HideOfficeVitalsHud();
    UFUNCTION(BlueprintPure,Category="Gate NX|Vitals") bool IsOfficeVitalsHudVisible() const;
    UPROPERTY(BlueprintAssignable,Category="Gate NX|Vitals") FGateNXOfficeVitalsChanged OnOfficeVitalsChanged;
protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
    UFUNCTION() void ResetAfterNewGame();
    UFUNCTION() void ResetAfterContinue(EGateNXRestoredBench BenchResult);
    void Publish(bool bForce);
    bool ReadyPlayer(APlayerController* PC)const;
    bool Transact(gatenx::office_vitals::Action Action,unsigned Ticks,bool bMovingSprint);
    UPROPERTY(Transient) TObjectPtr<UGateNXOfficeCareerComponent> Career;
    UPROPERTY(Transient) TObjectPtr<UGateNXOfficeContinueComponent> Office;
    UPROPERTY(Transient) TObjectPtr<UGateNXOfficeCareerBridgeComponent> Bridge;
    UPROPERTY(Transient) TObjectPtr<UGateNXOfficeVitalsHud> Hud;
    gatenx::office_vitals::Clock Timer;
    uint64 LastFrame=MAX_uint64,LastBagFrame=MAX_uint64;
    bool bBusy=false,bPublished=false;
    FGateNXOfficeVitals LastDisplayed;
};
