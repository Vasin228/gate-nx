#include "GateNXOfficeCareerPanel.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"

namespace {
constexpr int32 NoMouse=-100, BackButton=-1, ReviewStart=-2;
using CPage=EGateNXCareerPage;
using CEvent=EGateNXCareerEvent;
}

// Only the main surface takes keyboard focus. Mouse buttons and keyboard edges
// feed a single frame, so Back wins over Accept just like CP215.
class SGateNXOfficeCareerScreen final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SGateNXOfficeCareerScreen) {}
        SLATE_ARGUMENT(UGateNXOfficeCareerPanel*, Panel)
    SLATE_END_ARGS()
public:
    void Construct(const FArguments& Args)
    {
        Panel=Args._Panel;
        ChildSlot
        [
            SNew(SBorder).Padding(24).HAlign(HAlign_Center).VAlign(VAlign_Center)
            [
                SNew(SBox).MaxDesiredWidth(690.f)
                [
                    SNew(SScrollBox)+SScrollBox::Slot()[SAssignNew(Rows,SVerticalBox)]
                ]
            ]
        ];
        Render();
    }
    virtual bool SupportsKeyboardFocus() const override { return true; }
    void ResetAxis(int32 Value) { AnalogY=FMath::Clamp(Value,-32768,32767);LastAxis=AnalogY;bHadFocus=false;Pending={};MouseRow=NoMouse; }
    virtual FReply OnKeyDown(const FGeometry&,const FKeyEvent& Event) override
    {
        const FKey K=Event.GetKey();
        bool* Edge=nullptr;
        if(K==EKeys::Up||K==EKeys::Gamepad_DPad_Up)Edge=&Pending.bUp;
        else if(K==EKeys::Down||K==EKeys::Gamepad_DPad_Down)Edge=&Pending.bDown;
        else if(K==EKeys::Left||K==EKeys::Gamepad_DPad_Left)Edge=&Pending.bLeft;
        else if(K==EKeys::Right||K==EKeys::Gamepad_DPad_Right)Edge=&Pending.bRight;
        else if(K==EKeys::Enter||K==EKeys::Gamepad_FaceButton_Bottom)Edge=&Pending.bAccept;
        else if(K==EKeys::Escape||K==EKeys::Gamepad_FaceButton_Right)Edge=&Pending.bBack;
        else return FReply::Unhandled();
        if(!Event.IsRepeat())*Edge=true;
        return FReply::Handled();
    }
    virtual FReply OnAnalogValueChanged(const FGeometry&,const FAnalogInputEvent& E) override
    {
        if(E.GetKey()!=EKeys::Gamepad_LeftY)return FReply::Unhandled();
        AnalogY=FMath::RoundToInt(FMath::Clamp(E.GetAnalogValue(),-1.f,1.f)*32767.f);
        return FReply::Handled();
    }
    virtual void OnFocusLost(const FFocusEvent& E) override
    {
        SCompoundWidget::OnFocusLost(E);
        // Never replay an Accept/Back/click captured before a focus transition.
        Pending={};MouseRow=NoMouse;
    }
    virtual void Tick(const FGeometry& G,double Now,float Delta) override
    {
        SCompoundWidget::Tick(G,Now,Delta);
        if(!Panel.IsValid()||!Panel->Career)return;
        Pending.bFocused=HasKeyboardFocus();Pending.StickY=AnalogY;
        if(!Pending.bUp&&!Pending.bDown&&!Pending.bLeft&&!Pending.bRight&&!Pending.bAccept&&!Pending.bBack&&
           MouseRow==NoMouse&&LastAxis==AnalogY&&bHadFocus==Pending.bFocused)return;
        LastAxis=AnalogY;bHadFocus=Pending.bFocused;
        const auto Frame=Pending;const auto Click=MouseRow;Pending={};MouseRow=NoMouse;
        Panel->Deliver(Frame,Click);
    }
    void Render()
    {
        if(!Rows.IsValid())return;
        Rows->ClearChildren();
        const auto* Owner=Panel.Get();
        if(!Owner||!Owner->Career){Label(TEXT("Office career"));return;}
        const auto V=Owner->Career->GetCareerView();
        if(V.Page==CPage::Closed){return;}
        if(V.Page==CPage::AwaitOffice){Label(TEXT("Starting Office..."));return;}
        const auto* Job=gatenx::career_catalog::findJob(TCHAR_TO_UTF8(*V.DraftJobId.ToString()));
        if(V.Page==CPage::Job){
            Label(TEXT("Your job at GATE"));
            for(int32 I=0;I<int32(gatenx::career_wire::Jobs.size());++I){
                const auto& J=gatenx::career_wire::Jobs[unsigned(I)];
                Button(I,FString::Printf(TEXT("%s   (%d points)"),UTF8_TO_TCHAR(J.title),J.points),V.Cursor==I);
            }
            Label(TEXT("Singleplayer Office. Starting skills and gear are not implemented."));
            Button(BackButton,TEXT("Back to world setup"),false);return;
        }
        Label(V.Page==CPage::Traits?TEXT("Available traits"):TEXT("Final decision"));
        Label(FString::Printf(TEXT("%s   |   Available points: %d"),Job?UTF8_TO_TCHAR(Job->label):TEXT(""),V.RemainingPoints));
        if(V.Page==CPage::Traits){
            for(int32 I=0;I<int32(gatenx::career_wire::Traits);++I){
                const auto& T=gatenx::career_wire::Rows[unsigned(I)];
                const bool Selected=V.DraftTraits.Contains(FName(UTF8_TO_TCHAR(T.nativeKey)));
                const bool Available=gatenx::career_wire::officeTrait(gatenx::career_wire::Trait(I));
                FString Txt=Available?
                    FString::Printf(TEXT("%s %s [%+d]"),Selected?TEXT("[x]"):TEXT("[ ]"),UTF8_TO_TCHAR(T.title),T.cost):
                    FString::Printf(TEXT("%s [unavailable in Office]"),UTF8_TO_TCHAR(T.title));
                Button(I,Txt,V.Cursor==I);
            }
            Button(5,TEXT("Finish"),V.Cursor==5);Button(6,TEXT("Change job"),V.Cursor==6);
            if(V.Error==EGateNXCareerError::Conflict)Label(TEXT("Conflicting traits. Remove the opposite trait first."));
            else if(V.Error==EGateNXCareerError::Unsupported)Label(TEXT("Office has no active player melee. No points spent."));
            else if(V.Error==EGateNXCareerError::Budget)Label(TEXT("Not enough points."));
            else if(V.Cursor>=0&&V.Cursor<int32(gatenx::career_wire::Traits)&&gatenx::career_wire::officeTrait(gatenx::career_wire::Trait(V.Cursor)))
                Label(UTF8_TO_TCHAR(gatenx::career_wire::Rows[unsigned(V.Cursor)].hint));
            return;
        }
        if(V.DraftTraits.IsEmpty())Label(TEXT("No traits selected"));
        for(const auto& Id:V.DraftTraits){
            const auto* T=gatenx::career_catalog::findTrait(TCHAR_TO_UTF8(*Id.ToString()));
            if(T)Label(UTF8_TO_TCHAR(T->label));
        }
        Label(TEXT("Starting does not write over the existing save."));
        if(Owner->bStartFailed)Label(TEXT("Office could not start. Your previous career was kept."));
        Button(ReviewStart,TEXT("Start Office"),true);Button(BackButton,TEXT("Back to traits"),false);
    }
