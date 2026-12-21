// Fill out your copyright notice in the Description page of Project Settings.

#include "SteelEmberHUDWidget.h"
#include "HealthComponent.h"
#include "PlayerCombatComponent.h"
#include "EnemyCombatComponent.h"
#include "LockOnComponent.h"
#include "EnemyBoss.h"
#include "EmberWard.h"
#include "OffensiveParryGameMode.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/Widget.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "EngineUtils.h"

namespace
{
	constexpr float BindRetryInterval = 0.5f;
}

// ============================================================
// Lifecycle
// ============================================================

void USteelEmberHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// Start hidden; panels fade in as they become relevant
	auto Hide = [](UWidget* Widget)
		{
			if (Widget)
			{
				Widget->SetRenderOpacity(0.f);
			}
		};

	Hide(BossPanel);
	Hide(PosturePanel);
	Hide(PromptPanel);
	Hide(LockOnMarker);
	Hide(FinalStunMarker);

	if (PlayerPanel)
	{
		PlayerPanel->SetRenderOpacity(IdleOpacity);
	}
	PlayerPanelAlpha = IdleOpacity;

	if (LetterboxTop)
	{
		LetterboxTop->SetRenderTranslation(FVector2D(0.f, -LetterboxHeight));
	}
	if (LetterboxBottom)
	{
		LetterboxBottom->SetRenderTranslation(FVector2D(0.f, LetterboxHeight));
	}

	TryBindTargets();
}

void USteelEmberHUDWidget::NativeDestruct()
{
	UnbindAll();
	Super::NativeDestruct();
}

void USteelEmberHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// Widget time is real time: the HUD keeps moving during hitstop
	HUDTime += InDeltaTime;

	BindRetryTimer -= InDeltaTime;
	if (BindRetryTimer <= 0.f && (!bPlayerBound || !bBossBound || !bGameModeBound || !bWardSearched))
	{
		BindRetryTimer = BindRetryInterval;
		TryBindTargets();
	}

	UpdateCinematic(InDeltaTime);
	UpdatePlayer(InDeltaTime);
	UpdateBoss(InDeltaTime);
	UpdatePrompt(InDeltaTime);
	UpdateMarkers();
	UpdateNameReveal(InDeltaTime);
	UpdatePanels(InDeltaTime);
}

// ============================================================
// Binding
// ============================================================

void USteelEmberHUDWidget::TryBindTargets()
{
	if (!bPlayerBound)
	{
		BindPlayer();
	}

	if (!bWardSearched)
	{
		BindWard();
	}

	if (!bBossBound)
	{
		BindBoss();
	}

	if (!bGameModeBound)
	{
		BindGameMode();
	}
}

void USteelEmberHUDWidget::BindPlayer()
{
	ACharacter* Character = Cast<ACharacter>(GetOwningPlayerPawn());
	if (!Character)
	{
		return;
	}

	PlayerCharacter = Character;
	PlayerHealth = Character->FindComponentByClass<UHealthComponent>();
	PlayerCombat = Character->FindComponentByClass<UPlayerCombatComponent>();
	PlayerLockOn = Character->FindComponentByClass<ULockOnComponent>();

	if (UPlayerCombatComponent* Combat = PlayerCombat.Get())
	{
		Combat->OnOffensiveParry.AddUniqueDynamic(this, &USteelEmberHUDWidget::HandleOffensiveParry);
		Combat->OnCounterBreakReady.AddUniqueDynamic(this, &USteelEmberHUDWidget::HandleCounterBreakReady);
		Combat->OnCounterBreakDenied.AddUniqueDynamic(this, &USteelEmberHUDWidget::HandleCounterBreakDenied);
	}

	bPlayerBound = true;
}

void USteelEmberHUDWidget::BindWard()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	for (TActorIterator<AEmberWard> It(World); It; ++It)
	{
		Ward = *It;
		It->OnFightStarted.AddUniqueDynamic(this, &USteelEmberHUDWidget::HandleFightStarted);
		break;
	}

	// The level may simply have no ward (the boss bar then uses the fallback distance)
	bWardSearched = true;
}

