// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "LockOnComponent.generated.h"

class ACharacter;
class AController;
class UCombatComponent;
class ULockOnTargetComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnLockOnTargetChanged, ULockOnTargetComponent*, NewTarget);

/**
 * Souls-style lock-on for the player.
 * Acquisition, target switching, break rules, character facing, camera tracking
 * (with close-range damping), and camera recenter when no target is found.
 */
UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class OFFENSIVEPARRY_API ULockOnComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	ULockOnComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// ---------- Commands ----------

	UFUNCTION(BlueprintCallable, Category = "Lock On")
	void ToggleLockOn();

	UFUNCTION(BlueprintCallable, Category = "Lock On")
	bool TryLockOn();

	UFUNCTION(BlueprintCallable, Category = "Lock On")
	void ClearLockOn();

	void HandleLookInput(const FVector2D& LookInput);

	// ---------- Queries ----------

	UFUNCTION(BlueprintPure, Category = "Lock On")
	bool IsLockedOn() const { return bLockActive && CurrentTarget.IsValid(); }

	UFUNCTION(BlueprintPure, Category = "Lock On")
	ULockOnTargetComponent* GetCurrentTarget() const { return CurrentTarget.Get(); }

	UFUNCTION(BlueprintPure, Category = "Lock On")
	AActor* GetTargetActor() const;

	UFUNCTION(BlueprintPure, Category = "Lock On")
	FVector GetLockOnLocation() const;

	// ---------- Events ----------

	UPROPERTY(BlueprintAssignable, Category = "Lock On|Events")
	FOnLockOnTargetChanged OnTargetChanged;

protected:
	virtual void BeginPlay() override;

	// ---------- Acquisition ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Acquisition", meta = (ClampMin = "100"))
	float LockOnRange = 2000.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Acquisition", meta = (ClampMin = "1", ClampMax = "180"))
	float LockOnMaxAngle = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Acquisition", meta = (ClampMin = "0"))
	float DistanceWeight = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Acquisition")
	bool bRequireLineOfSight = true;

	// ---------- Break ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Break", meta = (ClampMin = "100"))
	float BreakDistance = 2500.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Break", meta = (ClampMin = "0"))
	float LostSightBreakTime = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Break")
	bool bAutoRetargetOnTargetLost = true;

	// ---------- Switching ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Switching", meta = (ClampMin = "0.1"))
	float SwitchInputThreshold = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Switching", meta = (ClampMin = "0"))
	float SwitchInputDecaySpeed = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Switching", meta = (ClampMin = "0"))
	float SwitchCooldown = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Switching", meta = (ClampMin = "1", ClampMax = "180"))
	float SwitchMaxAngle = 90.f;

	// ---------- Facing ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Facing", meta = (ClampMin = "0"))
	float FacingRotationRate = 720.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Facing", meta = (ClampMin = "0"))
	float BusyRotationRate = 180.f;

	// Don't turn toward the target when closer than this (prevents spinning when overlapping)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Facing", meta = (ClampMin = "0"))
	float FacingMinDistance = 60.f;

	// ---------- Camera ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Camera", meta = (ClampMin = "0.1"))
	float CameraInterpSpeed = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Camera")
	float CameraPivotHeight = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Camera")
	float CameraPitchOffset = -10.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Camera")
	float MinCameraPitch = -35.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Camera")
	float MaxCameraPitch = 10.f;

	// Camera tracking fades out below this distance to the target...
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Camera", meta = (ClampMin = "0"))
	float CloseRangeMaxDistance = 220.f;

	// ...and holds completely still below this distance (no whipping when very close)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Camera", meta = (ClampMin = "0"))
	float CloseRangeMinDistance = 80.f;

	// ---------- Camera Reset ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Camera Reset")
	bool bResetCameraWhenNoTarget = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Camera Reset", meta = (ClampMin = "0.1"))
	float CameraResetSpeed = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Camera Reset")
	float CameraResetPitch = -10.f;

	// ---------- Debug ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On|Debug")
	bool bDrawDebug = false;

private:
	void SetTarget(ULockOnTargetComponent* NewTarget);
	void ApplyLockedMovementSettings(bool bLocked);
	void UpdateTickState();

	void UpdateLockedOn(float DeltaTime);
	void UpdateFacing(float DeltaTime, const FVector& TargetLocation);
	void UpdateCamera(float DeltaTime, const FVector& TargetLocation);

	void StartCameraReset();
	void UpdateCameraReset(float DeltaTime);

	void GatherCandidates(TArray<ULockOnTargetComponent*>& OutCandidates) const;
	ULockOnTargetComponent* FindBestTarget(const ULockOnTargetComponent* Exclude = nullptr) const;
	ULockOnTargetComponent* FindSwitchTarget(float SwitchDirection) const;

	bool IsTargetUsable(const ULockOnTargetComponent* Target) const;
	bool HasLineOfSight(const ULockOnTargetComponent* Target) const;

	void GetViewPoint(FVector& OutLocation, FRotator& OutRotation) const;
	AController* GetOwnerController() const;

	UPROPERTY()
	TObjectPtr<ACharacter> OwnerCharacter;

	TWeakObjectPtr<UCombatComponent> OwnerCombat;
	TWeakObjectPtr<ULockOnTargetComponent> CurrentTarget;

	bool bLockActive = false;
	float TimeWithoutLineOfSight = 0.f;

	float SwitchInputAccumulator = 0.f;
	float SwitchCooldownRemaining = 0.f;

	bool bResettingCamera = false;
	float CameraResetYaw = 0.f;

	bool bSavedOrientRotationToMovement = true;
	bool bSavedUseControllerDesiredRotation = false;
};
