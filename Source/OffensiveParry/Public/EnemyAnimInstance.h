// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "EnemyAnimInstance.generated.h"

class ACharacter;
class UCharacterMovementComponent;

/**
 * Anim instance for AI characters.
 * Exposes speed, direction (for strafe blend spaces) and lock-on state.
 */
UCLASS()
class OFFENSIVEPARRY_API UEnemyAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

protected:
	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	TObjectPtr<ACharacter> OwnerCharacter;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	TObjectPtr<UCharacterMovementComponent> MovementComponent;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	FVector Velocity = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	float GroundSpeed = 0.f;

	// Movement direction relative to facing: 0 = forward, 90 = right, -90 = left, +-180 = back
	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	float Direction = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	bool bShouldMove = false;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	bool bIsFalling = false;

	// True while the character faces its target instead of its movement (lock-on / strafing)
	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	bool bIsLockedOn = false;

	// Minimum ground speed to count as moving
	UPROPERTY(EditDefaultsOnly, Category = "Locomotion", meta = (ClampMin = "0"))
	float MoveThreshold = 3.f;

private:
	void CacheOwner();
};
