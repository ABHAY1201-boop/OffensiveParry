// Fill out your copyright notice in the Description page of Project Settings.

#include "EmberWard.h"
#include "EnemyBoss.h"
#include "HealthComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/AudioComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "DrawDebugHelpers.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr int32 NameRevealMessageKey = 74601;

	// /Engine/BasicShapes/Sphere is 100 units across
	constexpr float EngineSphereRadius = 50.f;

	const FColor ArenaWallColor(255, 120, 0);
	const FColor FightStartColor(255, 220, 60);
}

AEmberWard::AEmberWard()
{
	// Ticks only while rising, sealed or releasing; after movement so containment has the final say
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.TickGroup = TG_PostPhysics;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	DomeMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DomeMesh"));
	DomeMesh->SetupAttachment(Root);
	DomeMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DomeMesh->SetGenerateOverlapEvents(false);
	DomeMesh->SetCanEverAffectNavigation(false);
	DomeMesh->SetCastShadow(false);
	DomeMesh->SetVisibility(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (SphereMesh.Succeeded())
	{
		DomeMesh->SetStaticMesh(SphereMesh.Object);
	}

	ArenaBoundsPreview = CreateDefaultSubobject<USphereComponent>(TEXT("ArenaBoundsPreview"));
	ArenaBoundsPreview->SetupAttachment(Root);
	ArenaBoundsPreview->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ArenaBoundsPreview->SetGenerateOverlapEvents(false);
	ArenaBoundsPreview->SetCanEverAffectNavigation(false);
	ArenaBoundsPreview->SetHiddenInGame(true);
	ArenaBoundsPreview->ShapeColor = ArenaWallColor;

	StartBoundsPreview = CreateDefaultSubobject<USphereComponent>(TEXT("StartBoundsPreview"));
	StartBoundsPreview->SetupAttachment(Root);
	StartBoundsPreview->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	StartBoundsPreview->SetGenerateOverlapEvents(false);
	StartBoundsPreview->SetCanEverAffectNavigation(false);
	StartBoundsPreview->SetHiddenInGame(true);
	StartBoundsPreview->ShapeColor = FightStartColor;

	RefreshPreviewBounds();
}

void AEmberWard::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshPreviewBounds();
}

void AEmberWard::RefreshPreviewBounds()
{
	if (ArenaBoundsPreview)
	{
		ArenaBoundsPreview->SetSphereRadius(ArenaRadius);
	}

	if (StartBoundsPreview)
	{
		StartBoundsPreview->SetSphereRadius(GetEffectiveStartRadius());
	}
}

float AEmberWard::GetEffectiveStartRadius() const
{
	// Always inside the wall, so the player is sealed in when the fight starts
	return FMath::Clamp(FightStartRadius, 100.f, FMath::Max(100.f, ArenaRadius - 100.f));
}

void AEmberWard::BeginPlay()
{
	Super::BeginPlay();

	RefreshPreviewBounds();
	SetActorTickEnabled(false);
	WardState = EEmberWardState::Dormant;

	if (DomeMesh)
	{
		DomeMesh->SetVisibility(false);

		if (DomeMaterial)
		{
			DomeMaterialInstance = UMaterialInstanceDynamic::Create(DomeMaterial, this);
			DomeMesh->SetMaterial(0, DomeMaterialInstance);
		}
	}

	// No boss assigned: use the nearest one in the level
	if (!Boss)
	{
		float BestDistanceSq = TNumericLimits<float>::Max();
		for (TActorIterator<AEnemyBoss> It(GetWorld()); It; ++It)
		{
			const float DistanceSq = FVector::DistSquared(It->GetActorLocation(), GetActorLocation());
			if (DistanceSq < BestDistanceSq)
			{
				BestDistanceSq = DistanceSq;
				Boss = *It;
			}
		}
	}

	if (Boss)
	{
		if (UHealthComponent* BossHealth = Boss->GetHealthComponent())
		{
			BossHealth->OnDeath.AddUniqueDynamic(this, &AEmberWard::OnBossDefeated);
		}
	}

	GetWorldTimerManager().SetTimer(TriggerTimerHandle, this, &AEmberWard::CheckFightStart,
		TriggerCheckInterval, true);
}

void AEmberWard::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(TriggerTimerHandle);
	GetWorldTimerManager().ClearTimer(NameRevealTimerHandle);
	GetWorldTimerManager().ClearTimer(ReleaseTimerHandle);

	if (SealedLoopAudio)
	{
		SealedLoopAudio->Stop();
	}

	Super::EndPlay(EndPlayReason);
}

