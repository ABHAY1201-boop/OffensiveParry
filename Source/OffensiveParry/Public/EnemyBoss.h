// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "EnemyBoss.generated.h"

class UEnemyCombatComponent;
class UHealthComponent;
class UCinematicClashComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnBossTitleChanged, const FText&, NewTitle);

/**
 * Boss character. Holds per-instance tuning (movement, perception, roaming, chase, combat, block, strafe, phases)
 * and its identity (name and phase 2 title, shown by the arena name reveal and the HUD).
 * Decisions are made by AEnemyAIController; actions are executed by UEnemyCombatComponent.
 * Owns the battle flow: crossing the health threshold forces the cinematic clash, then phase 2 begins;
 * the lethal blow starts the final stun (deathblow window) instead of killing.
 */
UCLASS()
class OFFENSIVEPARRY_API AEnemyBoss : public ACharacter
{
	GENERATED_BODY()

public:
	AEnemyBoss();

	// ---------- Called by the AI Controller ----------

	void SetMovementSpeed(float NewSpeed);
	void SetTurnRate(float NewTurnRate);

	// true = face the controller's focus (lock-on); false = face movement direction
	void SetFaceTargetMode(bool bFaceTarget);

	UEnemyCombatComponent* GetCombatComponent() const { return CombatComponent.Get(); }
	UHealthComponent* GetHealthComponent() const { return HealthComponent.Get(); }

	// ---------- Identity ----------

	// Current title: the phase 2 title once phase 2 begins (falls back to the boss name)
	UFUNCTION(BlueprintPure, Category = "Boss|Identity")
	FText GetBossDisplayName() const;

	UFUNCTION(BlueprintPure, Category = "Boss|Identity")
	FText GetBossName() const { return BossName; }

	// Fired when the displayed title changes (phase 2)
	UPROPERTY(BlueprintAssignable, Category = "Boss|Events")
	FOnBossTitleChanged OnBossTitleChanged;

	// Phases
	UFUNCTION(BlueprintPure, Category = "Boss|Phases")
	bool IsInPhase2() const;

	// Defeat: true from the lethal blow onwards (final stun, deathblow, death)
	UFUNCTION(BlueprintPure, Category = "Boss|Defeat")
	bool IsDefeatStarted() const { return bDefeatStarted; }

	// Movement
	float GetWalkSpeed() const { return WalkSpeed; }
	float GetRunSpeed() const { return RunSpeed; }
	float GetCatchUpSpeed() const { return CatchUpSpeed; }
	float GetTurnRate() const { return TurnRate; }

	// Perception
	float GetSightRadius() const { return SightRadius; }
	float GetLoseSightRadius() const { return LoseSightRadius; }
	float GetPeripheralVisionAngle() const { return PeripheralVisionAngle; }

	// Roaming
	float GetRoamRadius() const { return RoamRadius; }
	float GetMinWaitTime() const { return MinWaitTime; }
	float GetMaxWaitTime() const { return MaxWaitTime; }
	float GetAcceptanceRadius() const { return AcceptanceRadius; }

	// Chase
	float GetCatchUpStartDistance() const { return CatchUpStartDistance; }
	float GetCatchUpStopDistance() const { return CatchUpStopDistance; }
	float GetSpeedInterpRate() const { return SpeedInterpRate; }
	float GetChaseAcceptanceRadius() const { return ChaseAcceptanceRadius; }
	float GetLoseTargetDelay() const { return LoseTargetDelay; }

	// Combat (cooldowns are shorter in phase 2)
	float GetAttackRange() const { return AttackRange; }
	float GetCombatExitBuffer() const { return CombatExitBuffer; }
	float GetFirstAttackDelay() const { return FirstAttackDelay; }
	float GetMinAttackCooldown() const;
	float GetMaxAttackCooldown() const;
	float GetAttackFacingAngle() const { return AttackFacingAngle; }
	float GetCombatTurnRate() const { return CombatTurnRate; }
	float GetAttackTrackingTurnRate() const { return AttackTrackingTurnRate; }

	// Block (predictive blocking is phase 1 only; phase 2 blocks reflexively in the combat component)
	float GetBlockChance() const;
	float GetBlockReactionDelay() const { return BlockReactionDelay; }
	float GetBlockLingerTime() const { return BlockLingerTime; }
	float GetMaxBlockDuration() const { return MaxBlockDuration; }
	float GetBlockReactDistance() const { return BlockReactDistance; }
	float GetBlockFacingAngle() const { return BlockFacingAngle; }
	float GetBlockCounterAttackDelay() const { return BlockCounterAttackDelay; }

	// Strafe
	float GetStrafeChance() const { return StrafeChance; }
	float GetMinStrafeDuration() const { return MinStrafeDuration; }
	float GetMaxStrafeDuration() const { return MaxStrafeDuration; }
	float GetStrafeSpeed() const { return StrafeSpeed; }
	float GetStrafeStepDistance() const { return StrafeStepDistance; }
	float GetMinStrafeDistance() const { return MinStrafeDistance; }
	float GetMaxStrafeDistance() const { return MaxStrafeDistance; }
	float GetStrafeDirectionChangeChance() const { return StrafeDirectionChangeChance; }

	// Debug
	bool ShouldDrawDebug() const { return bDrawDebug; }

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat")
	TObjectPtr<UEnemyCombatComponent> CombatComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat")
	TObjectPtr<UHealthComponent> HealthComponent;

	// ---------- Identity ----------

	// Shown by the arena name reveal and the HUD boss bar
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Identity")
	FText BossName = NSLOCTEXT("OffensiveParry", "BossName", "Varkhul, Warden of the Hollow Gate");

