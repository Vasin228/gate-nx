#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GateNXCareerCore.h"
#include "GateNXOfficeCareerComponent.generated.h"

UENUM(BlueprintType)
enum class EGateNXCareerPage : uint8 { Closed, Job, Traits, Review, AwaitOffice };
UENUM(BlueprintType)
enum class EGateNXCareerEvent : uint8 { NoAction, ReturnedToWorldSetup, StartRequested };
UENUM(BlueprintType)
enum class EGateNXCareerError : uint8 { NoError, Conflict, Budget, Unsupported };
UENUM(BlueprintType)
enum class EGateNXCareerUse : uint8 { ReferenceOnly, OfficePlayable, NoOfficeMelee, TestOnly };

USTRUCT(BlueprintType)
struct GATENXCAREER_API FGateNXCareerInput
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Career") bool bUp=false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Career") bool bDown=false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Career") bool bLeft=false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Career") bool bRight=false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Career") bool bAccept=false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Career") bool bBack=false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Career") bool bFocused=true;
    /** Signed CP215-format axis, up positive; edge buttons above are pressed this frame, never held. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Career") int32 StickY=0;
};

USTRUCT(BlueprintType)
struct GATENXCAREER_API FGateNXCareerView
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="Career") EGateNXCareerPage Page=EGateNXCareerPage::Closed;
    UPROPERTY(BlueprintReadOnly, Category="Career") EGateNXCareerError Error=EGateNXCareerError::NoError;
    UPROPERTY(BlueprintReadOnly, Category="Career") int32 Cursor=-1;
    UPROPERTY(BlueprintReadOnly, Category="Career") FName DraftJobId;
    UPROPERTY(BlueprintReadOnly, Category="Career") TArray<FName> DraftTraits;
    UPROPERTY(BlueprintReadOnly, Category="Career") int32 RemainingPoints=0;
};
USTRUCT(BlueprintType)
struct GATENXCAREER_API FGateNXCareerJobRow
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="Career") FName Id;
    UPROPERTY(BlueprintReadOnly, Category="Career") FString Title;
    UPROPERTY(BlueprintReadOnly, Category="Career") int32 OfficeRow=-1;
    UPROPERTY(BlueprintReadOnly, Category="Career") bool bStartingPointsKnown=false;
    UPROPERTY(BlueprintReadOnly, Category="Career") int32 StartingPoints=0;
    UPROPERTY(BlueprintReadOnly, Category="Career") bool bOriginalStartKnown=false;
    UPROPERTY(BlueprintReadOnly, Category="Career") bool bOriginalStart=false;
};
USTRUCT(BlueprintType)
struct GATENXCAREER_API FGateNXCareerTraitRow
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="Career") FName Id;
    /** Empty when only the reference ID is attested. Do not invent a display title. */
    UPROPERTY(BlueprintReadOnly, Category="Career") FString Title;
    UPROPERTY(BlueprintReadOnly, Category="Career") int32 OfficeRow=-1;
    UPROPERTY(BlueprintReadOnly, Category="Career") EGateNXCareerUse Use=EGateNXCareerUse::ReferenceOnly;
    UPROPERTY(BlueprintReadOnly, Category="Career") bool bPointCostKnown=false;
    /** Positive numbers spend points; negative numbers grant points. */
    UPROPERTY(BlueprintReadOnly, Category="Career") int32 PointCost=0;
    UPROPERTY(BlueprintReadOnly, Category="Career") FName AttestedOppositeId;
    /** Primary original modifier only; not a promise of an active game system. */
    UPROPERTY(BlueprintReadOnly, Category="Career") FName PrimarySourceModifier;
    UPROPERTY(BlueprintReadOnly, Category="Career") int32 RawSourceModifier=0;
};

UCLASS(ClassGroup=(GateNX), meta=(BlueprintSpawnableComponent))
class GATENXCAREER_API UGateNXOfficeCareerComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UGateNXOfficeCareerComponent();
    /** Call on World Setup -> Next, not when opening title-page cosmetic customization. */
    UFUNCTION(BlueprintCallable, Category="Gate NX|Career") bool BeginCareer(int32 InitialStickY=0);
    UFUNCTION(BlueprintCallable, Category="Gate NX|Career") EGateNXCareerEvent SubmitCareerInput(const FGateNXCareerInput& Input);
    UFUNCTION(BlueprintCallable, Category="Gate NX|Career") bool FocusCareerRow(int32 Row);
    /** For outer UI teardown only. An ordinary Back press must use SubmitCareerInput. Never changes the committed session. */
    UFUNCTION(BlueprintCallable, Category="Gate NX|Career") bool CancelUncommittedCareer();
    UFUNCTION(BlueprintPure, Category="Gate NX|Career") FGateNXCareerView GetCareerView() const;
    /** Both catalogs are reference data; OfficeRow >= 0 locates an actual local UI row. */
    UFUNCTION(BlueprintPure, Category="Gate NX|Career|Catalog") TArray<FGateNXCareerJobRow> GetReferenceJobs() const;
    UFUNCTION(BlueprintPure, Category="Gate NX|Career|Catalog") TArray<FGateNXCareerTraitRow> GetReferenceTraits() const;
    UFUNCTION(BlueprintPure, Category="Gate NX|Career") bool GetPendingOfficeCareerWord(int32& Word) const;
    /** Resolve exactly once with the actual result of OfficeContinue.BeginOfficeRun. Does not write a save. */
    UFUNCTION(BlueprintCallable, Category="Gate NX|Career") bool ResolveOfficeStart(bool bOfficeAccepted);
    UFUNCTION(BlueprintPure, Category="Gate NX|Career") bool GetCommittedOfficeCareerWord(int32& Word) const;
    UFUNCTION(BlueprintCallable, Category="Gate NX|Career") bool RestoreOfficeCareerWord(int32 Word);
    /** Only for a successfully decoded, explicitly career-less legacy Office save. */
    UFUNCTION(BlueprintCallable, Category="Gate NX|Career") bool ClearForVerifiedLegacyContinue();
    /** One active CP215 fixed needs tick (0.01 s). Zero/one/two/etc are need-counter increments, NOT bars or hit points. Do not call while dead or paused. */
    UFUNCTION(BlueprintCallable, Category="Gate NX|Career") bool AdvanceOfficeNeedTick(bool bSprintHeld, bool bHasMovementInput, int32& FoodCounterDelta, int32& WaterCounterDelta);
private:
    // Transient game-thread state; all persistent data is carried by the Office record.
    gatenx::career::Controller Model;
};