void USteelEmberHUDWidget::BindBoss()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	AEnemyBoss* FoundBoss = Ward.IsValid() ? Ward->GetBoss() : nullptr;
	if (!FoundBoss)
	{
		for (TActorIterator<AEnemyBoss> It(World); It; ++It)
		{
			FoundBoss = *It;
			break;
		}
	}

	if (!FoundBoss)
	{
		return;
	}

	Boss = FoundBoss;
	BossHealth = FoundBoss->GetHealthComponent();
	BossCombat = FoundBoss->GetCombatComponent();

	FoundBoss->OnBossTitleChanged.AddUniqueDynamic(this, &USteelEmberHUDWidget::HandleBossTitleChanged);

	if (UEnemyCombatComponent* Combat = BossCombat.Get())
	{
		Combat->OnPostureBroken.AddUniqueDynamic(this, &USteelEmberHUDWidget::HandlePostureBroken);
		Combat->OnFinalStunStarted.AddUniqueDynamic(this, &USteelEmberHUDWidget::HandleFinalStunStarted);
	}

	if (BossNameText)
	{
		BossNameText->SetText(FoundBoss->GetBossDisplayName());
	}

	bBossBound = true;
}

void USteelEmberHUDWidget::BindGameMode()
{
	UWorld* World = GetWorld();
	AOffensiveParryGameMode* FoundGameMode = World ? World->GetAuthGameMode<AOffensiveParryGameMode>() : nullptr;
	if (!FoundGameMode)
	{
		return;
	}

	GameMode = FoundGameMode;
	FoundGameMode->OnPlayerDefeatedBanner.AddUniqueDynamic(this, &USteelEmberHUDWidget::HandleDeathBanner);
	FoundGameMode->OnVictoryBanner.AddUniqueDynamic(this, &USteelEmberHUDWidget::HandleVictoryBanner);

	bGameModeBound = true;
}

void USteelEmberHUDWidget::UnbindAll()
{
	if (UPlayerCombatComponent* Combat = PlayerCombat.Get())
	{
		Combat->OnOffensiveParry.RemoveAll(this);
		Combat->OnCounterBreakReady.RemoveAll(this);
		Combat->OnCounterBreakDenied.RemoveAll(this);
	}

	if (AEnemyBoss* BossActor = Boss.Get())
	{
		BossActor->OnBossTitleChanged.RemoveAll(this);
	}

	if (UEnemyCombatComponent* Combat = BossCombat.Get())
	{
		Combat->OnPostureBroken.RemoveAll(this);
		Combat->OnFinalStunStarted.RemoveAll(this);
	}

	if (AEmberWard* WardActor = Ward.Get())
	{
		WardActor->OnFightStarted.RemoveAll(this);
	}

	if (AOffensiveParryGameMode* Mode = GameMode.Get())
	{
		Mode->OnPlayerDefeatedBanner.RemoveAll(this);
		Mode->OnVictoryBanner.RemoveAll(this);
	}
}

// ============================================================
// State queries
// ============================================================

bool USteelEmberHUDWidget::IsFightActive() const
{
	if (const AEmberWard* WardActor = Ward.Get())
	{
		return WardActor->IsFightActive();
	}

	// No ward in the level: the fight is "on" when the player is near the boss
	const ACharacter* Player = PlayerCharacter.Get();
	const AEnemyBoss* BossActor = Boss.Get();
	return Player && BossActor
		&& FVector::Dist(Player->GetActorLocation(), BossActor->GetActorLocation()) <= BossBarFallbackDistance;
}

bool USteelEmberHUDWidget::IsPlayerDead() const
{
	const UHealthComponent* Health = PlayerHealth.Get();
	return Health && Health->IsDead();
}

bool USteelEmberHUDWidget::IsBossDead() const
{
	const UHealthComponent* Health = BossHealth.Get();
	return Health && Health->IsDead();
}

// ============================================================
// Bars
// ============================================================

bool USteelEmberHUDWidget::UpdateBar(FSteelEmberBarState& Bar, float NewFill, float DeltaTime)
{
	NewFill = FMath::Clamp(NewFill, 0.f, 1.f);

	if (!Bar.bInitialized)
	{
		Bar.Fill = NewFill;
		Bar.Chip = NewFill;
		Bar.ChipGlow = 0.f;
		Bar.bInitialized = true;
		return false;
	}

	const bool bDropped = NewFill < Bar.Fill - KINDA_SMALL_NUMBER;
	if (bDropped)
	{
		Bar.LastDropTime = HUDTime;
		Bar.ChipGlow = 1.f;
	}

	Bar.Fill = NewFill;

	if (Bar.Chip < Bar.Fill)
	{
		// Healed or reset: no lost segment
		Bar.Chip = Bar.Fill;
	}
	else if (HUDTime - Bar.LastDropTime >= ChipDelay)
	{
		Bar.Chip = FMath::FInterpConstantTo(Bar.Chip, Bar.Fill, DeltaTime, ChipDrainRate);
	}

	// Molten -> cooled
	Bar.ChipGlow = FMath::FInterpConstantTo(Bar.ChipGlow, 0.f, DeltaTime, 1.f / FMath::Max(0.05f, ChipCoolTime));
	return bDropped;
}

