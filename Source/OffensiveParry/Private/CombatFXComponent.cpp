// Fill out your copyright notice in the Description page of Project Settings.

#include "CombatFXComponent.h"
#include "CombatFXProfile.h"
#include "EnemyCombatComponent.h"
#include "EnemyBoss.h"
#include "HealthComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Sound/SoundBase.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "TimerManager.h"

UCombatFXComponent::UCombatFXComponent()
{
	// Ticks only for footsteps (switched off in BeginPlay when not needed)
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
}

// ============================================================
// Lifecycle
// ============================================================

void UCombatFXComponent::BeginPlay()
{
	Super::BeginPlay();

	AActor* Owner = GetOwner();
	if (!Owner)
	{
		SetComponentTickEnabled(false);
		return;
	}

	if (UCombatComponent* FoundCombat = Owner->FindComponentByClass<UCombatComponent>())
	{
		Combat = FoundCombat;
		FoundCombat->OnAttackStarted.AddUniqueDynamic(this, &UCombatFXComponent::HandleAttackStarted);
		FoundCombat->OnHitWindowStarted.AddUniqueDynamic(this, &UCombatFXComponent::HandleHitWindowStarted);
		FoundCombat->OnHitWindowEnded.AddUniqueDynamic(this, &UCombatFXComponent::HandleHitWindowEnded);
		FoundCombat->OnParryWindowChanged.AddUniqueDynamic(this, &UCombatFXComponent::HandleParryWindowChanged);
		FoundCombat->OnHitResolvedEvent.AddUniqueDynamic(this, &UCombatFXComponent::HandleHitResolved);
	}

	if (UEnemyCombatComponent* FoundEnemy = Owner->FindComponentByClass<UEnemyCombatComponent>())
	{
		EnemyCombat = FoundEnemy;
		FoundEnemy->OnPostureBroken.AddUniqueDynamic(this, &UCombatFXComponent::HandlePostureBroken);
		FoundEnemy->OnFinalStunStarted.AddUniqueDynamic(this, &UCombatFXComponent::HandleFinalStunStarted);
	}

	if (AEnemyBoss* FoundBoss = Cast<AEnemyBoss>(Owner))
	{
		Boss = FoundBoss;
		FoundBoss->OnBossTitleChanged.AddUniqueDynamic(this, &UCombatFXComponent::HandleBossTitleChanged);
	}

	if (UHealthComponent* FoundHealth = Owner->FindComponentByClass<UHealthComponent>())
	{
		Health = FoundHealth;
		FoundHealth->OnDeath.AddUniqueDynamic(this, &UCombatFXComponent::HandleDeath);
	}

	if (const ACharacter* Character = Cast<ACharacter>(Owner))
	{
		Movement = Character->GetCharacterMovement();
	}

	// Footsteps need a profile with a walk or run sound and a character movement component
	if (!Profile || !Profile->HasFootsteps() || !Movement.IsValid())
	{
		SetComponentTickEnabled(false);
	}

	// Loops that must switch themselves off only exist on enemies
	if (EnemyCombat.IsValid() || Boss.IsValid())
	{
		GetWorld()->GetTimerManager().SetTimer(LoopCheckTimerHandle, this,
			&UCombatFXComponent::CheckLoops, LoopCheckInterval, true);
	}
}

void UCombatFXComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(LoopCheckTimerHandle);
	}

	if (UCombatComponent* FoundCombat = Combat.Get())
	{
		FoundCombat->OnAttackStarted.RemoveAll(this);
		FoundCombat->OnHitWindowStarted.RemoveAll(this);
		FoundCombat->OnHitWindowEnded.RemoveAll(this);
		FoundCombat->OnParryWindowChanged.RemoveAll(this);
		FoundCombat->OnHitResolvedEvent.RemoveAll(this);
	}

	if (UEnemyCombatComponent* FoundEnemy = EnemyCombat.Get())
	{
		FoundEnemy->OnPostureBroken.RemoveAll(this);
		FoundEnemy->OnFinalStunStarted.RemoveAll(this);
	}

	if (AEnemyBoss* FoundBoss = Boss.Get())
	{
		FoundBoss->OnBossTitleChanged.RemoveAll(this);
	}

	if (UHealthComponent* FoundHealth = Health.Get())
	{
		FoundHealth->OnDeath.RemoveAll(this);
	}

	StopFootstepSound(FootstepWalk, true);
	StopFootstepSound(FootstepRun, true);
	CurrentFootstepMode = FootstepNone;

	StopEverything();

	Super::EndPlay(EndPlayReason);
}

void UCombatFXComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	UpdateFootsteps();
}

// ============================================================
// Helpers
// ============================================================

USkeletalMeshComponent* UCombatFXComponent::GetOwnerMesh() const
{
	const AActor* Owner = GetOwner();
	if (const ACharacter* Character = Cast<ACharacter>(Owner))
	{
		return Character->GetMesh();
	}
	return Owner ? Owner->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
}

FVector UCombatFXComponent::GetOwnerLocation() const
{
	const AActor* Owner = GetOwner();
	return Owner ? Owner->GetActorLocation() : FVector::ZeroVector;
}

bool UCombatFXComponent::IsOwnerInPhase2() const
{
	const AEnemyBoss* BossActor = Boss.Get();
	return BossActor && BossActor->IsInPhase2();
}

// ============================================================
// Shared spawning (static, also used by the anim notify preview)
// ============================================================

void UCombatFXComponent::ApplyEffectParameters(UNiagaraComponent* Component, const FLinearColor& Color, float Scale,
	FName InColorParameterName, FName InScaleParameterName)
{
	if (!Component)
	{
		return;
	}

	if (InColorParameterName != NAME_None)
	{
		Component->SetVariableLinearColor(InColorParameterName, Color);
	}

	if (InScaleParameterName != NAME_None)
	{
		Component->SetVariableFloat(InScaleParameterName, Scale);
	}
}

void UCombatFXComponent::SpawnEffectOnMesh(const UObject* WorldContext, USkeletalMeshComponent* Mesh, const FCombatFXEffect& Effect,
	const FVector& DefaultLocation, FName InColorParameterName, FName InScaleParameterName, float InDecalTraceDistance)
{
	if (!WorldContext || !Effect.HasAnything())
	{
		return;
	}

	UWorld* World = WorldContext->GetWorld();
	if (!World)
	{
		return;
	}

	const bool bHasSocket = Mesh && Effect.Socket != NAME_None && Mesh->DoesSocketExist(Effect.Socket);
	const FVector Location = (bHasSocket ? Mesh->GetSocketLocation(Effect.Socket) : DefaultLocation) + Effect.Offset;

	if (Effect.System)
	{
		UNiagaraComponent* Spawned = nullptr;

		if (Effect.bAttach && bHasSocket)
		{
			// Spawned inactive so Color / Scale are set before the first frame
			Spawned = UNiagaraFunctionLibrary::SpawnSystemAttached(Effect.System, Mesh, Effect.Socket,
				Effect.Offset, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, true, false);
		}
		else
		{
			Spawned = UNiagaraFunctionLibrary::SpawnSystemAtLocation(WorldContext, Effect.System, Location,
				FRotator::ZeroRotator, FVector(1.f), true, false);
		}

		if (Spawned)
		{
			ApplyEffectParameters(Spawned, Effect.Color, Effect.Scale, InColorParameterName, InScaleParameterName);
			Spawned->Activate(true);
		}
	}

	if (Effect.Sound)
	{
		const float Pitch = FMath::FRandRange(FMath::Min(Effect.PitchMin, Effect.PitchMax), FMath::Max(Effect.PitchMin, Effect.PitchMax));
		UGameplayStatics::PlaySoundAtLocation(WorldContext, Effect.Sound, Location, Effect.VolumeMultiplier, Pitch);
	}

	// No decals in the animation editor preview
	if (Effect.Decal && World->IsGameWorld())
	{
		SpawnDecalBelow(World, Effect, Location, Mesh ? Mesh->GetOwner() : nullptr, InDecalTraceDistance);
	}
}

void UCombatFXComponent::SpawnDecalBelow(UWorld* World, const FCombatFXEffect& Effect, const FVector& Location,
	const AActor* IgnoredActor, float TraceDistance)
{
	if (!World || !Effect.Decal)
	{
		return;
	}

	// Find the floor below (static geometry only, never the fighters)
	FHitResult Ground;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CombatFXDecal), false, IgnoredActor);
	const FVector End = Location - FVector(0.f, 0.f, TraceDistance);

	if (!World->LineTraceSingleByObjectType(Ground, Location, End, FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		return;
	}

	const float HalfSize = Effect.DecalSize * 0.5f;
	const FRotator Rotation(-90.f, 0.f, FMath::FRandRange(0.f, 360.f));

	UGameplayStatics::SpawnDecalAtLocation(World, Effect.Decal, FVector(20.f, HalfSize, HalfSize),
		Ground.ImpactPoint, Rotation, Effect.DecalLifetime);
}

