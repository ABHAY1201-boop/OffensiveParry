// Fill out your copyright notice in the Description page of Project Settings.

#include "PlayerCombatComponent.h"
#include "EnemyCombatComponent.h"
#include "HealthComponent.h"
#include "LockOnComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Camera/CameraShakeBase.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/PostProcessComponent.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "Misc/App.h"
#include "TimerManager.h"
#include "InputAction.h"

namespace
{
	constexpr int32 StruggleMessageKey = 74201;
	constexpr int32 ParryMessageKey = 74202;
	constexpr int32 TakedownPromptKey = 74203;
	constexpr int32 CounterBreakMessageKey = 74204;
	constexpr float TakedownPromptInterval = 0.1f;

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

	const TCHAR* TakedownPromptText(ETakedownType Type)
	{
		switch (Type)
		{
		case ETakedownType::Front:          return TEXT("GRAB (FRONT)");
		case ETakedownType::Back:           return TEXT("GRAB (BACK)");
		case ETakedownType::Stealth:        return TEXT("STEALTH ATTACK");
		case ETakedownType::DeathblowFront: return TEXT("DEATHBLOW (FRONT)");
		case ETakedownType::DeathblowBack:  return TEXT("DEATHBLOW (BACK)");
		default:                            return TEXT("");
		}
	}
}

UPlayerCombatComponent::UPlayerCombatComponent()
{
	// Ticks only while the choke effect is visible
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	// The back takedown is harder to line up, so it pays more
	BackTakedown.Damage = 100.f;
	BackTakedown.AlignDistance = 90.f;

	StealthAttack.Damage = 60.f;
	StealthAttack.AlignDistance = 80.f;

	// Deathblows always kill (Damage is ignored)
	DeathblowFront.Damage = 0.f;
	DeathblowFront.AlignDistance = 100.f;

	DeathblowBack.Damage = 0.f;
	DeathblowBack.AlignDistance = 90.f;
}

void UPlayerCombatComponent::BeginPlay()
{
	Super::BeginPlay();

	SetComponentTickEnabled(false);

	if (bEnableChokeEffect)
	{
		CreateChokePostProcess();
	}

	if (bShowTakedownPrompt)
	{
		GetWorld()->GetTimerManager().SetTimer(TakedownPromptTimerHandle, this,
			&UPlayerCombatComponent::UpdateTakedownPrompt, TakedownPromptInterval, true);
	}
}

void UPlayerCombatComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TakedownPromptTimerHandle);
		World->GetTimerManager().ClearTimer(CounterBreakCooldownTimerHandle);
	}

	BindTakedownNotifies(false);
	SetMoveInputLocked(false);
	EndHitstop();

	if (ChokePostProcess)
	{
		ChokePostProcess->BlendWeight = 0.f;
		ChokePostProcess->bEnabled = false;
	}

	Super::EndPlay(EndPlayReason);
}

void UPlayerCombatComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// Real time: the effect must not freeze during hitstop or slow motion
	UpdateChokeEffect(static_cast<float>(FApp::GetDeltaTime()));
}

// ============================================================
// Input
// ============================================================

void UPlayerCombatComponent::GetInputActions(TArray<const UInputAction*>& OutPrimaryActions, TArray<const UInputAction*>& OutModifierActions) const
{
	for (const FPlayerAttack& Attack : Attacks)
	{
		if (Attack.PrimaryInput)
		{
			OutPrimaryActions.AddUnique(Attack.PrimaryInput.Get());
		}
		if (Attack.ModifierInput)
		{
			OutModifierActions.AddUnique(Attack.ModifierInput.Get());
		}
	}

	if (CounterBreakPrimaryInput)
	{
		OutPrimaryActions.AddUnique(CounterBreakPrimaryInput.Get());
	}
	if (CounterBreakModifierInput)
	{
		OutModifierActions.AddUnique(CounterBreakModifierInput.Get());
	}

	if (TakedownInput)
	{
		OutPrimaryActions.AddUnique(TakedownInput.Get());
	}

	if (StruggleInput)
	{
		OutPrimaryActions.AddUnique(StruggleInput.Get());
	}
}

void UPlayerCombatComponent::SetModifierHeld(const UInputAction* ModifierAction, bool bHeld)
{
	if (!ModifierAction)
	{
		return;
	}

	if (bHeld)
	{
		HeldModifiers.Add(ModifierAction);
	}
	else
	{
		HeldModifiers.Remove(ModifierAction);
	}
}

