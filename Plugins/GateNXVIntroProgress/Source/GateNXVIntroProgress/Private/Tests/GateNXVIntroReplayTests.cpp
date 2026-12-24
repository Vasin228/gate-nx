#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "GateNXVIntroReplay.h"
#include "GateNXVIntroProgressComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGateNXVIntroReplayDefaults,"GateNX.VIntro.Replay.Defaults",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FGateNXVIntroReplayDefaults::RunTest(const FString& Parameters){
    (void)Parameters;
    const auto* Ch=GetDefault<AGateNXVIntroReplayCharacter>();const auto* Mode=GetDefault<AGateNXVIntroReplayGameMode>();
    TestTrue(TEXT("Character from replay game mode"),Mode->DefaultPawnClass==AGateNXVIntroReplayCharacter::StaticClass());
    TestTrue(TEXT("Source-facilities replay HUD"),Mode->HUDClass==AGateNXVIntroReplayHUD::StaticClass());
    TestTrue(TEXT("Progress is owned by replay character class"),Ch->Progress!=nullptr);
    TestTrue(TEXT("Source capsule in centimetres"),FMath::IsNearlyEqual(Ch->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight(),88.f));
    TestTrue(TEXT("Walk speed on CP215 model"),FMath::IsNearlyEqual(Ch->GetCharacterMovement()->MaxWalkSpeed,305.f));
    TestTrue(TEXT("Standing CDO cannot complete an unplayed intro"),!Ch->Progress->HasCompletedCrateSlice()&&!Ch->Progress->ReadIntroductionHUD().bReturnToMainMenu);
    return !HasAnyErrors();
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGateNXVIntroPrivateWorld,"GateNX.VIntro.Replay.PrivateWorld",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FGateNXVIntroPrivateWorld::RunTest(const FString& Parameters){
    (void)Parameters;
    if(!GEngine){AddError(TEXT("Requires an already running V_Intro PIE world."));return false;}
    for(const FWorldContext& Context:GEngine->GetWorldContexts()){
        UWorld* W=Context.World();if(!W||W->WorldType!=EWorldType::PIE||UGameplayStatics::GetCurrentLevelName(W,true)!=TEXT("V_Intro"))continue;
        auto* Ch=Cast<AGateNXVIntroReplayCharacter>(UGameplayStatics::GetPlayerCharacter(W,0));
        if(!Ch||!Ch->Progress){AddError(TEXT("PIE did not enter the native Replay character."));return false;}
        TestTrue(TEXT("World and 29 actual component bindings"),Ch->Progress->HasVerifiedLayout());
        TestTrue(TEXT("Pinned source captions"),Ch->Progress->HasVerifiedCaptions());
        TestTrue(TEXT("Real game input has a live port stage"),Ch->Progress->GetPortStage()>=0);
        return !HasAnyErrors();
    }
    AddError(TEXT("No existing V_Intro PIE session. Import the verified level and start the Replay GameMode first."));return false;
}
#endif
