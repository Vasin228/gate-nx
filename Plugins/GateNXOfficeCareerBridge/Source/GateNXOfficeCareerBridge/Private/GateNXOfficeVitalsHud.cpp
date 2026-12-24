#include "GateNXOfficeVitalsHud.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/Text/STextBlock.h"

TSharedRef<SWidget> UGateNXOfficeVitalsHud::RebuildWidget(){
    const auto Result=SNew(SBox).HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(18)
    [
        SNew(SBorder).Padding(8)
        [
            SNew(SBox).WidthOverride(260)
            [
                SNew(SVerticalBox)
                +SVerticalBox::Slot().AutoHeight()[SAssignNew(Numbers,STextBlock)]
                +SVerticalBox::Slot().AutoHeight().Padding(0,2)[SAssignNew(Food,SProgressBar).Percent(TOptional<float>(0.f)).FillColorAndOpacity(FLinearColor(.71f,.49f,.12f))]
                +SVerticalBox::Slot().AutoHeight().Padding(0,2)[SAssignNew(Water,SProgressBar).Percent(TOptional<float>(0.f)).FillColorAndOpacity(FLinearColor(.1f,.45f,.85f))]
                +SVerticalBox::Slot().AutoHeight().Padding(0,2)[SAssignNew(Hp,SProgressBar).Percent(TOptional<float>(0.f)).FillColorAndOpacity(FLinearColor(.75f,.2f,.15f))]
                +SVerticalBox::Slot().AutoHeight()[SAssignNew(Stocks,STextBlock)]
            ]
        ]
    ];
    // This overlay must not steal gamepad/keyboard focus or stop mouse interaction with the game.
    SetVisibility(ESlateVisibility::HitTestInvisible);
    FGateNXOfficeVitals V;
    if(IsValid(Source.Get())&&Source->GetOfficeVitals(V))ApplyMeters(V);else SetVisibility(ESlateVisibility::Collapsed);
    return Result;
}
bool UGateNXOfficeVitalsHud::SetVitalsSource(UGateNXOfficeVitalsComponent* Value){
    if(IsValid(Source.Get()))Source->OnOfficeVitalsChanged.RemoveDynamic(this,&UGateNXOfficeVitalsHud::ApplyMeters);
    Source=nullptr;if(!IsValid(Value)){SetVisibility(ESlateVisibility::Collapsed);return false;}
    FGateNXOfficeVitals V;if(!Value->GetOfficeVitals(V)||Value->GetWorld()!=GetWorld())return false;
    Source=Value;Source->OnOfficeVitalsChanged.AddUniqueDynamic(this,&UGateNXOfficeVitalsHud::ApplyMeters);ApplyMeters(V);return true;
}
void UGateNXOfficeVitalsHud::ApplyMeters(const FGateNXOfficeVitals& V){
    SetVisibility(ESlateVisibility::HitTestInvisible);
    if(!Food.IsValid()||!Water.IsValid()||!Hp.IsValid()||!Numbers.IsValid()||!Stocks.IsValid())return;
    Food->SetPercent(TOptional<float>(float(V.Food)*.01f));Water->SetPercent(TOptional<float>(float(V.Water)*.01f));Hp->SetPercent(TOptional<float>(float(V.Health)*.01f));
    Numbers->SetText(FText::FromString(FString::Printf(TEXT("Food %d   Water %d   HP %d"),V.Food,V.Water,V.Health)));
    Stocks->SetText(FText::FromString(FString::Printf(TEXT("Rations: %d    Bottles: %d"),V.Rations,V.Bottles)));
}
void UGateNXOfficeVitalsHud::ReleaseSlateResources(bool bReleaseChildren){Super::ReleaseSlateResources(bReleaseChildren);Food.Reset();Water.Reset();Hp.Reset();Numbers.Reset();Stocks.Reset();}
void UGateNXOfficeVitalsHud::NativeDestruct(){SetVitalsSource(nullptr);Super::NativeDestruct();}
