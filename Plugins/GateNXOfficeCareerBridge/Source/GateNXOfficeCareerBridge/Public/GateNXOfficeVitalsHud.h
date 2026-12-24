#pragma once
#include "Blueprint/UserWidget.h"
#include "GateNXOfficeVitalsComponent.h"
#include "GateNXOfficeVitalsHud.generated.h"

class SProgressBar;
class STextBlock;
UCLASS(BlueprintType)
class GATENXOFFICECAREERBRIDGE_API UGateNXOfficeVitalsHud : public UUserWidget {
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable,Category="Gate NX|Vitals") bool SetVitalsSource(UGateNXOfficeVitalsComponent* Value);
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void ReleaseSlateResources(bool bReleaseChildren) override;
    virtual void NativeDestruct() override;
private:
    UFUNCTION() void ApplyMeters(const FGateNXOfficeVitals& V);
    UPROPERTY(Transient) TObjectPtr<UGateNXOfficeVitalsComponent> Source;
    TSharedPtr<SProgressBar> Food,Water,Hp;
    TSharedPtr<STextBlock> Numbers,Stocks;
};