// ============================================================
// Fight flow
// ============================================================

void AEmberWard::CheckFightStart()
{
	if (WardState != EEmberWardState::Dormant)
	{
		GetWorldTimerManager().ClearTimer(TriggerTimerHandle);
		return;
	}

	if (bDrawDebugInGame)
	{
		DrawDebugBounds(TriggerCheckInterval * 1.5f);
	}

	ACharacter* Player = UGameplayStatics::GetPlayerCharacter(this, 0);
	if (!Player)
	{
		return;
	}

	const UHealthComponent* PlayerHealth = Player->FindComponentByClass<UHealthComponent>();
	if (PlayerHealth && PlayerHealth->IsDead())
	{
		return;
	}

	if (FVector::Dist2D(Player->GetActorLocation(), GetActorLocation()) <= GetEffectiveStartRadius())
	{
		StartFight();
	}
}

void AEmberWard::StartFight()
{
	if (WardState != EEmberWardState::Dormant)
	{
		return;
	}

	// The boss is already gone: nothing to fight
	if (Boss)
	{
		const UHealthComponent* BossHealth = Boss->GetHealthComponent();
		if (BossHealth && BossHealth->IsDead())
		{
			WardState = EEmberWardState::Released;
			GetWorldTimerManager().ClearTimer(TriggerTimerHandle);
			return;
		}
	}

	GetWorldTimerManager().ClearTimer(TriggerTimerHandle);

	WardState = EEmberWardState::Rising;
	StateElapsed = 0.f;
	ContactFlash = 0.f;

	Occupants.Reset();
	AddOccupant(UGameplayStatics::GetPlayerCharacter(this, 0), true);
	if (bContainBoss)
	{
		AddOccupant(Boss.Get(), false);
	}

	// No material = keep the mesh hidden (the default engine material would block the view)
	if (DomeMesh && DomeMaterialInstance)
	{
		DomeMesh->SetVisibility(true);
	}

	UpdateDomeShape(0.f);
	UpdateDomeGlow(0.f);

	if (RiseEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, RiseEffect, GetActorLocation(),
			FRotator::ZeroRotator, EffectScale);
	}

	if (SealSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, SealSound, GetActorLocation());
	}

	if (bShowNameReveal)
	{
		GetWorldTimerManager().SetTimer(NameRevealTimerHandle, this, &AEmberWard::ShowNameReveal,
			FMath::Max(NameRevealDelay, 0.01f), false);
	}

	SetActorTickEnabled(true);
	OnFightStarted.Broadcast(this);
}

void AEmberWard::EnterSealed()
{
	WardState = EEmberWardState::Sealed;
	StateElapsed = 0.f;

	UpdateDomeShape(1.f);

	if (SealedLoopEffect && !SealedLoopComponent)
	{
		SealedLoopComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(SealedLoopEffect, Root, NAME_None,
			FVector::ZeroVector, FRotator::ZeroRotator, EffectScale, EAttachLocation::KeepRelativeOffset,
			false, ENCPoolMethod::None);
	}

	if (SealedLoopSound && !SealedLoopAudio)
	{
		SealedLoopAudio = UGameplayStatics::SpawnSoundAttached(SealedLoopSound, Root);
	}

	OnWardSealed.Broadcast(this);
}

void AEmberWard::OnBossDefeated(UHealthComponent* Health, AActor* DamageInstigator)
{
	if (WardState == EEmberWardState::Dormant)
	{
		// Beaten before the ward ever rose: it never needs to
		WardState = EEmberWardState::Released;
		GetWorldTimerManager().ClearTimer(TriggerTimerHandle);
		return;
	}

	if (!IsFightActive())
	{
		return;
	}

	OnFightWon.Broadcast(this);

	GetWorldTimerManager().SetTimer(ReleaseTimerHandle, this, &AEmberWard::ReleaseWard,
		FMath::Max(ReleaseDelay, 0.01f), false);
}

