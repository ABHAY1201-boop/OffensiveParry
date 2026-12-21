// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "AnimNotifyState_ParryWindow.generated.h"

class UCombatComponent;

/**
 * Marks the frames of an attack where it can be Offensive Parried.
 * Place it just before the attack's hit frames (end it where the Attack Hit Window begins).
 */
UCLASS(meta = (DisplayName = "Parry Window"))
class OFFENSIVEPARRY_API UAnimNotifyState_ParryWindow : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	UAnimNotifyState_ParryWindow();

	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		float TotalDuration, const FAnimNotifyEventReference& EventReference) override;

	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;

	virtual FString GetNotifyName_Implementation() const override;

private:
	static UCombatComponent* FindCombatComponent(const USkeletalMeshComponent* MeshComp);
};
