// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "AnimNotifyState_AttackWindow.generated.h"

class UCombatComponent;

/**
 * Marks the active (damaging) frames of an attack montage.
 * While active, sweeps a sphere along the chosen bone/socket and sends hits
 * to the owner's combat component.
 */
UCLASS(meta = (DisplayName = "Attack Hit Window"))
class OFFENSIVEPARRY_API UAnimNotifyState_AttackWindow : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		float TotalDuration, const FAnimNotifyEventReference& EventReference) override;

	virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;

	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;

	virtual FString GetNotifyName_Implementation() const override;

protected:
	// Bone or socket that does the hitting (mannequin: hand_r, hand_l, foot_r, foot_l)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit Window")
	FName TraceSocketName = TEXT("hand_r");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit Window", meta = (ClampMin = "1"))
	float TraceRadius = 25.f;

private:
	static UCombatComponent* FindCombatComponent(const USkeletalMeshComponent* MeshComp);
};
