// Fill out your copyright notice in the Description page of Project Settings.

#include "EnemyCombatComponent.h"
#include "HealthComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimMontage.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
	constexpr int32 PostureMessageKey = 74301;
	constexpr int32 PostureBreakMessageKey = 74302;
	constexpr float PostureRecoveryInterval = 0.1f;

	const FName FinalStunActionName(TEXT("FinalStun"));

	FName TakedownTypeName(ETakedownType Type)
	{
		switch (Type)
		{
		case ETakedownType::Front:          return TEXT("Front");
		case ETakedownType::Back:           return TEXT("Back");
		case ETakedownType::Stealth:        return TEXT("Stealth");
		case ETakedownType::DeathblowFront: return TEXT("DeathblowFront");
		case ETakedownType::DeathblowBack:  return TEXT("DeathblowBack");
		default:                            return NAME_None;
		}
	}
}

UEnemyCombatComponent::UEnemyCombatComponent()
{
	// Bosses have hyper armor: hits don't interrupt their attacks
	bHitReactInterruptsAttacks = false;
}

void UEnemyCombatComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		FTimerManager& TimerManager = World->GetTimerManager();
		TimerManager.ClearTimer(StaggerCutTimerHandle);
		TimerManager.ClearTimer(GuardHoldTimerHandle);
		TimerManager.ClearTimer(PostureBreakTimerHandle);
		TimerManager.ClearTimer(PostureRecoveryTimerHandle);
		TimerManager.ClearTimer(GrabHoldTimerHandle);
		TimerManager.ClearTimer(FinalStunTimerHandle);
	}

	BindGrabNotifies(false);

	Super::EndPlay(EndPlayReason);
}

bool UEnemyCombatComponent::IsOwnerDead() const
{
	const UHealthComponent* Health = GetOwnerHealth();
	return IsDead() || (Health && Health->IsDead());
}

// ============================================================
// Attacks
// ============================================================

int32 UEnemyCombatComponent::ChooseAttack(float DistanceToTarget) const
{
	TArray<int32> Candidates;
	for (int32 i = 0; i < Attacks.Num(); ++i)
	{
		const FEnemyAttack& Attack = Attacks[i];
		if (Attack.Montage && Attack.SelectionWeight > 0.f
			&& DistanceToTarget >= Attack.MinRange && DistanceToTarget <= Attack.MaxRange)
		{
			Candidates.Add(i);
		}
	}

	if (Candidates.Num() == 0)
	{
		return INDEX_NONE;
	}

	if (bAvoidRepeatingAttack && Candidates.Num() > 1)
	{
		Candidates.Remove(LastAttackIndex);
	}

	float TotalWeight = 0.f;
	for (const int32 Index : Candidates)
	{
		TotalWeight += Attacks[Index].SelectionWeight;
	}

	float Roll = FMath::FRand() * TotalWeight;
	for (const int32 Index : Candidates)
	{
		Roll -= Attacks[Index].SelectionWeight;
		if (Roll <= 0.f)
		{
			return Index;
		}
	}

	return Candidates.Last();
}

bool UEnemyCombatComponent::PerformAttack(int32 AttackIndex)
{
	if (!IsIdle() || !Attacks.IsValidIndex(AttackIndex) || bFinalStunActive)
	{
		return false;
	}

	if (!bCanAttackInAir && IsOwnerFalling())
	{
		return false;
	}

	// Phase 2 aggression: faster swings
	FEnemyAttack Attack = Attacks[AttackIndex];
	if (IsPhase2())
	{
		Attack.PlayRate *= Phase2AttackSpeedMultiplier;
	}

	if (!StartAttack(Attack, false))
	{
		return false;
	}

	LastAttackIndex = AttackIndex;
	CurrentAttackPostureDamage = Attack.PostureDamage;
	return true;
}

// ============================================================
// Phases
// ============================================================

void UEnemyCombatComponent::SetBossPhase(EBossPhase NewPhase)
{
	if (BossPhase == NewPhase)
	{
		return;
	}

	BossPhase = NewPhase;
	CurrentPosture = 0.f;

	OnBossPhaseChanged.Broadcast(NewPhase);
	OnPostureChanged.Broadcast(CurrentPosture, MaxPosture);
	ShowPostureDebug();
}

// ============================================================
// Offensive Parry (being parried)
// ============================================================

