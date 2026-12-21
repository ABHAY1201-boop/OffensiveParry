// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CombatComponent.generated.h"

class UAnimMontage;
class UAnimInstance;
class ACharacter;
class UHealthComponent;

/** What a combat component is currently doing. */
UENUM(BlueprintType)
enum class ECombatState : uint8
{
	Idle            UMETA(DisplayName = "Idle"),
	Attacking       UMETA(DisplayName = "Attacking"),
	CounterBreaking UMETA(DisplayName = "Counter Breaking"),
	Blocking        UMETA(DisplayName = "Blocking"),
	BlockImpact     UMETA(DisplayName = "Block Impact"),
	HitReact        UMETA(DisplayName = "Hit React"),
	Grabbing        UMETA(DisplayName = "Grabbing"),
	Grabbed         UMETA(DisplayName = "Grabbed"),
	Cinematic       UMETA(DisplayName = "Cinematic"),
	Dead            UMETA(DisplayName = "Dead"),
	Staggered       UMETA(DisplayName = "Staggered")
};

/** Phase of a paired grab (same on both sides). */
UENUM(BlueprintType)
enum class EGrabPhase : uint8
{
	None    UMETA(DisplayName = "None"),
	Start   UMETA(DisplayName = "Start"),
	Hold    UMETA(DisplayName = "Hold"),
	Release UMETA(DisplayName = "Release")
};

/** Outcome of an incoming hit. */
UENUM(BlueprintType)
enum class ECombatHitResult : uint8
{
	Evaded  UMETA(DisplayName = "Evaded"),
	Blocked UMETA(DisplayName = "Blocked"),
	Hit     UMETA(DisplayName = "Hit"),
	Parried UMETA(DisplayName = "Parried")
};

/** Base attack data shared by every character. Player and enemy attacks extend this. */
USTRUCT(BlueprintType)
struct FCombatAttack
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack")
	FName AttackName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack")
	TObjectPtr<UAnimMontage> Montage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack", meta = (ClampMin = "0.1"))
	float PlayRate = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack", meta = (ClampMin = "0"))
	float Damage = 10.f;
};

/** Everything a defender needs to know about an incoming hit. */
USTRUCT(BlueprintType)
struct FCombatHitInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Hit")
	TObjectPtr<AActor> Attacker = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Hit")
	FName ActionName = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "Hit")
	float Damage = 0.f;

	// Posture this hit deals to a guarding defender (e.g. Counter Break against the phase 2 guard)
	UPROPERTY(BlueprintReadOnly, Category = "Hit")
	float PostureDamage = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Hit")
	FVector HitLocation = FVector::ZeroVector;

	// Attacker's socket that struck (the Attack Window socket: fist, foot, axe...)
	UPROPERTY(BlueprintReadOnly, Category = "Hit")
	FName AttackSocket = NAME_None;

	// The defender decides what this means in TryBlockHit (normally: ignores guards)
	UPROPERTY(BlueprintReadOnly, Category = "Hit")
	bool bUnblockable = false;

	// This strike can Offensive Parry an attack whose Parry Window is open
	UPROPERTY(BlueprintReadOnly, Category = "Hit")
	bool bCanParry = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCombatActionEvent, FName, ActionName);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCombatHitReceived, const FCombatHitInfo&, HitInfo, ECombatHitResult, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCombatHitDealt, AActor*, Target, ECombatHitResult, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCombatGrabEvent, AActor*, Partner);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCombatHitWindowEvent, FName, SocketName);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCombatParryWindowChanged, bool, bOpen);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FOnCombatHitResolved, const FCombatHitInfo&, HitInfo, ECombatHitResult, Result,
	AActor*, OtherActor, bool, bOwnerWasAttacker);

/**
 * Abstract combat base shared by the player and enemies.
 * Montage playback and state, hit detection (body-shape hits) and resolution
 * (evade / parry / block / hit), damage, hit reactions, stagger, death,
 * a paired grab engine (Start -> Hold loop -> Release) with grab damage, and cinematic playback.
 * Parrying and blocking are added by child classes through TryParryHit() / TryBlockHit().
 */