void USteelEmberHUDWidget::SetImageParam(UImage* Image, FName Param, float Value)
{
	if (!Image || Param == NAME_None)
	{
		return;
	}

	if (UMaterialInstanceDynamic* Material = Image->GetDynamicMaterial())
	{
		Material->SetScalarParameterValue(Param, Value);
	}
}

// ============================================================
// Player
// ============================================================

void USteelEmberHUDWidget::UpdatePlayer(float DeltaTime)
{
	const UHealthComponent* Health = PlayerHealth.Get();
	if (Health)
	{
		const float PreviousFill = PlayerBar.Fill;
		const float Percent = Health->GetHealthPercent();

		if (UpdateBar(PlayerBar, Percent, DeltaTime))
		{
			LastPlayerDamageTime = HUDTime;
			OnPlayerDamaged(FMath::Max(0.f, PreviousFill - Percent));
		}

		// Heartbeat at low health: one sharp beat per cycle
		float Pulse = 0.f;
		if (Percent > 0.f && Percent <= LowHealthThreshold)
		{
			HeartbeatPhase = FMath::Fmod(HeartbeatPhase + DeltaTime * HeartbeatRate, 1.f);
			Pulse = FMath::Pow(FMath::Sin(HeartbeatPhase * PI), 6.f);
		}
		else
		{
			HeartbeatPhase = 0.f;
		}

		SetImageParam(PlayerHealthBar, FillParam, PlayerBar.Fill);
		SetImageParam(PlayerHealthBar, ChipParam, PlayerBar.Chip);
		SetImageParam(PlayerHealthBar, ChipGlowParam, PlayerBar.ChipGlow);
		SetImageParam(PlayerHealthBar, PulseParam, Pulse);
	}

	if (const UPlayerCombatComponent* Combat = PlayerCombat.Get())
	{
		// The sigil reforges as the cooldown runs out
		SetImageParam(CounterBreakSigil, ProgressParam, 1.f - Combat->GetCounterBreakCooldownNormalized());
		SetImageParam(CounterBreakSigil, ReadyParam, Combat->IsCounterBreakReady() ? 1.f : 0.f);
	}
}

// ============================================================
// Boss
// ============================================================

void USteelEmberHUDWidget::UpdateBoss(float DeltaTime)
{
	const AEnemyBoss* BossActor = Boss.Get();
	const UHealthComponent* Health = BossHealth.Get();
	const UEnemyCombatComponent* Combat = BossCombat.Get();

	if (!BossActor || !Health)
	{
		return;
	}

	if (Health->IsDead() && BossDeathTime < 0.0)
	{
		BossDeathTime = HUDTime;
	}

	UpdateBar(BossBar, Health->GetHealthPercent(), DeltaTime);

	SetImageParam(BossHealthBar, FillParam, BossBar.Fill);
	SetImageParam(BossHealthBar, ChipParam, BossBar.Chip);
	SetImageParam(BossHealthBar, ChipGlowParam, BossBar.ChipGlow);
	SetImageParam(BossHealthBar, PhaseParam, BossActor->IsInPhase2() ? 1.f : 0.f);

	if (Combat)
	{
		SetImageParam(PostureBar, PostureParam, Combat->GetPostureNormalized());
		SetImageParam(PostureBar, BrokenParam, Combat->IsPostureBroken() ? 1.f : 0.f);

		// Catch the final stun even if its event was missed
		if (Combat->IsInFinalStun())
		{
			const float Remaining = Combat->GetFinalStunTimeRemaining();
			if (FinalStunStartRemaining <= 0.f)
			{
				FinalStunStartRemaining = Remaining;
			}

			SetImageParam(FinalStunMarker, RemainingParam,
				FinalStunStartRemaining > 0.f ? FMath::Clamp(Remaining / FinalStunStartRemaining, 0.f, 1.f) : 0.f);
		}
	}
}

// ============================================================
// Prompt
// ============================================================