bool UEnemyCombatComponent::TryParryHit(const FCombatHitInfo& HitInfo)
{
	// Only attacks inside their Parry Window can be parried
	if (!IsAttacking() || !IsParryWindowOpen())
	{
		return false;
	}

	const FName ParriedAttack = GetCurrentActionName();
	const float PostureDamage = CurrentAttackPostureDamage;
	bWantsToBlock = false;

	if (ParryStrikeDamageMultiplier > 0.f)
	{
		if (UHealthComponent* Health = GetOwnerHealth())
		{
			Health->ApplyDamage(HitInfo.Damage * ParryStrikeDamageMultiplier, HitInfo.Attacker);
		}

		// Dead, or the parry strike was the lethal blow (final stun already took over)
		if (IsDead() || bFinalStunActive)
		{
			return true;
		}
	}

	// Phase 2: parries build posture; a full bar breaks the boss
	if (IsPhase2())
	{
		AddPosture(PostureDamage);

		if (CurrentPosture >= MaxPosture)
		{
			StartPostureBreak();
			OnParried.Broadcast(ParriedAttack);
			return true;
		}
	}

	// Cancel the attack and stagger
	PlayStaggerMontage();

	// Phase 2: the stagger is brief, then the boss recovers into its guard
	if (IsPhase2() && IsStaggered())
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(StaggerCutTimerHandle, this,
				&UEnemyCombatComponent::CutStaggerShort, Phase2StaggerDuration, false);
		}
	}

	OnParried.Broadcast(ParriedAttack);
	return true;
}

bool UEnemyCombatComponent::PlayStaggerMontage()
{
	UAnimMontage* Stagger = PickRandomMontage(StaggerMontages, LastStaggerMontage);
	if (Stagger && PlayActionMontage(Stagger, StaggerPlayRate, ECombatState::Staggered, TEXT("Stagger"), 0.f, false))
	{
		LastStaggerMontage = Stagger;
		return true;
	}

	StopCurrentMontage(0.15f);
	InterruptCurrentAction();
	return false;
}

void UEnemyCombatComponent::CutStaggerShort()
{
	if (IsStaggered() && !bPostureBroken && !bFinalStunActive && GetCurrentActionName() == FName(TEXT("Stagger")))
	{
		bStaggerCutShort = true;
		StopCurrentMontage(0.2f);
	}
}

void UEnemyCombatComponent::StartPostStaggerGuard()
{
	if (!BlockMontage || bFinalStunActive)
	{
		return;
	}

	bWantsToBlock = true;
	PlayBlockStance();

	if (!IsBlocking())
	{
		bWantsToBlock = false;
		return;
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(GuardHoldTimerHandle, this,
			&UEnemyCombatComponent::EndPostStaggerGuard, FMath::Max(0.05f, PostStaggerGuardDuration), false);
	}
}

void UEnemyCombatComponent::EndPostStaggerGuard()
{
	StopBlocking();
}

// ============================================================
// Posture
// ============================================================

void UEnemyCombatComponent::AddPosture(float Amount)
{
	UWorld* World = GetWorld();
	if (!World || Amount <= 0.f || bPostureBroken || bFinalStunActive)
	{
		return;
	}

	CurrentPosture = FMath::Min(MaxPosture, CurrentPosture + Amount);
	LastPostureDamageTime = World->GetTimeSeconds();

	OnPostureChanged.Broadcast(CurrentPosture, MaxPosture);
	ShowPostureDebug();

	if (CurrentPosture < MaxPosture)
	{
		StartPostureRecovery();
	}
}

void UEnemyCombatComponent::StartPostureBreak()
{
	UWorld* World = GetWorld();
	if (!World || bFinalStunActive)
	{
		return;
	}

	FTimerManager& TimerManager = World->GetTimerManager();
	TimerManager.ClearTimer(StaggerCutTimerHandle);
	TimerManager.ClearTimer(GuardHoldTimerHandle);
	TimerManager.ClearTimer(PostureRecoveryTimerHandle);

	bPostureBroken = true;
	bStaggerCutShort = false;

	UAnimMontage* BreakMontage = PostureBreakMontage
		? PostureBreakMontage.Get()
		: PickRandomMontage(StaggerMontages, LastStaggerMontage);

	// Loop the first section for the whole stun
	if (BreakMontage && PlayActionMontage(BreakMontage, 1.f, ECombatState::Staggered, TEXT("PostureBreak"), 0.f, true))
	{
		TimerManager.SetTimer(PostureBreakTimerHandle, this,
			&UEnemyCombatComponent::OnPostureBreakTimerElapsed, PostureBreakDuration, false);
	}
	else
	{
		StopCurrentMontage(0.15f);
		InterruptCurrentAction();
		EndPostureBreak();
		return;
	}

	OnPostureChanged.Broadcast(CurrentPosture, MaxPosture);
	OnPostureBroken.Broadcast(TEXT("PostureBreak"));
	ShowPostureDebug();

	if (bShowPostureDebug && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(PostureBreakMessageKey, 2.f, FColor::Red,
			TEXT("POSTURE BROKEN!"), true, FVector2D(2.5f, 2.5f));
	}
}

