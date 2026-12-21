// Fill out your copyright notice in the Description page of Project Settings.

#include "CombatComponent.h"
#include "HealthComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "DrawDebugHelpers.h"

UCombatComponent::UCombatComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UCombatComponent::BeginPlay()
{
	Super::BeginPlay();

	OwnerCharacter = Cast<ACharacter>(GetOwner());

	if (UHealthComponent* Health = GetOwner() ? GetOwner()->FindComponentByClass<UHealthComponent>() : nullptr)
	{
		OwnerHealth = Health;
		Health->OnDeath.AddUniqueDynamic(this, &UCombatComponent::HandleOwnerDeath);
	}
}

void UCombatComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DeathPoseTimerHandle);
	}

	if (IsInGrab())
	{
		UCombatComponent* Partner = GrabPartner.Get();
		GrabPartner = nullptr;
		GrabPhase = EGrabPhase::Release;

		if (Partner)
		{
			Partner->NotifyGrabPartnerReleased(this);
		}
	}

	Super::EndPlay(EndPlayReason);
}

// ============================================================
// Helpers
// ============================================================

UAnimMontage* UCombatComponent::PickRandomMontage(const TArray<TObjectPtr<UAnimMontage>>& Montages, const UAnimMontage* Exclude)
{
	TArray<UAnimMontage*> Valid;
	for (const TObjectPtr<UAnimMontage>& Montage : Montages)
	{
		if (Montage)
		{
			Valid.Add(Montage.Get());
		}
	}

	if (Valid.Num() > 1 && Exclude)
	{
		Valid.Remove(const_cast<UAnimMontage*>(Exclude));
	}

	return Valid.Num() > 0 ? Valid[FMath::RandRange(0, Valid.Num() - 1)] : nullptr;
}

UAnimInstance* UCombatComponent::GetOwnerAnimInstance() const
{
	if (!OwnerCharacter || !OwnerCharacter->GetMesh())
	{
		return nullptr;
	}
	return OwnerCharacter->GetMesh()->GetAnimInstance();
}

bool UCombatComponent::IsOwnerFalling() const
{
	return OwnerCharacter
		&& OwnerCharacter->GetCharacterMovement()
		&& OwnerCharacter->GetCharacterMovement()->IsFalling();
}

bool UCombatComponent::IsInFront(const AActor* Other, float MaxAngleDegrees) const
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Other)
	{
		return false;
	}

	const FVector ToOther = (Other->GetActorLocation() - Owner->GetActorLocation()).GetSafeNormal2D();
	const FVector Forward = Owner->GetActorForwardVector().GetSafeNormal2D();
	return FVector::DotProduct(Forward, ToOther) >= FMath::Cos(FMath::DegreesToRadians(MaxAngleDegrees));
}

bool UCombatComponent::CanUseBodyShapeHits(const AActor* Target)
{
	const ACharacter* Character = Cast<ACharacter>(Target);
	const USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;

	return Mesh
		&& Mesh->GetPhysicsAsset() != nullptr
		&& Mesh->IsQueryCollisionEnabled()
		&& Mesh->GetCollisionObjectType() == ECC_Pawn;
}

void UCombatComponent::BindBlendOut(UAnimInstance* AnimInstance, UAnimMontage* Montage)
{
	FOnMontageBlendingOutStarted BlendOutDelegate;
	BlendOutDelegate.BindUObject(this, &UCombatComponent::OnMontageBlendingOut, CurrentActionId);
	AnimInstance->Montage_SetBlendingOutDelegate(BlendOutDelegate, Montage);
}

void UCombatComponent::ApplyLoop(UAnimInstance* AnimInstance, UAnimMontage* Montage, bool bLoopFirstSection)
{
	LoopSectionName = NAME_None;

	if (bLoopFirstSection)
	{
		LoopSectionName = Montage->GetSectionName(0);
		if (LoopSectionName != NAME_None)
		{
			AnimInstance->Montage_SetNextSection(LoopSectionName, LoopSectionName, Montage);
		}
	}
}

// ============================================================
// Parry window
// ============================================================

void UCombatComponent::SetParryWindowOpen(bool bOpen)
{
	SetParryWindowState(bOpen && IsAttacking());
}

