// Fill out your copyright notice in the Description page of Project Settings.

#include "LockOnComponent.h"
#include "LockOnTargetComponent.h"
#include "CombatComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "CollisionQueryParams.h"
#include "DrawDebugHelpers.h"

ULockOnComponent::ULockOnComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void ULockOnComponent::BeginPlay()
{
	Super::BeginPlay();

	OwnerCharacter = Cast<ACharacter>(GetOwner());
	OwnerCombat = GetOwner() ? GetOwner()->FindComponentByClass<UCombatComponent>() : nullptr;
}

// ============================================================
// Queries
// ============================================================

AActor* ULockOnComponent::GetTargetActor() const
{
	const ULockOnTargetComponent* Target = CurrentTarget.Get();
	return Target ? Target->GetOwner() : nullptr;
}

FVector ULockOnComponent::GetLockOnLocation() const
{
	const ULockOnTargetComponent* Target = CurrentTarget.Get();
	return Target ? Target->GetLockOnLocation() : FVector::ZeroVector;
}

AController* ULockOnComponent::GetOwnerController() const
{
	return OwnerCharacter ? OwnerCharacter->GetController() : nullptr;
}

void ULockOnComponent::GetViewPoint(FVector& OutLocation, FRotator& OutRotation) const
{
	if (const AController* Controller = GetOwnerController())
	{
		Controller->GetPlayerViewPoint(OutLocation, OutRotation);
		return;
	}

	if (const AActor* Owner = GetOwner())
	{
		Owner->GetActorEyesViewPoint(OutLocation, OutRotation);
		return;
	}

	OutLocation = FVector::ZeroVector;
	OutRotation = FRotator::ZeroRotator;
}

// ============================================================
// Commands
// ============================================================

void ULockOnComponent::ToggleLockOn()
{
	if (IsLockedOn())
	{
		ClearLockOn();
		return;
	}

	if (!TryLockOn() && bResetCameraWhenNoTarget)
	{
		StartCameraReset();
	}
}

bool ULockOnComponent::TryLockOn()
{
	ULockOnTargetComponent* Best = FindBestTarget();
	if (!Best)
	{
		return false;
	}

	SetTarget(Best);
	return true;
}

void ULockOnComponent::ClearLockOn()
{
	SetTarget(nullptr);
}

void ULockOnComponent::HandleLookInput(const FVector2D& LookInput)
{
	if (bResettingCamera && !LookInput.IsNearlyZero(0.1f))
	{
		bResettingCamera = false;
		UpdateTickState();
	}

	if (!IsLockedOn() || SwitchCooldownRemaining > 0.f)
	{
		return;
	}

	SwitchInputAccumulator += LookInput.X;

	if (FMath::Abs(SwitchInputAccumulator) >= SwitchInputThreshold)
	{
		const float SwitchDirection = FMath::Sign(SwitchInputAccumulator);
		SwitchInputAccumulator = 0.f;
		SwitchCooldownRemaining = SwitchCooldown;

		if (ULockOnTargetComponent* NewTarget = FindSwitchTarget(SwitchDirection))
		{
			SetTarget(NewTarget);
		}
	}
}

// ============================================================
// State
// ============================================================

void ULockOnComponent::SetTarget(ULockOnTargetComponent* NewTarget)
{
	if (CurrentTarget.Get() == NewTarget && bLockActive == (NewTarget != nullptr))
	{
		return;
	}

	const bool bWasLocked = bLockActive;

	CurrentTarget = NewTarget;
	bLockActive = NewTarget != nullptr;
	TimeWithoutLineOfSight = 0.f;
	SwitchInputAccumulator = 0.f;
	bResettingCamera = false;

	if (bLockActive != bWasLocked)
	{
		ApplyLockedMovementSettings(bLockActive);
	}

	UpdateTickState();
	OnTargetChanged.Broadcast(NewTarget);
}

void ULockOnComponent::ApplyLockedMovementSettings(bool bLocked)
{
	UCharacterMovementComponent* MoveComp = OwnerCharacter ? OwnerCharacter->GetCharacterMovement() : nullptr;
	if (!MoveComp)
	{
		return;
	}

	if (bLocked)
	{
		bSavedOrientRotationToMovement = MoveComp->bOrientRotationToMovement;
		bSavedUseControllerDesiredRotation = MoveComp->bUseControllerDesiredRotation;
		MoveComp->bOrientRotationToMovement = false;
		MoveComp->bUseControllerDesiredRotation = false;
	}
	else
	{
		MoveComp->bOrientRotationToMovement = bSavedOrientRotationToMovement;
		MoveComp->bUseControllerDesiredRotation = bSavedUseControllerDesiredRotation;
	}
}

void ULockOnComponent::UpdateTickState()
{
	SetComponentTickEnabled(bLockActive || bResettingCamera);
}

// ============================================================
// Tick
// ============================================================

void ULockOnComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (SwitchCooldownRemaining > 0.f)
	{
		SwitchCooldownRemaining -= DeltaTime;
	}

	if (bLockActive)
	{
		UpdateLockedOn(DeltaTime);
	}
	else if (bResettingCamera)
	{
		UpdateCameraReset(DeltaTime);
	}
}

void ULockOnComponent::UpdateLockedOn(float DeltaTime)
{
	ULockOnTargetComponent* Target = CurrentTarget.Get();
	const AActor* Owner = GetOwner();

	bool bLost = !Owner || !IsTargetUsable(Target)
		|| FVector::Dist(Owner->GetActorLocation(), Target->GetLockOnLocation()) > BreakDistance;

	if (!bLost && bRequireLineOfSight)
	{
		TimeWithoutLineOfSight = HasLineOfSight(Target) ? 0.f : TimeWithoutLineOfSight + DeltaTime;
		bLost = TimeWithoutLineOfSight > LostSightBreakTime;
	}

	if (bLost)
	{
		ULockOnTargetComponent* Next = bAutoRetargetOnTargetLost ? FindBestTarget(Target) : nullptr;
		SetTarget(Next);
		return;
	}

	SwitchInputAccumulator = FMath::FInterpTo(SwitchInputAccumulator, 0.f, DeltaTime, SwitchInputDecaySpeed);

	const FVector TargetLocation = Target->GetLockOnLocation();
	UpdateFacing(DeltaTime, TargetLocation);
	UpdateCamera(DeltaTime, TargetLocation);

	if (bDrawDebug)
	{
		DrawDebugSphere(GetWorld(), TargetLocation, 25.f, 12, FColor::Red, false, -1.f, 0, 2.f);
	}
}

void ULockOnComponent::UpdateFacing(float DeltaTime, const FVector& TargetLocation)
{
	if (!OwnerCharacter)
	{
		return;
	}

	const UCombatComponent* Combat = OwnerCombat.Get();
	const float Rate = (Combat && Combat->IsBusy()) ? BusyRotationRate : FacingRotationRate;
	if (Rate <= 0.f)
	{
		return;
	}

	const FVector Offset2D = FVector(TargetLocation - OwnerCharacter->GetActorLocation()) * FVector(1.f, 1.f, 0.f);
	if (Offset2D.Size() < FacingMinDistance)
	{
		return; // Basically on top of each other: direction is meaningless
	}

	const FVector ToTarget = Offset2D.GetSafeNormal();

	FRotator NewRotation = OwnerCharacter->GetActorRotation();
	NewRotation.Yaw = FMath::FixedTurn(NewRotation.Yaw, ToTarget.Rotation().Yaw, Rate * DeltaTime);
	NewRotation.Pitch = 0.f;
	NewRotation.Roll = 0.f;
	OwnerCharacter->SetActorRotation(NewRotation);
}

void ULockOnComponent::UpdateCamera(float DeltaTime, const FVector& TargetLocation)
{
	AController* Controller = GetOwnerController();
	if (!Controller || !Controller->IsLocalController() || !OwnerCharacter)
	{
		return;
	}

	// Close-range damping: at very short distances, small target movements cause huge
	// direction changes. Fade tracking out instead of whipping the camera.
	const float Distance2D = FVector::Dist2D(OwnerCharacter->GetActorLocation(), TargetLocation);
	const float MaxRange = FMath::Max(CloseRangeMaxDistance, CloseRangeMinDistance + 1.f);
	const float TrackingStrength = FMath::GetMappedRangeValueClamped(
		FVector2D(CloseRangeMinDistance, MaxRange), FVector2D(0.f, 1.f), Distance2D);

	if (TrackingStrength <= KINDA_SMALL_NUMBER)
	{
		return; // Hold the camera still
	}

	const FVector Pivot = OwnerCharacter->GetActorLocation() + FVector(0.f, 0.f, CameraPivotHeight);

	FRotator Desired = (TargetLocation - Pivot).Rotation();
	Desired.Pitch = FMath::Clamp(FRotator::NormalizeAxis(Desired.Pitch + CameraPitchOffset), MinCameraPitch, MaxCameraPitch);
	Desired.Roll = 0.f;

	Controller->SetControlRotation(FMath::RInterpTo(
		Controller->GetControlRotation(), Desired, DeltaTime, CameraInterpSpeed * TrackingStrength));
}

// ============================================================
// Camera reset
// ============================================================

void ULockOnComponent::StartCameraReset()
{
	if (!OwnerCharacter || !GetOwnerController())
	{
		return;
	}

	CameraResetYaw = OwnerCharacter->GetActorRotation().Yaw;
	bResettingCamera = true;
	UpdateTickState();
}

void ULockOnComponent::UpdateCameraReset(float DeltaTime)
{
	AController* Controller = GetOwnerController();
	if (!Controller)
	{
		bResettingCamera = false;
		UpdateTickState();
		return;
	}

	const FRotator Desired(CameraResetPitch, CameraResetYaw, 0.f);
	const FRotator NewRotation = FMath::RInterpTo(Controller->GetControlRotation(), Desired, DeltaTime, CameraResetSpeed);
	Controller->SetControlRotation(NewRotation);

	if (NewRotation.Equals(Desired, 1.f))
	{
		bResettingCamera = false;
		UpdateTickState();
	}
}