void UEnemyCombatComponent::OnPostureBreakTimerElapsed()
{
	if (!bPostureBroken)
	{
		return;
	}

	if (IsStaggered() && GetCurrentActionName() == FName(TEXT("PostureBreak")))
	{
		// OnActionEnded finishes the break when the montage blends out
		StopCurrentMontage(PostureBreakBlendOutTime);
	}
	else
	{
		EndPostureBreak();
	}
}

void UEnemyCombatComponent::EndPostureBreak()
{
	bPostureBroken = false;
	CurrentPosture = 0.f;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PostureBreakTimerHandle);
	}

	OnPostureChanged.Broadcast(CurrentPosture, MaxPosture);
	ShowPostureDebug();
}

void UEnemyCombatComponent::StartPostureRecovery()
{
	UWorld* World = GetWorld();
	if (!World || World->GetTimerManager().IsTimerActive(PostureRecoveryTimerHandle))
	{
		return;
	}

	World->GetTimerManager().SetTimer(PostureRecoveryTimerHandle, this,
		&UEnemyCombatComponent::TickPostureRecovery, PostureRecoveryInterval, true);
}

void UEnemyCombatComponent::TickPostureRecovery()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (bPostureBroken || bFinalStunActive || IsDead() || CurrentPosture <= 0.f)
	{
		World->GetTimerManager().ClearTimer(PostureRecoveryTimerHandle);
		return;
	}

	if (World->GetTimeSeconds() - LastPostureDamageTime < PostureRecoveryDelay)
	{
		return;
	}

	// Slower recovery as the boss gets weaker
	const UHealthComponent* Health = GetOwnerHealth();
	const float HealthPercent = Health ? FMath::Clamp(Health->GetHealthPercent(), 0.f, 1.f) : 1.f;
	const float RecoveryScale = FMath::Lerp(LowHealthPostureRecoveryScale, 1.f, HealthPercent);

	CurrentPosture = FMath::Max(0.f, CurrentPosture - PostureRecoveryPerSecond * RecoveryScale * PostureRecoveryInterval);

	OnPostureChanged.Broadcast(CurrentPosture, MaxPosture);
	ShowPostureDebug();

	if (CurrentPosture <= 0.f)
	{
		World->GetTimerManager().ClearTimer(PostureRecoveryTimerHandle);
	}
}

void UEnemyCombatComponent::ShowPostureDebug() const
{
	if (!bShowPostureDebug || !GEngine || !IsPhase2() || bFinalStunActive || IsOwnerDead())
	{
		return;
	}

	const FColor Color = bPostureBroken ? FColor::Red : FColor(255, 170, 0);
	GEngine->AddOnScreenDebugMessage(PostureMessageKey, 3600.f, Color,
		FString::Printf(TEXT("Boss Posture: %d / %d%s"),
			FMath::RoundToInt(CurrentPosture), FMath::RoundToInt(MaxPosture),
			bPostureBroken ? TEXT("  (BROKEN)") : TEXT("")));
}

void UEnemyCombatComponent::ClearPostureDebug() const
{
	if (GEngine)
	{
		GEngine->RemoveOnScreenDebugMessage(PostureMessageKey);
		GEngine->RemoveOnScreenDebugMessage(PostureBreakMessageKey);
	}
}

// ============================================================
// Takedowns (victim side)
// ============================================================

UAnimMontage* UEnemyCombatComponent::GetVictimMontage(ETakedownType Type) const
{
	switch (Type)
	{
	case ETakedownType::Front:   return FrontTakedownVictimMontage.Get();
	case ETakedownType::Back:    return BackTakedownVictimMontage.Get();
	case ETakedownType::Stealth: return StealthVictimMontage.Get();

		// Deathblows fall back to the other side's clip so a missing one never blocks the finisher
	case ETakedownType::DeathblowFront:
		return DeathblowFrontVictimMontage ? DeathblowFrontVictimMontage.Get() : DeathblowBackVictimMontage.Get();
	case ETakedownType::DeathblowBack:
		return DeathblowBackVictimMontage ? DeathblowBackVictimMontage.Get() : DeathblowFrontVictimMontage.Get();

	default: return nullptr;
	}
}

