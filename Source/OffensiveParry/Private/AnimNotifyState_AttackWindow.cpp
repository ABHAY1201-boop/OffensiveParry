// Fill out your copyright notice in the Description page of Project Settings.

#include "AnimNotifyState_AttackWindow.h"
#include "CombatComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"

UCombatComponent* UAnimNotifyState_AttackWindow::FindCombatComponent(const USkeletalMeshComponent* MeshComp)
{
	// In the animation editor preview there is no combat component, so this safely returns null
	const AActor* Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	return Owner ? Owner->FindComponentByClass<UCombatComponent>() : nullptr;
}

void UAnimNotifyState_AttackWindow::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	if (UCombatComponent* Combat = FindCombatComponent(MeshComp))
	{
		Combat->BeginHitWindow(TraceSocketName, TraceRadius);
	}
}

void UAnimNotifyState_AttackWindow::NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	float FrameDeltaTime, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);

	if (UCombatComponent* Combat = FindCombatComponent(MeshComp))
	{
		Combat->UpdateHitWindow();
	}
}

void UAnimNotifyState_AttackWindow::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);

	if (UCombatComponent* Combat = FindCombatComponent(MeshComp))
	{
		Combat->EndHitWindow();
	}
}

FString UAnimNotifyState_AttackWindow::GetNotifyName_Implementation() const
{
	return FString::Printf(TEXT("Hit Window (%s)"), *TraceSocketName.ToString());
}
