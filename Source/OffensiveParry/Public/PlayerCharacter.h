// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "InputActionValue.h"
#include "PlayerCharacter.generated.h"

class UInputMappingContext;
class UInputAction;
class UCameraComponent;
class USpringArmComponent;
class UPlayerCombatComponent;
class ULockOnComponent;
class ULockOnTargetComponent;
class UHealthComponent;
struct FInputActionInstance;

UCLASS()
class OFFENSIVEPARRY_API APlayerCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	APlayerCharacter();

	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

	ULockOnComponent* GetLockOnComponent() const { return LockOnComponent.Get(); }
	UHealthComponent* GetHealthComponent() const { return HealthComponent.Get(); }

protected:
	virtual void BeginPlay() override;

	// ---------- Components ----------

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat")
	TObjectPtr<UPlayerCombatComponent> CombatComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat")
	TObjectPtr<ULockOnComponent> LockOnComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat")
	TObjectPtr<UHealthComponent> HealthComponent;

	// ---------- Input ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputMappingContext> DefaultMappingContext;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputAction> JumpAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputAction> RunAction;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputAction> LockOnAction;

	// ---------- Movement ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0"))
	float WalkSpeed = 400.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0"))
	float RunSpeed = 800.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement|Lock On", meta = (ClampMin = "0"))
	float LockedOnWalkSpeed = 400.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Movement|Lock On", meta = (ClampMin = "0"))
	float LockedOnRunSpeed = 800.f;

	// ---------- Input handlers ----------

	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void StartRun();
	void StopRun();
	void StartJump();
	void ToggleLockOn();

	void OnCombatPrimaryStarted(const FInputActionInstance& Instance);
	void OnCombatPrimaryCompleted(const FInputActionInstance& Instance);
	void OnCombatModifierStarted(const FInputActionInstance& Instance);
	void OnCombatModifierCompleted(const FInputActionInstance& Instance);

private:
	UFUNCTION()
	void OnLockOnTargetChanged(ULockOnTargetComponent* NewTarget);

	UFUNCTION()
	void OnHealthDepleted(UHealthComponent* Health, AActor* DamageInstigator);

	void UpdateMovementSpeed();
	bool IsCombatBusy() const;

	bool bIsRunning = false;
};