UAnimMontage* UEnemyCombatComponent::GetGetUpMontage(ETakedownType Type) const
{
	switch (Type)
	{
	case ETakedownType::Front:   return FrontGetUpMontage.Get();
	case ETakedownType::Back:    return BackGetUpMontage.Get();
	case ETakedownType::Stealth: return StealthGetUpMontage.Get();
	default:                     return nullptr; // Deathblows: no getting up
	}
}

bool UEnemyCombatComponent::CanBeTakenDown() const
{
	return bPostureBroken
		&& !bFinalStunActive
		&& IsStaggered()
		&& TakedownPhase == ETakedownPhase::None
		&& !IsOwnerDead()
		&& (FrontTakedownVictimMontage || BackTakedownVictimMontage);
}

bool UEnemyCombatComponent::CanBeStealthAttacked(const AActor* Attacker) const
{
	const AActor* Owner = GetOwner();
	const UWorld* World = GetWorld();

	if (!Owner || !Attacker || !World || !StealthVictimMontage)
	{
		return false;
	}

	// Busy with something that can't be interrupted (posture break / final stun have their own finishers)
	if (IsOwnerDead() || IsInGrab() || IsInCinematic() || bPostureBroken || bFinalStunActive
		|| TakedownPhase != ETakedownPhase::None)
	{
		return false;
	}

	if (World->GetTimeSeconds() - LastStealthAttackTime < StealthAttackCooldown)
	{
		return false;
	}

	// The attacker must be behind this enemy
	const FVector ToAttacker = (Attacker->GetActorLocation() - Owner->GetActorLocation()).GetSafeNormal2D();
	const FVector Forward = Owner->GetActorForwardVector().GetSafeNormal2D();
	return FVector::DotProduct(Forward, ToAttacker) <= -FMath::Cos(FMath::DegreesToRadians(StealthAttackAngle));
}

bool UEnemyCombatComponent::BeginTakedownVictim(UCombatComponent* Attacker, ETakedownType Type, float PlayRate)
{
	UAnimMontage* VictimMontage = GetVictimMontage(Type);
	if (!Attacker || !VictimMontage)
	{
		return false;
	}

	const bool bDeathblow = IsDeathblowType(Type);

	bool bAllowed = false;
	if (bDeathblow)
	{
		bAllowed = CanBeDeathblowed();
	}
	else if (Type == ETakedownType::Stealth)
	{
		bAllowed = CanBeStealthAttacked(Attacker->GetOwner());
	}
	else
	{
		bAllowed = CanBeTakenDown();
	}

	if (!bAllowed)
	{
		return false;
	}

	if (UWorld* World = GetWorld())
	{
		FTimerManager& TimerManager = World->GetTimerManager();
		TimerManager.ClearTimer(PostureBreakTimerHandle);
		TimerManager.ClearTimer(StaggerCutTimerHandle);
		TimerManager.ClearTimer(GuardHoldTimerHandle);
	}

	bWantsToBlock = false;
	ActiveTakedownType = Type;
	TakedownPhase = ETakedownPhase::Takedown;

	// Cinematic = invulnerable, AI frozen. Interrupts whatever the boss was doing
	// (a posture-break stun ends here and posture resets; a final stun stays flagged
	// until the clip has started so its interruption is ignored by OnActionEnded).
	if (!PlayCinematicMontage(VictimMontage, PlayRate))
	{
		TakedownPhase = ETakedownPhase::None;
		return false;
	}

	if (bDeathblow)
	{
		// The deathblow replaces the timeout. The attacker's impact (or the clip's end) kills.
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(FinalStunTimerHandle);
		}

		bFinalStunActive = false;
		DefeatInstigator = Attacker->GetOwner();
		ClearPostureDebug();
	}
	else if (Type == ETakedownType::Stealth)
	{
		LastStealthAttackTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	}

	OnTakenDown.Broadcast(TakedownTypeName(Type));
	return true;
}

// ============================================================
// Defeat (final stun + deathblow)
// ============================================================

