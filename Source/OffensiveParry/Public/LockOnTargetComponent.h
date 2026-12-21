// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "LockOnTargetComponent.generated.h"

/**
 * Marks a point on an actor that can be locked on to.
 * Attach it to a socket (e.g. spine_05) so the camera aims at the chest, not the feet.
 * An actor may have several of these (multi-part bosses).
 */
UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class OFFENSIVEPARRY_API ULockOnTargetComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	ULockOnTargetComponent();

	UFUNCTION(BlueprintPure, Category = "Lock On")
	bool CanBeTargeted() const { return bCanBeTargeted; }

	// Turn off when the owner dies, becomes untargetable, etc.
	UFUNCTION(BlueprintCallable, Category = "Lock On")
	void SetCanBeTargeted(bool bNewCanBeTargeted) { bCanBeTargeted = bNewCanBeTargeted; }

	UFUNCTION(BlueprintPure, Category = "Lock On")
	FVector GetLockOnLocation() const { return GetComponentLocation(); }

protected:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lock On")
	bool bCanBeTargeted = true;
};
