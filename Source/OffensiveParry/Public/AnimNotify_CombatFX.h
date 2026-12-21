// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "CombatFXProfile.h"
#include "AnimNotify_CombatFX.generated.h"

UENUM(BlueprintType)
enum class ECombatFXNotifyTarget : uint8
{
	Self		UMETA(DisplayName = "Self (this montage's character)"),
	Opponent	UMETA(DisplayName = "Opponent (the other fighter)")
};

/**
 * Plays one combat effect on an exact animation frame (grabs, takedowns, stealth attacks,
 * deathblows, cutscene montages). Uses the target's Combat FX component when it has one.
 */
UCLASS(meta = (DisplayName = "Combat FX"))
class OFFENSIVEPARRY_API UAnimNotify_CombatFX : public UAnimNotify
{
	GENERATED_BODY()

public:
	UAnimNotify_CombatFX();

	virtual FString GetNotifyName_Implementation() const override;

	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;

	// Who the effect plays on
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat FX")
	ECombatFXNotifyTarget Target = ECombatFXNotifyTarget::Self;

	// Max distance to look for the other fighter
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat FX",
		meta = (EditCondition = "Target == ECombatFXNotifyTarget::Opponent", EditConditionHides, ClampMin = "50.0"))
	float OpponentSearchRadius = 1000.f;

	// The effect. Socket = bone on the TARGET's mesh (empty = body centre)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat FX", meta = (ShowOnlyInnerProperties))
	FCombatFXEffect Effect;

private:
	AActor* FindOpponent(const AActor* Owner) const;
};