	// Replaces the name when phase 2 begins (empty = keep the name)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Identity")
	FText Phase2Title = NSLOCTEXT("OffensiveParry", "BossPhase2Title", "Varkhul, the Unbound");

	// ---------- Movement ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Movement", meta = (ClampMin = "0"))
	float WalkSpeed = 300.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Movement", meta = (ClampMin = "0"))
	float RunSpeed = 500.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Movement", meta = (ClampMin = "0"))
	float CatchUpSpeed = 700.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Movement", meta = (ClampMin = "0"))
	float TurnRate = 270.f;

	// ---------- Perception ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Perception", meta = (ClampMin = "100"))
	float SightRadius = 2000.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Perception", meta = (ClampMin = "100"))
	float LoseSightRadius = 2500.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Perception", meta = (ClampMin = "1", ClampMax = "180"))
	float PeripheralVisionAngle = 70.f;

	// ---------- Roaming ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Roaming", meta = (ClampMin = "100"))
	float RoamRadius = 1500.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Roaming", meta = (ClampMin = "0"))
	float MinWaitTime = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Roaming", meta = (ClampMin = "0"))
	float MaxWaitTime = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Roaming", meta = (ClampMin = "0"))
	float AcceptanceRadius = 50.f;

	// ---------- Chase ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Chase", meta = (ClampMin = "0"))
	float CatchUpStartDistance = 1200.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Chase", meta = (ClampMin = "0"))
	float CatchUpStopDistance = 600.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Chase", meta = (ClampMin = "0.1"))
	float SpeedInterpRate = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Chase", meta = (ClampMin = "0"))
	float ChaseAcceptanceRadius = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Chase", meta = (ClampMin = "0"))
	float LoseTargetDelay = 5.f;

	// ---------- Combat ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Combat", meta = (ClampMin = "0"))
	float AttackRange = 250.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Combat", meta = (ClampMin = "0"))
	float CombatExitBuffer = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Combat", meta = (ClampMin = "0"))
	float FirstAttackDelay = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Combat", meta = (ClampMin = "0"))
	float MinAttackCooldown = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Combat", meta = (ClampMin = "0"))
	float MaxAttackCooldown = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Combat", meta = (ClampMin = "1", ClampMax = "180"))
	float AttackFacingAngle = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Combat", meta = (ClampMin = "0"))
	float CombatTurnRate = 360.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Combat", meta = (ClampMin = "0"))
	float AttackTrackingTurnRate = 120.f;

	// ---------- Block ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Block", meta = (ClampMin = "0", ClampMax = "1"))
	float BlockChance = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Block", meta = (ClampMin = "0"))
	float BlockReactionDelay = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Block", meta = (ClampMin = "0"))
	float BlockLingerTime = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Block", meta = (ClampMin = "0.1"))
	float MaxBlockDuration = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Block", meta = (ClampMin = "0"))
	float BlockReactDistance = 400.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Block", meta = (ClampMin = "1", ClampMax = "180"))
	float BlockFacingAngle = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Block", meta = (ClampMin = "0"))
	float BlockCounterAttackDelay = 0.2f;

	// ---------- Strafe ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Strafe", meta = (ClampMin = "0", ClampMax = "1"))
	float StrafeChance = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Strafe", meta = (ClampMin = "0.1"))
	float MinStrafeDuration = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Strafe", meta = (ClampMin = "0.1"))
	float MaxStrafeDuration = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Strafe", meta = (ClampMin = "0"))
	float StrafeSpeed = 200.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Strafe", meta = (ClampMin = "50"))
	float StrafeStepDistance = 200.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Strafe", meta = (ClampMin = "0"))
	float MinStrafeDistance = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Strafe", meta = (ClampMin = "0"))
	float MaxStrafeDistance = 250.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Strafe", meta = (ClampMin = "0", ClampMax = "1"))
	float StrafeDirectionChangeChance = 0.2f;

	// ---------- Phases ----------

	// Health fraction that triggers the clash cutscene and phase 2 (0.5 = 50%)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Phases", meta = (ClampMin = "0.05", ClampMax = "0.95"))
	float Phase2HealthThreshold = 0.5f;

	// Phase 2 aggression: attack cooldowns are multiplied by this
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Phases", meta = (ClampMin = "0.1", ClampMax = "1"))
	float Phase2CooldownMultiplier = 0.75f;

	// ---------- Defeat ----------

	// The lethal blow starts the final stun (deathblow window) instead of killing.
	// A lethal takedown / stealth attack counts as the deathblow itself.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Defeat")
	bool bUseFinalStun = true;

	// ---------- Debug ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Debug")
	bool bDrawDebug = false;

	// Skip phase 1 and the clash (for testing phase 2)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Debug")
	bool bStartInPhase2 = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boss|Debug")
	bool bShowPhaseDebug = true;

private:
	UFUNCTION()
	void OnHealthDepleted(UHealthComponent* Health, AActor* DamageInstigator);

	UFUNCTION()
	void OnBossHealthChanged(UHealthComponent* Health, float OldHealth, float NewHealth, AActor* DamageInstigator);

	UFUNCTION()
	void OnLethalDamagePrevented(UHealthComponent* Health, AActor* DamageInstigator);

	UFUNCTION()
	void OnTransitionClashEnded();

	void StartPhaseTransition();
	void EnterPhase2();

	UPROPERTY()
	TObjectPtr<UCinematicClashComponent> ClashComponent;

	bool bPhaseTransitionStarted = false;
	bool bDefeatStarted = false;
};