private:
    void Label(const FString& S){
        Rows->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(S))];
    }
    void Button(int32 Row,const FString& S,bool bCurrent){
        const FString Text=bCurrent?FString(TEXT("> "))+S:S;
        Rows->AddSlot().AutoHeight().Padding(2)[
            SNew(SButton).IsFocusable(false).Text(FText::FromString(Text)).OnClicked(FOnClicked::CreateSP(this,&SGateNXOfficeCareerScreen::Click,Row))
        ];
    }
    FReply Click(int32 Row){
        // Keep the first non-back click; Back wins if both occur in one tick.
        if(Row==BackButton)Pending.bBack=true;
        else if(MouseRow==NoMouse)MouseRow=Row;
        return FReply::Handled().SetUserFocus(SharedThis(this),EFocusCause::Mouse);
    }
    TWeakObjectPtr<UGateNXOfficeCareerPanel> Panel;
    TSharedPtr<SVerticalBox> Rows;
    FGateNXCareerInput Pending;
    int32 AnalogY=0, LastAxis=0, MouseRow=NoMouse;bool bHadFocus=false;
};

TSharedRef<SWidget> UGateNXOfficeCareerPanel::RebuildWidget(){
    return SAssignNew(Screen,SGateNXOfficeCareerScreen).Panel(this);
}
void UGateNXOfficeCareerPanel::NativeDestruct(){
    const bool bExternalCancel=IsValid(Career.Get())&&Career->CancelUncommittedCareer();
    Career=nullptr;Super::NativeDestruct();
    if(bExternalCancel)OnReturnToWorldSetup.Broadcast();
}
void UGateNXOfficeCareerPanel::ReleaseSlateResources(bool bReleaseChildren){
    Super::ReleaseSlateResources(bReleaseChildren);Screen.Reset();
}
bool UGateNXOfficeCareerPanel::OpenCareerPanel(UGateNXOfficeCareerComponent* InCareer,int32 InitialStickY){
    if(!IsValid(InCareer)||InCareer->GetWorld()!=GetWorld()||!GetOwningPlayer()||!GetOwningPlayer()->IsLocalController()||
        !FSlateApplication::IsInitialized()||InCareer->GetCareerView().Page!=CPage::Closed||
        (Career&&Career->GetCareerView().Page!=CPage::Closed))return false;
    const bool bAdded=!IsInViewport();if(bAdded&&!AddToPlayerScreen(100))return false;
    if(!Screen.IsValid()||!InCareer->BeginCareer(InitialStickY)){
        if(bAdded)RemoveFromParent();return false;
    }
    Career=InCareer;bStartFailed=false;Screen->ResetAxis(InitialStickY);Screen->Render();
    FSlateApplication::Get().SetKeyboardFocus(Screen,EFocusCause::SetDirectly);return true;
}
void UGateNXOfficeCareerPanel::Deliver(const FGateNXCareerInput& Input,int32 MouseRow){
    if(!Career)return;
    const auto Before=Career->GetCareerView();
    if(Before.Page==CPage::Closed||Before.Page==CPage::AwaitOffice)return;
    auto I=Input;
    if(I.bFocused&&!I.bBack&&MouseRow!=NoMouse){
        if(MouseRow==ReviewStart&&Before.Page==CPage::Review)I.bAccept=true;
        else if(Career->FocusCareerRow(MouseRow))I.bAccept=true;
        if(I.bAccept){I.bUp=I.bDown=I.bLeft=I.bRight=false;}
    }
    const auto E=Career->SubmitCareerInput(I);
    if(E==CEvent::ReturnedToWorldSetup){
        Career=nullptr;RemoveFromParent();OnReturnToWorldSetup.Broadcast();return;
    }
    if(E==CEvent::StartRequested){
        int32 Word=0;const bool bHasWord=Career->GetPendingOfficeCareerWord(Word);
        if(bHasWord&&OnOfficeStartRequested.IsBound())OnOfficeStartRequested.Broadcast(Word);
        else CompleteOfficeStart(false); // Missing Office owner is not a successful New Game.
        if(Screen.IsValid()) Screen->Render();
        return;
    }
    const auto V=Career->GetCareerView();
    if(V.Page!=Before.Page)bStartFailed=false;
    if(Screen.IsValid()&&(V.Page!=Before.Page||V.Cursor!=Before.Cursor||V.RemainingPoints!=Before.RemainingPoints||
       V.Error!=Before.Error||V.DraftTraits!=Before.DraftTraits||V.DraftJobId!=Before.DraftJobId))Screen->Render();
}
bool UGateNXOfficeCareerPanel::CompleteOfficeStart(bool bOfficeAccepted){
    if(!Career||!Career->ResolveOfficeStart(bOfficeAccepted))return false;
    if(bOfficeAccepted){Career=nullptr;RemoveFromParent();}
    else {bStartFailed=true;if(Screen.IsValid())Screen->Render();}
    return true;
}