// ============================================================
// Playback
// ============================================================

void UCombatFXComponent::PlayEffect(const FCombatFXEffect& Effect, const FVector& DefaultLocation)
{
	SpawnEffectOnMesh(this, GetOwnerMesh(), Effect, DefaultLocation,
		ColorParameterName, ScaleParameterName, DecalTraceDistance);
}

void UCombatFXComponent::PlayEffects(const TArray<FCombatFXEffect>& Effects, const FVector& DefaultLocation)
{
	for (const FCombatFXEffect& Effect : Effects)
	{
		PlayEffect(Effect, DefaultLocation);
	}
}

void UCombatFXComponent::PlayNotifyEffect(const FCombatFXEffect& Effect)
{
	// Plays even after death (deathblow blood lands on the final frames)
	USkeletalMeshComponent* Mesh = GetOwnerMesh();
	const FVector BodyCentre = Mesh ? Mesh->Bounds.Origin : GetOwnerLocation();
	PlayEffect(Effect, BodyCentre);
}

UNiagaraComponent* UCombatFXComponent::SpawnAttachedEffect(const FCombatFXEffect& Effect, FName FallbackSocket)
{
	if (!Effect.System)
	{
		return nullptr;
	}

	USkeletalMeshComponent* Mesh = GetOwnerMesh();
	USceneComponent* AttachTo = Mesh;
	FName AttachSocket = NAME_None;

	if (Mesh && Effect.Socket != NAME_None && Mesh->DoesSocketExist(Effect.Socket))
	{
		AttachSocket = Effect.Socket;
	}
	else if (Mesh && FallbackSocket != NAME_None && Mesh->DoesSocketExist(FallbackSocket))
	{
		AttachSocket = FallbackSocket;
	}

	if (!AttachTo)
	{
		AttachTo = GetOwner() ? GetOwner()->GetRootComponent() : nullptr;
	}

	if (!AttachTo)
	{
		return nullptr;
	}

	UNiagaraComponent* Spawned = UNiagaraFunctionLibrary::SpawnSystemAttached(Effect.System, AttachTo, AttachSocket,
		Effect.Offset, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, true, false);

	if (Spawned)
	{
		ApplyEffectParameters(Spawned, Effect.Color, Effect.Scale, ColorParameterName, ScaleParameterName);
		Spawned->Activate(true);
	}

	if (Effect.Sound)
	{
		const FVector SoundLocation = AttachTo->GetSocketLocation(AttachSocket);
		const float Pitch = FMath::FRandRange(FMath::Min(Effect.PitchMin, Effect.PitchMax), FMath::Max(Effect.PitchMin, Effect.PitchMax));
		UGameplayStatics::PlaySoundAtLocation(this, Effect.Sound, SoundLocation, Effect.VolumeMultiplier, Pitch);
	}

	return Spawned;
}

// ============================================================
// Footsteps (continuous: plays while moving, stops when standing)
// ============================================================

UAudioComponent* UCombatFXComponent::GetFootstepAudio(uint8 Mode) const
{
	if (Mode == FootstepWalk)
	{
		return WalkAudio;
	}
	if (Mode == FootstepRun)
	{
		return RunAudio;
	}
	return nullptr;
}

