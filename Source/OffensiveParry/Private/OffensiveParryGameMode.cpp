// Fill out your copyright notice in the Description page of Project Settings.

#include "OffensiveParryGameMode.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Engine/Engine.h"
#include "TimerManager.h"

namespace
{
	// Own key range (74301 = boss posture readout, 74401 = phase message)
	constexpr int32 BattleMessageKey = 74501;
}

// ============================================================
// Player death
// ============================================================

void AOffensiveParryGameMode::HandlePlayerDeath(APlayerController* PlayerController)
{
	if (bPlayerDeathInProgress || bBossDefeated)
	{
		return;
	}

	bPlayerDeathInProgress = true;
	DeadPlayerController = PlayerController;

	GetWorldTimerManager().SetTimer(DeathTimerHandle, this, &AOffensiveParryGameMode::ShowDeathMessage,
		FMath::Max(DeathMessageDelay, 0.01f), false);
}

void AOffensiveParryGameMode::ShowDeathMessage()
{
	OnPlayerDefeatedBanner.Broadcast(DeathMessage);
	ShowBattleMessage(DeathMessage, FColor::Red, DeathMessageDuration + FadeOutDuration + 1.f);

	GetWorldTimerManager().SetTimer(DeathTimerHandle, this, &AOffensiveParryGameMode::StartDeathFade,
		FMath::Max(DeathMessageDuration, 0.01f), false);
}

void AOffensiveParryGameMode::StartDeathFade()
{
	if (APlayerController* PC = DeadPlayerController.Get())
	{
		if (PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->StartCameraFade(0.f, 1.f, FadeOutDuration, FLinearColor::Black, true, true);
		}
	}

	GetWorldTimerManager().SetTimer(DeathTimerHandle, this, &AOffensiveParryGameMode::ReloadLevel,
		FMath::Max(FadeOutDuration, 0.01f), false);
}

void AOffensiveParryGameMode::ReloadLevel()
{
	// Soulsborne-style reset: reload the area so everything starts clean
	const FString LevelName = UGameplayStatics::GetCurrentLevelName(this, true);
	UGameplayStatics::OpenLevel(this, FName(*LevelName));
}

// ============================================================
// Victory
// ============================================================

void AOffensiveParryGameMode::HandleBossDefeated(AActor* Boss)
{
	if (bBossDefeated || bPlayerDeathInProgress)
	{
		return;
	}

	bBossDefeated = true;

	GetWorldTimerManager().SetTimer(VictoryTimerHandle, this, &AOffensiveParryGameMode::ShowVictoryMessage,
		FMath::Max(VictoryMessageDelay, 0.01f), false);
}

void AOffensiveParryGameMode::ShowVictoryMessage()
{
	OnVictoryBanner.Broadcast(VictoryMessage);
	ShowBattleMessage(VictoryMessage, FColor::Yellow, VictoryMessageDuration);

	if (VictorySound)
	{
		UGameplayStatics::PlaySound2D(this, VictorySound);
	}
}

// ============================================================
// Debug text (optional once the HUD shows the banners)
// ============================================================

void AOffensiveParryGameMode::ShowBattleMessage(const FText& Message, const FColor& Color, float Duration) const
{
	if (bShowDebugMessages && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(BattleMessageKey, Duration, Color, Message.ToString(), true,
			FVector2D(MessageTextScale, MessageTextScale));
	}
}
