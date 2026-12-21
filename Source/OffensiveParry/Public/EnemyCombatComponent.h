// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "CombatComponent.h"
#include "Animation/AnimInstance.h"
#include "EnemyCombatComponent.generated.h"

class ACharacter;
class UNiagaraSystem;
class USoundBase;

/** Boss fight phase. */
UENUM(BlueprintType)
enum class EBossPhase : uint8
{
	Phase1 UMETA(DisplayName = "Phase 1"),
	Phase2 UMETA(DisplayName = "Phase 2")
};

/** Where the boss is in a takedown. */
UENUM(BlueprintType)
enum class ETakedownPhase : uint8
{
	None      UMETA(DisplayName = "None"),
	Takedown  UMETA(DisplayName = "Takedown"),
	GettingUp UMETA(DisplayName = "Getting Up")
};

/** Which takedown is being performed. */
UENUM(BlueprintType)
enum class ETakedownType : uint8
{
	Front          UMETA(DisplayName = "Posture Break Front"),
	Back           UMETA(DisplayName = "Posture Break Back"),
	Stealth        UMETA(DisplayName = "Stealth Attack"),
	DeathblowFront UMETA(DisplayName = "Deathblow Front"),
	DeathblowBack  UMETA(DisplayName = "Deathblow Back")
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnBossPhaseChanged, EBossPhase, NewPhase);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnPostureChanged, float, CurrentPosture, float, MaxPosture);

/** Enemy attack: base attack data + AI selection rules + posture. */
USTRUCT(BlueprintType)
struct FEnemyAttack : public FCombatAttack
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AI", meta = (ClampMin = "0"))
	float MinRange = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AI", meta = (ClampMin = "0"))
	float MaxRange = 300.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AI", meta = (ClampMin = "0"))
	float SelectionWeight = 1.f;

	// Posture this enemy takes when this attack is Offensive Parried (phase 2). Heavy attacks = more.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Posture", meta = (ClampMin = "0"))
	float PostureDamage = 22.f;
};

/**
 * Enemy combat: AI-chosen attacks, getting Offensive Parried (stagger / posture),
 * blocking (guard, impacts, phase 2 full guard that turns posture hits into posture damage),
 * boss phases, takedowns (posture break front / back, stealth attack from behind) with get-ups,
 * the grabber side of grabs (hold timer, squeezes, slam on a failed struggle),
 * and the defeat: final stun (deathblow window) -> deathblow front / back, or death on timeout.
 */
UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class OFFENSIVEPARRY_API UEnemyCombatComponent : public UCombatComponent
{
	GENERATED_BODY()

public:
	UEnemyCombatComponent();

	// ---------- Attacks ----------

	UFUNCTION(BlueprintCallable, Category = "Combat|AI")
	int32 ChooseAttack(float DistanceToTarget) const;

	UFUNCTION(BlueprintCallable, Category = "Combat|AI")
	bool PerformAttack(int32 AttackIndex);

	// ---------- Phases ----------

	UFUNCTION(BlueprintCallable, Category = "Combat|Phase")
	void SetBossPhase(EBossPhase NewPhase);

	UFUNCTION(BlueprintPure, Category = "Combat|Phase")
	EBossPhase GetBossPhase() const { return BossPhase; }

	UFUNCTION(BlueprintPure, Category = "Combat|Phase")
	bool IsPhase2() const { return BossPhase == EBossPhase::Phase2; }

	// ---------- Posture ----------

	UFUNCTION(BlueprintPure, Category = "Combat|Posture")
	float GetPosture() const { return CurrentPosture; }

	UFUNCTION(BlueprintPure, Category = "Combat|Posture")
	float GetMaxPosture() const { return MaxPosture; }

	UFUNCTION(BlueprintPure, Category = "Combat|Posture")
	float GetPostureNormalized() const { return MaxPosture > 0.f ? FMath::Clamp(CurrentPosture / MaxPosture, 0.f, 1.f) : 0.f; }

	UFUNCTION(BlueprintPure, Category = "Combat|Posture")
	bool IsPostureBroken() const { return bPostureBroken; }

	// ---------- Takedowns (victim side) ----------

	// True while posture is broken and a front / back takedown can start
	UFUNCTION(BlueprintPure, Category = "Combat|Takedown")
	bool CanBeTakenDown() const;

	// True while this enemy's back is turned to Attacker and a stealth attack is allowed
	UFUNCTION(BlueprintPure, Category = "Combat|Stealth Attack")
	bool CanBeStealthAttacked(const AActor* Attacker) const;

	// Plays the matching victim montage (both sides stay invulnerable), then the matching get-up (none for deathblows)
	bool BeginTakedownVictim(UCombatComponent* Attacker, ETakedownType Type, float PlayRate);

	UFUNCTION(BlueprintPure, Category = "Combat|Takedown")
	bool IsInTakedown() const { return TakedownPhase != ETakedownPhase::None; }

	UFUNCTION(BlueprintPure, Category = "Combat|Takedown")
	ETakedownPhase GetTakedownPhase() const { return TakedownPhase; }

	static bool IsDeathblowType(ETakedownType Type)
	{
		return Type == ETakedownType::DeathblowFront || Type == ETakedownType::DeathblowBack;
	}

	// ---------- Defeat (final stun + deathblow) ----------

	// Called by the boss when the lethal blow is intercepted. False = could not start (boss dies normally).
	bool StartFinalStun(AActor* DamageInstigator);

	UFUNCTION(BlueprintPure, Category = "Combat|Defeat")
	bool IsInFinalStun() const { return bFinalStunActive; }

	// True while the final stun is running and a deathblow can start
	UFUNCTION(BlueprintPure, Category = "Combat|Defeat")
	bool CanBeDeathblowed() const;

	// Seconds left before the boss dies on its own (0 when not in the final stun)
	UFUNCTION(BlueprintPure, Category = "Combat|Defeat")
	float GetFinalStunTimeRemaining() const;

	// ---------- Blocking ----------

	UFUNCTION(BlueprintPure, Category = "Combat|Block")
	bool WantsToBlock() const { return bWantsToBlock; }

	UFUNCTION(BlueprintCallable, Category = "Combat|Block")
	bool StartBlocking();

	UFUNCTION(BlueprintCallable, Category = "Combat|Block")
	void StopBlocking();

	// ---------- Grab ----------

	UFUNCTION(BlueprintPure, Category = "Combat|Grab")
	bool CanGrabTarget(const AActor* Target) const;

	UFUNCTION(BlueprintCallable, Category = "Combat|Grab")
	bool TryGrab(AActor* Target);

	// True when the victim failed to struggle free and the slam is coming
	UFUNCTION(BlueprintPure, Category = "Combat|Grab")
	bool IsGrabSlamPending() const { return bGrabSlamPending; }

	// ---------- Events ----------

	// Fired when one of this enemy's attacks gets Offensive Parried (payload = parried attack name)
	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatActionEvent OnParried;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatActionEvent OnPostureBroken;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnPostureChanged OnPostureChanged;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnBossPhaseChanged OnBossPhaseChanged;

	// Payload: "Front", "Back", "Stealth", "DeathblowFront" or "DeathblowBack"
	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatActionEvent OnTakenDown;

	// Payload: "FinalStun". The deathblow window is open.
	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatActionEvent OnFinalStunStarted;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual bool TryParryHit(const FCombatHitInfo& HitInfo) override;
	virtual bool TryBlockHit(const FCombatHitInfo& HitInfo) override;
	virtual void OnActionEnded(ECombatState EndedState, FName ActionName, bool bInterrupted) override;
	virtual void OnHitResolved(const FCombatHitInfo& HitInfo, ECombatHitResult Result, AActor* OtherActor, bool bOwnerWasAttacker) override;
	virtual void OnGrabHoldStarted() override;
	virtual void OnGrabReleaseStarted(bool bSelfInitiated) override;

	// ---------- Attacks ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Attacks", meta = (TitleProperty = "AttackName"))
	TArray<FEnemyAttack> Attacks;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Attacks")
	bool bAvoidRepeatingAttack = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Attacks")
	bool bCanAttackInAir = false;

	// ---------- Parried ----------

	// Played at random when an attack is Offensive Parried (never the same one twice in a row)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Parried")
	TArray<TObjectPtr<UAnimMontage>> StaggerMontages;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Parried", meta = (ClampMin = "0.1"))
	float StaggerPlayRate = 1.f;

	// Damage dealt by the parrying strike itself (0 = the parry is a pure deflect)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Parried", meta = (ClampMin = "0"))
	float ParryStrikeDamageMultiplier = 0.f;

	// ---------- Phase 2 ----------

	// Phase 2: every hit is deflected unless posture is broken.
	// Posture hits (Counter Break) are absorbed as posture damage; other unblockable moves still land.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Phase 2")
	bool bReflexiveBlockInPhase2 = true;

	// Phase 2: parry staggers are cut to this length (seconds)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Phase 2", meta = (ClampMin = "0.1"))
	float Phase2StaggerDuration = 0.6f;

	// Phase 2: after a parry stagger the boss holds its guard this long
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Phase 2", meta = (ClampMin = "0"))
	float PostStaggerGuardDuration = 1.2f;

	// Phase 2: attack animation speed multiplier (aggression)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Phase 2", meta = (ClampMin = "0.5", ClampMax = "2"))
	float Phase2AttackSpeedMultiplier = 1.1f;

	// ---------- Posture ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Posture", meta = (ClampMin = "1"))
	float MaxPosture = 100.f;

	// Seconds after the last posture damage before recovery starts
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Posture", meta = (ClampMin = "0"))
	float PostureRecoveryDelay = 2.f;

	// Posture recovered per second at full health
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Posture", meta = (ClampMin = "0"))
	float PostureRecoveryPerSecond = 10.f;

	// Recovery speed multiplier at 0 HP (scales linearly with health)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Posture", meta = (ClampMin = "0", ClampMax = "1"))
	float LowHealthPostureRecoveryScale = 0.4f;

	// Loopable stun played on posture break (falls back to a looped stagger montage)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Posture")
	TObjectPtr<UAnimMontage> PostureBreakMontage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Posture", meta = (ClampMin = "0.5"))
	float PostureBreakDuration = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Posture", meta = (ClampMin = "0"))
	float PostureBreakBlendOutTime = 0.35f;

	// Damage multiplier for hits landed during a posture break
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Posture", meta = (ClampMin = "1"))
	float PostureBreakDamageMultiplier = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Posture")
	bool bShowPostureDebug = true;

	// ---------- Takedown (posture break victim) ----------

	// Played when grabbed from the front during a posture break (should end on the ground)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown")
	TObjectPtr<UAnimMontage> FrontTakedownVictimMontage = nullptr;

	// Played right after the front takedown (starts from its final pose on the ground)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown")
	TObjectPtr<UAnimMontage> FrontGetUpMontage = nullptr;

	// Played when grabbed from behind during a posture break (should end on the ground)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown")
	TObjectPtr<UAnimMontage> BackTakedownVictimMontage = nullptr;

	// Played right after the back takedown (starts from its final pose on the ground)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown")
	TObjectPtr<UAnimMontage> BackGetUpMontage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown", meta = (ClampMin = "0.1"))
	float GetUpPlayRate = 1.f;

	// ---------- Stealth Attack (victim) ----------

	// Played when the player stealth attacks from behind (should end on the ground)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Stealth Attack")
	TObjectPtr<UAnimMontage> StealthVictimMontage = nullptr;

	// Played right after the stealth attack (starts from its final pose on the ground)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Stealth Attack")
	TObjectPtr<UAnimMontage> StealthGetUpMontage = nullptr;

	// How far behind the boss the attacker must be (degrees from straight behind)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Stealth Attack", meta = (ClampMin = "1", ClampMax = "90"))
	float StealthAttackAngle = 60.f;

	// Seconds after a stealth attack before the boss can be stealth attacked again
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Stealth Attack", meta = (ClampMin = "0"))
	float StealthAttackCooldown = 8.f;

	// ---------- Defeat ----------

	// Loopable stun played after the lethal blow (first section loops). The boss is invulnerable.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Defeat")
	TObjectPtr<UAnimMontage> FinalStunMontage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Defeat", meta = (ClampMin = "0.1"))
	float FinalStunPlayRate = 1.f;

	// Deathblow window. When it runs out the boss dies on its own (normal death montage).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Defeat", meta = (ClampMin = "0.5"))
	float FinalStunDuration = 5.f;

	// Deathblow from the front (should end in a death pose; the pose is held)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Defeat")
	TObjectPtr<UAnimMontage> DeathblowFrontVictimMontage = nullptr;

	// Deathblow from behind (should end in a death pose; the pose is held)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Defeat")
	TObjectPtr<UAnimMontage> DeathblowBackVictimMontage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Defeat")
	bool bShowFinalStunDebug = true;

	// ---------- Block ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Block")
	TObjectPtr<UAnimMontage> BlockMontage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Block")
	TArray<TObjectPtr<UAnimMontage>> BlockImpactMontages;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Block", meta = (ClampMin = "1", ClampMax = "180"))
	float BlockAngle = 70.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Block", meta = (ClampMin = "0"))
	float BlockBlendOutTime = 0.15f;

	// ---------- Grab ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab")
	bool bCanGrab = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab")
	TObjectPtr<UAnimMontage> GrabStartMontage = nullptr;

	// Looping choke. Add "GrabImpact" Montage Notifies on the squeeze frames.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab")
	TObjectPtr<UAnimMontage> GrabHoldMontage = nullptr;

	// Played when the boss lets go after a failed struggle. Add a "GrabSlam" Montage Notify on the slam frame.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab")
	TObjectPtr<UAnimMontage> GrabReleaseMontage = nullptr;

	// Optional: played instead of the release when the victim breaks free (boss recoils)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab")
	TObjectPtr<UAnimMontage> GrabEscapedMontage = nullptr;

	// Seconds the victim has to break free once the hold loop starts (0 = hold until they escape)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab", meta = (ClampMin = "0"))
	float GrabHoldDuration = 3.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab", meta = (ClampMin = "0"))
	float GrabRange = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab", meta = (ClampMin = "1", ClampMax = "180"))
	float GrabFacingAngle = 45.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab", meta = (ClampMin = "1", ClampMax = "180"))
	float GrabBehindAngle = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab", meta = (ClampMin = "0"))
	float GrabCooldown = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab|Alignment")
	float GrabVictimForwardOffset = 55.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab|Alignment")
	float GrabVictimSideOffset = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab|Alignment")
	float GrabVictimYawOffset = 0.f;

	// ---------- Grab Damage ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab|Damage")
	FName GrabImpactNotifyName = TEXT("GrabImpact");

	// Damage per squeeze (each GrabImpact notify on the hold loop)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab|Damage", meta = (ClampMin = "0"))
	float GrabSqueezeDamage = 8.f;

	// False = squeezes leave the victim at 1 HP minimum (only the slam can kill)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab|Damage")
	bool bGrabSqueezeCanKill = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab|Damage")
	FName GrabSlamNotifyName = TEXT("GrabSlam");

	// Damage of the final slam after a failed struggle (can kill)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab|Damage", meta = (ClampMin = "0"))
	float GrabSlamDamage = 35.f;

	// ---------- Grab Feedback ----------

	// Victim bone / socket where grab effects spawn (falls back to the victim's location)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab|Feedback")
	FName GrabEffectVictimSocket = TEXT("neck_01");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab|Feedback")
	TObjectPtr<UNiagaraSystem> GrabSqueezeEffect = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab|Feedback")
	TObjectPtr<USoundBase> GrabSqueezeSound = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab|Feedback")
	TObjectPtr<UNiagaraSystem> GrabSlamEffect = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab|Feedback")
	TObjectPtr<USoundBase> GrabSlamSound = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab|Feedback")
	FVector GrabEffectScale = FVector(1.f);

private:
	// Parry / stagger
	bool PlayStaggerMontage();
	void CutStaggerShort();
	void StartPostStaggerGuard();
	void EndPostStaggerGuard();

	// Posture
	void AddPosture(float Amount);
	void StartPostureBreak();
	void OnPostureBreakTimerElapsed();
	void EndPostureBreak();
	void StartPostureRecovery();
	void TickPostureRecovery();
	void ShowPostureDebug() const;
	void ClearPostureDebug() const;

	// Takedowns
	UAnimMontage* GetVictimMontage(ETakedownType Type) const;
	UAnimMontage* GetGetUpMontage(ETakedownType Type) const;

	// Defeat
	void OnFinalStunTimerElapsed();
	void FinishDefeat();

	// Block / grab
	void PlayBlockStance();
	void PlayBlockImpact();
	void AlignForGrab(ACharacter* Victim);

	// Grab damage / feedback
	void OnGrabHoldTimerElapsed();
	void ApplyGrabSqueeze();
	void ApplyGrabSlam();
	void PlayGrabEffect(UNiagaraSystem* Effect, USoundBase* Sound) const;
	bool IsGrabVictimAlive() const;
	void BindGrabNotifies(bool bBind);
	void ResetGrabState();

	UFUNCTION()
	void OnGrabMontageNotify(FName NotifyName, const FBranchingPointNotifyPayload& BranchingPointPayload);

	bool IsOwnerDead() const;

	UPROPERTY()
	TObjectPtr<UAnimMontage> LastStaggerMontage;

	UPROPERTY(VisibleInstanceOnly, Category = "Combat|Debug")
	EBossPhase BossPhase = EBossPhase::Phase1;

	UPROPERTY(VisibleInstanceOnly, Category = "Combat|Debug")
	float CurrentPosture = 0.f;

	UPROPERTY(VisibleInstanceOnly, Category = "Combat|Debug")
	bool bPostureBroken = false;

	UPROPERTY(VisibleInstanceOnly, Category = "Combat|Debug")
	ETakedownPhase TakedownPhase = ETakedownPhase::None;

	UPROPERTY(VisibleInstanceOnly, Category = "Combat|Debug")
	ETakedownType ActiveTakedownType = ETakedownType::Front;

	UPROPERTY(VisibleInstanceOnly, Category = "Combat|Debug")
	bool bGrabSlamPending = false;

	UPROPERTY(VisibleInstanceOnly, Category = "Combat|Debug")
	bool bFinalStunActive = false;

	int32 LastAttackIndex = INDEX_NONE;
	float CurrentAttackPostureDamage = 0.f;
	bool bWantsToBlock = false;
	bool bStaggerCutShort = false;
	bool bGrabSlamApplied = false;
	double LastGrabEndTime = -1.0e6;
	double LastPostureDamageTime = -1.0e6;
	double LastStealthAttackTime = -1.0e6;

	TWeakObjectPtr<UCombatComponent> GrabVictim;
	TWeakObjectPtr<UAnimInstance> GrabNotifyAnimInstance;

	// Who gets credit for the boss's death (lethal blow / deathblow)
	TWeakObjectPtr<AActor> DefeatInstigator;

	FTimerHandle StaggerCutTimerHandle;
	FTimerHandle GuardHoldTimerHandle;
	FTimerHandle PostureBreakTimerHandle;
	FTimerHandle PostureRecoveryTimerHandle;
	FTimerHandle GrabHoldTimerHandle;
	FTimerHandle FinalStunTimerHandle;
};