void UPlayerCombatComponent::HandlePrimaryPressed(const UInputAction* PrimaryAction)
{
	if (!PrimaryAction || !GetOwnerCharacter() || IsDead())
	{
		return;
	}

	// 0) Grabbed: the only thing you can do is struggle
	if (IsGrabbed())
	{
		if (StruggleInput && PrimaryAction == StruggleInput.Get())
		{
			HandleStruggle();
		}
		return;
	}

	// 1) Deathblow (final stun), takedown (posture break) or stealth attack (back turned)
	if (TakedownInput && PrimaryAction == TakedownInput.Get())
	{
		TryStartTakedown();
		return;
	}

	// 2) Counter Break chord has priority over attacks (the press is consumed even on cooldown)
	if (IsCounterBreakInput(PrimaryAction))
	{
		if (!IsCounterBreakReady())
		{
			ShowCounterBreakMessage(FString::Printf(TEXT("COUNTER BREAK NOT READY - %.1fs"),
				GetCounterBreakCooldownRemaining()), FColor(255, 140, 0));

			// HUD: the sigil shakes
			OnCounterBreakDenied.Broadcast(TEXT("CounterBreak"));
		}
		else if (CanStartCounterBreak())
		{
			TryStartCounterBreak();
		}
		return;
	}

	// 3) Re-pressing the same button during a "finish swing" release resumes looping
	if (IsAttacking())
	{
		if (Attacks.IsValidIndex(CurrentAttackIndex))
		{
			const FPlayerAttack& Current = Attacks[CurrentAttackIndex];
			if (Current.bLoopWhileHeld && Current.PrimaryInput.Get() == PrimaryAction)
			{
				SetCurrentMontageLooping(true);
			}
		}
		return;
	}

	// 4) Busy or airborne
	if (IsBusy() || (!bCanActInAir && IsOwnerFalling()))
	{
		return;
	}

	// 5) Start a new attack
	const int32 AttackIndex = FindAttackIndex(PrimaryAction);
	if (AttackIndex == INDEX_NONE)
	{
		return;
	}

	RotateOwnerToInput();

	const FPlayerAttack& Attack = Attacks[AttackIndex];
	if (StartAttack(Attack, Attack.bLoopWhileHeld))
	{
		CurrentAttackIndex = AttackIndex;
		SetCurrentActionCanParry(Attack.bCanOffensiveParry);
	}
}

void UPlayerCombatComponent::HandlePrimaryReleased(const UInputAction* PrimaryAction)
{
	if (!IsAttacking() || !Attacks.IsValidIndex(CurrentAttackIndex))
	{
		return;
	}

	const FPlayerAttack& Attack = Attacks[CurrentAttackIndex];
	if (!Attack.bLoopWhileHeld || Attack.PrimaryInput.Get() != PrimaryAction)
	{
		return;
	}

	if (Attack.bFinishSwingOnRelease)
	{
		SetCurrentMontageLooping(false);
	}
	else
	{
		StopCurrentMontage(Attack.ReleaseBlendOutTime);
	}
}

int32 UPlayerCombatComponent::FindAttackIndex(const UInputAction* PrimaryAction) const
{
	int32 FallbackIndex = INDEX_NONE;

	for (int32 i = 0; i < Attacks.Num(); ++i)
	{
		const FPlayerAttack& Attack = Attacks[i];
		if (Attack.PrimaryInput.Get() != PrimaryAction || !Attack.Montage)
		{
			continue;
		}

		if (Attack.ModifierInput)
		{
			if (HeldModifiers.Contains(Attack.ModifierInput.Get()))
			{
				return i;
			}
		}
		else if (FallbackIndex == INDEX_NONE)
		{
			FallbackIndex = i;
		}
	}

	return FallbackIndex;
}

void UPlayerCombatComponent::RotateOwnerToInput()
{
	ACharacter* Character = GetOwnerCharacter();
	if (!bRotateToInputOnAction || !Character)
	{
		return;
	}

	if (const ULockOnComponent* LockOn = Character->FindComponentByClass<ULockOnComponent>())
	{
		if (LockOn->IsLockedOn())
		{
			const FVector ToTarget = (LockOn->GetLockOnLocation() - Character->GetActorLocation()).GetSafeNormal2D();
			if (!ToTarget.IsNearlyZero())
			{
				Character->SetActorRotation(FRotator(0.f, ToTarget.Rotation().Yaw, 0.f));
			}
			return;
		}
	}

	const FVector InputDir = Character->GetLastMovementInputVector();
	if (!InputDir.IsNearlyZero())
	{
		Character->SetActorRotation(FRotator(0.f, InputDir.Rotation().Yaw, 0.f));
	}
}

// ============================================================
// Counter Break (emergency counterattack)
// ============================================================

bool UPlayerCombatComponent::IsCounterBreakInput(const UInputAction* PrimaryAction) const
{
	if (!CounterBreakPrimaryInput || !CounterBreakMontage || CounterBreakPrimaryInput.Get() != PrimaryAction)
	{
		return false;
	}

	return !CounterBreakModifierInput || HeldModifiers.Contains(CounterBreakModifierInput.Get());
}

bool UPlayerCombatComponent::IsCounterBreakReady() const
{
	return GetCounterBreakCooldownRemaining() <= 0.f;
}

float UPlayerCombatComponent::GetCounterBreakCooldownRemaining() const
{
	const UWorld* World = GetWorld();
	if (!World || CounterBreakCooldown <= 0.f)
	{
		return 0.f;
	}

	return FMath::Max(0.f, static_cast<float>(LastCounterBreakTime + CounterBreakCooldown - World->GetTimeSeconds()));
}

