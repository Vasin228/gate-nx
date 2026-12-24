#include "GateNXVIntroReplay.h"
#include "GateNXVIntroProgressComponent.h"
#include "GateNXVIntroDialogue.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
struct FGateNXVIntroReplayInput{
    gatevintro::DialogueCursor Cursor{};
    bool bTried=false,bWaitRelease=true,bSentEnd=false;
    int64 Sequence=0;
};
AGateNXVIntroReplayCharacter::AGateNXVIntroReplayCharacter(){
    PrimaryActorTick.bCanEverTick=true;
    Progress=CreateDefaultSubobject<UGateNXVIntroProgressComponent>(TEXT("VerifiedVIntro"));
    Eyes=CreateDefaultSubobject<UCameraComponent>(TEXT("FirstPersonCamera"));Eyes->SetupAttachment(GetCapsuleComponent());
    Eyes->bUsePawnControlRotation=true;bUseControllerRotationYaw=true;
    GetCapsuleComponent()->InitCapsuleSize(28.5f,88.f);
    auto* Move=GetCharacterMovement();Move->bOrientRotationToMovement=false;Move->GetNavAgentPropertiesRef().bCanCrouch=true;
    Move->SetCrouchedHalfHeight(46.5f);Move->MaxStepHeight=31.5f;Move->JumpZVelocity=500.f;
    Move->MaxWalkSpeed=305.f;Move->MaxWalkSpeedCrouched=155.f;Move->SetWalkableFloorZ(.68f);
    BaseEyeHeight=74.f;CrouchedEyeHeight=31.5f;
    InputState=MakeUnique<FGateNXVIntroReplayInput>();
}
AGateNXVIntroReplayCharacter::~AGateNXVIntroReplayCharacter()=default;
void AGateNXVIntroReplayCharacter::Tick(float Dt){
    Super::Tick(Dt);
    APlayerController* PC=Cast<APlayerController>(GetController());if(!PC||!PC->IsLocalController()||!InputState)return;
    auto& I=*InputState;
    if(!I.bTried){
        I.bTried=true;
        if(!Progress->RestartIntroduction()){StartupError=TEXT("V_Intro: не проверены приватный профиль или 29 привязок карты.");return;}
        if(!Progress->HasVerifiedCaptions()){StartupError=TEXT("Не загружены три приватные таблицы диалогов CP215.");return;}
        PC->SetInputMode(FInputModeGameOnly());PC->bShowMouseCursor=false;
    }
    if(!StartupError.IsEmpty())return;
    if(Progress->ReadIntroductionHUD().bReturnToMainMenu){
        if(!I.bSentEnd){I.bSentEnd=true;auto* Mode=GetWorld()->GetAuthGameMode<AGateNXVIntroReplayGameMode>();
            if(!Mode||!Mode->RequestExistingMainMenu())StartupError=TEXT("Обучение закончено. Настоящая карта MainMenu не подключена.");}
        return;
    }
    auto Held=[PC](const FKey& Key){return PC->IsInputKeyDown(Key);};auto Pressed=[PC](const FKey& Key){return PC->WasInputKeyJustPressed(Key);};
    if(I.bWaitRelease){I.bWaitRelease=Held(EKeys::E)||Held(EKeys::Tab)||Held(EKeys::Q)||Held(EKeys::LeftMouseButton)||Held(EKeys::RightMouseButton)||Held(EKeys::SpaceBar);if(I.bWaitRelease)return;}
    int32 Count=0;FString Caption;
    I.Cursor.sync(Progress->GetCaptionGroup());
    Progress->ReadCaptionPage(int32(I.Cursor.page),Caption,Count);
    bool Use=Pressed(EKeys::E);bool Final=I.Cursor.last(unsigned(FMath::Max(Count,0)));
    if(Use&&I.Cursor.current>=0){Use=I.Cursor.use(unsigned(FMath::Max(Count,0)));Final=Use;} // Consume a page turn instead of sending it as a gameplay action.
    auto hud=Progress->ReadIntroductionHUD();bool bModal=I.Cursor.current>=0||hud.bCraftingOpen||Progress->IsGearOpen()||hud.PortStage==9||hud.PortStage==251;
    if(!bModal){
        float DX=0.f,DY=0.f;PC->GetInputMouseDelta(DX,DY);auto View=PC->GetControlRotation().GetNormalized();
        View.Yaw+=.15f*DX;View.Pitch=FMath::Clamp(View.Pitch+.15*DY,-88.,88.);View.Roll=0.;PC->SetControlRotation(View);
        const FRotator Yaw(0.,View.Yaw,0.);FVector2D Axis(int32(Held(EKeys::W))-int32(Held(EKeys::S)),int32(Held(EKeys::D))-int32(Held(EKeys::A)));
        if(Axis.SizeSquared()>1.)Axis=Axis.GetSafeNormal();AddMovementInput(Yaw.Vector(),Axis.X);AddMovementInput(FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y),Axis.Y);
        if(Held(EKeys::LeftControl))Crouch();else UnCrouch();
        GetCharacterMovement()->MaxWalkSpeed=Held(EKeys::LeftShift)?540.f:305.f;
        if(Pressed(EKeys::SpaceBar))Jump();if(!Held(EKeys::SpaceBar))StopJumping();
    }
    Eyes->SetRelativeLocation(FVector(0,0,(bIsCrouched?78.f:162.f)-GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
    Progress->SampleCharacterInputs(++I.Sequence,Use,Pressed(EKeys::Q),Pressed(EKeys::Tab),Pressed(EKeys::LeftMouseButton),
        Pressed(EKeys::RightMouseButton),Held(EKeys::E),Final,Dt);
    I.Cursor.sync(Progress->GetCaptionGroup());
}
FString AGateNXVIntroReplayCharacter::DialoguePage()const{
    if(!InputState||!Progress)return FString();
    int32 Total=0;FString Text;const auto& C=InputState->Cursor;
    if(!Progress->ReadCaptionPage(int32(C.page),Text,Total))return FString();
    return FString::Printf(TEXT("%s\n[E] %u/%d"),*Text,C.page+1,Total);
}
FString AGateNXVIntroReplayCharacter::Prompt()const{
    if(!StartupError.IsEmpty())return StartupError;if(!Progress)return FString();
    const auto H=Progress->ReadIntroductionHUD();
    switch(H.PortStage){
    case 0:return TEXT("Открой дверь будки [E] и войди.");
    case 1:return Progress->IsGATEPALCollected()?TEXT("Вернись к охраннику с GATEPAL [E]."):TEXT("Подойди к стойке охраны. Говорить и поднять GATEPAL: [E].");
    case 3:return TEXT("Пройди дальше вниз, к следующему посту.");
    case 4:return TEXT("Поговори с охранником у касок [E].");
    case 6:return !Progress->IsHardhatCollected()?TEXT("Возьми каску [E]."):Progress->IsGearOpen()?TEXT("Надеть каску [E]; закрыть снаряжение [Q]."):TEXT("Открой снаряжение [Tab] и надень каску [E].");
    case 8:return TEXT("Дойди до лифта и нажми кнопку [E].");
    case 9:return TEXT("Спуск на учебный этаж.");
    case 100:return TEXT("Подойди к инструктору и поговори [E].");
    case 102:return TEXT("Открой учебные ворота [E].");
    case 103:return TEXT("Сними крышку вентиляции [E].");
    case 104:return TEXT("Удерживай [Ctrl] и пролезь через вентиляцию.");
    case 105:return TEXT("Разбей учебный ящик двумя отдельными ударами [ЛКМ].");
    case 201:return H.bCraftingOpen?TEXT("Скрафтить три сети из одного лоскута [E]; отменить [Q]."):H.Cloth>0?TEXT("Открой крафт сетей [Tab]."):TEXT("Подбери ткань из разбитого ящика [E].");
    case 202:return H.bCraftingOpen?TEXT("Скрафтить сети [E]; отменить [Q]."):TEXT("Прицелься и брось сеть в манекен [ПКМ]. Крафт: [Tab].");
    case 203:return TEXT("Сеть летит.");
    case 204:return TEXT("Подойди к пойманному манекену и топни [E].");
    case 205:return TEXT("Открой проход в следующую комнату [E].");
    case 206:return TEXT("Пройди к панели двери, нажми [E] и войди в последнюю комнату.");
    case 251:return TEXT("У тебя кровотечение. Открой первую помощь [Tab].");
    case 252:return TEXT("Изготовь бинт из одного лоскута [E].");
    case 253:return TEXT("Применить бинт [E].");
    case 302:return TEXT("Упакуй обогреватель [E].");
    case 303:return TEXT("Поставь обогреватель на пол у розетки [E].");
    case 304:return H.bScrewdriver?TEXT("Удерживай [E], глядя на обогреватель."):TEXT("Найди и подними отвёртку [E].");
    case 305:return TEXT("Подключи нагреватель к розетке [E].");
    case 307:return TEXT("Дойди до кнопки отправления и нажми [E].");
    default:return FString();
    }
}
void AGateNXVIntroReplayHUD::DrawHUD(){
    Super::DrawHUD();if(!Canvas||!PlayerOwner)return;const auto* Ch=Cast<AGateNXVIntroReplayCharacter>(PlayerOwner->GetPawn());if(!Ch)return;
    const auto H=Ch->Progress->ReadIntroductionHUD();const FString Hint=Ch->Prompt(),Page=Ch->DialoguePage();
    if(!Hint.IsEmpty())DrawText(Hint,FLinearColor::White,30.f,28.f,nullptr,1.08f);
    if(!Page.IsEmpty()){const float Y=FMath::Max(80.f,Canvas->ClipY-128.f);DrawRect(FLinearColor(0,0,0,.68f),15.f,Y-8.f,FMath::Min(780.f,Canvas->ClipX-30.f),106.f);DrawText(Page,FLinearColor::White,28.f,Y,nullptr,1.f);}
    if(H.PortStage>=201&&H.PortStage<308)DrawText(FString::Printf(TEXT("HP %.0f   Ткань %d   Сети %d   Бинты %d"),H.Health,H.Cloth,H.Nets,H.Bandages),FLinearColor::White,30.f,51.f);
    if(H.PortStage==304&&H.HeaterAssembly>0)DrawText(FString::Printf(TEXT("Сборка: %.0f%%"),H.HeaterAssembly*100.f),FLinearColor::White,30.f,75.f);
}
AGateNXVIntroReplayGameMode::AGateNXVIntroReplayGameMode(){DefaultPawnClass=AGateNXVIntroReplayCharacter::StaticClass();HUDClass=AGateNXVIntroReplayHUD::StaticClass();}
AActor* AGateNXVIntroReplayGameMode::ChoosePlayerStart_Implementation(AController* Player){
    (void)Player;UWorld* W=GetWorld();if(!::gatenx::intro_profile::Available||!W||UGameplayStatics::GetCurrentLevelName(this,true)!=TEXT("V_Intro"))return nullptr;
    APlayerStart* Found=nullptr;
    for(TActorIterator<APlayerStart> It(W);It;++It){auto* Start=*It;if(Start->GetLevel()!=W->PersistentLevel||!Start->ActorHasTag(FName(*FString::Printf(TEXT("GateNX.V_Intro.PlayerStart.%d"),::gatenx::intro_profile::PlayerStart))))continue;
        if(Found)return nullptr;Found=Start;}
    return Found; // Never spawn the reconstruction at arbitrary zero / editor viewport coordinates.
}
bool AGateNXVIntroReplayGameMode::RequestExistingMainMenu(){
    if(MainMenuWorld.IsNull())return false;
    auto Path=MainMenuWorld.ToSoftObjectPath();const FString Pkg=Path.GetLongPackageName();
    if(Path.GetAssetName()!=TEXT("MainMenu")||!Pkg.StartsWith(TEXT("/Game/"))||!FPackageName::DoesPackageExist(Pkg))return false;
    UGameplayStatics::OpenLevel(this,FName(*Pkg),true);return true; // travel requested, not proof it completed.
}