void UCombatFXComponent::UpdateFootsteps()
{
	const UCharacterMovementComponent* Move = Movement.Get();
	if (!Profile || !Move)
	{
		return;
	}

	uint8 Desired = FootstepNone;
	const float Speed = Move->Velocity.Size2D();

	if (!bDead && Move->IsMovingOnGround() && Speed >= Profile->MinFootstepSpeed)
	{
		// Small buffer so the sound does not flicker between walk and run near the threshold
		const float RunThreshold = (CurrentFootstepMode == FootstepRun)
			? Profile->RunSpeedThreshold * 0.85f
			: Profile->RunSpeedThreshold;

		const bool bRunning = Speed >= RunThreshold;
		const bool bHasWalk = Profile->WalkFootstep.Sound != nullptr;
		const bool bHasRun = Profile->RunFootstep.Sound != nullptr;

		// Uses the other sound when only one of them is set
		if (bRunning)
		{
			Desired = bHasRun ? FootstepRun : (bHasWalk ? FootstepWalk : FootstepNone);
		}
		else
		{
			Desired = bHasWalk ? FootstepWalk : (bHasRun ? FootstepRun : FootstepNone);
		}
	}

	// Started, stopped or switched between walk and run
	if (Desired != CurrentFootstepMode)
	{
		StopFootstepSound(CurrentFootstepMode, false);
		CurrentFootstepMode = Desired;
		StartFootstepSound(Desired);
		return;
	}

	// Sound files without Looping: restart while still moving
	if (Desired != FootstepNone)
	{
		UAudioComponent* Audio = GetFootstepAudio(Desired);
		if (IsValid(Audio) && !Audio->IsPlaying())
		{
			Audio->Play();
		}
	}
}

void UCombatFXComponent::StartFootstepSound(uint8 Mode)
{
	if (!Profile || Mode == FootstepNone)
	{
		return;
	}

	const FCombatFXEffect& Effect = (Mode == FootstepWalk) ? Profile->WalkFootstep : Profile->RunFootstep;
	if (!Effect.Sound)
	{
		return;
	}

	TObjectPtr<UAudioComponent>& Audio = (Mode == FootstepWalk) ? WalkAudio : RunAudio;

	// Created once, attached to the character, reused for every walk / run
	if (!IsValid(Audio))
	{
		USceneComponent* Root = GetOwner() ? GetOwner()->GetRootComponent() : nullptr;
		if (!Root)
		{
			return;
		}

		Audio = UGameplayStatics::SpawnSoundAttached(Effect.Sound, Root, NAME_None, FVector::ZeroVector,
			EAttachLocation::KeepRelativeOffset, true, Effect.VolumeMultiplier, 1.f, 0.f, nullptr, nullptr, false);

		if (!Audio)
		{
			return;
		}

		// Started below with a fade
		Audio->Stop();
	}

	const float Pitch = FMath::FRandRange(FMath::Min(Effect.PitchMin, Effect.PitchMax), FMath::Max(Effect.PitchMin, Effect.PitchMax));
	Audio->SetVolumeMultiplier(Effect.VolumeMultiplier);
	Audio->SetPitchMultiplier(Pitch);
	Audio->FadeIn(FMath::Max(Profile->FootstepFadeTime, 0.f), 1.f);
}

void UCombatFXComponent::StopFootstepSound(uint8 Mode, bool bImmediate)
{
	UAudioComponent* Audio = GetFootstepAudio(Mode);
	if (!IsValid(Audio) || !Audio->IsPlaying())
	{
		return;
	}

	const float FadeTime = Profile ? Profile->FootstepFadeTime : 0.f;

	if (bImmediate || FadeTime <= 0.f)
	{
		Audio->Stop();
	}
	else
	{
		Audio->FadeOut(FadeTime, 0.f);
	}
}

// ============================================================
// Trails
// ============================================================

void UCombatFXComponent::HandleAttackStarted(FName ActionName)
{
	CurrentAttackName = ActionName;
}

void UCombatFXComponent::HandleHitWindowStarted(FName SocketName)
{
	if (bDead)
	{
		return;
	}

	StopTrails();
	CurrentWindowSocket = SocketName;

	// Remember which limb this attack uses (parry glint on the next swing)
	if (CurrentAttackName != NAME_None)
	{
		LearnedAttackSockets.Add(CurrentAttackName, SocketName);
	}

	const FCombatLimbFX* Limb = Profile ? Profile->FindLimb(SocketName) : nullptr;
	if (!Limb)
	{
		return;
	}

	// First swing of an attack: the glint could not be placed earlier
	const UCombatComponent* OwnerCombat = Combat.Get();
	if (OwnerCombat && OwnerCombat->IsParryWindowOpen() && !ActiveGlint)
	{
		StartGlint(*Limb);
	}

	USkeletalMeshComponent* Mesh = GetOwnerMesh();
	const FVector WindowLocation = (Mesh && Mesh->DoesSocketExist(SocketName))
		? Mesh->GetSocketLocation(SocketName) : GetOwnerLocation();

	PlayEffect(Limb->WindowStart, WindowLocation);
	StartTrails(*Limb, SocketName);
}