void UCombatComponent::SetParryWindowState(bool bOpen)
{
	if (bParryWindowOpen == bOpen)
	{
		return;
	}

	bParryWindowOpen = bOpen;
	OnParryWindowChanged.Broadcast(bOpen);
}

// ============================================================
// Action playback
// ============================================================

bool UCombatComponent::StartAttack(const FCombatAttack& Attack, bool bLoopFirstSection)
{
	if (!PlayActionMontage(Attack.Montage, Attack.PlayRate, ECombatState::Attacking,
		Attack.AttackName, Attack.Damage, bLoopFirstSection))
	{
		return false;
	}

	OnAttackStarted.Broadcast(Attack.AttackName);
	return true;
}

bool UCombatComponent::PlayActionMontage(UAnimMontage* Montage, float PlayRate, ECombatState NewState,
	FName ActionName, float Damage, bool bLoopFirstSection)
{
	UAnimInstance* AnimInstance = GetOwnerAnimInstance();
	if (!AnimInstance || !Montage)
	{
		return false;
	}

	if (IsDead() && NewState != ECombatState::Dead)
	{
		return false;
	}

	if (CombatState != ECombatState::Idle && !IsDead())
	{
		InterruptCurrentAction();
	}

	if (AnimInstance->Montage_Play(Montage, PlayRate) <= 0.f)
	{
		return false;
	}

	CurrentActionId = ++ActionIdCounter;
	CombatState = NewState;
	CurrentMontage = Montage;
	CurrentActionName = ActionName;
	CurrentActionDamage = Damage;
	CurrentActionPostureDamage = 0.f;
	bCurrentActionUnblockable = false;
	bCurrentActionCanParry = false;
	SetParryWindowState(false);

	ApplyLoop(AnimInstance, Montage, bLoopFirstSection);
	BindBlendOut(AnimInstance, Montage);
	return true;
}

bool UCombatComponent::SwitchActionMontage(UAnimMontage* Montage, float PlayRate, bool bLoopFirstSection)
{
	UAnimInstance* AnimInstance = GetOwnerAnimInstance();
	if (CombatState == ECombatState::Idle || IsDead() || !AnimInstance || !Montage)
	{
		return false;
	}

	CurrentActionId = ++ActionIdCounter;
	EndHitWindow();
	SetParryWindowState(false);

	if (AnimInstance->Montage_Play(Montage, PlayRate) <= 0.f)
	{
		FinishAction(true);
		return false;
	}

	CurrentMontage = Montage;
	ApplyLoop(AnimInstance, Montage, bLoopFirstSection);
	BindBlendOut(AnimInstance, Montage);
	return true;
}

void UCombatComponent::InterruptCurrentAction()
{
	if (CombatState != ECombatState::Idle && !IsDead())
	{
		FinishAction(true);
	}
}

void UCombatComponent::SetCurrentMontageLooping(bool bLoop)
{
	UAnimInstance* AnimInstance = GetOwnerAnimInstance();
	if (!AnimInstance || !CurrentMontage || LoopSectionName == NAME_None)
	{
		return;
	}

	AnimInstance->Montage_SetNextSection(LoopSectionName, bLoop ? LoopSectionName : NAME_None, CurrentMontage);
}

void UCombatComponent::StopCurrentMontage(float BlendOutTime)
{
	if (UAnimInstance* AnimInstance = GetOwnerAnimInstance())
	{
		if (CurrentMontage)
		{
			AnimInstance->Montage_Stop(BlendOutTime, CurrentMontage);
		}
	}
}

void UCombatComponent::OnMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, int32 ActionId)
{
	if (IsDead() || ActionId == 0 || ActionId != CurrentActionId)
	{
		return;
	}

	// Grab: start montage finished -> hold loop
	if (!bInterrupted && IsInGrab() && GrabPhase == EGrabPhase::Start && ActiveGrabHoldMontage)
	{
		GrabPhase = EGrabPhase::Hold;

		if (SwitchActionMontage(ActiveGrabHoldMontage, 1.f, true))
		{
			OnGrabHoldStarted();
		}
		return;
	}

	FinishAction(bInterrupted);
}

