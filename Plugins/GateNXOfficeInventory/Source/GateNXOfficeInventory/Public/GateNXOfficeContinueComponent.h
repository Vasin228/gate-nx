#pragma once
#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Components/ActorComponent.h"
#include "GateNXOfficeInventoryComponent.h"
#include "GateNXOfficeWorkbenchComponent.h"
#include "GateNXOfficeSessionCore.h"
#include "GateNXOfficeCableCore.h"
#include "InputCoreTypes.h"
#include "GateNXOfficeVitalsCore.h"
#include "GateNXOfficeContinueComponent.generated.h"

class UGateNXOfficeWorkbenchComponent;
class UPrimitiveComponent;
class APlayerController;

UENUM(BlueprintType)
enum class EGateNXOfficeSlotResult:uint8 { Ready, Missing, Corrupt, Unsupported, Refused, IOFailure };
UENUM(BlueprintType)
enum class EGateNXRestoredBench:uint8 { Packed, Restored, Repacked, Disconnected };

UENUM(BlueprintType)
enum class EGateNXOfficeCableAction:uint8 { NoTarget, Held, Cancelled, Linked, Unplugged, AlreadyLinked, NeedBench, NeedSource,
    TooFar, ThroughWall, WrongSide, Unavailable, RecipeOpened, RecipeUnpowered, RecipePowerUnknown, RecipeUnavailable };
USTRUCT(BlueprintType)
struct GATENXOFFICEINVENTORY_API FGateNXOfficeSourceHistory {
    GENERATED_BODY()
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") int32 VentBits=0;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") int32 WorkshopPicks=0;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") bool bWorkshopBandage=false;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") int32 Desktop0Strikes=0;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") int32 Desktop1Strikes=0;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") bool bDesktop0Claimed=false;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") bool bDesktop1Claimed=false;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") int32 Desktop0Fans=1;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") int32 Desktop1Fans=1;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") bool bScrewdriverEquipped=false;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") int32 FirstPipeRoll=0;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") bool bFirstPipeHarvested=false;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") bool bWorkbenchOwned=false;
    /** CP215: 0 unseeded, 1 rolled, 2 depleted/pending, 3 collected. */
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") int32 SecondPipePhase=0;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") int32 SecondPipeRoll=0;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") bool bExtraClothPicked=false;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") bool bExtraClothBandage=false;
};
USTRUCT(BlueprintType)
struct GATENXOFFICEINVENTORY_API FGateNXOfficePlacement {
    GENERATED_BODY()
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") int32 SupportComponentId=0;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") FVector FloorCm=FVector::ZeroVector;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") double YawDegrees=0;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") int32 SocketActorId=0;
    /** -1 means unknown (legacy); power is recomputed, never persisted as a boolean. */
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Gate NX|Office") double WorldSeconds=-1;
};
UENUM(BlueprintType)
enum class EGateNXOfficeStoryEvent:uint8 { None=0, CafeteriaUnlocked=2, TalkedToJager=3, TalkedToWarren=4 };
UENUM(BlueprintType)
enum class EGateNXOfficeStoryResult:uint8 { Fired, Invalid, AlreadyConsumed, MissingPrerequisite, WrongMap };
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGateNXOfficeResumed,EGateNXRestoredBench,BenchResult);

