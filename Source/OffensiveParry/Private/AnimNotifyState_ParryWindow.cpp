// Fill out your copyright notice in the Description page of Project Settings.

#include "AnimNotifyState_ParryWindow.h"
#include "CombatComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"

UAnimNotifyState_ParryWindow::UAnimNotifyState_ParryWindow()
{
#if WITH_EDITORONLY_DATA
	NotifyColor = FColor(255, 200, 0); // Gold in the montage timeline
#endif
}

UCombatComponent* UAnimNotifyState_ParryWindow::FindCombatComponent(const USkeletalMeshComponent* MeshComp)
{
	const AActor* Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	return Owner ? Owner->FindComponentByClass<UCombatComponent>() : nullptr;
}

void UAnimNotifyState_ParryWindow::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	if (UCombatComponent* Combat = FindCombatComponent(MeshComp))
	{
		Combat->SetParryWindowOpen(true);
	}
}

void UAnimNotifyState_ParryWindow::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);

	if (UCombatComponent* Combat = FindCombatComponent(MeshComp))
	{
		Combat->SetParryWindowOpen(false);
	}
}

FString UAnimNotifyState_ParryWindow::GetNotifyName_Implementation() const
{
	return TEXT("Parry Window");
}