UCLASS(Abstract, ClassGroup = (Combat))
class OFFENSIVEPARRY_API UCombatComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCombatComponent();

	// ---------- State ----------

	UFUNCTION(BlueprintPure, Category = "Combat")
	ECombatState GetCombatState() const { return CombatState; }

	UFUNCTION(BlueprintPure, Category = "Combat")
	bool IsIdle() const { return CombatState == ECombatState::Idle; }

	UFUNCTION(BlueprintPure, Category = "Combat")
	bool IsBusy() const { return CombatState != ECombatState::Idle; }

	UFUNCTION(BlueprintPure, Category = "Combat")
	bool IsAttacking() const { return CombatState == ECombatState::Attacking; }

	UFUNCTION(BlueprintPure, Category = "Combat")
	bool IsBlocking() const { return CombatState == ECombatState::Blocking || CombatState == ECombatState::BlockImpact; }

	UFUNCTION(BlueprintPure, Category = "Combat")
	bool IsStaggered() const { return CombatState == ECombatState::Staggered; }

	UFUNCTION(BlueprintPure, Category = "Combat")
	bool IsDead() const { return CombatState == ECombatState::Dead; }

	UFUNCTION(BlueprintPure, Category = "Combat")
	bool IsInvulnerable() const { return bIsInvulnerable; }

	UFUNCTION(BlueprintCallable, Category = "Combat")
	void SetInvulnerable(bool bNewInvulnerable) { bIsInvulnerable = bNewInvulnerable; }

	// ---------- Parry Window ----------

	UFUNCTION(BlueprintPure, Category = "Combat|Parry")
	bool IsParryWindowOpen() const { return bParryWindowOpen; }

	// Called by the Parry Window notify. Only opens while attacking.
	void SetParryWindowOpen(bool bOpen);

	// ---------- Cinematic ----------

	UFUNCTION(BlueprintPure, Category = "Combat|Cinematic")
	bool IsInCinematic() const { return CombatState == ECombatState::Cinematic; }

	UFUNCTION(BlueprintCallable, Category = "Combat|Cinematic")
	bool PlayCinematicMontage(UAnimMontage* Montage, float PlayRate = 1.f);

	UFUNCTION(BlueprintCallable, Category = "Combat|Cinematic")
	void StopCinematic(float BlendOutTime = 0.25f);

	// ---------- Grab ----------

	UFUNCTION(BlueprintPure, Category = "Combat|Grab")
	bool IsInGrab() const { return CombatState == ECombatState::Grabbing || CombatState == ECombatState::Grabbed; }

	UFUNCTION(BlueprintPure, Category = "Combat|Grab")
	bool IsGrabbed() const { return CombatState == ECombatState::Grabbed; }

	UFUNCTION(BlueprintPure, Category = "Combat|Grab")
	EGrabPhase GetGrabPhase() const { return GrabPhase; }

	virtual bool CanBeGrabbed() const { return false; }
	virtual bool BeginGrabbedBy(UCombatComponent* Grabber) { return false; }

	void NotifyGrabPartnerReleased(UCombatComponent* Partner);

	// Grab damage (squeeze / slam). Bypasses hit resolution: grabs can't be evaded, parried or blocked.
	// bCanKill = false leaves the victim at 1 HP minimum.
	void ReceiveGrabDamage(float Damage, bool bFinalBlow, bool bCanKill, AActor* DamageInstigator);

	// ---------- Hits ----------

	UFUNCTION(BlueprintCallable, Category = "Combat|Hit")
	ECombatHitResult ReceiveHit(const FCombatHitInfo& HitInfo);

	void BeginHitWindow(FName SocketName, float TraceRadius);
	void UpdateHitWindow();
	void EndHitWindow();

	UFUNCTION(BlueprintPure, Category = "Combat|Hit")
	bool IsHitWindowActive() const { return bHitWindowActive; }

	// ---------- Events ----------

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatActionEvent OnAttackStarted;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatActionEvent OnAttackEnded;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatHitReceived OnHitReceived;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatHitDealt OnHitDealt;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatGrabEvent OnGrabStarted;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatGrabEvent OnGrabEnded;

	// An Attack Window opened on this socket (FX: attach a trail)
	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatHitWindowEvent OnHitWindowStarted;

	// The Attack Window on this socket closed (FX: release the trail)
	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatHitWindowEvent OnHitWindowEnded;

	// The Parry Window opened or closed (FX: parry glint). Fires only on real changes.
	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatParryWindowChanged OnParryWindowChanged;

	// Every resolved hit this owner takes part in, as attacker or defender (FX / audio)
	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatHitResolved OnHitResolvedEvent;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ---------- For child classes ----------

	bool StartAttack(const FCombatAttack& Attack, bool bLoopFirstSection);

	bool PlayActionMontage(UAnimMontage* Montage, float PlayRate, ECombatState NewState,
		FName ActionName, float Damage, bool bLoopFirstSection);

	bool SwitchActionMontage(UAnimMontage* Montage, float PlayRate, bool bLoopFirstSection);

	void InterruptCurrentAction();
	void SetCurrentMontageLooping(bool bLoop);
	void StopCurrentMontage(float BlendOutTime);
	void SetCurrentActionUnblockable(bool bUnblockable) { bCurrentActionUnblockable = bUnblockable; }
	void SetCurrentActionCanParry(bool bCanParry) { bCurrentActionCanParry = bCanParry; }
	void SetCurrentActionPostureDamage(float PostureDamage) { CurrentActionPostureDamage = FMath::Max(0.f, PostureDamage); }
	FName GetCurrentActionName() const { return CurrentActionName; }

	bool BeginGrabAction(UCombatComponent* Partner, ECombatState GrabState,
		UAnimMontage* StartMontage, UAnimMontage* HoldMontage, UAnimMontage* ReleaseMontage);

	void BeginGrabRelease(bool bNotifyPartner);

	// Overrides the release montage of the current grab (call from OnGrabReleaseStarted)
	void SetGrabReleaseMontage(UAnimMontage* Montage) { ActiveGrabReleaseMontage = Montage; }

	UCombatComponent* GetGrabPartner() const { return GrabPartner.Get(); }
	UHealthComponent* GetOwnerHealth() const { return OwnerHealth.Get(); }

	UAnimInstance* GetOwnerAnimInstance() const;
	ACharacter* GetOwnerCharacter() const { return OwnerCharacter; }
	bool IsOwnerFalling() const;
	bool IsInFront(const AActor* Other, float MaxAngleDegrees) const;

	// Random valid montage, avoiding Exclude when there is another choice
	static UAnimMontage* PickRandomMontage(const TArray<TObjectPtr<UAnimMontage>>& Montages, const UAnimMontage* Exclude = nullptr);

	// Return true if the hit was Offensive Parried (child handles the reaction)
	virtual bool TryParryHit(const FCombatHitInfo& HitInfo) { return false; }

	// Return true if the hit was blocked. Called for every non-parried hit:
	// the child decides how HitInfo.bUnblockable and HitInfo.PostureDamage are treated.
	virtual bool TryBlockHit(const FCombatHitInfo& HitInfo) { return false; }

	virtual void OnActionEnded(ECombatState EndedState, FName ActionName, bool bInterrupted) {}

	// Called for every resolved hit this owner takes part in (as attacker or defender)
	virtual void OnHitResolved(const FCombatHitInfo& HitInfo, ECombatHitResult Result, AActor* OtherActor, bool bOwnerWasAttacker) {}

	// ---------- Grab hooks ----------

	// The grab moved from its start montage into the hold loop
	virtual void OnGrabHoldStarted() {}

	// The release is starting. bSelfInitiated = this side ended the grab (escape / grabber let go),
	// false = the partner ended it. Call SetGrabReleaseMontage here to pick a different release clip.
	virtual void OnGrabReleaseStarted(bool bSelfInitiated) {}

	// Grab damage was applied to this owner (feedback hook)
	virtual void OnGrabDamageReceived(float Damage, bool bFinalBlow, AActor* DamageInstigator) {}

	// ---------- Hit React ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Hit React")
	TArray<TObjectPtr<UAnimMontage>> HitReactMontages;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Hit React")
	bool bHitReactInterruptsAttacks = true;

	// ---------- Death ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Death")
	TArray<TObjectPtr<UAnimMontage>> DeathMontages;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Death")
	bool bRagdollIfNoDeathMontage = true;

	// Dying during a cinematic (e.g. a finishing takedown) lets the clip play out and holds its final pose
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Death")
	bool bHoldPoseOnCinematicDeath = true;

	// ---------- Hit Detection ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Hit Detection")
	bool bUseBodyShapeHits = true;

	// ---------- Debug ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Debug")
	bool bDrawHitTraces = false;