void UCombatFXComponent::HandleHitWindowEnded(FName SocketName)
{
	CurrentWindowSocket = NAME_None;
	StopTrails();
}

void UCombatFXComponent::StartTrails(const FCombatLimbFX& Limb, FName WindowSocket)
{
	USkeletalMeshComponent* Mesh = GetOwnerMesh();
	if (!Limb.Trail || !Mesh)
	{
		return;
	}

	// Colour: Counter Break override > phase 2 colour > normal
	FLinearColor Color = Limb.TrailColor;

	if (Limb.bUsePhase2TrailColor && IsOwnerInPhase2())
	{
		Color = Limb.Phase2TrailColor;
	}

	const UCombatComponent* OwnerCombat = Combat.Get();
	if (Profile && Profile->bOverrideCounterBreakTrailColor
		&& OwnerCombat && OwnerCombat->GetCombatState() == ECombatState::CounterBreaking)
	{
		Color = Profile->CounterBreakTrailColor;
	}

	TArray<FName> Sockets = Limb.TrailSockets;
	if (Sockets.Num() == 0)
	{
		Sockets.Add(WindowSocket);
	}

	for (const FName& Socket : Sockets)
	{
		if (Socket == NAME_None || !Mesh->DoesSocketExist(Socket))
		{
			continue;
		}

		UNiagaraComponent* Trail = UNiagaraFunctionLibrary::SpawnSystemAttached(Limb.Trail, Mesh, Socket,
			FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::SnapToTarget, true, false);

		if (Trail)
		{
			ApplyEffectParameters(Trail, Color, Limb.TrailScale, ColorParameterName, ScaleParameterName);
			Trail->Activate(true);
			ActiveTrails.Add(Trail);
		}
	}
}

void UCombatFXComponent::StopTrails()
{
	// Deactivate (not destroy): ribbons fade out naturally, then auto-destroy
	for (UNiagaraComponent* Trail : ActiveTrails)
	{
		if (IsValid(Trail))
		{
			Trail->Deactivate();
		}
	}

	ActiveTrails.Reset();
}

// ============================================================
// Parry glint
// ============================================================

void UCombatFXComponent::HandleParryWindowChanged(bool bOpen)
{
	if (!bOpen || bDead)
	{
		StopGlint();
		return;
	}

	if (!Profile)
	{
		return;
	}

	// Strike already in progress, or a limb learned from a previous swing of this attack
	FName LimbSocket = CurrentWindowSocket;
	if (LimbSocket == NAME_None)
	{
		if (const FName* Learned = LearnedAttackSockets.Find(CurrentAttackName))
		{
			LimbSocket = *Learned;
		}
	}

	// Unknown yet: HandleHitWindowStarted places it when the strike begins
	if (LimbSocket == NAME_None)
	{
		return;
	}

	if (const FCombatLimbFX* Limb = Profile->FindLimb(LimbSocket))
	{
		StartGlint(*Limb);
	}
}

void UCombatFXComponent::StartGlint(const FCombatLimbFX& Limb)
{
	if (!Limb.ParryGlint.System)
	{
		return;
	}

	StopGlint();
	ActiveGlint = SpawnAttachedEffect(Limb.ParryGlint, Limb.Socket);
}

void UCombatFXComponent::StopGlint()
{
	if (IsValid(ActiveGlint))
	{
		ActiveGlint->Deactivate();
	}

	ActiveGlint = nullptr;
}

// ============================================================
// Hits
// ============================================================

