#pragma once

#include "Blueprint/UserWidget.h"
#include "GateNXOfficeCareerComponent.h"
#include "GateNXOfficeCareerPanel.generated.h"

class SGateNXOfficeCareerScreen;
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGateNXOfficeCareerStartRequested, int32, CareerWord);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FGateNXOfficeCareerReturned);

UCLASS(BlueprintType)
class GATENXCAREER_API UGateNXOfficeCareerPanel : public UUserWidget
{
    GENERATED_BODY()
public:
    /** PC single-local-player presentation. Construct with CreateWidget using the actual local PlayerController. */
    UFUNCTION(BlueprintCallable, Category="Gate NX|Career|Screen")
    bool OpenCareerPanel(UGateNXOfficeCareerComponent* InCareer, int32 InitialStickY=0);
    /** Call with the actual BeginOfficeRun result in response to OnOfficeStartRequested. */
    UFUNCTION(BlueprintCallable, Category="Gate NX|Career|Screen")
    bool CompleteOfficeStart(bool bOfficeAccepted);

    UPROPERTY(BlueprintAssignable, Category="Gate NX|Career|Screen") FGateNXOfficeCareerStartRequested OnOfficeStartRequested;
    UPROPERTY(BlueprintAssignable, Category="Gate NX|Career|Screen") FGateNXOfficeCareerReturned OnReturnToWorldSetup;
protected:
    virtual void NativeDestruct() override;
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void ReleaseSlateResources(bool bReleaseChildren) override;
private:
    friend class SGateNXOfficeCareerScreen;
    void Deliver(const FGateNXCareerInput& Input, int32 MouseRow);
    UPROPERTY(Transient) TObjectPtr<UGateNXOfficeCareerComponent> Career;
    TSharedPtr<SGateNXOfficeCareerScreen> Screen;
    bool bStartFailed=false;
};