float UPlayerCombatComponent::GetCounterBreakCooldownNormalized() const
{
	return CounterBreakCooldown > 0.f
		? FMath::Clamp(GetCounterBreakCooldownRemaining() / CounterBreakCooldown, 0.f, 1.f)
		: 0.f;
}

bool UPlayerCombatComponent::CanStartCounterBreak() const
{
	if (!bCanActInAir && IsOwnerFalling())
	{
		return false;
	}

	return IsIdle()
		|| (IsAttacking() && bCounterBreakCanInterruptAttack)
		|| (GetCombatState() == ECombatState::HitReact && bCounterBreakFromHitReact);
}

void UPlayerCombatComponent::TryStartCounterBreak()
{
	if (!CounterBreakMontage)
	{
		return;
	}

	RotateOwnerToInput();

	// Counter Break never parries (PlayActionMontage resets the parry flag).
	// Also cancels a hit reaction (combo breaker).
	if (!PlayActionMontage(CounterBreakMontage, CounterBreakPlayRate, ECombatState::CounterBreaking,
		TEXT("CounterBreak"), CounterBreakDamage, false))
	{
		return;
	}

	// Phase 1: unblockable damage. Phase 2: the guard absorbs it as posture damage.
	SetCurrentActionUnblockable(bCounterBreakIsUnblockable);
	SetCurrentActionPostureDamage(CounterBreakPostureDamage);

	if (bInvulnerableDuringCounterBreak)
	{
		SetInvulnerable(true);
	}

	// Cooldown starts on use
	if (UWorld* World = GetWorld())
	{
		LastCounterBreakTime = World->GetTimeSeconds();

		if (CounterBreakCooldown > 0.f)
		{
			World->GetTimerManager().SetTimer(CounterBreakCooldownTimerHandle, this,
				&UPlayerCombatComponent::OnCounterBreakCooldownElapsed, CounterBreakCooldown, false);
		}
	}

	if (GEngine && bShowCounterBreakDebug)
	{
		GEngine->RemoveOnScreenDebugMessage(CounterBreakMessageKey);
	}

	OnCounterBreakStarted.Broadcast(TEXT("CounterBreak"));
}

void UPlayerCombatComponent::OnCounterBreakCooldownElapsed()
{
	if (IsDead())
	{
		return;
	}

	ShowCounterBreakMessage(TEXT("COUNTER BREAK READY"), FColor::Green);
	OnCounterBreakReady.Broadcast(TEXT("CounterBreak"));
}

void UPlayerCombatComponent::ShowCounterBreakMessage(const FString& Message, const FColor& Color) const
{
	if (bShowCounterBreakDebug && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(CounterBreakMessageKey, 1.5f, Color, Message, true, FVector2D(1.6f, 1.6f));
	}
}

// ============================================================
// Takedown (posture break) + stealth attack + deathblow
// ============================================================

const FPlayerTakedown& UPlayerCombatComponent::GetTakedownData(ETakedownType Type) const
{
	switch (Type)
	{
	case ETakedownType::Back:           return BackTakedown;
	case ETakedownType::Stealth:        return StealthAttack;
	case ETakedownType::DeathblowFront: return DeathblowFront;
	case ETakedownType::DeathblowBack:  return DeathblowBack;
	case ETakedownType::Front:
	default:                            return FrontTakedown;
	}
}

