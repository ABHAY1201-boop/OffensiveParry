// Fill out your copyright notice in the Description page of Project Settings.

#include "EnemyBoss.h"
#include "EnemyAIController.h"
#include "EnemyCombatComponent.h"
#include "HealthComponent.h"
#include "CinematicClashComponent.h"
#include "LockOnTargetComponent.h"
#include "OffensiveParryGameMode.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
	constexpr int32 PhaseMessageKey = 74401;
}

AEnemyBoss::AEnemyBoss()
{
	PrimaryActorTick.bCanEverTick = false;

	AIControllerClass = AEnemyAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	MoveComp->bOrientRotationToMovement = true;
	MoveComp->bUseControllerDesiredRotation = false;
	MoveComp->RotationRate = FRotator(0.f, TurnRate, 0.f);
	MoveComp->MaxWalkSpeed = WalkSpeed;
	MoveComp->bAllowPhysicsRotationDuringAnimRootMotion = true;

	CombatComponent = CreateDefaultSubobject<UEnemyCombatComponent>(TEXT("CombatComponent"));
	HealthComponent = CreateDefaultSubobject<UHealthComponent>(TEXT("HealthComponent"));
}

void AEnemyBoss::BeginPlay()
{
	Super::BeginPlay();

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	MoveComp->MaxWalkSpeed = WalkSpeed;
	MoveComp->RotationRate = FRotator(0.f, TurnRate, 0.f);

	// The player's camera boom must pass through the boss (prevents close-range camera snapping)
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	GetMesh()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

	if (HealthComponent)
	{
		HealthComponent->OnDeath.AddUniqueDynamic(this, &AEnemyBoss::OnHealthDepleted);
		HealthComponent->OnHealthChanged.AddUniqueDynamic(this, &AEnemyBoss::OnBossHealthChanged);

		if (bUseFinalStun)
		{
			HealthComponent->SetInterceptLethalDamage(true);
			HealthComponent->OnLethalDamagePrevented.AddUniqueDynamic(this, &AEnemyBoss::OnLethalDamagePrevented);
		}
	}

	ClashComponent = FindComponentByClass<UCinematicClashComponent>();
	if (ClashComponent)
	{
		ClashComponent->OnClashEnded.AddUniqueDynamic(this, &AEnemyBoss::OnTransitionClashEnded);
	}

	if (bStartInPhase2)
	{
		bPhaseTransitionStarted = true;
		EnterPhase2();
	}
}

// ============================================================
// Identity
// ============================================================

FText AEnemyBoss::GetBossDisplayName() const
{
	if (IsInPhase2() && !Phase2Title.IsEmpty())
	{
		return Phase2Title;
	}

	return BossName;
}

// ============================================================
// Phases
// ============================================================

bool AEnemyBoss::IsInPhase2() const
{
	return CombatComponent && CombatComponent->IsPhase2();
}

void AEnemyBoss::OnBossHealthChanged(UHealthComponent* Health, float OldHealth, float NewHealth, AActor* DamageInstigator)
{
	// Once per battle, never on the killing blow, never once the defeat has started
	if (bPhaseTransitionStarted || bDefeatStarted || !Health || NewHealth <= 0.f)
	{
		return;
	}

	const float Threshold = Health->GetMaxHealth() * Phase2HealthThreshold;
	if (OldHealth > Threshold && NewHealth <= Threshold)
	{
		bPhaseTransitionStarted = true;

		// We're in the middle of hit resolution: start the clash next frame so the hit finishes cleanly
		GetWorldTimerManager().SetTimerForNextTick(this, &AEnemyBoss::StartPhaseTransition);
	}
}

void AEnemyBoss::StartPhaseTransition()
{
	if (!HealthComponent || HealthComponent->IsDead() || bDefeatStarted)
	{
		return;
	}

	ACharacter* Player = nullptr;
	if (const AEnemyAIController* AI = Cast<AEnemyAIController>(GetController()))
	{
		Player = Cast<ACharacter>(AI->GetTargetActor());
	}
	if (!Player)
	{
		Player = UGameplayStatics::GetPlayerCharacter(this, 0);
	}

	const bool bClashStarted = ClashComponent && Player && ClashComponent->ForceStartClash(Player);

	// No clash possible (missing beats, player gone): go straight to phase 2
	if (!bClashStarted)
	{
		EnterPhase2();
	}
}