bool UEnemyCombatComponent::StartFinalStun(AActor* DamageInstigator)
{
	UWorld* World = GetWorld();
	if (!World || bFinalStunActive || IsOwnerDead() || IsInCinematic() || IsInGrab() || !FinalStunMontage)
	{
		return false;
	}

	// End everything that could fight the stun (posture break, parry stagger cut, guard, recovery)
	FTimerManager& TimerManager = World->GetTimerManager();
	TimerManager.ClearTimer(StaggerCutTimerHandle);
	TimerManager.ClearTimer(GuardHoldTimerHandle);
	TimerManager.ClearTimer(PostureBreakTimerHandle);
	TimerManager.ClearTimer(PostureRecoveryTimerHandle);

	bWantsToBlock = false;
	bStaggerCutShort = false;
	bPostureBroken = false;
	CurrentPosture = 0.f;
	DefeatInstigator = DamageInstigator;

	// Flag BEFORE playing: the montage we interrupt reports its end through OnActionEnded,
	// which must ignore it while the final stun is active
	bFinalStunActive = true;
	SetInvulnerable(true);

	// Staggered = the AI freezes (same as a posture break). First section loops for the whole window.
	if (!PlayActionMontage(FinalStunMontage, FinalStunPlayRate, ECombatState::Staggered, FinalStunActionName, 0.f, true))
	{
		bFinalStunActive = false;
		SetInvulnerable(false);
		return false;
	}

	TimerManager.SetTimer(FinalStunTimerHandle, this,
		&UEnemyCombatComponent::OnFinalStunTimerElapsed, FinalStunDuration, false);

	OnPostureChanged.Broadcast(CurrentPosture, MaxPosture);
	ClearPostureDebug();
	OnFinalStunStarted.Broadcast(FinalStunActionName);

	if (bShowFinalStunDebug && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(PostureBreakMessageKey, 2.f, FColor::Red,
			TEXT("FINAL STUN - DEATHBLOW!"), true, FVector2D(2.5f, 2.5f));
	}

	return true;
}

bool UEnemyCombatComponent::CanBeDeathblowed() const
{
	return bFinalStunActive
		&& IsStaggered()
		&& GetCurrentActionName() == FinalStunActionName
		&& TakedownPhase == ETakedownPhase::None
		&& !IsOwnerDead()
		&& (DeathblowFrontVictimMontage || DeathblowBackVictimMontage);
}

float UEnemyCombatComponent::GetFinalStunTimeRemaining() const
{
	const UWorld* World = GetWorld();
	if (!World || !bFinalStunActive)
	{
		return 0.f;
	}

	return FMath::Max(0.f, World->GetTimerManager().GetTimerRemaining(FinalStunTimerHandle));
}

void UEnemyCombatComponent::OnFinalStunTimerElapsed()
{
	if (!bFinalStunActive || IsOwnerDead())
	{
		return;
	}

	// Still Staggered (not Cinematic): the base plays a normal random death montage
	FinishDefeat();
}

void UEnemyCombatComponent::FinishDefeat()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FinalStunTimerHandle);
	}

	ClearPostureDebug();

	// bFinalStunActive stays set during Kill so the interrupted stun is ignored by OnActionEnded
	if (!IsOwnerDead())
	{
		if (UHealthComponent* Health = GetOwnerHealth())
		{
			Health->Kill(DefeatInstigator.Get());
		}
	}

	bFinalStunActive = false;
}

// ============================================================
// Hit feedback hook
// ============================================================

void UEnemyCombatComponent::OnHitResolved(const FCombatHitInfo& HitInfo, ECombatHitResult Result, AActor* OtherActor, bool bOwnerWasAttacker)
{
	Super::OnHitResolved(HitInfo, Result, OtherActor, bOwnerWasAttacker);

	// Posture broken: every landed hit deals bonus damage on top
	if (!bOwnerWasAttacker && Result == ECombatHitResult::Hit && bPostureBroken
		&& PostureBreakDamageMultiplier > 1.f && !IsDead())
	{
		if (UHealthComponent* Health = GetOwnerHealth())
		{
			Health->ApplyDamage(HitInfo.Damage * (PostureBreakDamageMultiplier - 1.f), HitInfo.Attacker);
		}
	}
}

// ============================================================
// Blocking
// ============================================================

bool UEnemyCombatComponent::StartBlocking()
{
	if (IsBlocking())
	{
		bWantsToBlock = true;
		return true;
	}

	if (!IsIdle() || !BlockMontage || bFinalStunActive)
	{
		return false;
	}

	bWantsToBlock = true;
	PlayBlockStance();

	if (!IsBlocking())
	{
		bWantsToBlock = false;
		return false;
	}
	return true;
}

void UEnemyCombatComponent::StopBlocking()
{
	bWantsToBlock = false;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(GuardHoldTimerHandle);
	}

	if (GetCombatState() == ECombatState::Blocking)
	{
		StopCurrentMontage(BlockBlendOutTime);
	}
}

void UEnemyCombatComponent::PlayBlockStance()
{
	PlayActionMontage(BlockMontage, 1.f, ECombatState::Blocking, TEXT("Block"), 0.f, true);
}

void UEnemyCombatComponent::PlayBlockImpact()
{
	if (UAnimMontage* ImpactMontage = PickRandomMontage(BlockImpactMontages))
	{
		PlayActionMontage(ImpactMontage, 1.f, ECombatState::BlockImpact, TEXT("BlockImpact"), 0.f, false);
	}
}

