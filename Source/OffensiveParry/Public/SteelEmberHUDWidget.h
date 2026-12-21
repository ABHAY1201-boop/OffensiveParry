// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SteelEmberHUDWidget.generated.h"

class UImage;
class UTextBlock;
class UWidget;
class ACharacter;
class UHealthComponent;
class UPlayerCombatComponent;
class ULockOnComponent;
class AEnemyBoss;
class UEnemyCombatComponent;
class AEmberWard;
class AOffensiveParryGameMode;

/** Display state of one health bar (plain C++ data). */
struct FSteelEmberBarState
{
	float Fill = 1.f;
	float Chip = 1.f;
	float ChipGlow = 0.f;
	double LastDropTime = -1.0e6;
	bool bInitialized = false;
};

/**
 * Steel & Ember HUD brain. Make a Widget Blueprint child of this class and add widgets with the exact
 * names below (all optional). Bars are UImages using materials; this class only drives their scalar
 * parameters, so the whole look lives in the materials and widget animations.
 *
 * Player:  PlayerPanel, PlayerHealthBar (Fill, Chip, ChipGlow, Pulse), CounterBreakSigil (Progress, Ready)
 * Boss:    BossPanel, BossNameText, BossHealthBar (Fill, Chip, ChipGlow, Phase), PosturePanel, PostureBar (Posture, Broken)
 * Prompt:  PromptPanel, PromptKeyText, PromptActionText
 * Markers: LockOnMarker, FinalStunMarker (Remaining)  [canvas: anchor top-left, position 0,0, alignment 0.5,0.5]
 * Text:    NameRevealText, BannerText
 * Bars:    LetterboxTop, LetterboxBottom
 */