UEnemyCombatComponent* UPlayerCombatComponent::FindTakedownTarget(ETakedownType& OutType) const
{
	const AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !World)
	{
		return nullptr;
	}

	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(TakedownSearch), false, Owner);
	const float SearchRadius = FMath::Max3(TakedownRange, StealthAttackRange, DeathblowRange);

	World->OverlapMultiByObjectType(Overlaps, Owner->GetActorLocation(), FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(SearchRadius), Params);

	UEnemyCombatComponent* BestTarget = nullptr;
	ETakedownType BestType = ETakedownType::Front;
	float BestDistanceSq = TNumericLimits<float>::Max();
	bool bBestIsDeathblow = false;

	for (const FOverlapResult& Overlap : Overlaps)
	{
		const AActor* Candidate = Overlap.GetActor();
		UEnemyCombatComponent* EnemyCombat = Candidate ? Candidate->FindComponentByClass<UEnemyCombatComponent>() : nullptr;
		if (!EnemyCombat)
		{
			continue;
		}

		const float DistanceSq = FVector::DistSquared2D(Owner->GetActorLocation(), Candidate->GetActorLocation());

		// Which half of the boss the player is standing in (front / back variants)
		const FVector ToPlayer = (Owner->GetActorLocation() - Candidate->GetActorLocation()).GetSafeNormal2D();
		const bool bInFront = FVector::DotProduct(Candidate->GetActorForwardVector().GetSafeNormal2D(), ToPlayer) >= 0.f;

		bool bValid = false;
		ETakedownType Type = ETakedownType::Front;

		if (EnemyCombat->CanBeDeathblowed())
		{
			// 0) Final stun: deathblow only (a missing player clip falls back to the other side)
			if (DistanceSq <= FMath::Square(DeathblowRange))
			{
				Type = bInFront ? ETakedownType::DeathblowFront : ETakedownType::DeathblowBack;
				if (!GetTakedownData(Type).Montage)
				{
					Type = bInFront ? ETakedownType::DeathblowBack : ETakedownType::DeathblowFront;
				}
				bValid = GetTakedownData(Type).Montage != nullptr;
			}
		}
		else if (EnemyCombat->CanBeTakenDown())
		{
			// 1) Posture broken: front / back takedown
			if (DistanceSq <= FMath::Square(TakedownRange))
			{
				Type = bInFront ? ETakedownType::Front : ETakedownType::Back;
				bValid = GetTakedownData(Type).Montage != nullptr;
			}
		}
		else if (StealthAttack.Montage && DistanceSq <= FMath::Square(StealthAttackRange)
			&& EnemyCombat->CanBeStealthAttacked(Owner))
		{
			// 2) Back turned: stealth attack
			Type = ETakedownType::Stealth;
			bValid = true;
		}

		if (!bValid)
		{
			continue;
		}

		// A deathblow always wins; otherwise the closest target wins
		const bool bIsDeathblow = UEnemyCombatComponent::IsDeathblowType(Type);
		if (BestTarget)
		{
			if (bBestIsDeathblow && !bIsDeathblow)
			{
				continue;
			}
			if (bBestIsDeathblow == bIsDeathblow && DistanceSq >= BestDistanceSq)
			{
				continue;
			}
		}

		BestTarget = EnemyCombat;
		BestType = Type;
		BestDistanceSq = DistanceSq;
		bBestIsDeathblow = bIsDeathblow;
	}

	OutType = BestType;
	return BestTarget;
}

void UPlayerCombatComponent::TryStartTakedown()
{
	if (bTakedownActive || !(IsIdle() || IsAttacking()) || IsOwnerFalling())
	{
		return;
	}

	ETakedownType Type = ETakedownType::Front;
	UEnemyCombatComponent* Victim = FindTakedownTarget(Type);
	if (!Victim)
	{
		return;
	}

	const FPlayerTakedown& Takedown = GetTakedownData(Type);
	if (!Takedown.Montage)
	{
		return;
	}

	// Front takedown + front deathblow stand in front; back, stealth and back deathblow stand behind
	const bool bStandInFront = (Type == ETakedownType::Front || Type == ETakedownType::DeathblowFront);
	AlignForTakedown(Victim->GetOwner(), Takedown, bStandInFront);

	// Cinematic = invulnerable; cancels any attack in progress
	if (!PlayCinematicMontage(Takedown.Montage, Takedown.PlayRate))
	{
		return;
	}

	if (!Victim->BeginTakedownVictim(this, Type, Takedown.PlayRate))
	{
		StopCinematic(0.2f);
		return;
	}

	bTakedownActive = true;
	bTakedownDamageApplied = false;
	bActiveTakedownIsDeathblow = UEnemyCombatComponent::IsDeathblowType(Type);
	ActiveTakedownDamage = Takedown.Damage;
	TakedownVictim = Victim;

	SetMoveInputLocked(true);
	BindTakedownNotifies(true);

	if (GEngine)
	{
		GEngine->RemoveOnScreenDebugMessage(TakedownPromptKey);
	}

	OnTakedownStarted.Broadcast(TakedownTypeName(Type));
}

void UPlayerCombatComponent::AlignForTakedown(const AActor* VictimActor, const FPlayerTakedown& Takedown, bool bStandInFront)
{
	ACharacter* Character = GetOwnerCharacter();
	if (!Character || !VictimActor)
	{
		return;
	}

	// Direction from the boss to where the player will stand
	const FVector BossForward = VictimActor->GetActorForwardVector().GetSafeNormal2D();
	const FVector StandDirection = bStandInFront ? BossForward : -BossForward;

	const FRotator FacingBoss(0.f, (-StandDirection).Rotation().Yaw, 0.f);
	const FVector PlayerRight = FacingBoss.RotateVector(FVector::RightVector);

	FVector Location = VictimActor->GetActorLocation()
		+ StandDirection * Takedown.AlignDistance
		+ PlayerRight * Takedown.AlignSideOffset;
	Location.Z = Character->GetActorLocation().Z;

	const FRotator Rotation(0.f, FacingBoss.Yaw + Takedown.AlignYawOffset, 0.f);
	Character->SetActorLocationAndRotation(Location, Rotation, false, nullptr, ETeleportType::TeleportPhysics);
}

