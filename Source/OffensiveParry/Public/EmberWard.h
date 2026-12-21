// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EmberWard.generated.h"

class USceneComponent;
class USphereComponent;
class UStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UNiagaraSystem;
class UNiagaraComponent;
class USoundBase;
class UAudioComponent;
class ACharacter;
class AEnemyBoss;
class UHealthComponent;
class AEmberWard;

/** Lifecycle of the arena barrier. */
UENUM(BlueprintType)
enum class EEmberWardState : uint8
{
	Dormant   UMETA(DisplayName = "Dormant"),
	Rising    UMETA(DisplayName = "Rising"),
	Sealed    UMETA(DisplayName = "Sealed"),
	Releasing UMETA(DisplayName = "Releasing"),
	Released  UMETA(DisplayName = "Released")
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEmberWardEvent, AEmberWard*, Ward);

/** A fighter sealed inside the ward (plain C++ data, not reflected). */
struct FEmberWardOccupant
{
	TWeakObjectPtr<ACharacter> Character;
	bool bIsPlayer = false;
	bool bContained = false;
	double LastRippleTime = -1.0e6;
};

/**
 * The Ember Ward: boss arena barrier and fight flow.
 * - Dormant until the player walks within the fight start radius.
 * - Rises as an ember hemisphere, seals the player (and the boss once it is inside) for the whole fight.
 * - Containment is done in code after movement each frame (reliable with root motion, snaps and cinematics);
 *   the dome itself has no collision, so the camera and navigation are unaffected.
 * - Touching the wall sends an ember ripple and a soft push back inside.
 * - Crumbles shortly after the boss dies. Player death reloads the level, which resets the ward.
 * Broadcasts fight events for the HUD (Stage 2) and the music (Stage 4).
 */
UCLASS()
class OFFENSIVEPARRY_API AEmberWard : public AActor
{
	GENERATED_BODY()

public:
	AEmberWard();

	virtual void Tick(float DeltaSeconds) override;
	virtual void OnConstruction(const FTransform& Transform) override;

	// Starts the fight now (normally triggered automatically when the player walks in)
	UFUNCTION(BlueprintCallable, Category = "Ember Ward")
	void StartFight();

	// Crumbles the ward now (normally triggered automatically after the boss dies)
	UFUNCTION(BlueprintCallable, Category = "Ember Ward")
	void ReleaseWard();

	UFUNCTION(BlueprintPure, Category = "Ember Ward")
	EEmberWardState GetWardState() const { return WardState; }

	// True from the moment the ward starts rising until it starts releasing
	UFUNCTION(BlueprintPure, Category = "Ember Ward")
	bool IsFightActive() const { return WardState == EEmberWardState::Rising || WardState == EEmberWardState::Sealed; }

	UFUNCTION(BlueprintPure, Category = "Ember Ward")
	AEnemyBoss* GetBoss() const { return Boss.Get(); }

	UFUNCTION(BlueprintPure, Category = "Ember Ward")
	float GetArenaRadius() const { return ArenaRadius; }

	UFUNCTION(BlueprintPure, Category = "Ember Ward")
	FVector GetArenaCenter() const { return GetActorLocation(); }

	// Moves a location inside the arena wall, keeping Margin from it (Z unchanged)
	UFUNCTION(BlueprintPure, Category = "Ember Ward")
	FVector ClampLocationToArena(const FVector& Location, float Margin) const;

	// ---------- Events ----------

	// The player walked in: the ward starts rising (HUD boss bar, music, name reveal hook in here)
	UPROPERTY(BlueprintAssignable, Category = "Ember Ward|Events")
	FOnEmberWardEvent OnFightStarted;

	// The ward finished rising
	UPROPERTY(BlueprintAssignable, Category = "Ember Ward|Events")
	FOnEmberWardEvent OnWardSealed;

	// The boss died while the ward was up (victory)
	UPROPERTY(BlueprintAssignable, Category = "Ember Ward|Events")
	FOnEmberWardEvent OnFightWon;

	// The ward finished crumbling; the arena is open
	UPROPERTY(BlueprintAssignable, Category = "Ember Ward|Events")
	FOnEmberWardEvent OnWardReleased;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ---------- Components ----------

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ember Ward|Components")
	TObjectPtr<USceneComponent> Root;

	// The visible hemisphere (engine sphere, center on the ground, lower half underground). No collision.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ember Ward|Components")
	TObjectPtr<UStaticMeshComponent> DomeMesh;

	// Editor-only wireframe of the arena wall
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ember Ward|Components")
	TObjectPtr<USphereComponent> ArenaBoundsPreview;

	// Editor-only wireframe of the fight start radius
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ember Ward|Components")
	TObjectPtr<USphereComponent> StartBoundsPreview;

	// ---------- Arena ----------

	// Radius of the arena wall (center to wall)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Arena", meta = (ClampMin = "300"))
	float ArenaRadius = 1500.f;

	// The fight starts when the player is this close to the center (always kept inside the wall)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Arena", meta = (ClampMin = "100"))
	float FightStartRadius = 1200.f;

	// Dome height relative to the radius (1 = full hemisphere, lower = flatter dome)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Arena", meta = (ClampMin = "0.2", ClampMax = "1"))
	float DomeHeightScale = 0.75f;

