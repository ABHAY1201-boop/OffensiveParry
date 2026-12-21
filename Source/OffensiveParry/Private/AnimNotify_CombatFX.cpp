// Fill out your copyright notice in the Description page of Project Settings.

#include "AnimNotify_CombatFX.h"
#include "CombatFXComponent.h"
#include "NiagaraSystem.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"
#include "EngineUtils.h"

UAnimNotify_CombatFX::UAnimNotify_CombatFX()
{
	// Most moments are blood: deep red by default
	Effect.Color = FLinearColor(0.3f, 0.f, 0.f, 1.f);
	Effect.Scale = 1.f;

#if WITH_EDITORONLY_DATA
	NotifyColor = FColor(200, 40, 40, 255);
#endif
}

FString UAnimNotify_CombatFX::GetNotifyName_Implementation() const
{
	const TCHAR* TargetLabel = (Target == ECombatFXNotifyTarget::Opponent) ? TEXT("Opponent") : TEXT("Self");

	if (Effect.System)
	{
		return FString::Printf(TEXT("FX %s (%s)"), *Effect.System->GetName(), TargetLabel);
	}

	return FString::Printf(TEXT("Combat FX (%s)"), TargetLabel);
}

void UAnimNotify_CombatFX::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	if (!MeshComp || !Effect.HasAnything())
	{
		return;
	}

	UWorld* World = MeshComp->GetWorld();
	if (!World)
	{
		return;
	}

	AActor* Owner = MeshComp->GetOwner();
	const bool bGameWorld = World->IsGameWorld();

	// Pick the target (the editor preview has no opponent: plays on the previewed mesh)
	AActor* TargetActor = Owner;
	if (bGameWorld && Target == ECombatFXNotifyTarget::Opponent)
	{
		TargetActor = FindOpponent(Owner);
		if (!TargetActor)
		{
			return;
		}
	}

	// In game: let the target's Combat FX component play it (its own Color / Scale settings)
	if (bGameWorld && TargetActor)
	{
		if (UCombatFXComponent* TargetFX = TargetActor->FindComponentByClass<UCombatFXComponent>())
		{
			TargetFX->PlayNotifyEffect(Effect);
			return;
		}
	}

	// Fallback: editor preview, or a target without a Combat FX component
	USkeletalMeshComponent* TargetMesh = MeshComp;
	if (TargetActor && TargetActor != Owner)
	{
		if (const ACharacter* TargetCharacter = Cast<ACharacter>(TargetActor))
		{
			TargetMesh = TargetCharacter->GetMesh();
		}
		else
		{
			TargetMesh = TargetActor->FindComponentByClass<USkeletalMeshComponent>();
		}
	}

	if (!TargetMesh)
	{
		return;
	}

	UCombatFXComponent::SpawnEffectOnMesh(TargetMesh, TargetMesh, Effect, TargetMesh->Bounds.Origin,
		TEXT("Color"), TEXT("Scale"), 300.f);
}

AActor* UAnimNotify_CombatFX::FindOpponent(const AActor* Owner) const
{
	if (!Owner)
	{
		return nullptr;
	}

	UWorld* World = Owner->GetWorld();
	if (!World)
	{
		return nullptr;
	}

	// Nearest other fighter (any pawn with a Combat FX component) within range
	APawn* Best = nullptr;
	float BestDistSq = FMath::Square(OpponentSearchRadius);
	const FVector OwnerLocation = Owner->GetActorLocation();

	for (TActorIterator<APawn> It(World); It; ++It)
	{
		APawn* Pawn = *It;
		if (!Pawn || Pawn == Owner || !Pawn->FindComponentByClass<UCombatFXComponent>())
		{
			continue;
		}

		const float DistSq = FVector::DistSquared(OwnerLocation, Pawn->GetActorLocation());
		if (DistSq <= BestDistSq)
		{
			BestDistSq = DistSq;
			Best = Pawn;
		}
	}

	return Best;
}