void UPlayerCombatComponent::BindTakedownNotifies(bool bBind)
{
	if (bBind)
	{
		const ACharacter* Character = GetOwnerCharacter();
		UAnimInstance* AnimInstance = (Character && Character->GetMesh()) ? Character->GetMesh()->GetAnimInstance() : nullptr;
		if (AnimInstance)
		{
			AnimInstance->OnPlayMontageNotifyBegin.AddUniqueDynamic(this, &UPlayerCombatComponent::OnTakedownMontageNotify);
			TakedownAnimInstance = AnimInstance;
		}
	}
	else
	{
		if (UAnimInstance* AnimInstance = TakedownAnimInstance.Get())
		{
			AnimInstance->OnPlayMontageNotifyBegin.RemoveDynamic(this, &UPlayerCombatComponent::OnTakedownMontageNotify);
		}
		TakedownAnimInstance = nullptr;
	}
}

void UPlayerCombatComponent::OnTakedownMontageNotify(FName NotifyName, const FBranchingPointNotifyPayload& BranchingPointPayload)
{
	if (!bTakedownActive)
	{
		return;
	}

	const bool bTakedownImpact = (NotifyName == TakedownImpactNotifyName);
	const bool bDeathblowImpact = bActiveTakedownIsDeathblow && (NotifyName == DeathblowImpactNotifyName);
	if (!bTakedownImpact && !bDeathblowImpact)
	{
		return;
	}

	// Every impact gets feedback; the first one deals the damage (deathblow: kills)
	PlayHitShake(bActiveTakedownIsDeathblow ? DeathblowShakeScale : TakedownShakeScale);
	StartHitstop(bActiveTakedownIsDeathblow ? DeathblowHitstopDuration : TakedownHitstopDuration);
	PlayTakedownImpactEffect();
	ApplyTakedownDamage();
}

void UPlayerCombatComponent::PlayTakedownImpactEffect() const
{
	if (!TakedownImpactEffect && !TakedownImpactSound)
	{
		return;
	}

	const ACharacter* Character = GetOwnerCharacter();
	if (!Character)
	{
		return;
	}

	FVector Location = Character->GetActorLocation();

	const USkeletalMeshComponent* Mesh = Character->GetMesh();
	if (Mesh && TakedownEffectSocket != NAME_None && Mesh->DoesSocketExist(TakedownEffectSocket))
	{
		Location = Mesh->GetSocketLocation(TakedownEffectSocket);
	}

	if (TakedownImpactEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), TakedownImpactEffect, Location,
			FRotator::ZeroRotator, TakedownEffectScale);
	}

	if (TakedownImpactSound)
	{
		UGameplayStatics::PlaySoundAtLocation(GetWorld(), TakedownImpactSound, Location);
	}
}

void UPlayerCombatComponent::ApplyTakedownDamage()
{
	if (bTakedownDamageApplied)
	{
		return;
	}

	bTakedownDamageApplied = true;

	const UEnemyCombatComponent* Victim = TakedownVictim.Get();
	AActor* VictimActor = Victim ? Victim->GetOwner() : nullptr;
	UHealthComponent* VictimHealth = VictimActor ? VictimActor->FindComponentByClass<UHealthComponent>() : nullptr;

	if (!VictimHealth || VictimHealth->IsDead())
	{
		return;
	}

	// Deathblow: always kills (bypasses the 1 HP hold). The boss holds its clip's final pose.
	if (bActiveTakedownIsDeathblow)
	{
		VictimHealth->Kill(GetOwner());
		return;
	}

	// Applied directly: the victim is in a cinematic and would evade a normal hit.
	// If this would be lethal, the boss treats the takedown as the deathblow and dies inside the clip.
	if (ActiveTakedownDamage > 0.f)
	{
		VictimHealth->ApplyDamage(ActiveTakedownDamage, GetOwner());
	}
}

void UPlayerCombatComponent::EndTakedown()
{
	if (!bTakedownActive)
	{
		return;
	}

	// Fallback if the clip has no impact notify (a deathblow still kills here)
	ApplyTakedownDamage();

	bTakedownActive = false;
	bActiveTakedownIsDeathblow = false;
	TakedownVictim = nullptr;
	ActiveTakedownDamage = 0.f;

	BindTakedownNotifies(false);
	SetMoveInputLocked(false);
}

void UPlayerCombatComponent::SetMoveInputLocked(bool bLocked)
{
	if (bMoveInputLocked == bLocked)
	{
		return;
	}

	const ACharacter* Character = GetOwnerCharacter();
	APlayerController* PC = Character ? Cast<APlayerController>(Character->GetController()) : nullptr;
	if (!PC)
	{
		return;
	}

	bMoveInputLocked = bLocked;
	PC->SetIgnoreMoveInput(bLocked);
}

void UPlayerCombatComponent::UpdateTakedownPrompt()
{
	if (!bShowTakedownPrompt || !GEngine || bTakedownActive || IsDead() || !(IsIdle() || IsAttacking()))
	{
		return;
	}

	ETakedownType Type = ETakedownType::Front;
	if (!FindTakedownTarget(Type))
	{
		return;
	}

	const FColor PromptColor = UEnemyCombatComponent::IsDeathblowType(Type) ? FColor::Red : FColor::White;

	GEngine->AddOnScreenDebugMessage(TakedownPromptKey, TakedownPromptInterval * 2.f, PromptColor,
		FString::Printf(TEXT("%s - %s"), *TakedownPromptLabel, TakedownPromptText(Type)),
		true, FVector2D(1.8f, 1.8f));
}