	// The boss of this arena (empty = the nearest boss in the level is used)
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Ember Ward|Arena")
	TObjectPtr<AEnemyBoss> Boss = nullptr;

	// Also seal the boss (once it is inside the wall)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Arena")
	bool bContainBoss = true;

	// How often the fight start radius is checked while dormant (seconds)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Arena", meta = (ClampMin = "0.02"))
	float TriggerCheckInterval = 0.1f;

	// ---------- Timing ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Timing", meta = (ClampMin = "0.1"))
	float RiseDuration = 2.f;

	// Delay after the boss dies before the ward crumbles (lets the deathblow / death play out)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Timing", meta = (ClampMin = "0"))
	float ReleaseDelay = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Timing", meta = (ClampMin = "0.1"))
	float ReleaseDuration = 2.f;

	// ---------- Containment ----------

	// Extra gap kept between a fighter's capsule and the wall
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Containment", meta = (ClampMin = "0"))
	float ContainmentPadding = 10.f;

	// Inward nudge given to the player on each wall touch (0 = none)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Containment", meta = (ClampMin = "0"))
	float PushBackSpeed = 250.f;

	// Minimum seconds between two ripples from the same fighter
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Containment", meta = (ClampMin = "0.05"))
	float RippleCooldown = 0.35f;

	// ---------- Visuals ----------

	// Translucent, two-sided ember material. Empty = the dome mesh stays hidden (containment still works).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Visuals")
	TObjectPtr<UMaterialInterface> DomeMaterial = nullptr;

	// Optional scalar parameter (0..1) driven while rising / releasing
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Visuals")
	FName RevealParameterName = TEXT("Reveal");

	// Optional scalar parameter driving the glow strength
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Visuals")
	FName IntensityParameterName = TEXT("Intensity");

	// Glow while forming / crumbling
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Visuals", meta = (ClampMin = "0"))
	float ActiveIntensity = 1.f;

	// Glow during the fight (faint heat shimmer)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Visuals", meta = (ClampMin = "0"))
	float SealedIntensity = 0.15f;

	// Extra glow flash on each wall touch
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Visuals", meta = (ClampMin = "0"))
	float ContactFlashIntensity = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Visuals", meta = (ClampMin = "0.05"))
	float ContactFlashDecayTime = 0.4f;

	// ---------- Effects (built in the effects stage) ----------

	// Ember ring rising from the ground when the fight starts (spawned at the center)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Effects")
	TObjectPtr<UNiagaraSystem> RiseEffect = nullptr;

	// Looping shimmer attached to the ward while sealed
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Effects")
	TObjectPtr<UNiagaraSystem> SealedLoopEffect = nullptr;

	// Ripple at the contact point (X axis faces into the arena)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Effects")
	TObjectPtr<UNiagaraSystem> RippleEffect = nullptr;

	// Embers crumbling away when the ward releases (spawned at the center)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Effects")
	TObjectPtr<UNiagaraSystem> ReleaseEffect = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Effects")
	FVector EffectScale = FVector(1.f);

	// ---------- Audio (filled in the audio stage) ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Audio")
	TObjectPtr<USoundBase> SealSound = nullptr;

	// Looping hum while sealed
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Audio")
	TObjectPtr<USoundBase> SealedLoopSound = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Audio")
	TObjectPtr<USoundBase> RippleSound = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Audio")
	TObjectPtr<USoundBase> ReleaseSound = nullptr;

	// ---------- Name Reveal (debug text until the HUD stage) ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Name Reveal")
	bool bShowNameReveal = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Name Reveal", meta = (ClampMin = "0"))
	float NameRevealDelay = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Name Reveal", meta = (ClampMin = "0.5"))
	float NameRevealDuration = 4.f;

	// ---------- Debug ----------

	// Draws the arena wall and fight start radius during play
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ember Ward|Debug")
	bool bDrawDebugInGame = false;

private:
	void CheckFightStart();
	void EnterSealed();
	void FinishRelease();
	void ApplyContainment();
	void AddOccupant(ACharacter* Character, bool bIsPlayer);
	void UpdateDomeShape(float RevealAlpha);
	void UpdateDomeGlow(float DeltaSeconds);
	void ShowNameReveal();
	void RefreshPreviewBounds();
	void DrawDebugBounds(float LifeTime) const;
	float GetEffectiveStartRadius() const;
	float GetRevealAlpha() const;

	UFUNCTION()
	void OnBossDefeated(UHealthComponent* Health, AActor* DamageInstigator);

	UPROPERTY(VisibleInstanceOnly, Category = "Ember Ward|Debug")
	EEmberWardState WardState = EEmberWardState::Dormant;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> DomeMaterialInstance;

	UPROPERTY()
	TObjectPtr<UNiagaraComponent> SealedLoopComponent;

	UPROPERTY()
	TObjectPtr<UAudioComponent> SealedLoopAudio;

	TArray<FEmberWardOccupant> Occupants;

	float StateElapsed = 0.f;
	float ContactFlash = 0.f;

	FTimerHandle TriggerTimerHandle;
	FTimerHandle NameRevealTimerHandle;
	FTimerHandle ReleaseTimerHandle;
};
