// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CombatComponent.h"
#include "CombatFXComponent.generated.h"

class UCombatFXProfile;
class UNiagaraComponent;
class UNiagaraSystem;
class UHealthComponent;
class UEnemyCombatComponent;
class AEnemyBoss;
class USkeletalMeshComponent;
class UCharacterMovementComponent;
class UAudioComponent;
struct FCombatFXEffect;
struct FCombatLimbFX;

/**
 * Plays a character's combat effects (and continuous footsteps) from its FX Profile.
 * Only listens, never changes gameplay. Add one to the player and one to the boss.
 */
UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class OFFENSIVEPARRY_API UCombatFXComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCombatFXComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UFUNCTION(BlueprintPure, Category = "Combat FX")
	UCombatFXProfile* GetProfile() const { return Profile; }

	// Plays one effect on this character (used by the Combat FX anim notify). Socket = bone on this mesh
	void PlayNotifyEffect(const FCombatFXEffect& Effect);

	// Spawns Niagara / sound / decal for one effect on any mesh (also works in the animation editor preview)
	static void SpawnEffectOnMesh(const UObject* WorldContext, USkeletalMeshComponent* Mesh, const FCombatFXEffect& Effect,
		const FVector& DefaultLocation, FName InColorParameterName, FName InScaleParameterName, float InDecalTraceDistance);

	// Sends Color and Scale to a Niagara component's User parameters
	static void ApplyEffectParameters(UNiagaraComponent* Component, const FLinearColor& Color, float Scale,
		FName InColorParameterName, FName InScaleParameterName);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// All of this character's effects
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat FX")
	TObjectPtr<UCombatFXProfile> Profile = nullptr;

	// Niagara User parameter receiving each effect's Color
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat FX|Parameters")
	FName ColorParameterName = TEXT("Color");

	// Niagara User parameter receiving each effect's Scale
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat FX|Parameters")
	FName ScaleParameterName = TEXT("Scale");

	// How far below a hit to look for the ground (decals)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat FX|Decals", meta = (ClampMin = "10"))
	float DecalTraceDistance = 300.f;

	// Seconds between checks that switch looping effects off (final stun ended, etc.)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat FX|Loops", meta = (ClampMin = "0.02"))
	float LoopCheckInterval = 0.1f;

private:
	// ---------- Event handlers ----------

	UFUNCTION()
	void HandleAttackStarted(FName ActionName);

	UFUNCTION()
	void HandleHitWindowStarted(FName SocketName);

	UFUNCTION()
	void HandleHitWindowEnded(FName SocketName);

	UFUNCTION()
	void HandleParryWindowChanged(bool bOpen);

	UFUNCTION()
	void HandleHitResolved(const FCombatHitInfo& HitInfo, ECombatHitResult Result, AActor* OtherActor, bool bOwnerWasAttacker);

	UFUNCTION()
	void HandlePostureBroken(FName ActionName);

	UFUNCTION()
	void HandleFinalStunStarted(FName ActionName);

	UFUNCTION()
	void HandleBossTitleChanged(const FText& NewTitle);

	UFUNCTION()
	void HandleDeath(UHealthComponent* DeadHealth, AActor* DamageInstigator);

	// ---------- Playback ----------

	void PlayEffect(const FCombatFXEffect& Effect, const FVector& DefaultLocation);
	void PlayEffects(const TArray<FCombatFXEffect>& Effects, const FVector& DefaultLocation);
	UNiagaraComponent* SpawnAttachedEffect(const FCombatFXEffect& Effect, FName FallbackSocket);
	static void SpawnDecalBelow(UWorld* World, const FCombatFXEffect& Effect, const FVector& Location,
		const AActor* IgnoredActor, float TraceDistance);

	// ---------- Trails / glint ----------

	void StartTrails(const FCombatLimbFX& Limb, FName WindowSocket);
	void StopTrails();
	void StartGlint(const FCombatLimbFX& Limb);
	void StopGlint();

	// ---------- Loops ----------

	void StartLoops(const TArray<FCombatFXEffect>& Effects, TArray<TObjectPtr<UNiagaraComponent>>& OutComponents);
	static void StopLoops(TArray<TObjectPtr<UNiagaraComponent>>& Components);
	void StartPhase2();
	void CheckLoops();
	void StopEverything();

	// ---------- Footsteps (continuous) ----------

	static constexpr uint8 FootstepNone = 0;
	static constexpr uint8 FootstepWalk = 1;
	static constexpr uint8 FootstepRun = 2;

	void UpdateFootsteps();
	void StartFootstepSound(uint8 Mode);
	void StopFootstepSound(uint8 Mode, bool bImmediate);
	UAudioComponent* GetFootstepAudio(uint8 Mode) const;

	// ---------- Helpers ----------

	USkeletalMeshComponent* GetOwnerMesh() const;
	FVector GetOwnerLocation() const;
	bool IsOwnerInPhase2() const;

	// ---------- State ----------

	TWeakObjectPtr<UCombatComponent> Combat;
	TWeakObjectPtr<UEnemyCombatComponent> EnemyCombat;
	TWeakObjectPtr<AEnemyBoss> Boss;
	TWeakObjectPtr<UHealthComponent> Health;
	TWeakObjectPtr<UCharacterMovementComponent> Movement;

	UPROPERTY()
	TArray<TObjectPtr<UNiagaraComponent>> ActiveTrails;

	UPROPERTY()
	TObjectPtr<UNiagaraComponent> ActiveGlint;

	UPROPERTY()
	TArray<TObjectPtr<UNiagaraComponent>> FinalStunLoops;

	UPROPERTY()
	TArray<TObjectPtr<UNiagaraComponent>> Phase2Loops;

	// Continuous footstep sounds (created once, reused)
	UPROPERTY()
	TObjectPtr<UAudioComponent> WalkAudio;

	UPROPERTY()
	TObjectPtr<UAudioComponent> RunAudio;

	// Attack name -> socket its strike used (lets the parry glint appear before the strike)
	TMap<FName, FName> LearnedAttackSockets;

	FName CurrentAttackName = NAME_None;
	FName CurrentWindowSocket = NAME_None;

	bool bFinalStunActive = false;
	bool bPhase2Active = false;
	bool bDead = false;

	uint8 CurrentFootstepMode = FootstepNone;

	FTimerHandle LoopCheckTimerHandle;
};