void UCombatComponent::FinishAction(bool bInterrupted)
{
	if (IsDead())
	{
		return;
	}

	const ECombatState EndedState = CombatState;
	const FName EndedName = CurrentActionName;
	const bool bWasGrab = EndedState == ECombatState::Grabbing || EndedState == ECombatState::Grabbed;

	EndHitWindow();

	CombatState = ECombatState::Idle;
	CurrentMontage = nullptr;
	CurrentActionName = NAME_None;
	CurrentActionDamage = 0.f;
	CurrentActionPostureDamage = 0.f;
	bCurrentActionUnblockable = false;
	bCurrentActionCanParry = false;
	SetParryWindowState(false);
	LoopSectionName = NAME_None;
	CurrentActionId = 0;

	if (bWasGrab)
	{
		CleanupGrab();
	}
	else if (EndedState == ECombatState::Cinematic)
	{
		SetPawnCollisionIgnored(false);
	}

	if (EndedState == ECombatState::Attacking)
	{
		OnAttackEnded.Broadcast(EndedName);
	}

	OnActionEnded(EndedState, EndedName, bInterrupted);
}

// ============================================================
// Death
// ============================================================

void UCombatComponent::HandleOwnerDeath(UHealthComponent* Health, AActor* DamageInstigator)
{
	if (IsDead())
	{
		return;
	}

	// Finishing takedown: let the cinematic clip play out and hold its last pose
	if (bHoldPoseOnCinematicDeath && IsInCinematic() && TryHoldCinematicDeathPose())
	{
		return;
	}

	if (CombatState != ECombatState::Idle)
	{
		FinishAction(true);
	}

	bIsInvulnerable = false;
	SetMovementLocked(true);
	SetPawnCollisionIgnored(true);

	UAnimMontage* DeathMontage = PickRandomMontage(DeathMontages, LastDeathMontage);

	if (DeathMontage && PlayActionMontage(DeathMontage, 1.f, ECombatState::Dead, TEXT("Death"), 0.f, false))
	{
		LastDeathMontage = DeathMontage;

		const float HoldTime = FMath::Max(0.05f,
			DeathMontage->GetPlayLength() - DeathMontage->BlendOut.GetBlendTime() - 0.05f);

		GetWorld()->GetTimerManager().SetTimer(DeathPoseTimerHandle, this, &UCombatComponent::FreezeDeathPose, HoldTime, false);
	}
	else
	{
		CombatState = ECombatState::Dead;

		if (bRagdollIfNoDeathMontage)
		{
			EnableRagdoll();
		}
	}
}

bool UCombatComponent::TryHoldCinematicDeathPose()
{
	UAnimInstance* AnimInstance = GetOwnerAnimInstance();
	UAnimMontage* Montage = CurrentMontage;
	UWorld* World = GetWorld();

	if (!AnimInstance || !Montage || !World || !AnimInstance->Montage_IsPlaying(Montage))
	{
		return false;
	}

	const FName EndedName = CurrentActionName;

	// Become dead without stopping the clip. ActionId 0 = its blend-out is ignored.
	EndHitWindow();
	CombatState = ECombatState::Dead;
	CurrentActionId = 0;
	CurrentActionName = TEXT("Death");
	CurrentActionDamage = 0.f;
	CurrentActionPostureDamage = 0.f;
	bCurrentActionUnblockable = false;
	bCurrentActionCanParry = false;
	SetParryWindowState(false);
	LoopSectionName = NAME_None;

	bIsInvulnerable = false;
	SetMovementLocked(true);
	SetPawnCollisionIgnored(true);

	// Freeze just before the clip would start blending out
	const float PlayRate = FMath::Max(0.01f, FMath::Abs(AnimInstance->Montage_GetPlayRate(Montage)));
	const float Remaining = Montage->GetPlayLength() - AnimInstance->Montage_GetPosition(Montage)
		- Montage->BlendOut.GetBlendTime() - 0.05f;
	const float HoldTime = FMath::Max(0.05f, Remaining / PlayRate);

	World->GetTimerManager().SetTimer(DeathPoseTimerHandle, this, &UCombatComponent::FreezeDeathPose, HoldTime, false);

	// Children clean up their cinematic state (no get-up: the owner is dead)
	OnActionEnded(ECombatState::Cinematic, EndedName, true);
	return true;
}

