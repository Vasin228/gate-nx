#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "GateNXVIntroReplay.generated.h"
class UGateNXVIntroProgressComponent;
class UCameraComponent;
class APlayerController;
struct FGateNXVIntroReplayInput;
/** Native input entry for the existing private V_Intro world. No project-global input remapping. */
UCLASS()
class GATENXVINTROPROGRESS_API AGateNXVIntroReplayCharacter:public ACharacter{
    GENERATED_BODY()
public:
    AGateNXVIntroReplayCharacter();
    virtual ~AGateNXVIntroReplayCharacter() override;
    virtual void Tick(float DeltaSeconds) override;
    UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Gate NX|Replay") TObjectPtr<UGateNXVIntroProgressComponent> Progress;
    UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Gate NX|Replay") TObjectPtr<UCameraComponent> Eyes;
    FString Prompt()const;
    FString DialoguePage()const;
    FString StartupError;
private:
    TUniquePtr<FGateNXVIntroReplayInput> InputState;
};
UCLASS()
class GATENXVINTROPROGRESS_API AGateNXVIntroReplayHUD:public AHUD{
    GENERATED_BODY()
public:
    virtual void DrawHUD() override;
};
UCLASS()
class GATENXVINTROPROGRESS_API AGateNXVIntroReplayGameMode:public AGameModeBase{
    GENERATED_BODY()
public:
    AGateNXVIntroReplayGameMode();
    virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;
    /** Optional existing world. Never routes through Office1 and never creates a substitute MainMenu. */
    UPROPERTY(EditDefaultsOnly,BlueprintReadWrite,Category="Gate NX|Replay") TSoftObjectPtr<UWorld> MainMenuWorld;
    UFUNCTION(BlueprintCallable,Category="Gate NX|Replay") bool RequestExistingMainMenu();
};
