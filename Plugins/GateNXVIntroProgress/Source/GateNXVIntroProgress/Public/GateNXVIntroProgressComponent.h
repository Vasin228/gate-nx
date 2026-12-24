#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GateNXVIntroProgressComponent.generated.h"
struct FGateNXVIntroState;
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGateNXVIntroOriginalComponentEvent,int32,SourceComponentId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FGateNXVIntroLandingEvent,FVector,FeetSourceFrameCm,float,SourceYaw);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGateNXVIntroStageEvent,int32,PortStage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FGateNXVIntroReturnEvent);
USTRUCT(BlueprintType)
struct GATENXVINTROPROGRESS_API FGateNXVIntroHUD {
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly,Category="Gate NX|V Intro") int32 PortStage=-1;
    UPROPERTY(BlueprintReadOnly,Category="Gate NX|V Intro") int32 Cloth=0;
    UPROPERTY(BlueprintReadOnly,Category="Gate NX|V Intro") int32 Nets=0;
    UPROPERTY(BlueprintReadOnly,Category="Gate NX|V Intro") int32 Bandages=0;
    UPROPERTY(BlueprintReadOnly,Category="Gate NX|V Intro") float Health=100.f;
    UPROPERTY(BlueprintReadOnly,Category="Gate NX|V Intro") float HeaterAssembly=0.f;
    UPROPERTY(BlueprintReadOnly,Category="Gate NX|V Intro") bool bBleeding=false;
    UPROPERTY(BlueprintReadOnly,Category="Gate NX|V Intro") bool bCraftingOpen=false;
    UPROPERTY(BlueprintReadOnly,Category="Gate NX|V Intro") bool bScrewdriver=false;
    UPROPERTY(BlueprintReadOnly,Category="Gate NX|V Intro") bool bHeaterPowered=false;
    UPROPERTY(BlueprintReadOnly,Category="Gate NX|V Intro") bool bReturnToMainMenu=false;
};
UCLASS(ClassGroup=(GateNX),meta=(BlueprintSpawnableComponent))
class GATENXVINTROPROGRESS_API UGateNXVIntroProgressComponent:public UActorComponent
{
    GENERATED_BODY()
public:
    UGateNXVIntroProgressComponent();
    virtual ~UGateNXVIntroProgressComponent() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    /** Fresh private Replay Introduction; requires the verified profile and all 29 bound mesh components in V_Intro. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|V Intro") bool RestartIntroduction();
    UFUNCTION(BlueprintPure,Category="Gate NX|V Intro") bool HasVerifiedLayout() const;
    UFUNCTION(BlueprintPure,Category="Gate NX|V Intro") int32 GetPortStage() const;
    UFUNCTION(BlueprintPure,Category="Gate NX|V Intro") bool HasCompletedCrateSlice() const;
    UFUNCTION(BlueprintPure,Category="Gate NX|V Intro") FGateNXVIntroHUD ReadIntroductionHUD() const;
    /** Page text is only read from the owner-provided, pinned CP215 tables; no fallback lines are fabricated. */
    UFUNCTION(BlueprintPure,Category="Gate NX|V Intro") bool HasVerifiedCaptions() const;
    UFUNCTION(BlueprintPure,Category="Gate NX|V Intro") int32 GetCaptionGroup() const;
    UFUNCTION(BlueprintPure,Category="Gate NX|V Intro") bool ReadCaptionPage(int32 PageIndex,FString& PageText,int32& PageCount) const;
    UFUNCTION(BlueprintPure,Category="Gate NX|V Intro") bool IsGATEPALCollected() const;
    UFUNCTION(BlueprintPure,Category="Gate NX|V Intro") bool IsHardhatCollected() const;
    UFUNCTION(BlueprintPure,Category="Gate NX|V Intro") bool IsGearOpen() const;
    /** Compatibility entry for the original crate slice. Throw and true hold require SampleCharacterInputs. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|V Intro") bool SampleCharacter(int64 FrameSequence,bool UsePressed,bool CancelPressed,bool InventoryPressed,bool StrikePressed,bool DialogueAtFinalPage,float DeltaSeconds);
    /** Edge inputs only apart from UseHeld. True when frame accepted, even when no objective advanced. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|V Intro") bool SampleCharacterInputs(int64 FrameSequence,bool UsePressed,bool CancelPressed,bool InventoryPressed,bool StrikePressed,bool ThrowPressed,bool UseHeld,bool DialogueAtFinalPage,float DeltaSeconds);
    /** Self-placed lift uses a real walkable floor and checked capsule teleport; confirmation is postponed until grounded. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|V Intro") bool PlaceAtVerifiedLowerLanding();
    UFUNCTION(BlueprintCallable,Category="Gate NX|V Intro") bool ConfirmLowerLanding(int32 SourceLandingId);
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|V Intro") bool bPlaceAtVerifiedLowerLanding=true;
    UPROPERTY(BlueprintAssignable,Category="Gate NX|V Intro") FGateNXVIntroOriginalComponentEvent OnSourceColliderDisabled;
    UPROPERTY(BlueprintAssignable,Category="Gate NX|V Intro") FGateNXVIntroLandingEvent OnLowerLandingRequested;
    UPROPERTY(BlueprintAssignable,Category="Gate NX|V Intro") FGateNXVIntroStageEvent OnPortStageChanged;
    /** Routed once only. Bind to the actual existing MainMenu controller, not an Office1 map. */
    UPROPERTY(BlueprintAssignable,Category="Gate NX|V Intro") FGateNXVIntroReturnEvent OnReturnToMainMenuRequested;
private:
    TUniquePtr<FGateNXVIntroState> State;
    uint64 SessionEpoch=0;
};
