// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Animation/AnimInstance.h"
#include "CinematicClashComponent.generated.h"

class ACharacter;
class ACameraActor;
class APlayerController;
class UAnimMontage;
class UCombatComponent;

UENUM(BlueprintType)
enum class EClashPlayMode : uint8
{
	Sequence     UMETA(DisplayName = "Play All Beats In Order"),
	RandomSingle UMETA(DisplayName = "Play One Random Beat")
};

/** One paired animation of the clash (player clip + boss clip, recorded together). */
USTRUCT(BlueprintType)
struct FClashBeat
{
	GENERATED_BODY()

	// e.g. "Fist Fight A"
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Beat")
	TObjectPtr<UAnimMontage> PlayerMontage = nullptr;

	// e.g. "Fist Fight B" (the matching partner clip)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Beat")
	TObjectPtr<UAnimMontage> BossMontage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Beat", meta = (ClampMin = "0.1"))
	float PlayRate = 1.f;

	bool IsValid() const { return PlayerMontage != nullptr && BossMontage != nullptr; }
};

/**
 * One camera shot. The camera moves from the Start values to the End values over the
 * shot's duration (orbit, dolly, crane, zoom), so every shot has motion.
 * Angle: 0 = behind the player, 90 = side, 180 = behind the boss.
 */
USTRUCT(BlueprintType)
struct FClashCameraShot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot", meta = (ClampMin = "0.3"))
	float Duration = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot|Orbit")
	float StartAngle = 80.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot|Orbit")
	float EndAngle = 110.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot|Dolly", meta = (ClampMin = "50"))
	float StartDistance = 550.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot|Dolly", meta = (ClampMin = "50"))
	float EndDistance = 480.f;

	// Height relative to the fighters' chest (negative = low heroic angle)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot|Crane")
	float StartHeight = 80.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot|Crane")
	float EndHeight = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot|Lens", meta = (ClampMin = "20", ClampMax = "110"))
	float StartFieldOfView = 65.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot|Lens", meta = (ClampMin = "20", ClampMax = "110"))
	float EndFieldOfView = 60.f;

	// Shifts the look-at point sideways (rule-of-thirds framing). Positive = subjects shift left in frame.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot|Framing")
	float LookAtSideOffset = 0.f;

	// 0 = hard cut into this shot. Above 0 = the camera swings smoothly from the previous shot.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot|Transition", meta = (ClampMin = "0"))
	float BlendInTime = 0.f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnClashEvent);

/**
 * Cinematic fist-fight clash between the boss (owner) and the player.
 * Started by the boss's phase transition (ForceStartClash), once per battle.
 * Plays paired montages on both fighters (both invulnerable), drives a procedural cinematic camera
 * (auto-framing, camera moves, handheld drift, impact punches), then hands control back cleanly.
 */
UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class OFFENSIVEPARRY_API UCinematicClashComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCinematicClashComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// Starts the clash now, interrupting whatever both fighters are doing. Once per battle.
	UFUNCTION(BlueprintCallable, Category = "Clash")
	bool ForceStartClash(ACharacter* Player);

	UFUNCTION(BlueprintCallable, Category = "Clash")
	void AbortClash();

	UFUNCTION(BlueprintPure, Category = "Clash")
	bool IsClashActive() const { return bClashActive; }

	UFUNCTION(BlueprintPure, Category = "Clash")
	bool HasClashed() const { return bHasClashed; }

	UPROPERTY(BlueprintAssignable, Category = "Clash|Events")
	FOnClashEvent OnClashStarted;

	UPROPERTY(BlueprintAssignable, Category = "Clash|Events")
	FOnClashEvent OnClashEnded;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ---------- Beats ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Beats")
	TArray<FClashBeat> Beats;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Beats")
	EClashPlayMode PlayMode = EClashPlayMode::Sequence;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Beats", meta = (ClampMin = "0"))
	float BeatBlendTime = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Beats", meta = (ClampMin = "0"))
	float EndBlendTime = 0.3f;

	// ---------- Alignment ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Alignment")
	float ClashForwardOffset = 110.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Alignment")
	float ClashSideOffset = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Alignment")
	float BossYawOffset = 0.f;

	// ---------- Camera: Shots ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Camera")
	TArray<FClashCameraShot> Shots;

	// Keep the first shot (establishing) first, shuffle the rest each clash
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Camera")
	bool bShuffleShots = true;

	// Look-at height above the fighters' capsule centers
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Camera")
	float CameraFocusHeight = 25.f;

	// How quickly the camera follows the fighters as they circle
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Camera", meta = (ClampMin = "0.1"))
	float FightLineSmoothing = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Camera", meta = (ClampMin = "0"))
	float CameraBlendInTime = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Camera", meta = (ClampMin = "0"))
	float CameraBlendOutTime = 0.7f;

	// ---------- Camera: Auto Framing ----------

	// Pushes the camera back so both full bodies always fit in frame
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Camera|Framing")
	bool bAutoFrame = true;

	// Extra space around the fighters, left and right
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Camera|Framing", meta = (ClampMin = "0", EditCondition = "bAutoFrame"))
	float FramingPadding = 80.f;

	// Vertical space to keep in frame (character height plus headroom)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Camera|Framing", meta = (ClampMin = "50", EditCondition = "bAutoFrame"))
	float FramingHeight = 230.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Camera|Framing", meta = (ClampMin = "1", EditCondition = "bAutoFrame"))
	float AutoFrameMargin = 1.15f;

	// ---------- Camera: Handheld ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Camera|Handheld", meta = (ClampMin = "0"))
	float HandheldLocationAmplitude = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Camera|Handheld", meta = (ClampMin = "0"))
	float HandheldRotationAmplitude = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Camera|Handheld", meta = (ClampMin = "0"))
	float HandheldFrequency = 0.35f;

	// ---------- Camera: Letterbox ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Camera|Letterbox")
	bool bLetterbox = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Camera|Letterbox", meta = (ClampMin = "1", EditCondition = "bLetterbox"))
	float LetterboxAspectRatio = 2.0f;

	// ---------- Impacts (Montage Notifies on punch frames) ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Impacts")
	FName LightImpactNotifyName = TEXT("ClashImpact");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Impacts")
	FName HeavyImpactNotifyName = TEXT("ClashImpactHeavy");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Impacts", meta = (ClampMin = "0"))
	float ImpactShakeLocation = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Impacts", meta = (ClampMin = "0"))
	float ImpactShakeRotation = 1.5f;

	// FOV punch-in on impact (degrees)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Impacts", meta = (ClampMin = "0"))
	float ImpactFOVKick = 4.f;

	// How fast the impact shake fades (per second)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Impacts", meta = (ClampMin = "0.1"))
	float ImpactRecoverySpeed = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Impacts", meta = (ClampMin = "0.01", ClampMax = "1"))
	float HitstopTimeScale = 0.05f;

	// Real-time seconds (0 = no hitstop)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Impacts", meta = (ClampMin = "0"))
	float LightHitstopDuration = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Impacts", meta = (ClampMin = "0"))
	float HeavyHitstopDuration = 0.12f;

	// ---------- Slow Motion ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Slow Motion", meta = (ClampMin = "0.05", ClampMax = "1"))
	float IntroSlowMoTimeScale = 0.35f;

	// Real-time seconds (0 = off)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Clash|Slow Motion", meta = (ClampMin = "0"))
	float IntroSlowMoDuration = 0.4f;

private:
	// Flow
	bool HasValidBeat() const;
	bool StartClash(ACharacter* Player);
	void AlignFighters();
	bool PlayNextBeat();
	void OnBeatTimerElapsed();
	void EndClash(bool bAborted);
	APlayerController* GetPlayerController() const;

	// Camera
	void SpawnCinematicCamera(APlayerController* PC);
	void UpdateCamera(float DeltaTime, float RealDeltaTime);
	void AdvanceShot();
	void ComputeShotPose(const FClashCameraShot& Shot, float Alpha, FVector& OutLocation, FRotator& OutRotation, float& OutFOV) const;
	void ReleaseCamera(APlayerController* PC);

	// Impacts
	void BindImpactNotifies(bool bBind);
	void TriggerImpact(bool bHeavy);

	UFUNCTION()
	void OnFighterMontageNotify(FName NotifyName, const FBranchingPointNotifyPayload& BranchingPointPayload);

	// Time dilation (intro slow-mo + hitstop share one controller)
	void UpdateTimeDilation(float RealDeltaTime);
	void ApplyTimeDilation();
	void ResetTimeDilation();

	UPROPERTY()
	TObjectPtr<ACharacter> ClashBoss;

	UPROPERTY()
	TObjectPtr<ACharacter> ClashPlayer;

	UPROPERTY()
	TObjectPtr<ACameraActor> CinematicCamera;

	TWeakObjectPtr<UCombatComponent> BossCombat;
	TWeakObjectPtr<UCombatComponent> PlayerCombat;
	TWeakObjectPtr<UAnimInstance> BoundPlayerAnim;
	TWeakObjectPtr<UAnimInstance> BoundBossAnim;

	TArray<int32> ActiveBeatOrder;
	int32 CurrentBeat = INDEX_NONE;

	FTimerHandle BeatTimerHandle;

	bool bClashActive = false;
	bool bHasClashed = false;
	bool bPlayerWasLockedOn = false;

	// Camera state
	TArray<int32> ShotOrder;
	int32 ShotCursor = 0;
	float ShotTime = 0.f;
	float SmoothedFightYaw = 0.f;
	float CameraNoiseTime = 0.f;

	bool bHasBlendSource = false;
	FVector BlendFromLocation = FVector::ZeroVector;
	FRotator BlendFromRotation = FRotator::ZeroRotator;
	float BlendFromFOV = 60.f;

	FVector LastBaseLocation = FVector::ZeroVector;
	FRotator LastBaseRotation = FRotator::ZeroRotator;
	float LastBaseFOV = 60.f;

	// Effects
	float ImpactTrauma = 0.f;
	float SlowMoRemaining = 0.f;
	float HitstopRemaining = 0.f;
};