void AEmberWard::ReleaseWard()
{
	if (!IsFightActive())
	{
		return;
	}

	GetWorldTimerManager().ClearTimer(ReleaseTimerHandle);

	WardState = EEmberWardState::Releasing;
	StateElapsed = 0.f;
	Occupants.Reset();

	if (SealedLoopComponent)
	{
		SealedLoopComponent->Deactivate();
		SealedLoopComponent = nullptr;
	}

	if (SealedLoopAudio)
	{
		SealedLoopAudio->FadeOut(ReleaseDuration, 0.f);
		SealedLoopAudio = nullptr;
	}

	if (ReleaseEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, ReleaseEffect, GetActorLocation(),
			FRotator::ZeroRotator, EffectScale);
	}

	if (ReleaseSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, ReleaseSound, GetActorLocation());
	}

	SetActorTickEnabled(true);
}

void AEmberWard::FinishRelease()
{
	WardState = EEmberWardState::Released;
	StateElapsed = 0.f;

	if (DomeMesh)
	{
		DomeMesh->SetVisibility(false);
	}

	SetActorTickEnabled(false);
	OnWardReleased.Broadcast(this);
}

void AEmberWard::ShowNameReveal()
{
	if (!GEngine || !Boss || !IsFightActive())
	{
		return;
	}

	const FString BossName = Boss->GetBossDisplayName().ToString();
	if (BossName.IsEmpty())
	{
		return;
	}

	GEngine->AddOnScreenDebugMessage(NameRevealMessageKey, NameRevealDuration, FColor(255, 200, 90),
		BossName, true, FVector2D(2.2f, 2.2f));
}

// ============================================================
// Tick: dome animation + containment
// ============================================================

void AEmberWard::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	StateElapsed += DeltaSeconds;

	switch (WardState)
	{
	case EEmberWardState::Rising:
		if (StateElapsed >= RiseDuration)
		{
			EnterSealed();
		}
		else
		{
			UpdateDomeShape(GetRevealAlpha());
		}
		break;

	case EEmberWardState::Releasing:
		if (StateElapsed >= ReleaseDuration)
		{
			FinishRelease();
			return;
		}
		UpdateDomeShape(GetRevealAlpha());
		break;

	case EEmberWardState::Sealed:
		break;

	default:
		SetActorTickEnabled(false);
		return;
	}

	if (IsFightActive())
	{
		ApplyContainment();
	}

	UpdateDomeGlow(DeltaSeconds);

	if (bDrawDebugInGame)
	{
		DrawDebugBounds(0.f);
	}
}

float AEmberWard::GetRevealAlpha() const
{
	switch (WardState)
	{
	case EEmberWardState::Rising:
		return FMath::InterpEaseOut(0.f, 1.f, FMath::Clamp(StateElapsed / RiseDuration, 0.f, 1.f), 2.f);

	case EEmberWardState::Sealed:
		return 1.f;

	case EEmberWardState::Releasing:
		return FMath::InterpEaseIn(1.f, 0.f, FMath::Clamp(StateElapsed / ReleaseDuration, 0.f, 1.f), 2.f);

	default:
		return 0.f;
	}
}

void AEmberWard::AddOccupant(ACharacter* Character, bool bIsPlayer)
{
	if (!Character)
	{
		return;
	}

	FEmberWardOccupant Occupant;
	Occupant.Character = Character;
	Occupant.bIsPlayer = bIsPlayer;

	// The player is always sealed; the boss only once it is inside (no teleport pop)
	const float Distance = FVector::Dist2D(Character->GetActorLocation(), GetActorLocation());
	Occupant.bContained = bIsPlayer || Distance <= ArenaRadius;

	Occupants.Add(Occupant);
}