// ============================================================
// Target search
// ============================================================

bool ULockOnComponent::IsTargetUsable(const ULockOnTargetComponent* Target) const
{
	return IsValid(Target)
		&& Target->CanBeTargeted()
		&& IsValid(Target->GetOwner())
		&& Target->GetOwner() != GetOwner();
}

bool ULockOnComponent::HasLineOfSight(const ULockOnTargetComponent* Target) const
{
	UWorld* World = GetWorld();
	if (!World || !Target)
	{
		return false;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	GetViewPoint(ViewLocation, ViewRotation);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(LockOnLineOfSight), false, GetOwner());
	Params.AddIgnoredActor(Target->GetOwner());

	FHitResult Hit;
	return !World->LineTraceSingleByChannel(Hit, ViewLocation, Target->GetLockOnLocation(), ECC_Visibility, Params);
}

void ULockOnComponent::GatherCandidates(TArray<ULockOnTargetComponent*>& OutCandidates) const
{
	UWorld* World = GetWorld();
	const AActor* Owner = GetOwner();
	if (!World || !Owner)
	{
		return;
	}

	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(LockOnSearch), false, Owner);

	World->OverlapMultiByObjectType(Overlaps, Owner->GetActorLocation(), FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(LockOnRange), Params);

	TSet<const AActor*> Visited;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		const AActor* Actor = Overlap.GetActor();
		if (!Actor || Visited.Contains(Actor))
		{
			continue;
		}
		Visited.Add(Actor);

		TInlineComponentArray<ULockOnTargetComponent*> TargetComponents(Actor);
		for (ULockOnTargetComponent* TargetComponent : TargetComponents)
		{
			if (IsTargetUsable(TargetComponent))
			{
				OutCandidates.Add(TargetComponent);
			}
		}
	}
}

ULockOnTargetComponent* ULockOnComponent::FindBestTarget(const ULockOnTargetComponent* Exclude) const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return nullptr;
	}

	TArray<ULockOnTargetComponent*> Candidates;
	GatherCandidates(Candidates);

	FVector ViewLocation;
	FRotator ViewRotation;
	GetViewPoint(ViewLocation, ViewRotation);
	const FVector ViewDir = ViewRotation.Vector().GetSafeNormal2D();

	ULockOnTargetComponent* Best = nullptr;
	float BestScore = TNumericLimits<float>::Max();

	for (ULockOnTargetComponent* Candidate : Candidates)
	{
		if (Candidate == Exclude)
		{
			continue;
		}

		const FVector CandidateLocation = Candidate->GetLockOnLocation();
		const float Distance = FVector::Dist(Owner->GetActorLocation(), CandidateLocation);
		if (Distance > LockOnRange)
		{
			continue;
		}

		const FVector ToCandidate = (CandidateLocation - ViewLocation).GetSafeNormal2D();
		const float Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(ViewDir, ToCandidate), -1.f, 1.f)));
		if (Angle > LockOnMaxAngle)
		{
			continue;
		}

		if (bRequireLineOfSight && !HasLineOfSight(Candidate))
		{
			continue;
		}

		const float Score = Angle + (Distance / LockOnRange) * DistanceWeight;
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = Candidate;
		}
	}

	return Best;
}

ULockOnTargetComponent* ULockOnComponent::FindSwitchTarget(float SwitchDirection) const
{
	const ULockOnTargetComponent* Current = CurrentTarget.Get();
	const AActor* Owner = GetOwner();
	if (!Current || !Owner)
	{
		return nullptr;
	}

	TArray<ULockOnTargetComponent*> Candidates;
	GatherCandidates(Candidates);

	FVector ViewLocation;
	FRotator ViewRotation;
	GetViewPoint(ViewLocation, ViewRotation);

	const float CurrentYaw = (Current->GetLockOnLocation() - ViewLocation).Rotation().Yaw;

	ULockOnTargetComponent* Best = nullptr;
	float BestDelta = TNumericLimits<float>::Max();

	for (ULockOnTargetComponent* Candidate : Candidates)
	{
		if (Candidate == Current)
		{
			continue;
		}

		if (FVector::Dist(Owner->GetActorLocation(), Candidate->GetLockOnLocation()) > LockOnRange)
		{
			continue;
		}

		const float CandidateYaw = (Candidate->GetLockOnLocation() - ViewLocation).Rotation().Yaw;
		const float Delta = FMath::FindDeltaAngleDegrees(CurrentYaw, CandidateYaw);

		if (Delta * SwitchDirection <= 0.f || FMath::Abs(Delta) > SwitchMaxAngle)
		{
			continue;
		}

		if (bRequireLineOfSight && !HasLineOfSight(Candidate))
		{
			continue;
		}

		if (FMath::Abs(Delta) < BestDelta)
		{
			BestDelta = FMath::Abs(Delta);
			Best = Candidate;
		}
	}

	return Best;
}
