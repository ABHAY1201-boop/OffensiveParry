// Fill out your copyright notice in the Description page of Project Settings.

#include "EnemyAIController.h"
#include "EnemyBoss.h"
#include "EnemyCombatComponent.h"
#include "HealthComponent.h"
#include "NavigationSystem.h"
#include "AI/NavigationSystemBase.h"
#include "Navigation/PathFollowingComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Sight.h"
#include "TimerManager.h"
#include "DrawDebugHelpers.h"

AEnemyAIController::AEnemyAIController()
{
	BossPerception = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("BossPerception"));
	SetPerceptionComponent(*BossPerception);

	SightConfig = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("SightConfig"));
	SightConfig->SightRadius = 2000.f;
	SightConfig->LoseSightRadius = 2500.f;
	SightConfig->PeripheralVisionAngleDegrees = 70.f;
	SightConfig->SetMaxAge(5.f);

	SightConfig->DetectionByAffiliation.bDetectEnemies = true;
	SightConfig->DetectionByAffiliation.bDetectNeutrals = true;
	SightConfig->DetectionByAffiliation.bDetectFriendlies = true;

	BossPerception->ConfigureSense(*SightConfig);
	BossPerception->SetDominantSense(SightConfig->GetSenseImplementation());
}

// ============================================================
// Possession
// ============================================================

void AEnemyAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	ControlledBoss = Cast<AEnemyBoss>(InPawn);
	if (!ControlledBoss)
	{
		return;
	}

	HomeLocation = InPawn->GetActorLocation();

	SightConfig->SightRadius = ControlledBoss->GetSightRadius();
	SightConfig->LoseSightRadius = FMath::Max(ControlledBoss->GetLoseSightRadius(), ControlledBoss->GetSightRadius());
	SightConfig->PeripheralVisionAngleDegrees = ControlledBoss->GetPeripheralVisionAngle();
	BossPerception->ConfigureSense(*SightConfig);

	BossPerception->OnTargetPerceptionUpdated.AddUniqueDynamic(this, &AEnemyAIController::OnTargetPerceptionUpdated);

	ScheduleNextRoam(InitialDelay);
}

void AEnemyAIController::OnUnPossess()
{
	StopStrafing();
	EndBlock();
	UnbindFromTargetCombat();

	if (BossPerception)
	{
		BossPerception->OnTargetPerceptionUpdated.RemoveDynamic(this, &AEnemyAIController::OnTargetPerceptionUpdated);
	}

	FTimerManager& TimerManager = GetWorldTimerManager();
	TimerManager.ClearTimer(RoamTimerHandle);
	TimerManager.ClearTimer(EngagementTimerHandle);
	TimerManager.ClearTimer(LoseTargetTimerHandle);

	AIState = EBossAIState::Idle;
	TargetActor = nullptr;
	ControlledBoss = nullptr;
	bWasInCinematic = false;
	ClearFocus(EAIFocusPriority::Gameplay);
	StopMovement();

	Super::OnUnPossess();
}

// ============================================================
// Perception
// ============================================================

bool AEnemyAIController::IsActorDead(const AActor* Actor)
{
	const UHealthComponent* Health = Actor ? Actor->FindComponentByClass<UHealthComponent>() : nullptr;
	return Health && Health->IsDead();
}

void AEnemyAIController::OnTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus)
{
	if (!ControlledBoss)
	{
		return;
	}

	const APawn* SensedPawn = Cast<APawn>(Actor);
	if (!SensedPawn || !SensedPawn->IsPlayerControlled())
	{
		return;
	}

	// Defeated players are ignored
	if (IsActorDead(Actor))
	{
		if (IsEngaged() && TargetActor.Get() == Actor)
		{
			StopChase();
		}
		return;
	}

	if (Stimulus.WasSuccessfullySensed())
	{
		GetWorldTimerManager().ClearTimer(LoseTargetTimerHandle);

		if (!IsEngaged() || TargetActor.Get() != Actor)
		{
			StartChase(Actor);
		}
	}
	else if (IsEngaged() && TargetActor.Get() == Actor)
	{
		GetWorldTimerManager().SetTimer(
			LoseTargetTimerHandle, this, &AEnemyAIController::OnLoseTargetTimerExpired,
			FMath::Max(ControlledBoss->GetLoseTargetDelay(), 0.01f), false);
	}
}

// ============================================================
// Roaming
// ============================================================