void AEmberWard::ApplyContainment()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const FVector Center = GetActorLocation();
	const double Now = World->GetTimeSeconds();

	for (FEmberWardOccupant& Occupant : Occupants)
	{
		ACharacter* Character = Occupant.Character.Get();
		if (!Character)
		{
			continue;
		}

		const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
		const float CapsuleRadius = Capsule ? Capsule->GetScaledCapsuleRadius() : 40.f;
		const float MaxDistance = FMath::Max(0.f, ArenaRadius - CapsuleRadius - ContainmentPadding);

		const FVector Location = Character->GetActorLocation();
		FVector Offset = Location - Center;
		Offset.Z = 0.f;
		const float Distance = Offset.Size();

		// The boss joins the seal the moment it walks inside
		if (!Occupant.bContained)
		{
			if (Distance <= MaxDistance)
			{
				Occupant.bContained = true;
			}
			continue;
		}

		if (Distance <= MaxDistance || Distance < KINDA_SMALL_NUMBER)
		{
			continue;
		}

		// Put the fighter back on the inside of the wall
		const FVector Outward = Offset / Distance;
		FVector Clamped = Center + Outward * MaxDistance;
		Clamped.Z = Location.Z;
		Character->SetActorLocation(Clamped, false, nullptr, ETeleportType::None);

		// Remove the outward motion so they don't keep grinding into the wall
		if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
		{
			const float OutwardSpeed = FVector::DotProduct(Movement->Velocity, Outward);
			if (OutwardSpeed > 0.f)
			{
				Movement->Velocity -= Outward * OutwardSpeed;
			}
		}

		if (Now - Occupant.LastRippleTime < RippleCooldown)
		{
			continue;
		}

		Occupant.LastRippleTime = Now;
		ContactFlash = ContactFlashIntensity;

		// Soft push back for the player
		if (Occupant.bIsPlayer && PushBackSpeed > 0.f)
		{
			if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
			{
				Movement->Velocity -= Outward * PushBackSpeed;
			}
		}

		FVector ContactPoint = Center + Outward * ArenaRadius;
		ContactPoint.Z = Location.Z;

		if (RippleEffect)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, RippleEffect, ContactPoint,
				(-Outward).Rotation(), EffectScale);
		}

		if (RippleSound)
		{
			UGameplayStatics::PlaySoundAtLocation(this, RippleSound, ContactPoint);
		}
	}
}

void AEmberWard::UpdateDomeShape(float RevealAlpha)
{
	if (!DomeMesh)
	{
		return;
	}

	// The dome grows upward from the ground (center on the ground, lower half underground)
	const float Scale = ArenaRadius / EngineSphereRadius;
	const float HeightAlpha = FMath::Max(RevealAlpha, 0.01f);
	DomeMesh->SetRelativeScale3D(FVector(Scale, Scale, Scale * DomeHeightScale * HeightAlpha));

	if (DomeMaterialInstance && RevealParameterName != NAME_None)
	{
		DomeMaterialInstance->SetScalarParameterValue(RevealParameterName, RevealAlpha);
	}
}

void AEmberWard::UpdateDomeGlow(float DeltaSeconds)
{
	if (ContactFlash > 0.f)
	{
		ContactFlash = FMath::FInterpConstantTo(ContactFlash, 0.f, DeltaSeconds,
			ContactFlashIntensity / FMath::Max(0.05f, ContactFlashDecayTime));
	}

	if (!DomeMaterialInstance || IntensityParameterName == NAME_None)
	{
		return;
	}

	float BaseIntensity = SealedIntensity;
	if (WardState == EEmberWardState::Rising)
	{
		BaseIntensity = FMath::Lerp(ActiveIntensity, SealedIntensity, FMath::Clamp(StateElapsed / RiseDuration, 0.f, 1.f));
	}
	else if (WardState == EEmberWardState::Releasing)
	{
		BaseIntensity = FMath::Lerp(ActiveIntensity, 0.f, FMath::Clamp(StateElapsed / ReleaseDuration, 0.f, 1.f));
	}

	DomeMaterialInstance->SetScalarParameterValue(IntensityParameterName, BaseIntensity + ContactFlash);
}

FVector AEmberWard::ClampLocationToArena(const FVector& Location, float Margin) const
{
	const FVector Center = GetActorLocation();
	FVector Offset = Location - Center;
	Offset.Z = 0.f;

	const float MaxDistance = FMath::Max(0.f, ArenaRadius - Margin);
	const float Distance = Offset.Size();
	if (Distance <= MaxDistance || Distance < KINDA_SMALL_NUMBER)
	{
		return Location;
	}

	FVector Clamped = Center + (Offset / Distance) * MaxDistance;
	Clamped.Z = Location.Z;
	return Clamped;
}

void AEmberWard::DrawDebugBounds(float LifeTime) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const FVector Center = GetActorLocation() + FVector(0.f, 0.f, 5.f);

	// Horizontal circles: the plane is defined by the X and Y axes
	DrawDebugCircle(World, Center, ArenaRadius, 96, ArenaWallColor, false, LifeTime, 0, 4.f,
		FVector(1.f, 0.f, 0.f), FVector(0.f, 1.f, 0.f), false);

	if (WardState == EEmberWardState::Dormant)
	{
		DrawDebugCircle(World, Center, GetEffectiveStartRadius(), 96, FightStartColor, false, LifeTime, 0, 2.f,
			FVector(1.f, 0.f, 0.f), FVector(0.f, 1.f, 0.f), false);
	}
}