UCLASS(Abstract)
class OFFENSIVEPARRY_API USteelEmberHUDWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	// ---------- Blueprint events (play widget animations here) ----------

	UFUNCTION(BlueprintImplementableEvent, Category = "Steel Ember|Events")
	void OnFightStarted();

	UFUNCTION(BlueprintImplementableEvent, Category = "Steel Ember|Events")
	void OnNameReveal(const FText& BossName);

	UFUNCTION(BlueprintImplementableEvent, Category = "Steel Ember|Events")
	void OnBossTitleChanged(const FText& NewTitle);

	UFUNCTION(BlueprintImplementableEvent, Category = "Steel Ember|Events")
	void OnParryFlash();

	UFUNCTION(BlueprintImplementableEvent, Category = "Steel Ember|Events")
	void OnBossPostureBroken();

	UFUNCTION(BlueprintImplementableEvent, Category = "Steel Ember|Events")
	void OnFinalStunStarted();

	UFUNCTION(BlueprintImplementableEvent, Category = "Steel Ember|Events")
	void OnCounterBreakReady();

	UFUNCTION(BlueprintImplementableEvent, Category = "Steel Ember|Events")
	void OnCounterBreakDenied();

	// HealthLost is a fraction of max health (0..1)
	UFUNCTION(BlueprintImplementableEvent, Category = "Steel Ember|Events")
	void OnPlayerDamaged(float HealthLost);

	UFUNCTION(BlueprintImplementableEvent, Category = "Steel Ember|Events")
	void OnDeathBanner(const FText& Message);

	UFUNCTION(BlueprintImplementableEvent, Category = "Steel Ember|Events")
	void OnVictoryBanner(const FText& Message);

	// ---------- Bound widgets (all optional, names must match) ----------

	UPROPERTY(BlueprintReadOnly, Category = "Steel Ember|Widgets", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> PlayerPanel;

	UPROPERTY(BlueprintReadOnly, Category = "Steel Ember|Widgets", meta = (BindWidgetOptional))
	TObjectPtr<UImage> PlayerHealthBar;

	UPROPERTY(BlueprintReadOnly, Category = "Steel Ember|Widgets", meta = (BindWidgetOptional))
	TObjectPtr<UImage> CounterBreakSigil;

	UPROPERTY(BlueprintReadOnly, Category = "Steel Ember|Widgets", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> BossPanel;

	UPROPERTY(BlueprintReadOnly, Category = "Steel Ember|Widgets", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> BossNameText;

	UPROPERTY(BlueprintReadOnly, Category = "Steel Ember|Widgets", meta = (BindWidgetOptional))
	TObjectPtr<UImage> BossHealthBar;

	UPROPERTY(BlueprintReadOnly, Category = "Steel Ember|Widgets", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> PosturePanel;

	UPROPERTY(BlueprintReadOnly, Category = "Steel Ember|Widgets", meta = (BindWidgetOptional))
	TObjectPtr<UImage> PostureBar;

	UPROPERTY(BlueprintReadOnly, Category = "Steel Ember|Widgets", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> PromptPanel;

	UPROPERTY(BlueprintReadOnly, Category = "Steel Ember|Widgets", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PromptKeyText;

	UPROPERTY(BlueprintReadOnly, Category = "Steel Ember|Widgets", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PromptActionText;

	UPROPERTY(BlueprintReadOnly, Category = "Steel Ember|Widgets", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> LockOnMarker;

	UPROPERTY(BlueprintReadOnly, Category = "Steel Ember|Widgets", meta = (BindWidgetOptional))
	TObjectPtr<UImage> FinalStunMarker;

	UPROPERTY(BlueprintReadOnly, Category = "Steel Ember|Widgets", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> NameRevealText;

	UPROPERTY(BlueprintReadOnly, Category = "Steel Ember|Widgets", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> BannerText;

	UPROPERTY(BlueprintReadOnly, Category = "Steel Ember|Widgets", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> LetterboxTop;

	UPROPERTY(BlueprintReadOnly, Category = "Steel Ember|Widgets", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> LetterboxBottom;

	// ---------- Material parameter names ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Material Parameters")
	FName FillParam = TEXT("Fill");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Material Parameters")
	FName ChipParam = TEXT("Chip");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Material Parameters")
	FName ChipGlowParam = TEXT("ChipGlow");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Material Parameters")
	FName PulseParam = TEXT("Pulse");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Material Parameters")
	FName PhaseParam = TEXT("Phase");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Material Parameters")
	FName PostureParam = TEXT("Posture");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Material Parameters")
	FName BrokenParam = TEXT("Broken");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Material Parameters")
	FName ProgressParam = TEXT("Progress");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Material Parameters")
	FName ReadyParam = TEXT("Ready");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Material Parameters")
	FName RemainingParam = TEXT("Remaining");

	// ---------- Bars ----------

	// Seconds the lost segment stays before draining
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Bars", meta = (ClampMin = "0"))
	float ChipDelay = 0.6f;

	// Fraction of the bar drained per second
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Bars", meta = (ClampMin = "0.05"))
	float ChipDrainRate = 0.5f;

	// Seconds for the molten glow to cool down
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Bars", meta = (ClampMin = "0.05"))
	float ChipCoolTime = 0.8f;

	// Heartbeat below this health fraction
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Bars", meta = (ClampMin = "0", ClampMax = "1"))
	float LowHealthThreshold = 0.25f;

	// Heartbeats per second
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Bars", meta = (ClampMin = "0.1"))
	float HeartbeatRate = 1.2f;

	// ---------- Breathing / visibility ----------

	// Player panel opacity when nothing is happening
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Visibility", meta = (ClampMin = "0", ClampMax = "1"))
	float IdleOpacity = 0.1f;

	// Seconds the player panel stays visible after taking damage
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Visibility", meta = (ClampMin = "0"))
	float BreathingHoldTime = 4.f;

	// Opacity change per second for panels
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Visibility", meta = (ClampMin = "0.1"))
	float PanelFadeSpeed = 3.f;

	// Seconds the boss bar lingers after the boss dies
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Visibility", meta = (ClampMin = "0"))
	float BossBarHideDelay = 2.f;

	// Without an Ember Ward: show the boss bar when the player is this close to the boss
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Visibility", meta = (ClampMin = "100"))
	float BossBarFallbackDistance = 3000.f;

	// ---------- Prompt ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Prompt", meta = (ClampMin = "0.1"))
	float PromptFadeSpeed = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Prompt")
	FLinearColor PromptColor = FLinearColor(0.92f, 0.88f, 0.8f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Prompt")
	FLinearColor DeathblowPromptColor = FLinearColor(0.85f, 0.08f, 0.05f, 1.f);

	// ---------- Markers ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Markers")
	FVector LockOnMarkerOffset = FVector::ZeroVector;

	// Offset from the boss's location (its capsule center)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Markers")
	FVector FinalStunMarkerOffset = FVector(0.f, 0.f, 40.f);

	// ---------- Cinematic ----------

	// Height of each letterbox bar (match the widgets' size)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Cinematic", meta = (ClampMin = "0"))
	float LetterboxHeight = 90.f;

	// Letterbox / HUD fade per second
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Cinematic", meta = (ClampMin = "0.1"))
	float CinematicFadeSpeed = 3.f;

	// ---------- Name Reveal ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steel Ember|Name Reveal", meta = (ClampMin = "0"))
	float NameRevealDelay = 0.8f;

private:
	// Binding
	void TryBindTargets();
	void BindPlayer();
	void BindWard();
	void BindBoss();
	void BindGameMode();
	void UnbindAll();

	// Per-frame updates
	void UpdatePlayer(float DeltaTime);
	void UpdateBoss(float DeltaTime);
	void UpdatePrompt(float DeltaTime);
	void UpdateMarkers();
	void UpdateCinematic(float DeltaTime);
	void UpdatePanels(float DeltaTime);
	void UpdateNameReveal(float DeltaTime);

	// Helpers
	bool UpdateBar(FSteelEmberBarState& Bar, float NewFill, float DeltaTime);
	static void SetImageParam(UImage* Image, FName Param, float Value);
	bool ProjectToWidget(const FVector& WorldLocation, FVector2D& OutPosition) const;
	void PlaceMarker(UWidget* Marker, const FVector& WorldLocation, bool bShow) const;
	bool IsFightActive() const;
	bool IsPlayerDead() const;
	bool IsBossDead() const;

	// Event handlers
	UFUNCTION()
	void HandleOffensiveParry(FName ActionName);

	UFUNCTION()
	void HandleCounterBreakReady(FName ActionName);

	UFUNCTION()
	void HandleCounterBreakDenied(FName ActionName);

	UFUNCTION()
	void HandlePostureBroken(FName ActionName);

	UFUNCTION()
	void HandleFinalStunStarted(FName ActionName);

	UFUNCTION()
	void HandleBossTitleChanged(const FText& NewTitle);

	UFUNCTION()
	void HandleFightStarted(AEmberWard* Ward);

	UFUNCTION()
	void HandleDeathBanner(const FText& Message);

	UFUNCTION()
	void HandleVictoryBanner(const FText& Message);

	// Targets
	TWeakObjectPtr<ACharacter> PlayerCharacter;
	TWeakObjectPtr<UHealthComponent> PlayerHealth;
	TWeakObjectPtr<UPlayerCombatComponent> PlayerCombat;
	TWeakObjectPtr<ULockOnComponent> PlayerLockOn;

	TWeakObjectPtr<AEnemyBoss> Boss;
	TWeakObjectPtr<UHealthComponent> BossHealth;
	TWeakObjectPtr<UEnemyCombatComponent> BossCombat;

	TWeakObjectPtr<AEmberWard> Ward;
	TWeakObjectPtr<AOffensiveParryGameMode> GameMode;

	bool bPlayerBound = false;
	bool bWardSearched = false;
	bool bBossBound = false;
	bool bGameModeBound = false;
	float BindRetryTimer = 0.f;

	// Display state
	FSteelEmberBarState PlayerBar;
	FSteelEmberBarState BossBar;

	double HUDTime = 0.0;
	double LastPlayerDamageTime = -1.0e6;
	double BossDeathTime = -1.0;
	float HeartbeatPhase = 0.f;
	float FinalStunStartRemaining = 0.f;
	float NameRevealCountdown = -1.f;

	float PlayerPanelAlpha = 0.f;
	float BossPanelAlpha = 0.f;
	float PostureAlpha = 0.f;
	float PromptAlpha = 0.f;
	float CinematicAlpha = 0.f;

	FString CurrentPromptKey;
	FString CurrentPromptAction;
	bool bCurrentPromptDeathblow = false;
};