void AEnemyAIController::ScheduleNextRoam(float Delay)
{
	AIState = EBossAIState::Idle;

	GetWorldTimerManager().SetTimer(
		RoamTimerHandle, this, &AEnemyAIController::StartRoam, FMath::Max(Delay, 0.01f), false);
}

void AEnemyAIController::StartRoam()
{
	if (!ControlledBoss || IsEngaged())
	{
		return;
	}

	if (const UEnemyCombatComponent* Combat = ControlledBoss->GetCombatComponent())
	{
		if (Combat->IsDead())
		{
			return;
		}

		if (Combat->IsBusy())
		{
			ScheduleNextRoam(RetryDelay);
			return;
		}
	}

	ControlledBoss->SetMovementSpeed(ControlledBoss->GetWalkSpeed());
	ControlledBoss->SetTurnRate(ControlledBoss->GetTurnRate());
	ControlledBoss->SetFaceTargetMode(false);

	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	FNavLocation TargetLocation;

	if (!NavSys || !NavSys->GetRandomReachablePointInRadius(HomeLocation, ControlledBoss->GetRoamRadius(), TargetLocation))
	{
		ScheduleNextRoam(RetryDelay);
		return;
	}

	AIState = EBossAIState::Roaming;

	const EPathFollowingRequestResult::Type Request =
		MoveToLocation(TargetLocation.Location, ControlledBoss->GetAcceptanceRadius());

	if (Request == EPathFollowingRequestResult::Failed)
	{
		ScheduleNextRoam(RetryDelay);
		return;
	}

	if (Request == EPathFollowingRequestResult::AlreadyAtGoal)
	{
		const float MinWait = ControlledBoss->GetMinWaitTime();
		ScheduleNextRoam(FMath::FRandRange(MinWait, FMath::Max(MinWait, ControlledBoss->GetMaxWaitTime())));
		return;
	}

	if (ControlledBoss->ShouldDrawDebug())
	{
		DrawDebugSphere(GetWorld(), TargetLocation.Location, 40.f, 12, FColor::Green, false, 5.f);
		DrawDebugCircle(GetWorld(), HomeLocation, ControlledBoss->GetRoamRadius(), 64, FColor::Yellow,
			false, 5.f, 0, 3.f, FVector(1, 0, 0), FVector(0, 1, 0), false);
	}
}

void AEnemyAIController::OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result)
{
	Super::OnMoveCompleted(RequestID, Result);

	if (!ControlledBoss || AIState != EBossAIState::Roaming)
	{
		return;
	}

	if (Result.IsSuccess())
	{
		const float MinWait = ControlledBoss->GetMinWaitTime();
		ScheduleNextRoam(FMath::FRandRange(MinWait, FMath::Max(MinWait, ControlledBoss->GetMaxWaitTime())));
	}
	else
	{
		ScheduleNextRoam(RetryDelay);
	}
}

// ============================================================
// Engagement
// ============================================================

void AEnemyAIController::StartChase(AActor* NewTarget)
{
	if (!ControlledBoss || !NewTarget || IsActorDead(NewTarget))
	{
		return;
	}

	GetWorldTimerManager().ClearTimer(RoamTimerHandle);
	StopStrafing();

	AIState = EBossAIState::Chasing;
	TargetActor = NewTarget;
	bIsCatchingUp = false;
	CurrentChaseSpeed = ControlledBoss->GetWalkSpeed();

	UnbindFromTargetCombat();
	BindToTargetCombat(NewTarget);

	ControlledBoss->SetTurnRate(ControlledBoss->GetTurnRate());
	ControlledBoss->SetFaceTargetMode(false);
	SetFocus(NewTarget);

	MoveToActor(NewTarget, ControlledBoss->GetChaseAcceptanceRadius());

	GetWorldTimerManager().SetTimer(
		EngagementTimerHandle, this, &AEnemyAIController::UpdateEngagement, UpdateInterval, true);
}