// ============================================================
// HUD context prompt
// ============================================================

bool UPlayerCombatComponent::GetContextPrompt(FText& OutKeyLabel, FText& OutActionLabel, bool& bOutIsDeathblow) const
{
	bOutIsDeathblow = false;

	if (IsDead() || !GetOwnerCharacter())
	{
		return false;
	}

	// Grabbed: the only action is struggling
	if (GetCombatState() == ECombatState::Grabbed)
	{
		if (!StruggleInput)
		{
			return false;
		}

		OutKeyLabel = FText::FromString(StrugglePromptLabel);
		OutActionLabel = FText::FromString(TEXT("STRUGGLE"));
		return true;
	}

	// Same conditions as the debug prompt / TryStartTakedown
	if (!TakedownInput || bTakedownActive || !(IsIdle() || IsAttacking()))
	{
		return false;
	}

	ETakedownType Type = ETakedownType::Front;
	if (!FindTakedownTarget(Type))
	{
		return false;
	}

	OutKeyLabel = FText::FromString(TakedownPromptLabel);
	OutActionLabel = FText::FromString(TakedownPromptText(Type));
	bOutIsDeathblow = UEnemyCombatComponent::IsDeathblowType(Type);
	return true;
}

// ============================================================
// Grab (victim side)
// ============================================================

bool UPlayerCombatComponent::CanBeGrabbed() const
{
	return GrabbedStartMontage
		&& GrabbedHoldMontage
		&& !IsDead()
		&& !IsInvulnerable()
		&& !IsInGrab()
		&& !IsInCinematic()
		&& GetCombatState() != ECombatState::CounterBreaking
		&& !IsOwnerFalling();
}

bool UPlayerCombatComponent::BeginGrabbedBy(UCombatComponent* Grabber)
{
	if (!Grabber || !CanBeGrabbed())
	{
		return false;
	}

	if (!BeginGrabAction(Grabber, ECombatState::Grabbed, GrabbedStartMontage, GrabbedHoldMontage, GrabEscapeMontage))
	{
		return false;
	}

	StruggleProgress = 0.f;
	LastStruggleTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	OnStruggleProgressChanged.Broadcast(0.f);

	if (ACharacter* Character = GetOwnerCharacter())
	{
		if (ULockOnComponent* LockOn = Character->FindComponentByClass<ULockOnComponent>())
		{
			LockOn->ClearLockOn();
		}
	}

	PlayHitShake(GrabStartShakeScale);

	// The grabber is already aligned: behind us = a choke
	const bool bFromBehind = !IsInFront(Grabber->GetOwner(), 90.f);
	if (!bChokeOnlyFromBehind || bFromBehind)
	{
		StartChokeEffect();
	}

	ShowStruggleMessage(TEXT("GRABBED!  Mash STRUGGLE to break free"), FColor::Red);
	return true;
}

float UPlayerCombatComponent::GetStruggleProgressNormalized() const
{
	return RequiredStrugglePresses > 0.f ? FMath::Clamp(StruggleProgress / RequiredStrugglePresses, 0.f, 1.f) : 0.f;
}

void UPlayerCombatComponent::HandleStruggle()
{
	if (!IsGrabbed() || GetGrabPhase() == EGrabPhase::Release)
	{
		return;
	}

	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	const float Elapsed = static_cast<float>(Now - LastStruggleTime);
	StruggleProgress = FMath::Max(0.f, StruggleProgress - StruggleDecayPerSecond * Elapsed) + 1.f;
	LastStruggleTime = Now;

	OnStruggleProgressChanged.Broadcast(GetStruggleProgressNormalized());

	if (StruggleProgress >= RequiredStrugglePresses)
	{
		ShowStruggleMessage(TEXT("BROKE FREE!"), FColor::Green);
		BeginGrabRelease(true);
		return;
	}

	ShowStruggleMessage(FString::Printf(TEXT("STRUGGLE  %d%%"),
		FMath::RoundToInt(GetStruggleProgressNormalized() * 100.f)), FColor::Yellow);
}

void UPlayerCombatComponent::ShowStruggleMessage(const FString& Message, const FColor& Color) const
{
	if (bShowStruggleDebug && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(StruggleMessageKey, 1.5f, Color, Message);
	}
}

void UPlayerCombatComponent::OnGrabReleaseStarted(bool bSelfInitiated)
{
	Super::OnGrabReleaseStarted(bSelfInitiated);

	// We broke free
	if (bSelfInitiated)
	{
		PlayHitShake(GrabEscapeShakeScale);

		if (GrabEscapeSound)
		{
			if (const AActor* Owner = GetOwner())
			{
				UGameplayStatics::PlaySoundAtLocation(this, GrabEscapeSound, Owner->GetActorLocation());
			}
		}

		StopChokeEffect();
		return;
	}

	// The grabber let go: a failed struggle means the slam is coming
	const UEnemyCombatComponent* Grabber = Cast<UEnemyCombatComponent>(GetGrabPartner());
	if (Grabber && Grabber->IsGrabSlamPending())
	{
		if (GrabSlammedMontage)
		{
			SetGrabReleaseMontage(GrabSlammedMontage);
		}
		// The red stays until the slam lands (OnGrabDamageReceived)
		return;
	}

	StopChokeEffect();
}

