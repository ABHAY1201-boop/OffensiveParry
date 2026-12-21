// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "CombatComponent.h"
#include "Animation/AnimInstance.h"
#include "PlayerCombatComponent.generated.h"

class UInputAction;
class UCameraShakeBase;
class USoundBase;
class UNiagaraSystem;
class UPostProcessComponent;
class UEnemyCombatComponent;
enum class ETakedownType : uint8;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnStruggleProgressChanged, float, NormalizedProgress);

/** Player attack: base attack data + chord input + hold-to-loop + Offensive Parry. */
USTRUCT(BlueprintType)
struct FPlayerAttack : public FCombatAttack
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputAction> PrimaryInput = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputAction> ModifierInput = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hold")
	bool bLoopWhileHeld = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hold", meta = (EditCondition = "bLoopWhileHeld"))
	bool bFinishSwingOnRelease = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hold", meta = (ClampMin = "0", EditCondition = "bLoopWhileHeld && !bFinishSwingOnRelease"))
	float ReleaseBlendOutTime = 0.1f;

	// This attack's strikes can Offensive Parry the boss during its Parry Window
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Offensive Parry")
	bool bCanOffensiveParry = true;
};

/** One takedown (the player's half of a paired animation): posture break front / back, stealth attack, or deathblow. */
USTRUCT(BlueprintType)
struct FPlayerTakedown
{
	GENERATED_BODY()

	// Player clip. Add "TakedownImpact" (or "DeathblowImpact" on deathblows) Montage Notifies on the impact frames.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Takedown")
	TObjectPtr<UAnimMontage> Montage = nullptr;

	// Also used for the boss's victim clip so both stay in sync
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Takedown", meta = (ClampMin = "0.1"))
	float PlayRate = 1.f;

	// Ignored by deathblows (they always kill)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Takedown", meta = (ClampMin = "0"))
	float Damage = 80.f;

	// Distance from the boss's center where the player is placed
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Takedown|Alignment")
	float AlignDistance = 100.f;

	// Sideways offset (positive = player's right)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Takedown|Alignment")
	float AlignSideOffset = 0.f;

	// Extra yaw applied to the player after facing the boss
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Takedown|Alignment")
	float AlignYawOffset = 0.f;
};

/**
 * Player combat: chorded attacks (hold-to-loop) that can Offensive Parry, Counter Break
 * (emergency backflip counter: cooldown, combo breaker, damage in phase 1 / posture in phase 2),
 * takedowns (posture break front / back, stealth attack from behind, deathblow front / back on the
 * boss's final stun), the victim side of grabs (mash to break free, squeeze / slam feedback,
 * red choke screen effect), and hit / parry feedback.
 */
UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class OFFENSIVEPARRY_API UPlayerCombatComponent : public UCombatComponent
{
	GENERATED_BODY()

public:
	UPlayerCombatComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// ---------- Input (called by the owning character) ----------

	void HandlePrimaryPressed(const UInputAction* PrimaryAction);
	void HandlePrimaryReleased(const UInputAction* PrimaryAction);
	void SetModifierHeld(const UInputAction* ModifierAction, bool bHeld);

	void GetInputActions(TArray<const UInputAction*>& OutPrimaryActions, TArray<const UInputAction*>& OutModifierActions) const;

	// ---------- Counter Break ----------

	UFUNCTION(BlueprintPure, Category = "Combat|Counter Break")
	bool IsCounterBreaking() const { return GetCombatState() == ECombatState::CounterBreaking; }

	UFUNCTION(BlueprintPure, Category = "Combat|Counter Break")
	bool IsCounterBreakReady() const;

	// Seconds until Counter Break can be used again (0 = ready)
	UFUNCTION(BlueprintPure, Category = "Combat|Counter Break")
	float GetCounterBreakCooldownRemaining() const;

	// 1 = just used, 0 = ready (for a cooldown bar)
	UFUNCTION(BlueprintPure, Category = "Combat|Counter Break")
	float GetCounterBreakCooldownNormalized() const;

	// ---------- Takedown ----------

	UFUNCTION(BlueprintPure, Category = "Combat|Takedown")
	bool IsPerformingTakedown() const { return bTakedownActive; }

	UFUNCTION(BlueprintPure, Category = "Combat|Deathblow")
	bool IsPerformingDeathblow() const { return bTakedownActive && bActiveTakedownIsDeathblow; }

	// ---------- HUD ----------

	// Context prompt for the HUD: Struggle while grabbed, otherwise the takedown / stealth attack /
	// deathblow the takedown key would perform right now. Returns false when there is no prompt.
	bool GetContextPrompt(FText& OutKeyLabel, FText& OutActionLabel, bool& bOutIsDeathblow) const;

	// ---------- Grab (victim side) ----------

	virtual bool CanBeGrabbed() const override;
	virtual bool BeginGrabbedBy(UCombatComponent* Grabber) override;

	UFUNCTION(BlueprintPure, Category = "Combat|Grab")
	float GetStruggleProgressNormalized() const;

	// Current strength of the red choke screen effect (0..1)
	UFUNCTION(BlueprintPure, Category = "Combat|Choke Effect")
	float GetChokeEffectStrength() const { return ChokeStrength; }

	// ---------- Events ----------

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatActionEvent OnCounterBreakStarted;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatActionEvent OnCounterBreakEnded;

	// Fired when the Counter Break cooldown finishes
	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatActionEvent OnCounterBreakReady;

	// Fired when Counter Break is pressed while still on cooldown (HUD sigil shake)
	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatActionEvent OnCounterBreakDenied;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnStruggleProgressChanged OnStruggleProgressChanged;

	// Fired when one of the player's strikes Offensive Parries an attack
	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatActionEvent OnOffensiveParry;

	// Payload: "Front", "Back", "Stealth", "DeathblowFront" or "DeathblowBack"
	UPROPERTY(BlueprintAssignable, Category = "Combat|Events")
	FOnCombatActionEvent OnTakedownStarted;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnActionEnded(ECombatState EndedState, FName ActionName, bool bInterrupted) override;
	virtual void OnHitResolved(const FCombatHitInfo& HitInfo, ECombatHitResult Result, AActor* OtherActor, bool bOwnerWasAttacker) override;
	virtual void OnGrabReleaseStarted(bool bSelfInitiated) override;
	virtual void OnGrabDamageReceived(float Damage, bool bFinalBlow, AActor* DamageInstigator) override;

	// ---------- Attacks ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Attacks", meta = (TitleProperty = "AttackName"))
	TArray<FPlayerAttack> Attacks;

	// ---------- Counter Break (emergency counterattack) ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Counter Break")
	TObjectPtr<UInputAction> CounterBreakPrimaryInput = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Counter Break")
	TObjectPtr<UInputAction> CounterBreakModifierInput = nullptr;

	// Backflip + counter combo. Add one Attack Window per counter hit.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Counter Break")
	TObjectPtr<UAnimMontage> CounterBreakMontage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Counter Break", meta = (ClampMin = "0.1"))
	float CounterBreakPlayRate = 1.f;

	// Health damage per hit (lands through the boss's guard in phase 1)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Counter Break", meta = (ClampMin = "0"))
	float CounterBreakDamage = 15.f;

	// Posture per hit against the phase 2 guard (absorbed as posture instead of health damage)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Counter Break", meta = (ClampMin = "0"))
	float CounterBreakPostureDamage = 30.f;

	// Seconds before Counter Break can be used again (starts when it's used)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Counter Break", meta = (ClampMin = "0"))
	float CounterBreakCooldown = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Counter Break")
	bool bCounterBreakCanInterruptAttack = true;

	// Combo breaker: Counter Break can cancel the player's hit reactions
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Counter Break")
	bool bCounterBreakFromHitReact = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Counter Break")
	bool bInvulnerableDuringCounterBreak = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Counter Break")
	bool bCounterBreakIsUnblockable = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Counter Break")
	bool bShowCounterBreakDebug = true;

	// ---------- Takedown (posture break, stealth attack and deathblow share this input) ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown")
	TObjectPtr<UInputAction> TakedownInput = nullptr;

	// Posture break: used when standing in the boss's front half
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown")
	FPlayerTakedown FrontTakedown;

	// Posture break: used when standing in the boss's back half
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown")
	FPlayerTakedown BackTakedown;

	// Posture break: max distance to the boss (center to center)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown", meta = (ClampMin = "50"))
	float TakedownRange = 220.f;

	// Montage Notify name placed on the impact frames of every takedown clip (including the stealth attack)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown")
	FName TakedownImpactNotifyName = TEXT("TakedownImpact");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown", meta = (ClampMin = "0"))
	float TakedownShakeScale = 1.6f;

	// Real-time seconds
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown", meta = (ClampMin = "0"))
	float TakedownHitstopDuration = 0.15f;

	// Optional effect spawned on every TakedownImpact / DeathblowImpact
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown")
	TObjectPtr<UNiagaraSystem> TakedownImpactEffect = nullptr;

	// Optional sound played on every TakedownImpact / DeathblowImpact
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown")
	TObjectPtr<USoundBase> TakedownImpactSound = nullptr;

	// Player bone / socket where takedown effects spawn (falls back to the player's location)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown")
	FName TakedownEffectSocket = TEXT("hand_r");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown")
	FVector TakedownEffectScale = FVector(1.f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown")
	bool bShowTakedownPrompt = true;

	// Key name shown in the debug prompt and the HUD key-cap
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Takedown")
	FString TakedownPromptLabel = TEXT("F");

	// ---------- Stealth Attack ----------

	// Performed from behind whenever the boss's back is turned (always places the player behind)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Stealth Attack")
	FPlayerTakedown StealthAttack;

	// Max distance to the boss (center to center)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Stealth Attack", meta = (ClampMin = "50"))
	float StealthAttackRange = 150.f;

	// ---------- Deathblow (boss final stun) ----------

	// Used when standing in the boss's front half during its final stun (always kills, Damage is ignored)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Deathblow")
	FPlayerTakedown DeathblowFront;

	// Used when standing in the boss's back half during its final stun (always kills, Damage is ignored)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Deathblow")
	FPlayerTakedown DeathblowBack;

	// Max distance to the boss (center to center)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Deathblow", meta = (ClampMin = "50"))
	float DeathblowRange = 220.f;

	// Montage Notify name on the killing frame of the deathblow clips ("TakedownImpact" works too)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Deathblow")
	FName DeathblowImpactNotifyName = TEXT("DeathblowImpact");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Deathblow", meta = (ClampMin = "0"))
	float DeathblowShakeScale = 2.2f;

	// Real-time seconds
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Deathblow", meta = (ClampMin = "0"))
	float DeathblowHitstopDuration = 0.2f;

	// ---------- Grab (victim side) ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab")
	TObjectPtr<UInputAction> StruggleInput = nullptr;

	// Key name shown on the HUD key-cap while grabbed
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab")
	FString StrugglePromptLabel = TEXT("E");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab")
	TObjectPtr<UAnimMontage> GrabbedStartMontage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab")
	TObjectPtr<UAnimMontage> GrabbedHoldMontage = nullptr;

	// Played when breaking free (also used for the slam if Grab Slammed Montage is empty)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab")
	TObjectPtr<UAnimMontage> GrabEscapeMontage = nullptr;

	// Optional: played when the struggle fails and the boss slams the player (knockdown + get up)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab")
	TObjectPtr<UAnimMontage> GrabSlammedMontage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab", meta = (ClampMin = "1"))
	float RequiredStrugglePresses = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab", meta = (ClampMin = "0"))
	float StruggleDecayPerSecond = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab")
	bool bShowStruggleDebug = true;

	// ---------- Grab Feedback ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab Feedback", meta = (ClampMin = "0"))
	float GrabStartShakeScale = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab Feedback", meta = (ClampMin = "0"))
	float GrabSqueezeShakeScale = 0.7f;

	// Real-time seconds
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab Feedback", meta = (ClampMin = "0"))
	float GrabSqueezeHitstopDuration = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab Feedback", meta = (ClampMin = "0"))
	float GrabSlamShakeScale = 1.8f;

	// Real-time seconds
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab Feedback", meta = (ClampMin = "0"))
	float GrabSlamHitstopDuration = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab Feedback", meta = (ClampMin = "0"))
	float GrabEscapeShakeScale = 0.5f;

	// Optional sound when breaking free
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Grab Feedback")
	TObjectPtr<USoundBase> GrabEscapeSound = nullptr;

	// ---------- Choke Effect (red screen while choked) ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Choke Effect")
	bool bEnableChokeEffect = true;

	// Only grabs from behind (chokes) turn the screen red
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Choke Effect")
	bool bChokeOnlyFromBehind = true;

	// Color the world is tinted toward
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Choke Effect")
	FLinearColor ChokeTint = FLinearColor(1.f, 0.2f, 0.2f, 1.f);

	// World saturation at full strength (0 = grey, 1 = normal)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Choke Effect", meta = (ClampMin = "0", ClampMax = "1"))
	float ChokeSaturation = 0.35f;

	// Dark edges at full strength
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Choke Effect", meta = (ClampMin = "0", ClampMax = "1"))
	float ChokeVignetteIntensity = 1.f;

	// Strength right when the choke starts (ramps to 1 over Ramp Time)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Choke Effect", meta = (ClampMin = "0", ClampMax = "1"))
	float ChokeStartStrength = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Choke Effect", meta = (ClampMin = "0"))
	float ChokeRampTime = 3.f;

	// Strength multiplier when the struggle bar is full (mashing pushes the red back)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Choke Effect", meta = (ClampMin = "0", ClampMax = "1"))
	float ChokeStrengthAtFullStruggle = 0.3f;

	// Real-time seconds
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Choke Effect", meta = (ClampMin = "0.01"))
	float ChokeFadeInTime = 0.15f;

	// Real-time seconds
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Choke Effect", meta = (ClampMin = "0.01"))
	float ChokeFadeOutTime = 0.6f;

	// How much the heartbeat pulse dims the effect between beats
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Choke Effect", meta = (ClampMin = "0", ClampMax = "1"))
	float ChokePulseDepth = 0.25f;

	// Heartbeats per second at the start / end of the ramp
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Choke Effect", meta = (ClampMin = "0.1"))
	float ChokePulseRateStart = 1.1f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Choke Effect", meta = (ClampMin = "0.1"))
	float ChokePulseRateEnd = 2.f;

	// Extra flash added on each squeeze / on the slam
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Choke Effect", meta = (ClampMin = "0", ClampMax = "1"))
	float ChokeSqueezeFlash = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Choke Effect", meta = (ClampMin = "0", ClampMax = "1"))
	float ChokeSlamFlash = 0.6f;

	// Real-time seconds for a flash to fade
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Choke Effect", meta = (ClampMin = "0.01"))
	float ChokeFlashDecayTime = 0.25f;

	// Higher than any level post process volume so the choke always wins
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Choke Effect")
	float ChokePostProcessPriority = 100.f;

	// ---------- Hit Feedback ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Hit Feedback")
	TSubclassOf<UCameraShakeBase> HitCameraShake;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Hit Feedback", meta = (ClampMin = "0"))
	float DealtShakeScale = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Hit Feedback", meta = (ClampMin = "0"))
	float ReceivedShakeScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Hit Feedback", meta = (ClampMin = "0"))
	float BlockedShakeScale = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Hit Feedback", meta = (ClampMin = "0"))
	float HeavyHitDamage = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Hit Feedback", meta = (ClampMin = "1"))
	float HeavyShakeMultiplier = 1.6f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Hit Feedback", meta = (ClampMin = "0.01", ClampMax = "1"))
	float HitstopTimeScale = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Hit Feedback", meta = (ClampMin = "0"))
	float LightHitstopDuration = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Hit Feedback", meta = (ClampMin = "0"))
	float HeavyHitstopDuration = 0.08f;

	// ---------- Parry Feedback ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Parry Feedback", meta = (ClampMin = "0"))
	float ParryShakeScale = 1.4f;

	// Real-time seconds
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Parry Feedback", meta = (ClampMin = "0"))
	float ParryHitstopDuration = 0.12f;

	// Optional spark effect at the impact point
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Parry Feedback")
	TObjectPtr<UNiagaraSystem> ParryEffect = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Parry Feedback")
	FVector ParryEffectScale = FVector(1.f);

	// Optional parry sound
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Parry Feedback")
	TObjectPtr<USoundBase> ParrySound = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|Parry Feedback")
	bool bShowParryDebug = true;

	// ---------- General ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|General")
	bool bCanActInAir = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat|General")
	bool bRotateToInputOnAction = true;

private:
	int32 FindAttackIndex(const UInputAction* PrimaryAction) const;

	// Counter Break
	bool IsCounterBreakInput(const UInputAction* PrimaryAction) const;
	bool CanStartCounterBreak() const;
	void TryStartCounterBreak();
	void OnCounterBreakCooldownElapsed();
	void ShowCounterBreakMessage(const FString& Message, const FColor& Color) const;

	void RotateOwnerToInput();

	// Takedown / stealth attack / deathblow
	const FPlayerTakedown& GetTakedownData(ETakedownType Type) const;
	UEnemyCombatComponent* FindTakedownTarget(ETakedownType& OutType) const;
	void TryStartTakedown();
	void AlignForTakedown(const AActor* VictimActor, const FPlayerTakedown& Takedown, bool bStandInFront);
	void ApplyTakedownDamage();
	void PlayTakedownImpactEffect() const;
	void EndTakedown();
	void SetMoveInputLocked(bool bLocked);
	void UpdateTakedownPrompt();
	void BindTakedownNotifies(bool bBind);

	UFUNCTION()
	void OnTakedownMontageNotify(FName NotifyName, const FBranchingPointNotifyPayload& BranchingPointPayload);

	// Grab
	void HandleStruggle();
	void ShowStruggleMessage(const FString& Message, const FColor& Color) const;

	// Choke effect
	void CreateChokePostProcess();
	void ApplyChokeSettings();
	void StartChokeEffect();
	void StopChokeEffect();
	void AddChokeFlash(float Amount);
	void UpdateChokeEffect(float RealDeltaTime);

	// Feedback
	void PlayParryFeedback(const FCombatHitInfo& HitInfo);
	void PlayHitShake(float Scale) const;
	void StartHitstop(float RealDuration);
	void EndHitstop();

	TSet<const UInputAction*> HeldModifiers;
	int32 CurrentAttackIndex = INDEX_NONE;

	// Counter Break state
	double LastCounterBreakTime = -1.0e6;
	FTimerHandle CounterBreakCooldownTimerHandle;

	float StruggleProgress = 0.f;
	double LastStruggleTime = 0.0;

	FTimerHandle HitstopTimerHandle;
	bool bHitstopActive = false;

	// Takedown state
	TWeakObjectPtr<UEnemyCombatComponent> TakedownVictim;
	TWeakObjectPtr<UAnimInstance> TakedownAnimInstance;
	FTimerHandle TakedownPromptTimerHandle;
	float ActiveTakedownDamage = 0.f;
	bool bTakedownActive = false;
	bool bTakedownDamageApplied = false;
	bool bActiveTakedownIsDeathblow = false;
	bool bMoveInputLocked = false;

	// Choke effect state
	UPROPERTY()
	TObjectPtr<UPostProcessComponent> ChokePostProcess;

	bool bChokeActive = false;
	float ChokeStrength = 0.f;
	float ChokeFlash = 0.f;
	float ChokeElapsed = 0.f;
	float ChokePulsePhase = 0.f;
};