void AEnemyAIController::UpdateEngagement()
{
	AActor* Target = TargetActor.Get();
	if (!ControlledBoss || !Target || IsActorDead(Target))
	{
		StopChase();
		return;
	}

	// Cinematics own both fighters: make no decisions at all
	if (UpdateCinematicHold(Target))
	{
		return;
	}

	const float Distance = FVector::Dist2D(ControlledBoss->GetActorLocation(), Target->GetActorLocation());

	if (AIState == EBossAIState::Chasing)
	{
		UpdateChasing(Target, Distance);
	}
	else if (AIState == EBossAIState::Combat)
	{
		UpdateCombat(Target, Distance);
	}

	if (ControlledBoss && ControlledBoss->ShouldDrawDebug())
	{
		FColor LineColor = bIsCatchingUp ? FColor::Red : FColor::Orange;
		const UEnemyCombatComponent* Combat = ControlledBoss->GetCombatComponent();

		if (Combat && Combat->IsInGrab())
		{
			LineColor = FColor::Yellow;
		}
		else if (AIState == EBossAIState::Combat)
		{
			if (Combat && Combat->IsBlocking())
			{
				LineColor = FColor::Cyan;
			}
			else if (bIsStrafing)
			{
				LineColor = FColor::Green;
			}
			else
			{
				LineColor = FColor::Magenta;
			}
		}

		DrawDebugLine(GetWorld(), ControlledBoss->GetActorLocation(), Target->GetActorLocation(),
			LineColor, false, UpdateInterval + 0.02f, 0, 2.f);

		DrawDebugCircle(GetWorld(), ControlledBoss->GetActorLocation(), ControlledBoss->GetAttackRange(), 32,
			FColor::Magenta, false, UpdateInterval + 0.02f, 0, 1.5f, FVector(1, 0, 0), FVector(0, 1, 0), false);
	}
}

bool AEnemyAIController::UpdateCinematicHold(AActor* Target)
{
	const UEnemyCombatComponent* Combat = ControlledBoss ? ControlledBoss->GetCombatComponent() : nullptr;
	if (!Combat)
	{
		return false;
	}

	if (Combat->IsInCinematic())
	{
		if (!bWasInCinematic)
		{
			bWasInCinematic = true;
			StopStrafing();
			EndBlock();
			StopMovement();
		}
		return true;
	}

	if (bWasInCinematic)
	{
		// Cinematic just ended: give the player a breather and re-acquire the target
		bWasInCinematic = false;
		TimeUntilNextAttack = FMath::Max(TimeUntilNextAttack, PostCinematicAttackDelay);
		SetFocus(Target);
	}

	return false;
}

void AEnemyAIController::UpdateChasing(AActor* Target, float Distance)
{
	// No new moves while an action is playing
	if (const UEnemyCombatComponent* Combat = ControlledBoss->GetCombatComponent())
	{
		if (Combat->IsBusy())
		{
			return;
		}
	}

	if (TryGrabTarget(Target))
	{
		return;
	}

	if (Distance <= ControlledBoss->GetAttackRange())
	{
		EnterCombat();
		return;
	}

	if (!bIsCatchingUp && Distance > ControlledBoss->GetCatchUpStartDistance())
	{
		bIsCatchingUp = true;
	}
	else if (bIsCatchingUp && Distance < ControlledBoss->GetCatchUpStopDistance())
	{
		bIsCatchingUp = false;
	}

	const float TargetSpeed = bIsCatchingUp ? ControlledBoss->GetCatchUpSpeed() : ControlledBoss->GetRunSpeed();
	CurrentChaseSpeed = FMath::FInterpTo(CurrentChaseSpeed, TargetSpeed, UpdateInterval, ControlledBoss->GetSpeedInterpRate());
	ControlledBoss->SetMovementSpeed(CurrentChaseSpeed);

	if (GetMoveStatus() == EPathFollowingStatus::Idle
		&& Distance > ControlledBoss->GetChaseAcceptanceRadius() + RechaseBuffer)
	{
		MoveToActor(Target, ControlledBoss->GetChaseAcceptanceRadius());
	}

	ControlledBoss->SetFaceTargetMode(false);
}

