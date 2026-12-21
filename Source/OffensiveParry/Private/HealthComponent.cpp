// Fill out your copyright notice in the Description page of Project Settings.

#include "HealthComponent.h"
#include "GameFramework/Actor.h"
#include "Engine/Engine.h"

namespace
{
	constexpr float LethalHoldHealth = 1.f;
}

UHealthComponent::UHealthComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UHealthComponent::BeginPlay()
{
	Super::BeginPlay();

	CurrentHealth = MaxHealth;
	bIsDead = false;
	bLethalDamagePrevented = false;
	ShowDebugHealth();
}

float UHealthComponent::ApplyDamage(float Amount, AActor* DamageInstigator)
{
	// Held at 1 HP: only Kill() can finish the owner
	if (bIsDead || bLethalDamagePrevented || Amount <= 0.f)
	{
		return 0.f;
	}

	const float OldHealth = CurrentHealth;
	float NewHealth = FMath::Clamp(CurrentHealth - Amount, 0.f, MaxHealth);

	bool bPrevented = false;
	if (NewHealth <= 0.f && bInterceptLethalDamage)
	{
		NewHealth = FMath::Min(OldHealth, LethalHoldHealth);
		bLethalDamagePrevented = true;
		bPrevented = true;
	}

	CurrentHealth = NewHealth;

	if (CurrentHealth <= 0.f)
	{
		bIsDead = true;
	}

	ShowDebugHealth();

	// Listeners react before OnHealthChanged (e.g. the boss flags its defeat so the phase check ignores this blow)
	if (bPrevented)
	{
		OnLethalDamagePrevented.Broadcast(this, DamageInstigator);

		// A listener may have finished the owner with Kill() (which already broadcast everything)
		if (bIsDead)
		{
			return OldHealth;
		}
	}

	OnHealthChanged.Broadcast(this, OldHealth, CurrentHealth, DamageInstigator);

	if (bIsDead)
	{
		OnDeath.Broadcast(this, DamageInstigator);
	}

	return OldHealth - CurrentHealth;
}

void UHealthComponent::Kill(AActor* DamageInstigator)
{
	if (bIsDead)
	{
		return;
	}

	const float OldHealth = CurrentHealth;
	CurrentHealth = 0.f;
	bIsDead = true;
	bLethalDamagePrevented = false;

	ShowDebugHealth();
	OnHealthChanged.Broadcast(this, OldHealth, CurrentHealth, DamageInstigator);
	OnDeath.Broadcast(this, DamageInstigator);
}

void UHealthComponent::ResetHealth()
{
	const float OldHealth = CurrentHealth;
	CurrentHealth = MaxHealth;
	bIsDead = false;
	bLethalDamagePrevented = false;

	ShowDebugHealth();
	OnHealthChanged.Broadcast(this, OldHealth, CurrentHealth, nullptr);
}

void UHealthComponent::ShowDebugHealth() const
{
	if (!bShowDebugHealth || !GEngine)
	{
		return;
	}

	const FString Name = DebugName.IsEmpty() ? GetNameSafe(GetOwner()) : DebugName;

	FString Text;
	FColor Color = FColor::Green;

	if (bIsDead)
	{
		Text = FString::Printf(TEXT("%s  HP 0 / %.0f  (DEAD)"), *Name, MaxHealth);
		Color = FColor::Red;
	}
	else if (bLethalDamagePrevented)
	{
		Text = FString::Printf(TEXT("%s  HP %.0f / %.0f  (FINAL STUN)"), *Name, CurrentHealth, MaxHealth);
		Color = FColor::Orange;
	}
	else
	{
		Text = FString::Printf(TEXT("%s  HP %.0f / %.0f"), *Name, CurrentHealth, MaxHealth);
	}

	const uint64 Key = 50000ull + static_cast<uint64>(GetUniqueID());
	GEngine->AddOnScreenDebugMessage(Key, 1000.f, Color, Text);
}