void UCombatFXComponent::HandleHitResolved(const FCombatHitInfo& HitInfo, ECombatHitResult Result, AActor* OtherActor, bool bOwnerWasAttacker)
{
	if (!Profile || Result == ECombatHitResult::Evaded)
	{
		return;
	}

	const FVector HitLocation = HitInfo.HitLocation;

	// ---------- Weapon half (attacker) ----------
	if (bOwnerWasAttacker)
	{
		if (Result == ECombatHitResult::Parried)
		{
			PlayEffects(Profile->ParryDealt, HitLocation);
			return;
		}

		const FCombatLimbFX* Limb = Profile->FindLimb(HitInfo.AttackSocket);
		if (!Limb)
		{
			return;
		}

		if (Result == ECombatHitResult::Blocked)
		{
			PlayEffect(Limb->BlockedImpact, HitLocation);
		}
		else if (Result == ECombatHitResult::Hit)
		{
			PlayEffect(Limb->HitImpact, HitLocation);
		}
		return;
	}

	// ---------- Body half (defender) ----------
	switch (Result)
	{
	case ECombatHitResult::Parried:
		PlayEffects(Profile->ParryReceived, HitLocation);
		break;

	case ECombatHitResult::Blocked:
		// Characters without block logic (the player) never play block effects
		if (!Profile->bCanBlock)
		{
			break;
		}
		PlayEffects(Profile->BlockReceived, HitLocation);
		if (HitInfo.PostureDamage > 0.f)
		{
			PlayEffects(Profile->GuardCrackReceived, HitLocation);
		}
		break;

	case ECombatHitResult::Hit:
		PlayEffects(Profile->HitReceived, HitLocation);
		if (HitInfo.Damage >= Profile->HeavyHitThreshold)
		{
			PlayEffects(Profile->HeavyHitReceived, HitLocation);
		}
		if (const UEnemyCombatComponent* Enemy = EnemyCombat.Get())
		{
			if (Enemy->IsPostureBroken())
			{
				PlayEffects(Profile->HitWhilePostureBroken, HitLocation);
			}
		}
		break;

	default:
		break;
	}
}

// ============================================================
// Moments
// ============================================================

void UCombatFXComponent::HandlePostureBroken(FName ActionName)
{
	if (Profile && !bDead)
	{
		PlayEffects(Profile->PostureBroken, GetOwnerLocation());
	}
}

void UCombatFXComponent::HandleFinalStunStarted(FName ActionName)
{
	if (!Profile || bDead || bFinalStunActive)
	{
		return;
	}

	bFinalStunActive = true;
	PlayEffects(Profile->FinalStunStart, GetOwnerLocation());
	StartLoops(Profile->FinalStunLoop, FinalStunLoops);
}

void UCombatFXComponent::HandleBossTitleChanged(const FText& NewTitle)
{
	StartPhase2();
}

void UCombatFXComponent::StartPhase2()
{
	if (!Profile || bDead || bPhase2Active)
	{
		return;
	}

	bPhase2Active = true;
	PlayEffects(Profile->Phase2Start, GetOwnerLocation());
	StartLoops(Profile->Phase2Loop, Phase2Loops);
}

void UCombatFXComponent::HandleDeath(UHealthComponent* DeadHealth, AActor* DamageInstigator)
{
	if (bDead)
	{
		return;
	}

	bDead = true;

	// Silence footsteps, stop ticking
	StopFootstepSound(CurrentFootstepMode, false);
	CurrentFootstepMode = FootstepNone;
	SetComponentTickEnabled(false);

	StopEverything();

	if (Profile)
	{
		PlayEffects(Profile->Death, GetOwnerLocation());
	}
}

// ============================================================
// Loops
// ============================================================

void UCombatFXComponent::StartLoops(const TArray<FCombatFXEffect>& Effects, TArray<TObjectPtr<UNiagaraComponent>>& OutComponents)
{
	StopLoops(OutComponents);

	for (const FCombatFXEffect& Effect : Effects)
	{
		if (UNiagaraComponent* Spawned = SpawnAttachedEffect(Effect, NAME_None))
		{
			OutComponents.Add(Spawned);
		}
	}
}

void UCombatFXComponent::StopLoops(TArray<TObjectPtr<UNiagaraComponent>>& Components)
{
	for (UNiagaraComponent* Component : Components)
	{
		if (IsValid(Component))
		{
			Component->Deactivate();
		}
	}

	Components.Reset();
}

void UCombatFXComponent::CheckLoops()
{
	if (bDead)
	{
		return;
	}

	// Final stun ended (timeout): switch the aura off
	if (bFinalStunActive)
	{
		const UEnemyCombatComponent* Enemy = EnemyCombat.Get();
		if (!Enemy || !Enemy->IsInFinalStun())
		{
			bFinalStunActive = false;
			StopLoops(FinalStunLoops);
		}
	}

	// Safety: phase 2 started without the title event
	if (!bPhase2Active && IsOwnerInPhase2())
	{
		StartPhase2();
	}
}

void UCombatFXComponent::StopEverything()
{
	StopTrails();
	StopGlint();
	StopLoops(FinalStunLoops);
	StopLoops(Phase2Loops);
	bFinalStunActive = false;
}