void AEnemyAIController::UpdateCombat(AActor* Target, float Distance)
{
	UEnemyCombatComponent* Combat = ControlledBoss->GetCombatComponent();
	if (!Combat)
	{
		return;
	}

	// Staggered = helpless (no turning); attacking = limited tracking
	float CombatTurnRate = ControlledBoss->GetCombatTurnRate();
	if (Combat->IsStaggered())
	{
		CombatTurnRate = 0.f;
	}
	else if (Combat->IsAttacking())
	{
		CombatTurnRate = ControlledBoss->GetAttackTrackingTurnRate();
	}

	ControlledBoss->SetFaceTargetMode(true);
	ControlledBoss->SetTurnRate(CombatTurnRate);

	if (Combat->IsBusy())
	{
		return;
	}

	if (TryGrabTarget(Target))
	{
		return;
	}

	if (Distance > ControlledBoss->GetAttackRange() + ControlledBoss->GetCombatExitBuffer())
	{
		ExitCombatToChase(Target);
		return;
	}

	TimeUntilNextAttack -= UpdateInterval;

	if (StrafeTimeRemaining > 0.f)
	{
		StrafeTimeRemaining -= UpdateInterval;
		if (StrafeTimeRemaining > 0.f)
		{
			UpdateStrafe(Target, Distance);
			return;
		}
		StopStrafing();
	}

	if (TimeUntilNextAttack > 0.f)
	{
		return;
	}

	const int32 AttackIndex = Combat->ChooseAttack(Distance);
	if (AttackIndex == INDEX_NONE)
	{
		if (GetMoveStatus() == EPathFollowingStatus::Idle
			&& Distance > ControlledBoss->GetChaseAcceptanceRadius() + RechaseBuffer)
		{
			MoveToActor(Target, ControlledBoss->GetChaseAcceptanceRadius());
		}
		return;
	}

	if (!IsFacingTarget(Target, ControlledBoss->GetAttackFacingAngle()))
	{
		return;
	}

	StopMovement();

	if (Combat->PerformAttack(AttackIndex))
	{
		const float MinCooldown = ControlledBoss->GetMinAttackCooldown();
		TimeUntilNextAttack = FMath::FRandRange(MinCooldown, FMath::Max(MinCooldown, ControlledBoss->GetMaxAttackCooldown()));
		QueueStrafe();
	}
}

void AEnemyAIController::EnterCombat()
{
	AIState = EBossAIState::Combat;
	bIsCatchingUp = false;
	StopStrafing();
	StopMovement();

	ControlledBoss->SetMovementSpeed(ControlledBoss->GetWalkSpeed());
	ControlledBoss->SetFaceTargetMode(true);
	ControlledBoss->SetTurnRate(ControlledBoss->GetCombatTurnRate());

	TimeUntilNextAttack = ControlledBoss->GetFirstAttackDelay();
}

void AEnemyAIController::ExitCombatToChase(AActor* Target)
{
	StopStrafing();
	EndBlock();

	AIState = EBossAIState::Chasing;
	CurrentChaseSpeed = ControlledBoss->GetWalkSpeed();

	ControlledBoss->SetFaceTargetMode(false);
	ControlledBoss->SetTurnRate(ControlledBoss->GetTurnRate());

	MoveToActor(Target, ControlledBoss->GetChaseAcceptanceRadius());
}

void AEnemyAIController::OnLoseTargetTimerExpired()
{
	StopChase();
}

void AEnemyAIController::OnTargetDied(UHealthComponent* Health, AActor* DamageInstigator)
{
	StopChase();
}

void AEnemyAIController::StopChase()
{
	StopStrafing();
	EndBlock();
	UnbindFromTargetCombat();

	FTimerManager& TimerManager = GetWorldTimerManager();
	TimerManager.ClearTimer(EngagementTimerHandle);
	TimerManager.ClearTimer(LoseTargetTimerHandle);

	AIState = EBossAIState::Idle;
	TargetActor = nullptr;
	bIsCatchingUp = false;
	bWasInCinematic = false;

	ClearFocus(EAIFocusPriority::Gameplay);
	StopMovement();

	if (ControlledBoss)
	{
		ControlledBoss->SetFaceTargetMode(false);
		ControlledBoss->SetTurnRate(ControlledBoss->GetTurnRate());
		ControlledBoss->SetMovementSpeed(ControlledBoss->GetWalkSpeed());
		ScheduleNextRoam(ControlledBoss->GetMinWaitTime());
	}
}

bool AEnemyAIController::IsFacingTarget(const AActor* Target, float MaxAngleDegrees) const
{
	if (!ControlledBoss || !Target)
	{
		return false;
	}

	const FVector ToTarget = (Target->GetActorLocation() - ControlledBoss->GetActorLocation()).GetSafeNormal2D();
	const FVector Forward = ControlledBoss->GetActorForwardVector().GetSafeNormal2D();
	return FVector::DotProduct(Forward, ToTarget) >= FMath::Cos(FMath::DegreesToRadians(MaxAngleDegrees));
}

// ============================================================
// Grab
// ============================================================

bool AEnemyAIController::TryGrabTarget(AActor* Target)
{
	UEnemyCombatComponent* Combat = ControlledBoss ? ControlledBoss->GetCombatComponent() : nullptr;
	if (!Combat || !Combat->CanGrabTarget(Target))
	{
		return false;
	}

	StopStrafing();
	EndBlock();
	StopMovement();

	if (!Combat->TryGrab(Target))
	{
		return false;
	}

	if (AIState != EBossAIState::Combat)
	{
		EnterCombat();
	}
	else
	{
		TimeUntilNextAttack = ControlledBoss->GetFirstAttackDelay();
	}

	return true;
}