bool UEnemyCombatComponent::TryBlockHit(const FCombatHitInfo& HitInfo)
{
	// Final stun is invulnerable (hits are evaded before this); never react with a guard
	if (bFinalStunActive)
	{
		return false;
	}

	const bool bFromFront = IsInFront(HitInfo.Attacker, BlockAngle);

	// ---------- Phase 2: only a posture break lets damage through ----------
	if (IsPhase2() && bReflexiveBlockInPhase2 && !bPostureBroken)
	{
		if (HitInfo.PostureDamage > 0.f)
		{
			// Posture hits (Counter Break): the guard absorbs them but takes heavy posture damage
			AddPosture(HitInfo.PostureDamage);

			if (CurrentPosture >= MaxPosture)
			{
				// Guard crushed: the rest of the combo lands on the broken posture
				StartPostureBreak();
				return true;
			}
		}
		else if (HitInfo.bUnblockable)
		{
			// Other unblockable moves still get through
			return false;
		}

		// Visible guard reaction only where it reads correctly (facing the attacker, free to react)
		if (bFromFront && (IsIdle() || IsBlocking() || IsStaggered()))
		{
			if (IsStaggered())
			{
				// Snap out of the parry stagger straight into the guard
				bWantsToBlock = true;

				if (UWorld* World = GetWorld())
				{
					World->GetTimerManager().SetTimer(GuardHoldTimerHandle, this,
						&UEnemyCombatComponent::EndPostStaggerGuard, FMath::Max(0.05f, PostStaggerGuardDuration), false);
				}
			}

			PlayBlockImpact();
		}

		// Attacking (armor), hit from behind, or mid-reaction: deflected without interrupting anything
		return true;
	}

	// ---------- Phase 1 (or posture broken): unblockable moves ignore the guard ----------
	if (HitInfo.bUnblockable)
	{
		return false;
	}

	if (!IsBlocking() || !bFromFront)
	{
		return false;
	}

	PlayBlockImpact();
	return true;
}

// ============================================================
// Grab
// ============================================================

bool UEnemyCombatComponent::CanGrabTarget(const AActor* Target) const
{
	const AActor* Owner = GetOwner();
	const UWorld* World = GetWorld();

	if (!bCanGrab || !Owner || !Target || !World || !IsIdle() || IsOwnerFalling() || bFinalStunActive)
	{
		return false;
	}

	if (!GrabStartMontage || !GrabHoldMontage)
	{
		return false;
	}

	if (World->GetTimeSeconds() - LastGrabEndTime < GrabCooldown)
	{
		return false;
	}

	if (FVector::Dist2D(Owner->GetActorLocation(), Target->GetActorLocation()) > GrabRange)
	{
		return false;
	}

	const FVector ToTarget = (Target->GetActorLocation() - Owner->GetActorLocation()).GetSafeNormal2D();
	if (FVector::DotProduct(Owner->GetActorForwardVector().GetSafeNormal2D(), ToTarget)
		< FMath::Cos(FMath::DegreesToRadians(GrabFacingAngle)))
	{
		return false;
	}

	const FVector TargetForward = Target->GetActorForwardVector().GetSafeNormal2D();
	if (FVector::DotProduct(TargetForward, -ToTarget) > -FMath::Cos(FMath::DegreesToRadians(GrabBehindAngle)))
	{
		return false;
	}

	const UCombatComponent* VictimCombat = Target->FindComponentByClass<UCombatComponent>();
	return VictimCombat && VictimCombat->CanBeGrabbed();
}

bool UEnemyCombatComponent::TryGrab(AActor* Target)
{
	if (!CanGrabTarget(Target))
	{
		return false;
	}

	ACharacter* Victim = Cast<ACharacter>(Target);
	UCombatComponent* VictimCombat = Target->FindComponentByClass<UCombatComponent>();
	if (!Victim || !VictimCombat)
	{
		return false;
	}

	bWantsToBlock = false;
	AlignForGrab(Victim);

	if (!BeginGrabAction(VictimCombat, ECombatState::Grabbing, GrabStartMontage, GrabHoldMontage, GrabReleaseMontage))
	{
		return false;
	}

	if (!VictimCombat->BeginGrabbedBy(this))
	{
		StopCurrentMontage(0.2f);
		return false;
	}

	GrabVictim = VictimCombat;
	bGrabSlamPending = false;
	bGrabSlamApplied = false;
	BindGrabNotifies(true);
	return true;
}

