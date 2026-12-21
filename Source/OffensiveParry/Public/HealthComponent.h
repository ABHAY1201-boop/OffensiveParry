// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "HealthComponent.generated.h"

class UHealthComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FOnHealthChanged, UHealthComponent*, HealthComponent, float, OldHealth, float, NewHealth, AActor*, DamageInstigator);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnHealthDepleted, UHealthComponent*, HealthComponent, AActor*, DamageInstigator);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnLethalDamagePrevented, UHealthComponent*, HealthComponent, AActor*, DamageInstigator);

/**
 * Health for any combatant. Applies damage, reports changes, and fires OnDeath once at zero.
 * Optionally intercepts the lethal blow (holds at 1 HP) so the owner can run a defeat sequence,
 * then dies through Kill().
 * Shows an on-screen debug readout until the real UI exists.
 */
UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class OFFENSIVEPARRY_API UHealthComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHealthComponent();

	// Returns the damage actually applied
	UFUNCTION(BlueprintCallable, Category = "Health")
	float ApplyDamage(float Amount, AActor* DamageInstigator);

	// Forced death (deathblow, defeat timeout). Ignores lethal interception.
	UFUNCTION(BlueprintCallable, Category = "Health")
	void Kill(AActor* DamageInstigator);

	UFUNCTION(BlueprintCallable, Category = "Health")
	void ResetHealth();

	// True = a blow that would kill holds health at 1 HP and fires OnLethalDamagePrevented instead
	UFUNCTION(BlueprintCallable, Category = "Health")
	void SetInterceptLethalDamage(bool bIntercept) { bInterceptLethalDamage = bIntercept; }

	UFUNCTION(BlueprintPure, Category = "Health")
	float GetHealth() const { return CurrentHealth; }

	UFUNCTION(BlueprintPure, Category = "Health")
	float GetMaxHealth() const { return MaxHealth; }

	UFUNCTION(BlueprintPure, Category = "Health")
	float GetHealthPercent() const { return MaxHealth > 0.f ? CurrentHealth / MaxHealth : 0.f; }

	UFUNCTION(BlueprintPure, Category = "Health")
	bool IsDead() const { return bIsDead; }

	// True while held at 1 HP after an intercepted lethal blow (further damage is ignored)
	UFUNCTION(BlueprintPure, Category = "Health")
	bool IsLethalDamagePrevented() const { return bLethalDamagePrevented; }

	UPROPERTY(BlueprintAssignable, Category = "Health|Events")
	FOnHealthChanged OnHealthChanged;

	UPROPERTY(BlueprintAssignable, Category = "Health|Events")
	FOnHealthDepleted OnDeath;

	// Fired BEFORE OnHealthChanged when a lethal blow is intercepted
	UPROPERTY(BlueprintAssignable, Category = "Health|Events")
	FOnLethalDamagePrevented OnLethalDamagePrevented;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Health", meta = (ClampMin = "1"))
	float MaxHealth = 100.f;

	// A blow that would kill holds at 1 HP instead (the boss enables this for its final stun)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Health")
	bool bInterceptLethalDamage = false;

	// Name shown in the debug readout (empty = actor name)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Health|Debug")
	FString DebugName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Health|Debug")
	bool bShowDebugHealth = true;

private:
	void ShowDebugHealth() const;

	UPROPERTY(VisibleInstanceOnly, Category = "Health|Debug")
	float CurrentHealth = 0.f;

	bool bIsDead = false;
	bool bLethalDamagePrevented = false;
};