// ============================================================
// Strafing
// ============================================================

void AEnemyAIController::QueueStrafe()
{
	if (!ControlledBoss || FMath::FRand() >= ControlledBoss->GetStrafeChance())
	{
		return;
	}

	const float MinDuration = ControlledBoss->GetMinStrafeDuration();
	StrafeTimeRemaining = FMath::FRandRange(MinDuration, FMath::Max(MinDuration, ControlledBoss->GetMaxStrafeDuration()));
	StrafeDirection = FMath::RandBool() ? 1 : -1;

	TimeUntilNextAttack = FMath::Max(TimeUntilNextAttack, StrafeTimeRemaining);
}

void AEnemyAIController::UpdateStrafe(AActor* Target, float Distance)
{
	ControlledBoss->SetMovementSpeed(ControlledBoss->GetStrafeSpeed());

	const bool bNeedsNewPoint =
		!bIsStrafing ||
		GetMoveStatus() == EPathFollowingStatus::Idle ||
		FVector::Dist2D(ControlledBoss->GetActorLocation(), CurrentStrafePoint) <= StrafeRepathDistance;

	if (!bNeedsNewPoint)
	{
		return;
	}

	if (bIsStrafing && FMath::FRand() < ControlledBoss->GetStrafeDirectionChangeChance())
	{
		StrafeDirection = -StrafeDirection;
	}

	if (MoveToStrafePoint(Target, Distance))
	{
		return;
	}

	StrafeDirection = -StrafeDirection;
	if (!MoveToStrafePoint(Target, Distance))
	{
		StopStrafing();
	}
}

bool AEnemyAIController::MoveToStrafePoint(AActor* Target, float Distance)
{
	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!NavSys || !Target)
	{
		return false;
	}

	const FVector BossLocation = ControlledBoss->GetActorLocation();
	const FVector TargetLocation = Target->GetActorLocation();

	const FVector FacingDir = (TargetLocation - BossLocation).GetSafeNormal2D();
	if (FacingDir.IsNearlyZero())
	{
		return false;
	}

	const FVector RightDir = FVector::CrossProduct(FVector::UpVector, FacingDir);

	const float Radius = FMath::Clamp(Distance, ControlledBoss->GetMinStrafeDistance(), ControlledBoss->GetMaxStrafeDistance());
	const FVector SideStep = BossLocation + RightDir * (ControlledBoss->GetStrafeStepDistance() * StrafeDirection);
	const FVector DirFromTarget = (SideStep - TargetLocation).GetSafeNormal2D();

	FVector DesiredPoint = TargetLocation + DirFromTarget * Radius;
	DesiredPoint.Z = BossLocation.Z;

	FNavLocation NavPoint;
	if (!NavSys->ProjectPointToNavigation(DesiredPoint, NavPoint, FVector(50.f, 50.f, 250.f)))
	{
		return false;
	}

	const EPathFollowingRequestResult::Type Request = MoveToLocation(
		NavPoint.Location, StrafeAcceptanceRadius,
		/*bStopOnOverlap*/ false, /*bUsePathfinding*/ true,
		/*bProjectDestinationToNavigation*/ false, /*bCanStrafe*/ true);

	if (Request != EPathFollowingRequestResult::RequestSuccessful)
	{
		return false;
	}

	CurrentStrafePoint = NavPoint.Location;
	bIsStrafing = true;

	if (ControlledBoss->ShouldDrawDebug())
	{
		DrawDebugSphere(GetWorld(), CurrentStrafePoint, 25.f, 8, FColor::Blue, false, 1.f);
	}

	return true;
}

void AEnemyAIController::StopStrafing()
{
	const bool bWasStrafing = bIsStrafing;

	bIsStrafing = false;
	StrafeTimeRemaining = 0.f;

	if (bWasStrafing)
	{
		StopMovement();
		if (ControlledBoss)
		{
			ControlledBoss->SetMovementSpeed(ControlledBoss->GetWalkSpeed());
		}
	}
}

// ============================================================
// Blocking
// ============================================================