void UPlayerCombatComponent::OnGrabDamageReceived(float Damage, bool bFinalBlow, AActor* DamageInstigator)
{
	Super::OnGrabDamageReceived(Damage, bFinalBlow, DamageInstigator);

	if (bFinalBlow)
	{
		PlayHitShake(GrabSlamShakeScale);
		StartHitstop(GrabSlamHitstopDuration);
		AddChokeFlash(ChokeSlamFlash);
		StopChokeEffect();
		ShowStruggleMessage(TEXT("SLAMMED!"), FColor::Red);
	}
	else
	{
		PlayHitShake(GrabSqueezeShakeScale);
		StartHitstop(GrabSqueezeHitstopDuration);
		AddChokeFlash(ChokeSqueezeFlash);
	}
}

// ============================================================
// Choke effect (red screen)
// ============================================================

void UPlayerCombatComponent::CreateChokePostProcess()
{
	AActor* Owner = GetOwner();
	if (!Owner || ChokePostProcess)
	{
		return;
	}

	UPostProcessComponent* PostProcess = NewObject<UPostProcessComponent>(Owner, TEXT("ChokePostProcess"));
	if (!PostProcess)
	{
		return;
	}

	// Unbound = affects the whole view; only its blend weight is ever animated
	PostProcess->bUnbound = true;
	PostProcess->Priority = ChokePostProcessPriority;
	PostProcess->BlendWeight = 0.f;
	PostProcess->bEnabled = false;

	if (USceneComponent* Root = Owner->GetRootComponent())
	{
		PostProcess->SetupAttachment(Root);
	}

	PostProcess->RegisterComponent();
	ChokePostProcess = PostProcess;

	ApplyChokeSettings();
}

void UPlayerCombatComponent::ApplyChokeSettings()
{
	if (!ChokePostProcess)
	{
		return;
	}

	FPostProcessSettings& Settings = ChokePostProcess->Settings;

	Settings.bOverride_SceneColorTint = true;
	Settings.SceneColorTint = ChokeTint;

	Settings.bOverride_ColorSaturation = true;
	Settings.ColorSaturation = FVector4(ChokeSaturation, ChokeSaturation, ChokeSaturation, 1.f);

	Settings.bOverride_VignetteIntensity = true;
	Settings.VignetteIntensity = ChokeVignetteIntensity;
}

void UPlayerCombatComponent::StartChokeEffect()
{
	if (!bEnableChokeEffect || !ChokePostProcess)
	{
		return;
	}

	ApplyChokeSettings();

	bChokeActive = true;
	ChokeElapsed = 0.f;
	ChokePulsePhase = 0.f;
	SetComponentTickEnabled(true);
}

void UPlayerCombatComponent::StopChokeEffect()
{
	// The tick keeps fading the effect out, then switches itself off
	bChokeActive = false;
}

void UPlayerCombatComponent::AddChokeFlash(float Amount)
{
	if (!ChokePostProcess || Amount <= 0.f || (!bChokeActive && ChokeStrength <= 0.f))
	{
		return;
	}

	ChokeFlash = FMath::Min(1.f, ChokeFlash + Amount);
	SetComponentTickEnabled(true);
}

void UPlayerCombatComponent::UpdateChokeEffect(float RealDeltaTime)
{
	if (!ChokePostProcess)
	{
		SetComponentTickEnabled(false);
		return;
	}

	if (bChokeActive)
	{
		ChokeElapsed += RealDeltaTime;
	}

	const float Ramp = ChokeRampTime > 0.f ? FMath::Clamp(ChokeElapsed / ChokeRampTime, 0.f, 1.f) : 1.f;

	// Target: grows over time, pushed back by struggling
	float Target = 0.f;
	if (bChokeActive)
	{
		const float TimeStrength = FMath::Lerp(ChokeStartStrength, 1.f, Ramp);
		const float StruggleScale = FMath::Lerp(1.f, ChokeStrengthAtFullStruggle, GetStruggleProgressNormalized());
		Target = TimeStrength * StruggleScale;
	}

	const float FadeTime = (Target > ChokeStrength) ? ChokeFadeInTime : ChokeFadeOutTime;
	ChokeStrength = FMath::FInterpConstantTo(ChokeStrength, Target, RealDeltaTime, 1.f / FMath::Max(0.01f, FadeTime));

	// Heartbeat: one sharp beat per cycle, faster as the choke goes on
	const float PulseRate = FMath::Lerp(ChokePulseRateStart, ChokePulseRateEnd, Ramp);
	ChokePulsePhase = FMath::Fmod(ChokePulsePhase + RealDeltaTime * PulseRate, 1.f);
	const float Beat = FMath::Pow(FMath::Sin(ChokePulsePhase * PI), 6.f);
	const float Pulse = (1.f - ChokePulseDepth) + ChokePulseDepth * Beat;

	// Squeeze / slam flashes fade quickly
	ChokeFlash = FMath::FInterpConstantTo(ChokeFlash, 0.f, RealDeltaTime, 1.f / FMath::Max(0.01f, ChokeFlashDecayTime));

	const float Weight = FMath::Clamp(ChokeStrength * Pulse + ChokeFlash, 0.f, 1.f);
	ChokePostProcess->BlendWeight = Weight;
	ChokePostProcess->bEnabled = Weight > KINDA_SMALL_NUMBER;

	// Fully faded: stop ticking
	if (!bChokeActive && ChokeStrength <= 0.f && ChokeFlash <= 0.f)
	{
		ChokePostProcess->BlendWeight = 0.f;
		ChokePostProcess->bEnabled = false;
		SetComponentTickEnabled(false);
	}
}

