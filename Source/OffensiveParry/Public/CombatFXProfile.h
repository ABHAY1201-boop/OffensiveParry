// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "CombatFXProfile.generated.h"

class UNiagaraSystem;
class USoundBase;
class UMaterialInterface;

/**
 * One effect: any mix of Niagara system, sound and floor decal. Empty fields are skipped.
 */
USTRUCT(BlueprintType)
struct OFFENSIVEPARRY_API FCombatFXEffect
{
	GENERATED_BODY()

	// ---------- Visual ----------

	// Niagara system to spawn (receives User.Color and User.Scale)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Visual")
	TObjectPtr<UNiagaraSystem> System = nullptr;

	// Sent to the system's User.Color
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Visual")
	FLinearColor Color = FLinearColor::White;

	// Sent to the system's User.Scale
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Visual", meta = (ClampMin = "0.01"))
	float Scale = 1.f;

	// Bone or socket to spawn at. Empty = the impact point (or the body centre)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Visual")
	FName Socket = NAME_None;

	// Follow the socket instead of staying where it spawned
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Visual")
	bool bAttach = false;

	// Extra offset (relative to the socket when attached, world space otherwise)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Visual")
	FVector Offset = FVector::ZeroVector;

	// ---------- Audio ----------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio")
	TObjectPtr<USoundBase> Sound = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio", meta = (ClampMin = "0.0"))
	float VolumeMultiplier = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio", meta = (ClampMin = "0.1"))
	float PitchMin = 0.95f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio", meta = (ClampMin = "0.1"))
	float PitchMax = 1.05f;

	// ---------- Decal ----------

	// Floor decal placed under the effect (blood stain, scorch mark)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Decal")
	TObjectPtr<UMaterialInterface> Decal = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Decal", meta = (ClampMin = "1.0"))
	float DecalSize = 60.f;

	// Seconds before the decal disappears (0 = never)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Decal", meta = (ClampMin = "0.0"))
	float DecalLifetime = 20.f;

	bool HasAnything() const
	{
		return System != nullptr || Sound != nullptr || Decal != nullptr;
	}
};

/**
 * Effects of one striking limb (the "weapon half": fist, foot, axe).
 */
USTRUCT(BlueprintType)
struct OFFENSIVEPARRY_API FCombatLimbFX
{
	GENERATED_BODY()

	// Name shown in the list (for example "Right Fist", "Axe")
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Limb")
	FString LimbLabel;

	// Hit-window socket that identifies this limb. Empty = fallback for unknown sockets
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Limb")
	FName Socket = NAME_None;

	// ---------- Trail ----------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trail")
	TObjectPtr<UNiagaraSystem> Trail = nullptr;

	// Sockets that each get a trail. Empty = the hit-window socket
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trail")
	TArray<FName> TrailSockets;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trail")
	FLinearColor TrailColor = FLinearColor(1.f, 0.45f, 0.1f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trail", meta = (ClampMin = "0.01"))
	float TrailScale = 1.f;

	// Boss only: switch trail colour in phase 2
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trail")
	bool bUsePhase2TrailColor = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Trail", meta = (EditCondition = "bUsePhase2TrailColor"))
	FLinearColor Phase2TrailColor = FLinearColor(0.6f, 0.02f, 0.02f, 1.f);

	// ---------- Effects ----------

	// Plays when this limb's hit window opens (whoosh, flare)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects")
	FCombatFXEffect WindowStart;

	// This limb landed a clean hit
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects")
	FCombatFXEffect HitImpact;

	// This limb was blocked by the opponent
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects")
	FCombatFXEffect BlockedImpact;

	// Shines while this limb's attack can be parried
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects")
	FCombatFXEffect ParryGlint;
};

/**
 * All combat effects of one character. Weapon half = Limbs, body half = Received.
 */
UCLASS(BlueprintType)
class OFFENSIVEPARRY_API UCombatFXProfile : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	// Limb whose Socket matches, or the first limb with an empty Socket
	const FCombatLimbFX* FindLimb(FName SocketName) const;

	// True when a walk or run sound is set
	bool HasFootsteps() const { return WalkFootstep.Sound != nullptr || RunFootstep.Sound != nullptr; }

	// ---------- Limbs ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limbs", meta = (TitleProperty = "LimbLabel"))
	TArray<FCombatLimbFX> Limbs;

	// Player only: all limb trails use one colour during Counter Break
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limbs|Counter Break")
	bool bOverrideCounterBreakTrailColor = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limbs|Counter Break", meta = (EditCondition = "bOverrideCounterBreakTrailColor"))
	FLinearColor CounterBreakTrailColor = FLinearColor(1.f, 0.75f, 0.3f, 1.f);

	// ---------- Received (body half) ----------

	// Untick for characters without block logic (the player). Hides and ignores the block effects
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Received")
	bool bCanBlock = true;

	// Damage at or above this also plays Heavy Hit Received
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Received", meta = (ClampMin = "0.0"))
	float HeavyHitThreshold = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Received")
	TArray<FCombatFXEffect> HitReceived;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Received")
	TArray<FCombatFXEffect> HeavyHitReceived;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Received")
	TArray<FCombatFXEffect> HitWhilePostureBroken;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Received", meta = (EditCondition = "bCanBlock", EditConditionHides))
	TArray<FCombatFXEffect> BlockReceived;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Received", meta = (EditCondition = "bCanBlock", EditConditionHides))
	TArray<FCombatFXEffect> GuardCrackReceived;

	// This character's attack was parried
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Received")
	TArray<FCombatFXEffect> ParryReceived;

	// ---------- Dealt ----------

	// This character parried an attack
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dealt")
	TArray<FCombatFXEffect> ParryDealt;

	// ---------- Moments ----------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Moments")
	TArray<FCombatFXEffect> PostureBroken;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Moments")
	TArray<FCombatFXEffect> FinalStunStart;

	// Looping: stops automatically when the final stun ends
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Moments")
	TArray<FCombatFXEffect> FinalStunLoop;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Moments")
	TArray<FCombatFXEffect> Phase2Start;

	// Looping: runs for the rest of the fight
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Moments")
	TArray<FCombatFXEffect> Phase2Loop;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Moments")
	TArray<FCombatFXEffect> Death;

	// ---------- Footsteps (continuous) ----------

	// Plays continuously while walking, stops when the character stops. Only Sound, Volume and Pitch are used
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Footsteps")
	FCombatFXEffect WalkFootstep;

	// Plays continuously while running, stops when the character stops. Only Sound, Volume and Pitch are used
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Footsteps")
	FCombatFXEffect RunFootstep;

	// Ground speed (cm/s) from which the run sound replaces the walk sound
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Footsteps", meta = (ClampMin = "0.0"))
	float RunSpeedThreshold = 300.f;

	// Below this ground speed (cm/s) the character counts as standing still
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Footsteps", meta = (ClampMin = "0.0"))
	float MinFootstepSpeed = 20.f;

	// Seconds to fade the footstep sound in and out (no clicks when starting or stopping)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Footsteps", meta = (ClampMin = "0.0"))
	float FootstepFadeTime = 0.12f;
};