void AEnemyAIController::BindToTargetCombat(AActor* Target)
{
	if (!Target)
	{
		return;
	}

	if (UCombatComponent* Combat = Target->FindComponentByClass<UCombatComponent>())
	{
		Combat->OnAttackStarted.AddUniqueDynamic(this, &AEnemyAIController::OnTargetAttackStarted);
		Combat->OnAttackEnded.AddUniqueDynamic(this, &AEnemyAIController::OnTargetAttackEnded);
		TargetCombat = Combat;
	}

	if (UHealthComponent* Health = Target->FindComponentByClass<UHealthComponent>())
	{
		Health->OnDeath.AddUniqueDynamic(this, &AEnemyAIController::OnTargetDied);
		TargetHealth = Health;
	}
}

void AEnemyAIController::UnbindFromTargetCombat()
{
	if (UCombatComponent* Combat = TargetCombat.Get())
	{
		Combat->OnAttackStarted.RemoveDynamic(this, &AEnemyAIController::OnTargetAttackStarted);
		Combat->OnAttackEnded.RemoveDynamic(this, &AEnemyAIController::OnTargetAttackEnded);
	}
	TargetCombat = nullptr;

	if (UHealthComponent* Health = TargetHealth.Get())
	{
		Health->OnDeath.RemoveDynamic(this, &AEnemyAIController::OnTargetDied);
	}
	TargetHealth = nullptr;
}

void AEnemyAIController::OnTargetAttackStarted(FName AttackName)
{
	if (!ControlledBoss || AIState != EBossAIState::Combat)
	{
		return;
	}

	UEnemyCombatComponent* Combat = ControlledBoss->GetCombatComponent();
	AActor* Target = TargetActor.Get();
	if (!Combat || !Target || Combat->IsInCinematic())
	{
		return;
	}

	FTimerManager& TimerManager = GetWorldTimerManager();

	if (Combat->IsBlocking())
	{
		TimerManager.SetTimer(BlockReleaseTimerHandle, this, &AEnemyAIController::EndBlock,
			ControlledBoss->GetMaxBlockDuration(), false);
		return;
	}

	if (!Combat->IsIdle())
	{
		return;
	}

	// Block chance is 0 in phase 2 (reflexive blocking takes over)
	const float Distance = FVector::Dist2D(ControlledBoss->GetActorLocation(), Target->GetActorLocation());
	if (Distance > ControlledBoss->GetBlockReactDistance()
		|| !IsFacingTarget(Target, ControlledBoss->GetBlockFacingAngle())
		|| FMath::FRand() >= ControlledBoss->GetBlockChance())
	{
		return;
	}

	const float Delay = ControlledBoss->GetBlockReactionDelay();
	if (Delay > 0.f)
	{
		TimerManager.SetTimer(BlockReactionTimerHandle, this, &AEnemyAIController::BeginBlock, Delay, false);
	}
	else
	{
		BeginBlock();
	}
}

void AEnemyAIController::OnTargetAttackEnded(FName AttackName)
{
	if (!ControlledBoss)
	{
		return;
	}

	FTimerManager& TimerManager = GetWorldTimerManager();
	TimerManager.ClearTimer(BlockReactionTimerHandle);

	const UEnemyCombatComponent* Combat = ControlledBoss->GetCombatComponent();
	if (Combat && Combat->WantsToBlock())
	{
		TimerManager.SetTimer(BlockReleaseTimerHandle, this, &AEnemyAIController::EndBlock,
			FMath::Max(ControlledBoss->GetBlockLingerTime(), 0.01f), false);
	}
}

void AEnemyAIController::BeginBlock()
{
	if (!ControlledBoss || AIState != EBossAIState::Combat)
	{
		return;
	}

	UEnemyCombatComponent* Combat = ControlledBoss->GetCombatComponent();
	if (Combat && Combat->StartBlocking())
	{
		StopStrafing();
		StopMovement();

		GetWorldTimerManager().SetTimer(BlockReleaseTimerHandle, this, &AEnemyAIController::EndBlock,
			ControlledBoss->GetMaxBlockDuration(), false);
	}
}

void AEnemyAIController::EndBlock()
{
	FTimerManager& TimerManager = GetWorldTimerManager();
	TimerManager.ClearTimer(BlockReactionTimerHandle);
	TimerManager.ClearTimer(BlockReleaseTimerHandle);

	if (!ControlledBoss)
	{
		return;
	}

	UEnemyCombatComponent* Combat = ControlledBoss->GetCombatComponent();
	if (Combat && Combat->WantsToBlock())
	{
		Combat->StopBlocking();
		TimeUntilNextAttack = FMath::Min(TimeUntilNextAttack, ControlledBoss->GetBlockCounterAttackDelay());
	}
}