// ============================================================
// Hit / parry feedback
// ============================================================

void UPlayerCombatComponent::OnHitResolved(const FCombatHitInfo& HitInfo, ECombatHitResult Result, AActor* OtherActor, bool bOwnerWasAttacker)
{
	if (Result == ECombatHitResult::Evaded)
	{
		return;
	}

	if (Result == ECombatHitResult::Parried)
	{
		if (bOwnerWasAttacker)
		{
			PlayParryFeedback(HitInfo);
			OnOffensiveParry.Broadcast(HitInfo.ActionName);
		}
		return;
	}

	const bool bHeavy = HitInfo.Damage >= HeavyHitDamage;

	float ShakeScale = (Result == ECombatHitResult::Blocked)
		? BlockedShakeScale
		: (bOwnerWasAttacker ? DealtShakeScale : ReceivedShakeScale);

	if (bHeavy && Result == ECombatHitResult::Hit)
	{
		ShakeScale *= HeavyShakeMultiplier;
	}

	PlayHitShake(ShakeScale);

	if (Result == ECombatHitResult::Hit)
	{
		StartHitstop(bHeavy ? HeavyHitstopDuration : LightHitstopDuration);
	}
}

void UPlayerCombatComponent::PlayParryFeedback(const FCombatHitInfo& HitInfo)
{
	PlayHitShake(ParryShakeScale);
	StartHitstop(ParryHitstopDuration);

	if (ParryEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, ParryEffect, HitInfo.HitLocation,
			FRotator::ZeroRotator, ParryEffectScale);
	}

	if (ParrySound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, ParrySound, HitInfo.HitLocation);
	}

	if (bShowParryDebug && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(ParryMessageKey, 1.f, FColor::Cyan, TEXT("PARRY!"), true, FVector2D(2.5f, 2.5f));
	}
}

void UPlayerCombatComponent::PlayHitShake(float Scale) const
{
	const ACharacter* Character = GetOwnerCharacter();
	APlayerController* PC = Character ? Cast<APlayerController>(Character->GetController()) : nullptr;

	if (PC && HitCameraShake && Scale > 0.f)
	{
		PC->ClientStartCameraShake(HitCameraShake, Scale);
	}
}

void UPlayerCombatComponent::StartHitstop(float RealDuration)
{
	UWorld* World = GetWorld();
	if (!World || RealDuration <= 0.f)
	{
		return;
	}

	if (!bHitstopActive && !FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(this), 1.f))
	{
		return;
	}

	UGameplayStatics::SetGlobalTimeDilation(this, HitstopTimeScale);
	bHitstopActive = true;

	World->GetTimerManager().SetTimer(HitstopTimerHandle, this, &UPlayerCombatComponent::EndHitstop,
		RealDuration * HitstopTimeScale, false);
}

void UPlayerCombatComponent::EndHitstop()
{
	if (!bHitstopActive)
	{
		return;
	}

	bHitstopActive = false;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HitstopTimerHandle);
	}

	UGameplayStatics::SetGlobalTimeDilation(this, 1.f);
}

// ============================================================
// Action end hook
// ============================================================

void UPlayerCombatComponent::OnActionEnded(ECombatState EndedState, FName ActionName, bool bInterrupted)
{
	Super::OnActionEnded(EndedState, ActionName, bInterrupted);

	if (EndedState == ECombatState::Attacking)
	{
		CurrentAttackIndex = INDEX_NONE;
	}
	else if (EndedState == ECombatState::CounterBreaking)
	{
		SetInvulnerable(false);
		OnCounterBreakEnded.Broadcast(ActionName);
	}
	else if (EndedState == ECombatState::Grabbed)
	{
		StruggleProgress = 0.f;
		OnStruggleProgressChanged.Broadcast(0.f);
		StopChokeEffect();
	}
	else if (EndedState == ECombatState::Cinematic && bTakedownActive)
	{
		EndTakedown();
	}
}
