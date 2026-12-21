// Fill out your copyright notice in the Description page of Project Settings.

#include "PlayerAnimInstance.h"
#include "LockOnComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

void UPlayerAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	CacheOwner();
}

void UPlayerAnimInstance::CacheOwner()
{
	OwnerCharacter = Cast<ACharacter>(TryGetPawnOwner());
	MovementComponent = OwnerCharacter ? OwnerCharacter->GetCharacterMovement() : nullptr;
	LockOnComponent = OwnerCharacter ? OwnerCharacter->FindComponentByClass<ULockOnComponent>() : nullptr;
}

void UPlayerAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	if (!OwnerCharacter || !MovementComponent)
	{
		CacheOwner();
		if (!OwnerCharacter || !MovementComponent)
		{
			return; // Editor preview, no pawn
		}
	}

	Velocity = MovementComponent->Velocity;
	GroundSpeed = Velocity.Size2D();
	bIsFalling = MovementComponent->IsFalling();

	// Players need input to count as moving; AI-driven pawns have no input acceleration
	const bool bHasAcceleration = !MovementComponent->GetCurrentAcceleration().IsNearlyZero();
	bShouldMove = GroundSpeed > MoveThreshold && (bHasAcceleration || !OwnerCharacter->IsPlayerControlled());

	bIsLockedOn = LockOnComponent && LockOnComponent->IsLockedOn();

	if (!bIsLockedOn)
	{
		Direction = 0.f; // Free movement: character faces its movement, always "forward"
	}
	else if (GroundSpeed > MoveThreshold)
	{
		const FVector LocalVelocity = OwnerCharacter->GetActorRotation().UnrotateVector(Velocity);
		Direction = FMath::RadiansToDegrees(FMath::Atan2(LocalVelocity.Y, LocalVelocity.X));
	}
	// Locked on and stopped: keep the last direction so the blend to idle is smooth
}