void UEnemyCombatComponent::AlignForGrab(ACharacter* Victim)
{
	ACharacter* Grabber = GetOwnerCharacter();
	if (!Grabber || !Victim)
	{
		return;
	}

	const FRotator GrabberRotation(0.f, Victim->GetActorRotation().Yaw - GrabVictimYawOffset, 0.f);
	const FVector LocalOffset(GrabVictimForwardOffset, GrabVictimSideOffset, 0.f);

	FVector GrabberLocation = Victim->GetActorLocation() - GrabberRotation.RotateVector(LocalOffset);
	GrabberLocation.Z = Grabber->GetActorLocation().Z;

	Grabber->SetActorLocationAndRotation(GrabberLocation, GrabberRotation, false, nullptr, ETeleportType::TeleportPhysics);

	if (AController* Controller = Grabber->GetController())
	{
		Controller->SetControlRotation(GrabberRotation);
	}
}

// ============================================================
// Grab damage + feedback
// ============================================================

void UEnemyCombatComponent::OnGrabHoldStarted()
{
	Super::OnGrabHoldStarted();

	UWorld* World = GetWorld();
	if (!World || GetCombatState() != ECombatState::Grabbing || GrabHoldDuration <= 0.f)
	{
		return;
	}

	World->GetTimerManager().SetTimer(GrabHoldTimerHandle, this,
		&UEnemyCombatComponent::OnGrabHoldTimerElapsed, GrabHoldDuration, false);
}

void UEnemyCombatComponent::OnGrabHoldTimerElapsed()
{
	if (GetCombatState() != ECombatState::Grabbing || GetGrabPhase() != EGrabPhase::Hold || IsOwnerDead())
	{
		return;
	}

	// The victim failed to break free: queue the slam and let go
	bGrabSlamPending = true;
	bGrabSlamApplied = false;
	BeginGrabRelease(true);
}

void UEnemyCombatComponent::OnGrabReleaseStarted(bool bSelfInitiated)
{
	Super::OnGrabReleaseStarted(bSelfInitiated);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(GrabHoldTimerHandle);
	}

	// The victim broke free: recoil instead of the slam release
	if (!bSelfInitiated && !bGrabSlamPending && GrabEscapedMontage && IsGrabVictimAlive())
	{
		SetGrabReleaseMontage(GrabEscapedMontage);
	}
}

void UEnemyCombatComponent::BindGrabNotifies(bool bBind)
{
	if (bBind)
	{
		if (UAnimInstance* AnimInstance = GetOwnerAnimInstance())
		{
			AnimInstance->OnPlayMontageNotifyBegin.AddUniqueDynamic(this, &UEnemyCombatComponent::OnGrabMontageNotify);
			GrabNotifyAnimInstance = AnimInstance;
		}
	}
	else
	{
		if (UAnimInstance* AnimInstance = GrabNotifyAnimInstance.Get())
		{
			AnimInstance->OnPlayMontageNotifyBegin.RemoveDynamic(this, &UEnemyCombatComponent::OnGrabMontageNotify);
		}
		GrabNotifyAnimInstance = nullptr;
	}
}

void UEnemyCombatComponent::OnGrabMontageNotify(FName NotifyName, const FBranchingPointNotifyPayload& BranchingPointPayload)
{
	if (GetCombatState() != ECombatState::Grabbing)
	{
		return;
	}

	if (NotifyName == GrabImpactNotifyName && GetGrabPhase() != EGrabPhase::Release)
	{
		ApplyGrabSqueeze();
	}
	else if (NotifyName == GrabSlamNotifyName && GetGrabPhase() == EGrabPhase::Release)
	{
		ApplyGrabSlam();
	}
}

void UEnemyCombatComponent::ApplyGrabSqueeze()
{
	UCombatComponent* Victim = GrabVictim.Get();
	if (!Victim || !Victim->IsGrabbed() || IsOwnerDead())
	{
		return;
	}

	PlayGrabEffect(GrabSqueezeEffect, GrabSqueezeSound);
	Victim->ReceiveGrabDamage(GrabSqueezeDamage, false, bGrabSqueezeCanKill, GetOwner());
}

void UEnemyCombatComponent::ApplyGrabSlam()
{
	if (!bGrabSlamPending || bGrabSlamApplied || IsOwnerDead())
	{
		return;
	}

	bGrabSlamApplied = true;

	UCombatComponent* Victim = GrabVictim.Get();
	if (!Victim || !IsGrabVictimAlive())
	{
		return;
	}

	PlayGrabEffect(GrabSlamEffect, GrabSlamSound);
	Victim->ReceiveGrabDamage(GrabSlamDamage, true, true, GetOwner());
}

