// Fill out your copyright notice in the Description page of Project Settings.

#include "EnemyAnimInstance.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

void UEnemyAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	CacheOwner();
}

void UEnemyAnimInstance::CacheOwner()
{
	OwnerCharacter = Cast<ACharacter>(TryGetPawnOwner());
	MovementComponent = OwnerCharacter ? OwnerCharacter->GetCharacterMovement() : nullptr;
}

void UEnemyAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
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

	// AI has no input acceleration, so speed alone decides movement
	bShouldMove = GroundSpeed > MoveThreshold;

	// Locked on = rotating toward the controller (focus), not toward movement
	bIsLockedOn = MovementComponent->bUseControllerDesiredRotation && !MovementComponent->bOrientRotationToMovement;

	// Keep the last direction when stopping, so the blend to idle doesn't snap
	if (bShouldMove)
	{
		const FVector LocalVelocity = OwnerCharacter->GetActorRotation().UnrotateVector(Velocity);
		Direction = FMath::RadiansToDegrees(FMath::Atan2(LocalVelocity.Y, LocalVelocity.X));
	}
}