private:
	UFUNCTION()
	void HandleOwnerDeath(UHealthComponent* Health, AActor* DamageInstigator);

	bool TryHoldCinematicDeathPose();
	void FreezeDeathPose();
	void EnableRagdoll();

	void OnMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, int32 ActionId);
	void FinishAction(bool bInterrupted);
	void PlayHitReact();

	void BindBlendOut(UAnimInstance* AnimInstance, UAnimMontage* Montage);
	void ApplyLoop(UAnimInstance* AnimInstance, UAnimMontage* Montage, bool bLoopFirstSection);

	// Single place that opens / closes the parry window (broadcasts OnParryWindowChanged on real changes)
	void SetParryWindowState(bool bOpen);

	void CleanupGrab();
	void SetMovementLocked(bool bLocked);
	void SetPawnCollisionIgnored(bool bIgnore);

	static bool CanUseBodyShapeHits(const AActor* Target);

	UPROPERTY()
	TObjectPtr<ACharacter> OwnerCharacter;

	UPROPERTY()
	TObjectPtr<UAnimMontage> CurrentMontage;

	UPROPERTY()
	TArray<TObjectPtr<AActor>> HitActorsThisWindow;

	UPROPERTY()
	TObjectPtr<UAnimMontage> ActiveGrabHoldMontage;

	UPROPERTY()
	TObjectPtr<UAnimMontage> ActiveGrabReleaseMontage;

	UPROPERTY()
	TObjectPtr<UAnimMontage> LastHitReactMontage;

	UPROPERTY()
	TObjectPtr<UAnimMontage> LastDeathMontage;

	UPROPERTY(VisibleInstanceOnly, Category = "Combat|Debug")
	ECombatState CombatState = ECombatState::Idle;

	UPROPERTY(VisibleInstanceOnly, Category = "Combat|Debug")
	EGrabPhase GrabPhase = EGrabPhase::None;

	UPROPERTY(VisibleInstanceOnly, Category = "Combat|Debug")
	bool bIsInvulnerable = false;

	UPROPERTY(VisibleInstanceOnly, Category = "Combat|Debug")
	bool bParryWindowOpen = false;

	TWeakObjectPtr<UHealthComponent> OwnerHealth;

	FName CurrentActionName = NAME_None;
	float CurrentActionDamage = 0.f;
	float CurrentActionPostureDamage = 0.f;
	bool bCurrentActionUnblockable = false;
	bool bCurrentActionCanParry = false;
	FName LoopSectionName = NAME_None;

	int32 CurrentActionId = 0;
	int32 ActionIdCounter = 0;

	bool bHitWindowActive = false;
	FName HitTraceSocket = NAME_None;
	float HitTraceRadius = 25.f;
	FVector LastHitTraceLocation = FVector::ZeroVector;

	TWeakObjectPtr<UCombatComponent> GrabPartner;
	bool bMovementLocked = false;
	bool bPawnCollisionIgnored = false;
	TEnumAsByte<ECollisionResponse> SavedPawnResponse = ECR_Block;

	FTimerHandle DeathPoseTimerHandle;
};
