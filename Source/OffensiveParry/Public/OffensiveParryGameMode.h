// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "OffensiveParryGameMode.generated.h"

class APlayerController;
class USoundBase;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnBattleBanner, const FText&, Message);

/**
 * Battle flow:
 * - Player death: wait, death banner, fade to black, reload the level (clean reset of everything).
 * - Boss defeated: victory banner (+ optional victory sound).
 * The HUD listens to the banner events; debug text is optional.
 */
UCLASS()
class OFFENSIVEPARRY_API AOffensiveParryGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	void HandlePlayerDeath(APlayerController* PlayerController);
	void HandleBossDefeated(AActor* Boss);

	UFUNCTION(BlueprintPure, Category = "Battle")
	bool IsBossDefeated() const { return bBossDefeated; }

	UFUNCTION(BlueprintPure, Category = "Battle")
	bool IsPlayerDeathInProgress() const { return bPlayerDeathInProgress; }

	// The moment the death banner should appear (after the death animation delay)
	UPROPERTY(BlueprintAssignable, Category = "Battle|Events")
	FOnBattleBanner OnPlayerDefeatedBanner;

	// The moment the victory banner should appear
	UPROPERTY(BlueprintAssignable, Category = "Battle|Events")
	FOnBattleBanner OnVictoryBanner;

protected:
	// ---------- Player Death ----------

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Battle|Player Death")
	FText DeathMessage = NSLOCTEXT("OffensiveParry", "DeathBanner", "UNPARRIED");

	// Time for the death animation before the banner
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Battle|Player Death", meta = (ClampMin = "0"))
	float DeathMessageDelay = 1.5f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Battle|Player Death", meta = (ClampMin = "0"))
	float DeathMessageDuration = 3.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Battle|Player Death", meta = (ClampMin = "0"))
	float FadeOutDuration = 1.5f;

	// ---------- Victory ----------

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Battle|Victory")
	FText VictoryMessage = NSLOCTEXT("OffensiveParry", "VictoryBanner", "FOE SUNDERED");

	// Time for the death / deathblow animation before the banner
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Battle|Victory", meta = (ClampMin = "0"))
	float VictoryMessageDelay = 1.5f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Battle|Victory", meta = (ClampMin = "0"))
	float VictoryMessageDuration = 4.f;

	// Optional sound played with the victory banner
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Battle|Victory")
	TObjectPtr<USoundBase> VictorySound = nullptr;

	// ---------- Debug ----------

	// On-screen debug text for the banners (turn off once the HUD shows them)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Battle|Debug")
	bool bShowDebugMessages = true;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Battle|Debug", meta = (ClampMin = "1"))
	float MessageTextScale = 3.f;

private:
	void ShowDeathMessage();
	void StartDeathFade();
	void ReloadLevel();
	void ShowVictoryMessage();
	void ShowBattleMessage(const FText& Message, const FColor& Color, float Duration) const;

	TWeakObjectPtr<APlayerController> DeadPlayerController;

	FTimerHandle DeathTimerHandle;
	FTimerHandle VictoryTimerHandle;

	bool bPlayerDeathInProgress = false;
	bool bBossDefeated = false;
};