void UCombatComponent::FreezeDeathPose()
{
	if (!IsDead())
	{
		return;
	}

	if (UAnimInstance* AnimInstance = GetOwnerAnimInstance())
	{
		if (CurrentMontage)
		{
			AnimInstance->Montage_Pause(CurrentMontage);
		}
	}
}

void UCombatComponent::EnableRagdoll()
{
	USkeletalMeshComponent* Mesh = OwnerCharacter ? OwnerCharacter->GetMesh() : nullptr;
	if (!Mesh || !Mesh->GetPhysicsAsset())
	{
		return;
	}

	Mesh->SetCollisionProfileName(TEXT("Ragdoll"));
	Mesh->SetAllBodiesSimulatePhysics(true);
	Mesh->SetSimulatePhysics(true);
	Mesh->WakeAllRigidBodies();
}

// ============================================================
// Cinematic
// ============================================================

bool UCombatComponent::PlayCinematicMontage(UAnimMontage* Montage, float PlayRate)
{
	if (!Montage || IsDead())
	{
		return false;
	}

	if (IsInCinematic())
	{
		return SwitchActionMontage(Montage, PlayRate, false);
	}

	if (!PlayActionMontage(Montage, PlayRate, ECombatState::Cinematic, TEXT("Cinematic"), 0.f, false))
	{
		return false;
	}

	if (OwnerCharacter && OwnerCharacter->GetCharacterMovement())
	{
		OwnerCharacter->GetCharacterMovement()->StopMovementImmediately();
	}

	SetPawnCollisionIgnored(true);
	return true;
}

void UCombatComponent::StopCinematic(float BlendOutTime)
{
	if (!IsInCinematic())
	{
		return;
	}

	StopCurrentMontage(BlendOutTime);
	FinishAction(true);
}

// ============================================================
// Grab (paired action)
// ============================================================

bool UCombatComponent::BeginGrabAction(UCombatComponent* Partner, ECombatState GrabState,
	UAnimMontage* StartMontage, UAnimMontage* HoldMontage, UAnimMontage* ReleaseMontage)
{
	if (!Partner || Partner == this || !StartMontage || !HoldMontage || IsDead())
	{
		return false;
	}

	if (GrabState != ECombatState::Grabbing && GrabState != ECombatState::Grabbed)
	{
		return false;
	}

	const FName ActionName = (GrabState == ECombatState::Grabbing) ? FName(TEXT("Grab")) : FName(TEXT("Grabbed"));
	if (!PlayActionMontage(StartMontage, 1.f, GrabState, ActionName, 0.f, false))
	{
		return false;
	}

	GrabPartner = Partner;
	GrabPhase = EGrabPhase::Start;
	ActiveGrabHoldMontage = HoldMontage;
	ActiveGrabReleaseMontage = ReleaseMontage;

	SetMovementLocked(true);
	SetPawnCollisionIgnored(true);

	OnGrabStarted.Broadcast(Partner->GetOwner());
	return true;
}

void UCombatComponent::BeginGrabRelease(bool bNotifyPartner)
{
	if (!IsInGrab() || GrabPhase == EGrabPhase::Release)
	{
		return;
	}

	GrabPhase = EGrabPhase::Release;
	UCombatComponent* Partner = GrabPartner.Get();

	SetMovementLocked(false);

	// Children react (feedback, slam vs escape) and may swap the release clip
	OnGrabReleaseStarted(bNotifyPartner);

	UAnimMontage* ReleaseMontage = ActiveGrabReleaseMontage;
	if (ReleaseMontage)
	{
		SwitchActionMontage(ReleaseMontage, 1.f, false);
	}
	else
	{
		StopCurrentMontage(0.2f);
	}

	if (bNotifyPartner && Partner)
	{
		Partner->NotifyGrabPartnerReleased(this);
	}
}

void UCombatComponent::NotifyGrabPartnerReleased(UCombatComponent* Partner)
{
	if (!IsInGrab() || GrabPartner.Get() != Partner)
	{
		return;
	}

	BeginGrabRelease(false);
}