UCLASS(ClassGroup=(GateNX),meta=(BlueprintSpawnableComponent))
class GATENXOFFICEINVENTORY_API UGateNXOfficeContinueComponent : public UActorComponent {
    GENERATED_BODY()
public:
    UGateNXOfficeContinueComponent();
    /** Bind the player's two real v3 components. Call before New / Continue. Different binding discards only this transient session. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office") void BindOfficeComponents(UGateNXOfficeInventoryComponent* Inventory,UGateNXOfficeWorkbenchComponent* Workbench);
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office") bool BeginOfficeRun(int32 CareerWord,EGateNXOfficeWorldRule WorldRule,int64 SessionSeed,FVector GroundedFeetCm,FRotator ViewRotation);
    /** Call on verified Office gameplay changes, not UI preview. Joins sources, signed clock/placement and all ten displayed item counts. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office") bool SyncOfficeSources(const FGateNXOfficeSourceHistory& Sources,const FGateNXOfficePlacement& Placement);
    UFUNCTION(BlueprintPure,Category="Gate NX|Office") bool ReadOfficeSources(FGateNXOfficeSourceHistory& Sources,FGateNXOfficePlacement& Placement) const;
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office") bool SetOfficeCareerWord(int32 CareerWord);
    UFUNCTION(BlueprintPure,Category="Gate NX|Office") int32 GetOfficeCareerWord() const;
    UFUNCTION(BlueprintPure,Category="Gate NX|Office") bool DidContinueUseAtrium() const;
    /** Call on *completed* verified interactions, not hover, merely opening a menu or approaching the door. Cafeteria uses root 4921. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office") EGateNXOfficeStoryResult CommitOfficeStoryEvent(EGateNXOfficeStoryEvent Event,int32 VerifiedSourceId);
    UFUNCTION(BlueprintPure,Category="Gate NX|Office") int32 GetTrackedOfficeQuest() const;
    UFUNCTION(BlueprintPure,Category="Gate NX|Office") int32 GetOfficeQuestStatus(int32 QuestId) const;
    UFUNCTION(BlueprintPure,Category="Gate NX|Office") EGateNXOfficeWorldRule GetSavedOfficeWorldRule() const;
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office") bool UpdateOfficeCheckpointPose(FVector FeetCm,FRotator ViewRotation,int32 SpawnPreset,bool bDoorOpen,bool bCrouched,bool bGrounded,bool bClearOfGeometry);
    UFUNCTION(BlueprintPure,Category="Gate NX|Office") bool ReadOfficePose(FVector& FeetCm,FRotator& ViewRotation,int32& SpawnPreset,bool& bDoorOpen,bool& bCrouched) const;
    /** Bind the verified Office connector exclusion bundle. Without it, saved deployments safely return to inventory. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office") bool SetOfficeDoorBundle(const TArray<uint8>& PrivateGNDR,bool bVerifiedWestWing);
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office") bool RegisterOfficeOutlet(int32 SocketActorId,UPrimitiveComponent* VerifiedOutlet,UPrimitiveComponent* VerifiedPlug);
    /** Register the OWNED placed bench (one tagged scene component at the exact saved floor/yaw). Never pass static decor. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office|Cable") bool RegisterOfficeBenchReceiver(UPrimitiveComponent* VerifiedReceiver);
    /** Call from the existing Use/Cancel actions after other higher-priority interactions; only the held cable consumes Cancel. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office|Cable") EGateNXOfficeCableAction RouteOfficePowerEdges(APlayerController* Controller,bool bUsePressed,bool bCancelPressed,bool bOtherModalOpen,bool bHigherPriorityUseHandled);
    /** Optional existing controller tick: uses the KEY BINDINGS supplied by the actual game, once per frame. Does not install global input bindings. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office|Cable") EGateNXOfficeCableAction PollOfficePowerKeys(APlayerController* Controller,FKey Use,FKey Cancel,bool bOtherModalOpen,bool bHigherPriorityUseHandled);
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office|Cable") EGateNXWorkbenchResult RouteBoundOfficeRecipe(APlayerController* Controller,bool bCancelModal,bool bEscapeHeld,bool bEscapePressed,bool bConfirmPressed,bool bGameplayInputActive);
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office|Cable") void CancelOfficeTransientInput();
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office|Cable") bool AdvanceVerifiedOfficeClock(APlayerController* Controller,double DeltaSeconds,bool bGameplayFocused);
    UFUNCTION(BlueprintPure,Category="Gate NX|Office|Cable") int32 GetHeldOfficeOutlet() const;
    UFUNCTION(BlueprintPure,Category="Gate NX|Office|Cable") int32 GetConnectedOfficeOutlet() const;
    /** Directory must exist, no symlinks. Windows: D: only. Never defaults to a profile folder. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office") EGateNXOfficeSlotResult SaveOffice(const FString& AbsoluteSlotDirectory);
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office") EGateNXOfficeSlotResult ContinueOffice(const FString& AbsoluteSlotDirectory,EGateNXRestoredBench& BenchResult);
    /** Read actual CP215 saves/<session>-office-cp1860/1 without renaming or writing either file. Use "manual" for a normal PC session. */
    UFUNCTION(BlueprintCallable,Category="Gate NX|Office") EGateNXOfficeSlotResult ImportCP215Office(const FString& AbsoluteLegacySavesDirectory,const FString& SessionLabel,EGateNXRestoredBench& BenchResult);
    /** Join the calling career owner after a fully validated load and before publishing the Office state and its multicast. */
    EGateNXOfficeSlotResult ContinueOfficeCoordinated(const FString& AbsoluteSlotDirectory,EGateNXRestoredBench& BenchResult,TFunctionRef<bool(int32)> AdoptCareer);
    EGateNXOfficeSlotResult ContinueOfficeWithPose(const FString& AbsoluteSlotDirectory,EGateNXRestoredBench& BenchResult,TFunctionRef<bool(int32,FVector,FRotator,int32,bool,bool)> Adopt);
    UFUNCTION(BlueprintPure,Category="Gate NX|Office") EGateNXWorkbenchPower GetVerifiedWorkbenchPower() const;
    UPROPERTY(BlueprintAssignable,Category="Gate NX|Office") FGateNXOfficeResumed OnOfficeResumed;
    // Optional Office vitals addon; exact save-state owner, no second ledger.
    bool ReadOfficeVitalsCP215(gatenx::office_vitals::View& Out) const;
    bool ChangeOfficeVitalsCP215(gatenx::office_vitals::Action Action,uint32 Ticks,bool bMovingSprint,int32 ExpectedCareerWord,
        gatenx::office_vitals::View& Out,TFunctionRef<bool(int32)> AdoptCareer);
private:
    EGateNXOfficeSlotResult LoadOfficePair(const FString& Dir,const FString* LegacySession,EGateNXRestoredBench& BenchResult,TFunctionRef<bool(int32,FVector,FRotator,int32,bool,bool)> Adopt);
    UPROPERTY(Transient) TObjectPtr<UGateNXOfficeInventoryComponent> Items;
    UPROPERTY(Transient) TObjectPtr<UGateNXOfficeWorkbenchComponent> Station;
    gatenx::office_continue::Snapshot State{};
    gate_nx::office_doors::Bundle Doors{gatenx::office_continue::ExpectedDoorChecksum};
    TMap<int32,TWeakObjectPtr<UPrimitiveComponent>> Outlets,Plugs;
    bool bReady=false,bWest=false,bPoseSaveable=false,bLastAtrium=false;
    uint64 PoseWitnessFrame=0;
    gatenx::office_cable::Input CableInput;
    TWeakObjectPtr<UPrimitiveComponent> BenchReceiver;
    uint64 LastPowerInputFrame=MAX_uint64,LastRecipeInputFrame=MAX_uint64,LastRecipeOpenedFrame=MAX_uint64,LastClockFrame=MAX_uint64;
};