void UEnemyCombatComponent::PlayGrabEffect(UNiagaraSystem* Effect, USoundBase* Sound) const
{
	if (!Effect && !Sound)
	{
		return;
	}

	FVector Location = GetOwner() ? GetOwner()->GetActorLocation() : FVector::ZeroVector;

	const UCombatComponent* Victim = GrabVictim.Get();
	if (const ACharacter* VictimCharacter = Victim ? Cast<ACharacter>(Victim->GetOwner()) : nullptr)
	{
		Location = VictimCharacter->GetActorLocation();

		const USkeletalMeshComponent* Mesh = VictimCharacter->GetMesh();
		if (Mesh && GrabEffectVictimSocket != NAME_None && Mesh->DoesSocketExist(GrabEffectVictimSocket))
		{
			Location = Mesh->GetSocketLocation(GrabEffectVictimSocket);
		}
	}

	if (Effect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Effect, Location, FRotator::ZeroRotator, GrabEffectScale);
	}

	if (Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, Location);
	}
}

bool UEnemyCombatComponent::IsGrabVictimAlive() const
{
	const UCombatComponent* Victim = GrabVictim.Get();
	const AActor* VictimActor = Victim ? Victim->GetOwner() : nullptr;
	const UHealthComponent* VictimHealth = VictimActor ? VictimActor->FindComponentByClass<UHealthComponent>() : nullptr;

	return Victim && !Victim->IsDead() && (!VictimHealth || !VictimHealth->IsDead());
}

void UEnemyCombatComponent::ResetGrabState()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(GrabHoldTimerHandle);
	}

	BindGrabNotifies(false);
	GrabVictim = nullptr;
	bGrabSlamPending = false;
	bGrabSlamApplied = false;
}

// ============================================================
// Action end hook
// ============================================================

void UEnemyCombatComponent::OnActionEnded(ECombatState EndedState, FName ActionName, bool bInterrupted)
{
	Super::OnActionEnded(EndedState, ActionName, bInterrupted);

	// ---------- Grab finished ----------
	if (EndedState == ECombatState::Grabbing)
	{
		LastGrabEndTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

		// Fallback: the release clip had no GrabSlam notify (or there is no release clip)
		ApplyGrabSlam();
		ResetGrabState();
		return;
	}

	// ---------- Takedown / stealth attack / deathblow ----------
	if (EndedState == ECombatState::Cinematic && TakedownPhase != ETakedownPhase::None)
	{
		const ETakedownPhase EndedPhase = TakedownPhase;
		TakedownPhase = ETakedownPhase::None;

		// Deathblow: no getting up. Safety net if the clip ended before the attacker's impact killed.
		if (EndedPhase == ETakedownPhase::Takedown && IsDeathblowType(ActiveTakedownType))
		{
			if (!IsOwnerDead())
			{
				FinishDefeat();
			}
			return;
		}

		if (EndedPhase == ETakedownPhase::Takedown && !bInterrupted && !IsOwnerDead())
		{
			// Getting up is cinematic too: invulnerable, and the AI keeps waiting
			UAnimMontage* GetUpMontage = GetGetUpMontage(ActiveTakedownType);
			if (GetUpMontage && PlayCinematicMontage(GetUpMontage, GetUpPlayRate))
			{
				TakedownPhase = ETakedownPhase::GettingUp;
			}
		}
		return;
	}

	// ---------- Stagger / posture break / final stun ending ----------
	if (EndedState == ECombatState::Staggered)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(StaggerCutTimerHandle);
		}

		// Final stun: interrupted by the deathblow or death (both handled elsewhere).
		// If the loop ever ends on its own, finish the defeat now instead of freeing the AI.
		if (bFinalStunActive)
		{
			if (!bInterrupted && !IsOwnerDead())
			{
				FinishDefeat();
			}
			return;
		}

		const bool bWasPostureBreak = bPostureBroken;
		if (bWasPostureBreak)
		{
			EndPostureBreak();
		}

		const bool bCutShort = bStaggerCutShort;
		bStaggerCutShort = false;

		// Phase 2: recover from a parry stagger straight into guard
		if (!bWasPostureBreak && !IsOwnerDead() && IsPhase2() && IsIdle() && (!bInterrupted || bCutShort))
		{
			StartPostStaggerGuard();
		}
		return;
	}

	const bool bShouldResumeGuard =
		!bInterrupted && bWantsToBlock && IsIdle() && !bFinalStunActive &&
		(EndedState == ECombatState::Blocking ||
			EndedState == ECombatState::BlockImpact ||
			EndedState == ECombatState::HitReact);

	if (bShouldResumeGuard)
	{
		PlayBlockStance();
	}
}