void UCombatComponent::ReceiveGrabDamage(float Damage, bool bFinalBlow, bool bCanKill, AActor* DamageInstigator)
{
	UHealthComponent* Health = OwnerHealth.Get();
	if (IsDead() || !Health || Health->IsDead() || Damage <= 0.f)
	{
		return;
	}

	float FinalDamage = Damage;
	if (!bCanKill)
	{
		FinalDamage = FMath::Min(Damage, Health->GetHealth() - 1.f);
	}

	if (FinalDamage > 0.f)
	{
		Health->ApplyDamage(FinalDamage, DamageInstigator);
	}

	// Feedback even at 1 HP (the squeeze still lands)
	OnGrabDamageReceived(FMath::Max(0.f, FinalDamage), bFinalBlow, DamageInstigator);
}

void UCombatComponent::CleanupGrab()
{
	UCombatComponent* Partner = GrabPartner.Get();
	const bool bReleasedProperly = GrabPhase == EGrabPhase::Release;

	GrabPhase = EGrabPhase::None;
	GrabPartner = nullptr;
	ActiveGrabHoldMontage = nullptr;
	ActiveGrabReleaseMontage = nullptr;

	SetMovementLocked(false);
	SetPawnCollisionIgnored(false);

	OnGrabEnded.Broadcast(Partner ? Partner->GetOwner() : nullptr);

	if (!bReleasedProperly && Partner)
	{
		Partner->NotifyGrabPartnerReleased(this);
	}
}

void UCombatComponent::SetMovementLocked(bool bLocked)
{
	UCharacterMovementComponent* MoveComp = OwnerCharacter ? OwnerCharacter->GetCharacterMovement() : nullptr;
	if (!MoveComp || bMovementLocked == bLocked)
	{
		return;
	}

	bMovementLocked = bLocked;

	if (bLocked)
	{
		MoveComp->StopMovementImmediately();
		MoveComp->DisableMovement();
	}
	else
	{
		MoveComp->SetMovementMode(MOVE_Walking);
	}
}

void UCombatComponent::SetPawnCollisionIgnored(bool bIgnore)
{
	UCapsuleComponent* Capsule = OwnerCharacter ? OwnerCharacter->GetCapsuleComponent() : nullptr;
	if (!Capsule || bPawnCollisionIgnored == bIgnore)
	{
		return;
	}

	bPawnCollisionIgnored = bIgnore;

	if (bIgnore)
	{
		SavedPawnResponse = Capsule->GetCollisionResponseToChannel(ECC_Pawn);
		Capsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	}
	else
	{
		Capsule->SetCollisionResponseToChannel(ECC_Pawn, SavedPawnResponse);
	}
}

// ============================================================
// Hit reactions
// ============================================================

void UCombatComponent::PlayHitReact()
{
	if (UAnimMontage* ReactMontage = PickRandomMontage(HitReactMontages, LastHitReactMontage))
	{
		if (PlayActionMontage(ReactMontage, 1.f, ECombatState::HitReact, TEXT("HitReact"), 0.f, false))
		{
			LastHitReactMontage = ReactMontage;
		}
	}
}

// ============================================================
// Receiving hits
// ============================================================

ECombatHitResult UCombatComponent::ReceiveHit(const FCombatHitInfo& HitInfo)
{
	if (IsDead())
	{
		return ECombatHitResult::Evaded;
	}

	ECombatHitResult Result = ECombatHitResult::Hit;

	if (bIsInvulnerable || IsInCinematic())
	{
		Result = ECombatHitResult::Evaded;
	}
	else if (HitInfo.bCanParry && TryParryHit(HitInfo))
	{
		Result = ECombatHitResult::Parried;
	}
	else if (TryBlockHit(HitInfo))
	{
		// The defender decides whether unblockable / posture hits can be guarded
		Result = ECombatHitResult::Blocked;
	}
	else
	{
		if (UHealthComponent* Health = OwnerHealth.Get())
		{
			Health->ApplyDamage(HitInfo.Damage, HitInfo.Attacker);
		}

		if (!IsDead())
		{
			// Grabs, armored attacks and staggers take damage without flinching
			const bool bHasHyperArmor = IsInGrab() || IsStaggered()
				|| (IsAttacking() && !bHitReactInterruptsAttacks);

			if (!bHasHyperArmor)
			{
				PlayHitReact();
			}
		}
	}

	OnHitReceived.Broadcast(HitInfo, Result);
	OnHitResolved(HitInfo, Result, HitInfo.Attacker, false);
	OnHitResolvedEvent.Broadcast(HitInfo, Result, HitInfo.Attacker, false);
	return Result;
}