void USteelEmberHUDWidget::UpdatePrompt(float DeltaTime)
{
	FText KeyLabel;
	FText ActionLabel;
	bool bDeathblow = false;

	const UPlayerCombatComponent* Combat = PlayerCombat.Get();
	const bool bHasPrompt = Combat && !IsPlayerDead() && CinematicAlpha < 0.5f
		&& Combat->GetContextPrompt(KeyLabel, ActionLabel, bDeathblow);

	if (bHasPrompt)
	{
		const FString Key = KeyLabel.ToString();
		const FString Action = ActionLabel.ToString();

		// Only touch the text when it changes
		if (Key != CurrentPromptKey || Action != CurrentPromptAction || bDeathblow != bCurrentPromptDeathblow)
		{
			CurrentPromptKey = Key;
			CurrentPromptAction = Action;
			bCurrentPromptDeathblow = bDeathblow;

			if (PromptKeyText)
			{
				PromptKeyText->SetText(KeyLabel);
			}

			if (PromptActionText)
			{
				PromptActionText->SetText(ActionLabel);
				PromptActionText->SetColorAndOpacity(FSlateColor(bDeathblow ? DeathblowPromptColor : PromptColor));
			}
		}
	}

	PromptAlpha = FMath::FInterpConstantTo(PromptAlpha, bHasPrompt ? 1.f : 0.f, DeltaTime, PromptFadeSpeed);
}

// ============================================================
// World markers
// ============================================================

bool USteelEmberHUDWidget::ProjectToWidget(const FVector& WorldLocation, FVector2D& OutPosition) const
{
	APlayerController* PC = GetOwningPlayer();
	FVector2D ScreenPosition;
	if (!PC || !UGameplayStatics::ProjectWorldToScreen(PC, WorldLocation, ScreenPosition, false))
	{
		return false;
	}

	// Viewport pixels -> widget (DPI scaled) units
	const float ViewportScale = UWidgetLayoutLibrary::GetViewportScale(this);
	OutPosition = ScreenPosition / FMath::Max(ViewportScale, KINDA_SMALL_NUMBER);
	return true;
}

void USteelEmberHUDWidget::PlaceMarker(UWidget* Marker, const FVector& WorldLocation, bool bShow) const
{
	if (!Marker)
	{
		return;
	}

	FVector2D Position;
	if (bShow && ProjectToWidget(WorldLocation, Position))
	{
		Marker->SetRenderTranslation(Position);
		Marker->SetRenderOpacity(1.f - CinematicAlpha);
	}
	else
	{
		Marker->SetRenderOpacity(0.f);
	}
}

void USteelEmberHUDWidget::UpdateMarkers()
{
	const UEnemyCombatComponent* Combat = BossCombat.Get();
	const AEnemyBoss* BossActor = Boss.Get();

	const bool bFinalStun = Combat && BossActor && Combat->IsInFinalStun() && !IsBossDead();
	if (!bFinalStun)
	{
		FinalStunStartRemaining = 0.f;
	}

	PlaceMarker(FinalStunMarker, BossActor ? BossActor->GetActorLocation() + FinalStunMarkerOffset : FVector::ZeroVector,
		bFinalStun);

	// The X replaces the lock-on glint during the final stun
	const ULockOnComponent* LockOn = PlayerLockOn.Get();
	const bool bLocked = LockOn && LockOn->IsLockedOn() && !bFinalStun && !IsPlayerDead();
	PlaceMarker(LockOnMarker, bLocked ? LockOn->GetLockOnLocation() + LockOnMarkerOffset : FVector::ZeroVector, bLocked);
}

// ============================================================
// Cinematic + panels
// ============================================================

void USteelEmberHUDWidget::UpdateCinematic(float DeltaTime)
{
	const UPlayerCombatComponent* Player = PlayerCombat.Get();
	const UEnemyCombatComponent* Enemy = BossCombat.Get();

	const bool bCinematic = (Player && Player->IsInCinematic()) || (Enemy && Enemy->IsInCinematic() && !IsBossDead());
	CinematicAlpha = FMath::FInterpConstantTo(CinematicAlpha, bCinematic ? 1.f : 0.f, DeltaTime, CinematicFadeSpeed);

	if (LetterboxTop)
	{
		LetterboxTop->SetRenderTranslation(FVector2D(0.f, -(1.f - CinematicAlpha) * LetterboxHeight));
	}
	if (LetterboxBottom)
	{
		LetterboxBottom->SetRenderTranslation(FVector2D(0.f, (1.f - CinematicAlpha) * LetterboxHeight));
	}
}

