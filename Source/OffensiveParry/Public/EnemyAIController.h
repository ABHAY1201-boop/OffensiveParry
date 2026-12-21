// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Perception/AIPerceptionTypes.h"
#include "EnemyAIController.generated.h"

class AEnemyBoss;
class UCombatComponent;
class UHealthComponent;
class UAIPerceptionComponent;
class UAISenseConfig_Sight;

UENUM(BlueprintType)
enum class EBossAIState : uint8
{
	Idle     UMETA(DisplayName = "Idle"),
	Roaming  UMETA(DisplayName = "Roaming"),
	Chasing  UMETA(DisplayName = "Chasing"),
	Combat   UMETA(DisplayName = "Combat")
};

/**
 * Boss AI:
 * - Roams around its home location.
 * - Spots the player and chases, with catch-up speed when far.
 * - Grabs the player from behind whenever their back is turned.
 * - In range: locks on, attacks with cooldowns, strafes between attacks, blocks the player's attacks.
 * - Holds completely still during cinematics, and stops turning while staggered.
 * - Gives up after losing sight for a while, or when the player is defeated.
 */
UCLASS()
class OFFENSIVEPARRY_API AEnemyAIController : public AAIController
{
	GENERATED_BODY()

public:
	AEnemyAIController();

	UFUNCTION(BlueprintPure, Category = "Boss AI")
	EBossAIState GetAIState() const { return AIState; }

	UFUNCTION(BlueprintPure, Category = "Boss AI")
	AActor* GetTargetActor() const { return TargetActor.Get(); }

	UFUNCTION(BlueprintPure, Category = "Boss AI")
	bool IsStrafing() const { return bIsStrafing; }

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Boss AI")
	TObjectPtr<UAIPerceptionComponent> BossPerception;

	UPROPERTY()
	TObjectPtr<UAISenseConfig_Sight> SightConfig;

	UPROPERTY(EditAnywhere, Category = "Boss AI", meta = (ClampMin = "0"))
	float InitialDelay = 1.f;

	UPROPERTY(EditAnywhere, Category = "Boss AI", meta = (ClampMin = "0.1"))
	float RetryDelay = 0.5f;

	UPROPERTY(EditAnywhere, Category = "Boss AI", meta = (ClampMin = "0.02"))
	float UpdateInterval = 0.1f;

	UPROPERTY(EditAnywhere, Category = "Boss AI", meta = (ClampMin = "0"))
	float RechaseBuffer = 75.f;

	// Breathing room before the first attack after a cinematic
	UPROPERTY(EditAnywhere, Category = "Boss AI", meta = (ClampMin = "0"))
	float PostCinematicAttackDelay = 1.5f;

	UPROPERTY(EditAnywhere, Category = "Boss AI|Strafe", meta = (ClampMin = "0"))
	float StrafeRepathDistance = 75.f;

	UPROPERTY(EditAnywhere, Category = "Boss AI|Strafe", meta = (ClampMin = "0"))
	float StrafeAcceptanceRadius = 30.f;

private:
	UFUNCTION()
	void OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);

	// Roaming
	void StartRoam();
	void ScheduleNextRoam(float Delay);

	// Engagement
	void StartChase(AActor* NewTarget);
	void UpdateEngagement();
	bool UpdateCinematicHold(AActor* Target);
	void UpdateChasing(AActor* Target, float Distance);
	void UpdateCombat(AActor* Target, float Distance);
	void EnterCombat();
	void ExitCombatToChase(AActor* Target);
	void StopChase();
	void OnLoseTargetTimerExpired();

	UFUNCTION()
	void OnTargetDied(UHealthComponent* Health, AActor* DamageInstigator);

	// Grab
	bool TryGrabTarget(AActor* Target);

	// Strafing
	void QueueStrafe();
	void UpdateStrafe(AActor* Target, float Distance);
	bool MoveToStrafePoint(AActor* Target, float Distance);
	void StopStrafing();

	// Blocking
	UFUNCTION()
	void OnTargetAttackStarted(FName AttackName);

	UFUNCTION()
	void OnTargetAttackEnded(FName AttackName);

	void BeginBlock();
	void EndBlock();
	void BindToTargetCombat(AActor* Target);
	void UnbindFromTargetCombat();

	// Helpers
	bool IsEngaged() const { return AIState == EBossAIState::Chasing || AIState == EBossAIState::Combat; }
	bool IsFacingTarget(const AActor* Target, float MaxAngleDegrees) const;
	static bool IsActorDead(const AActor* Actor);

	UPROPERTY()
	TObjectPtr<AEnemyBoss> ControlledBoss;

	TWeakObjectPtr<AActor> TargetActor;
	TWeakObjectPtr<UCombatComponent> TargetCombat;
	TWeakObjectPtr<UHealthComponent> TargetHealth;

	FVector HomeLocation = FVector::ZeroVector;

	FTimerHandle RoamTimerHandle;
	FTimerHandle EngagementTimerHandle;
	FTimerHandle LoseTargetTimerHandle;
	FTimerHandle BlockReactionTimerHandle;
	FTimerHandle BlockReleaseTimerHandle;

	float CurrentChaseSpeed = 0.f;
	bool bIsCatchingUp = false;
	float TimeUntilNextAttack = 0.f;
	bool bWasInCinematic = false;

	bool bIsStrafing = false;
	float StrafeTimeRemaining = 0.f;
	int32 StrafeDirection = 1;
	FVector CurrentStrafePoint = FVector::ZeroVector;

	UPROPERTY(VisibleInstanceOnly, Category = "Boss AI|Debug")
	EBossAIState AIState = EBossAIState::Idle;
};