// ============================================================
// Hit detection
// ============================================================

void UCombatComponent::BeginHitWindow(FName SocketName, float TraceRadius)
{
	if (CombatState != ECombatState::Attacking && CombatState != ECombatState::CounterBreaking)
	{
		return;
	}

	USkeletalMeshComponent* Mesh = OwnerCharacter ? OwnerCharacter->GetMesh() : nullptr;
	if (!Mesh)
	{
		return;
	}

	// A previous window still open (back-to-back strikes): close it so its trail is released
	if (bHitWindowActive)
	{
		EndHitWindow();
	}

	bHitWindowActive = true;
	HitTraceSocket = SocketName;
	HitTraceRadius = TraceRadius;
	HitActorsThisWindow.Reset();
	LastHitTraceLocation = Mesh->GetSocketLocation(SocketName);

	OnHitWindowStarted.Broadcast(SocketName);

	UpdateHitWindow();
}

void UCombatComponent::UpdateHitWindow()
{
	if (!bHitWindowActive)
	{
		return;
	}

	if (CombatState != ECombatState::Attacking && CombatState != ECombatState::CounterBreaking)
	{
		EndHitWindow();
		return;
	}

	USkeletalMeshComponent* Mesh = OwnerCharacter ? OwnerCharacter->GetMesh() : nullptr;
	UWorld* World = GetWorld();
	if (!Mesh || !World)
	{
		return;
	}

	const FVector CurrentLocation = Mesh->GetSocketLocation(HitTraceSocket);

	TArray<FHitResult> Hits;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CombatHitTrace), false, GetOwner());
	World->SweepMultiByObjectType(Hits, LastHitTraceLocation, CurrentLocation, FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(HitTraceRadius), QueryParams);

	if (bDrawHitTraces)
	{
		DrawDebugLine(World, LastHitTraceLocation, CurrentLocation, FColor::Red, false, 1.f, 0, 2.f);
		DrawDebugSphere(World, CurrentLocation, HitTraceRadius, 8, FColor::Red, false, 1.f);
	}

	LastHitTraceLocation = CurrentLocation;

	for (const FHitResult& Hit : Hits)
	{
		AActor* HitActor = Hit.GetActor();
		if (!HitActor || HitActor == GetOwner() || HitActorsThisWindow.Contains(HitActor))
		{
			continue;
		}

		if (bUseBodyShapeHits && CanUseBodyShapeHits(HitActor) && !Cast<USkeletalMeshComponent>(Hit.GetComponent()))
		{
			continue;
		}

		UCombatComponent* TargetCombat = HitActor->FindComponentByClass<UCombatComponent>();
		if (!TargetCombat || TargetCombat->IsDead())
		{
			continue;
		}

		HitActorsThisWindow.Add(HitActor);

		if (bDrawHitTraces)
		{
			DrawDebugSphere(World, Hit.ImpactPoint, 8.f, 8, FColor::Yellow, false, 1.f);
		}

		FCombatHitInfo HitInfo;
		HitInfo.Attacker = GetOwner();
		HitInfo.ActionName = CurrentActionName;
		HitInfo.Damage = CurrentActionDamage;
		HitInfo.PostureDamage = CurrentActionPostureDamage;
		HitInfo.HitLocation = Hit.ImpactPoint;
		HitInfo.AttackSocket = HitTraceSocket;
		HitInfo.bUnblockable = bCurrentActionUnblockable;
		HitInfo.bCanParry = bCurrentActionCanParry;

		const ECombatHitResult Result = TargetCombat->ReceiveHit(HitInfo);
		OnHitDealt.Broadcast(HitActor, Result);
		OnHitResolved(HitInfo, Result, HitActor, true);
		OnHitResolvedEvent.Broadcast(HitInfo, Result, HitActor, true);

		if (!bHitWindowActive)
		{
			break;
		}
	}
}

void UCombatComponent::EndHitWindow()
{
	if (!bHitWindowActive)
	{
		HitActorsThisWindow.Reset();
		return;
	}

	const FName EndedSocket = HitTraceSocket;

	bHitWindowActive = false;
	HitActorsThisWindow.Reset();

	OnHitWindowEnded.Broadcast(EndedSocket);
}