void USteelEmberHUDWidget::UpdatePanels(float DeltaTime)
{
	const bool bPlayerDead = IsPlayerDead();
	const bool bFight = IsFightActive();
	const UPlayerCombatComponent* Combat = PlayerCombat.Get();

	// Player panel: breathing HUD
	float PlayerTarget = IdleOpacity;
	if (bPlayerDead)
	{
		PlayerTarget = 0.f;
	}
	else if (bFight
		|| PlayerBar.Fill < 0.999f
		|| (Combat && !Combat->IsCounterBreakReady())
		|| HUDTime - LastPlayerDamageTime < BreathingHoldTime)
	{
		PlayerTarget = 1.f;
	}
	PlayerPanelAlpha = FMath::FInterpConstantTo(PlayerPanelAlpha, PlayerTarget, DeltaTime, PanelFadeSpeed);

	// Boss panel: during the fight, lingers briefly after the boss dies
	bool bShowBoss = Boss.IsValid() && bFight && !bPlayerDead;
	if (BossDeathTime >= 0.0)
	{
		bShowBoss = !bPlayerDead && (HUDTime - BossDeathTime < BossBarHideDelay);
	}
	BossPanelAlpha = FMath::FInterpConstantTo(BossPanelAlpha, bShowBoss ? 1.f : 0.f, DeltaTime, PanelFadeSpeed);

	// Posture: phase 2 only, hidden during the final stun
	const UEnemyCombatComponent* Enemy = BossCombat.Get();
	const AEnemyBoss* BossActor = Boss.Get();
	const bool bShowPosture = bShowBoss && BossActor && BossActor->IsInPhase2() && Enemy
		&& !Enemy->IsInFinalStun() && !IsBossDead();
	PostureAlpha = FMath::FInterpConstantTo(PostureAlpha, bShowPosture ? 1.f : 0.f, DeltaTime, PanelFadeSpeed);

	const float Visible = 1.f - CinematicAlpha;

	if (PlayerPanel)
	{
		PlayerPanel->SetRenderOpacity(PlayerPanelAlpha * Visible);
	}
	if (BossPanel)
	{
		BossPanel->SetRenderOpacity(BossPanelAlpha * Visible);
	}
	if (PosturePanel)
	{
		PosturePanel->SetRenderOpacity(PostureAlpha * Visible);
	}
	if (PromptPanel)
	{
		PromptPanel->SetRenderOpacity(PromptAlpha * Visible);
	}
}

// ============================================================
// Name reveal
// ============================================================

void USteelEmberHUDWidget::UpdateNameReveal(float DeltaTime)
{
	if (NameRevealCountdown < 0.f)
	{
		return;
	}

	NameRevealCountdown -= DeltaTime;
	if (NameRevealCountdown > 0.f)
	{
		return;
	}

	NameRevealCountdown = -1.f;

	const AEnemyBoss* BossActor = Boss.Get();
	if (!BossActor)
	{
		return;
	}

	const FText Name = BossActor->GetBossDisplayName();
	if (NameRevealText)
	{
		NameRevealText->SetText(Name);
	}
	OnNameReveal(Name);
}

// ============================================================
// Event handlers
// ============================================================

void USteelEmberHUDWidget::HandleOffensiveParry(FName ActionName)
{
	OnParryFlash();
}

void USteelEmberHUDWidget::HandleCounterBreakReady(FName ActionName)
{
	OnCounterBreakReady();
}

void USteelEmberHUDWidget::HandleCounterBreakDenied(FName ActionName)
{
	OnCounterBreakDenied();
}

void USteelEmberHUDWidget::HandlePostureBroken(FName ActionName)
{
	OnBossPostureBroken();
}

void USteelEmberHUDWidget::HandleFinalStunStarted(FName ActionName)
{
	if (const UEnemyCombatComponent* Combat = BossCombat.Get())
	{
		FinalStunStartRemaining = Combat->GetFinalStunTimeRemaining();
	}

	OnFinalStunStarted();
}

void USteelEmberHUDWidget::HandleBossTitleChanged(const FText& NewTitle)
{
	if (BossNameText)
	{
		BossNameText->SetText(NewTitle);
	}

	OnBossTitleChanged(NewTitle);
}

void USteelEmberHUDWidget::HandleFightStarted(AEmberWard* InWard)
{
	NameRevealCountdown = NameRevealDelay;
	OnFightStarted();
}

void USteelEmberHUDWidget::HandleDeathBanner(const FText& Message)
{
	if (BannerText)
	{
		BannerText->SetText(Message);
	}

	OnDeathBanner(Message);
}

void USteelEmberHUDWidget::HandleVictoryBanner(const FText& Message)
{
	if (BannerText)
	{
		BannerText->SetText(Message);
	}

	OnVictoryBanner(Message);
}