void AEnemyBoss::OnTransitionClashEnded()
{
	if (bPhaseTransitionStarted && !bDefeatStarted)
	{
		EnterPhase2();
	}
}

void AEnemyBoss::EnterPhase2()
{
	if (!CombatComponent || CombatComponent->IsPhase2() || (HealthComponent && HealthComponent->IsDead()))
	{
		return;
	}

	CombatComponent->SetBossPhase(EBossPhase::Phase2);

	const FText NewTitle = GetBossDisplayName();
	OnBossTitleChanged.Broadcast(NewTitle);

	if (bShowPhaseDebug && GEngine)
	{
		const FString Message = Phase2Title.IsEmpty() ? FString(TEXT("PHASE 2")) : NewTitle.ToString();
		GEngine->AddOnScreenDebugMessage(PhaseMessageKey, 3.f, FColor::Red, Message, true, FVector2D(2.5f, 2.5f));
	}
}

float AEnemyBoss::GetMinAttackCooldown() const
{
	return MinAttackCooldown * (IsInPhase2() ? Phase2CooldownMultiplier : 1.f);
}

float AEnemyBoss::GetMaxAttackCooldown() const
{
	return MaxAttackCooldown * (IsInPhase2() ? Phase2CooldownMultiplier : 1.f);
}

float AEnemyBoss::GetBlockChance() const
{
	// Phase 2 replaces predictive blocking with reflexive blocking
	return IsInPhase2() ? 0.f : BlockChance;
}

// ============================================================
// Defeat
// ============================================================

void AEnemyBoss::OnLethalDamagePrevented(UHealthComponent* Health, AActor* DamageInstigator)
{
	if (bDefeatStarted || !Health)
	{
		return;
	}

	// Flag first: the phase check (OnHealthChanged) runs right after this
	bDefeatStarted = true;

	// A lethal takedown / stealth attack is the deathblow itself: die inside the clip (holds its final pose)
	if (!CombatComponent || CombatComponent->IsInCinematic())
	{
		Health->Kill(DamageInstigator);
		return;
	}

	// Otherwise: final stun (deathblow window). No stun montage = normal death.
	if (!CombatComponent->StartFinalStun(DamageInstigator))
	{
		Health->Kill(DamageInstigator);
	}
}

void AEnemyBoss::OnHealthDepleted(UHealthComponent* Health, AActor* DamageInstigator)
{
	bDefeatStarted = true;

	// Can no longer be locked on (the player's lock-on releases automatically)
	TInlineComponentArray<ULockOnTargetComponent*> LockOnTargets(this);
	for (ULockOnTargetComponent* Target : LockOnTargets)
	{
		Target->SetCanBeTargeted(false);
	}

	// Shut the AI down completely (timers, movement, focus, blocking)
	if (AController* BossController = GetController())
	{
		BossController->UnPossess();
	}

	if (AOffensiveParryGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AOffensiveParryGameMode>() : nullptr)
	{
		GameMode->HandleBossDefeated(this);
	}
}

// ============================================================
// Movement
// ============================================================

void AEnemyBoss::SetMovementSpeed(float NewSpeed)
{
	GetCharacterMovement()->MaxWalkSpeed = FMath::Max(0.f, NewSpeed);
}

void AEnemyBoss::SetTurnRate(float NewTurnRate)
{
	GetCharacterMovement()->RotationRate = FRotator(0.f, FMath::Max(0.f, NewTurnRate), 0.f);
}

void AEnemyBoss::SetFaceTargetMode(bool bFaceTarget)
{
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	MoveComp->bOrientRotationToMovement = !bFaceTarget;
	MoveComp->bUseControllerDesiredRotation = bFaceTarget;
}
