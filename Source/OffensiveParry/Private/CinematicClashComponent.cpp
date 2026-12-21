// Fill out your copyright notice in the Description page of Project Settings.

#include "CinematicClashComponent.h"
#include "CombatComponent.h"
#include "LockOnComponent.h"
#include "AIController.h"
#include "Animation/AnimMontage.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Misc/App.h"

namespace
{
	FClashCameraShot MakeShot(float Duration,
		float StartAngle, float EndAngle,
		float StartDistance, float EndDistance,
		float StartHeight, float EndHeight,
		float StartFOV, float EndFOV,
		float LookAtSideOffset, float BlendInTime)
	{
		FClashCameraShot Shot;
		Shot.Duration = Duration;
		Shot.StartAngle = StartAngle;
		Shot.EndAngle = EndAngle;
		Shot.StartDistance = StartDistance;
		Shot.EndDistance = EndDistance;
		Shot.StartHeight = StartHeight;
		Shot.EndHeight = EndHeight;
		Shot.StartFieldOfView = StartFOV;
		Shot.EndFieldOfView = EndFOV;
		Shot.LookAtSideOffset = LookAtSideOffset;
		Shot.BlendInTime = BlendInTime;
		return Shot;
	}

	float Ease(float Alpha)
	{
		return FMath::InterpEaseInOut(0.f, 1.f, FMath::Clamp(Alpha, 0.f, 1.f), 2.f);
	}
}

UCinematicClashComponent::UCinematicClashComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false; // Ticks only during a clash
	PrimaryComponentTick.TickGroup = TG_PostPhysics;    // Camera follows final character positions

	//                 Dur   Angle         Distance      Height        FOV         Side   Blend
	// 0: Establishing - wide crane down while orbiting the side
	Shots.Add(MakeShot(3.0f, 70.f, 110.f, 700.f, 560.f, 170.f, 50.f, 70.f, 62.f, 0.f, 0.0f));
	// 1: Over the player's shoulder - slow dolly in, boss framed on a third
	Shots.Add(MakeShot(2.5f, 20.f, 35.f, 420.f, 360.f, 60.f, 50.f, 58.f, 52.f, 70.f, 0.0f));
	// 2: Low heroic sweep - camera swings in smoothly from the previous shot
	Shots.Add(MakeShot(2.5f, -130.f, -70.f, 480.f, 440.f, -40.f, -20.f, 72.f, 66.f, 0.f, 0.6f));
	// 3: Over the boss's shoulder - player framed on a third
	Shots.Add(MakeShot(2.5f, 165.f, 145.f, 420.f, 360.f, 60.f, 50.f, 58.f, 52.f, -70.f, 0.0f));
	// 4: High wide orbit - big sweeping move
	Shots.Add(MakeShot(3.0f, -150.f, -220.f, 750.f, 620.f, 230.f, 140.f, 66.f, 60.f, 0.f, 0.8f));
}

void UCinematicClashComponent::BeginPlay()
{
	Super::BeginPlay();

	ClashBoss = Cast<ACharacter>(GetOwner());
}

void UCinematicClashComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bClashActive)
	{
		EndClash(true);
	}

	Super::EndPlay(EndPlayReason);
}

// ============================================================
// Clash flow
// ============================================================

bool UCinematicClashComponent::HasValidBeat() const
{
	for (const FClashBeat& Beat : Beats)
	{
		if (Beat.IsValid())
		{
			return true;
		}
	}
	return false;
}

bool UCinematicClashComponent::ForceStartClash(ACharacter* Player)
{
	if (bClashActive || bHasClashed || !ClashBoss || !Player || !HasValidBeat())
	{
		return false;
	}

	const UCombatComponent* BossCombatComp = ClashBoss->FindComponentByClass<UCombatComponent>();
	const UCombatComponent* PlayerCombatComp = Player->FindComponentByClass<UCombatComponent>();

	if (!BossCombatComp || !PlayerCombatComp || BossCombatComp->IsDead() || PlayerCombatComp->IsDead())
	{
		return false;
	}

	// Once per battle (a level reload on retry resets it)
	bHasClashed = true;

	// Playing the cinematic montages interrupts every action on both fighters
	// (grabs release cleanly on both sides through the grab cleanup)
	return StartClash(Player);
}

void UCinematicClashComponent::AbortClash()
{
	EndClash(true);
}

APlayerController* UCinematicClashComponent::GetPlayerController() const
{
	return ClashPlayer ? Cast<APlayerController>(ClashPlayer->GetController()) : nullptr;
}

bool UCinematicClashComponent::StartClash(ACharacter* Player)
{
	ClashPlayer = Player;
	BossCombat = ClashBoss->FindComponentByClass<UCombatComponent>();
	PlayerCombat = Player->FindComponentByClass<UCombatComponent>();

	ActiveBeatOrder.Reset();
	for (int32 i = 0; i < Beats.Num(); ++i)
	{
		if (Beats[i].IsValid())
		{
			ActiveBeatOrder.Add(i);
		}
	}

	if (PlayMode == EClashPlayMode::RandomSingle && ActiveBeatOrder.Num() > 1)
	{
		const int32 Pick = ActiveBeatOrder[FMath::RandRange(0, ActiveBeatOrder.Num() - 1)];
		ActiveBeatOrder.Reset();
		ActiveBeatOrder.Add(Pick);
	}

	AlignFighters();

	APlayerController* PC = GetPlayerController();
	if (PC)
	{
		Player->DisableInput(PC);
	}

	bPlayerWasLockedOn = false;
	if (ULockOnComponent* LockOn = Player->FindComponentByClass<ULockOnComponent>())
	{
		bPlayerWasLockedOn = LockOn->IsLockedOn();
		LockOn->ClearLockOn();
	}

	if (AAIController* AI = Cast<AAIController>(ClashBoss->GetController()))
	{
		AI->StopMovement();
		AI->ClearFocus(EAIFocusPriority::Gameplay);
	}

	bClashActive = true;
	CurrentBeat = INDEX_NONE;

	if (!PlayNextBeat())
	{
		EndClash(true);
		return false;
	}

	BindImpactNotifies(true);
	SpawnCinematicCamera(PC);

	ImpactTrauma = 0.f;
	HitstopRemaining = 0.f;
	SlowMoRemaining = (IntroSlowMoTimeScale < 1.f) ? IntroSlowMoDuration : 0.f;
	ApplyTimeDilation();

	SetComponentTickEnabled(true);

	OnClashStarted.Broadcast();
	return true;
}

void UCinematicClashComponent::AlignFighters()
{
	const FVector PlayerLocation = ClashPlayer->GetActorLocation();

	FVector Direction = (ClashBoss->GetActorLocation() - PlayerLocation).GetSafeNormal2D();
	if (Direction.IsNearlyZero())
	{
		Direction = ClashPlayer->GetActorForwardVector().GetSafeNormal2D();
	}

	const FRotator PlayerRotation(0.f, Direction.Rotation().Yaw, 0.f);
	ClashPlayer->SetActorRotation(PlayerRotation);

	FVector BossLocation = PlayerLocation + PlayerRotation.RotateVector(FVector(ClashForwardOffset, ClashSideOffset, 0.f));
	BossLocation.Z = ClashBoss->GetActorLocation().Z;

	const FRotator BossRotation(0.f, PlayerRotation.Yaw + 180.f + BossYawOffset, 0.f);
	ClashBoss->SetActorLocationAndRotation(BossLocation, BossRotation, false, nullptr, ETeleportType::TeleportPhysics);

	if (AController* BossController = ClashBoss->GetController())
	{
		BossController->SetControlRotation(BossRotation);
	}
}

bool UCinematicClashComponent::PlayNextBeat()
{
	++CurrentBeat;
	if (!ActiveBeatOrder.IsValidIndex(CurrentBeat))
	{
		return false;
	}

	const FClashBeat& Beat = Beats[ActiveBeatOrder[CurrentBeat]];
	UCombatComponent* PlayerCombatComp = PlayerCombat.Get();
	UCombatComponent* BossCombatComp = BossCombat.Get();

	if (!PlayerCombatComp || !BossCombatComp
		|| !PlayerCombatComp->PlayCinematicMontage(Beat.PlayerMontage, Beat.PlayRate)
		|| !BossCombatComp->PlayCinematicMontage(Beat.BossMontage, Beat.PlayRate))
	{
		return false;
	}

	const float Length = FMath::Min(Beat.PlayerMontage->GetPlayLength(), Beat.BossMontage->GetPlayLength()) / Beat.PlayRate;
	const bool bIsLastBeat = CurrentBeat == ActiveBeatOrder.Num() - 1;
	const float Delay = FMath::Max(0.1f, Length - (bIsLastBeat ? EndBlendTime : BeatBlendTime));

	GetWorld()->GetTimerManager().SetTimer(BeatTimerHandle, this, &UCinematicClashComponent::OnBeatTimerElapsed, Delay, false);
	return true;
}

void UCinematicClashComponent::OnBeatTimerElapsed()
{
	if (!PlayNextBeat())
	{
		EndClash(false);
	}
}

void UCinematicClashComponent::EndClash(bool bAborted)
{
	if (!bClashActive)
	{
		return;
	}

	bClashActive = false;
	SetComponentTickEnabled(false);

	GetWorld()->GetTimerManager().ClearTimer(BeatTimerHandle);
	ResetTimeDilation();
	BindImpactNotifies(false);

	if (UCombatComponent* PlayerCombatComp = PlayerCombat.Get())
	{
		PlayerCombatComp->StopCinematic(EndBlendTime);
	}
	if (UCombatComponent* BossCombatComp = BossCombat.Get())
	{
		BossCombatComp->StopCinematic(EndBlendTime);
	}

	APlayerController* PC = GetPlayerController();
	ReleaseCamera(PC);

	if (ClashPlayer)
	{
		if (PC)
		{
			ClashPlayer->EnableInput(PC);
		}

		if (ClashBoss)
		{
			if (AAIController* AI = Cast<AAIController>(ClashBoss->GetController()))
			{
				AI->SetFocus(ClashPlayer);
			}
		}

		if (bPlayerWasLockedOn)
		{
			if (ULockOnComponent* LockOn = ClashPlayer->FindComponentByClass<ULockOnComponent>())
			{
				LockOn->TryLockOn();
			}
		}
	}

	bPlayerWasLockedOn = false;
	ClashPlayer = nullptr;
	ActiveBeatOrder.Reset();
	CurrentBeat = INDEX_NONE;

	OnClashEnded.Broadcast();
}

// ============================================================
// Tick
// ============================================================

void UCinematicClashComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bClashActive)
	{
		return;
	}

	const UCombatComponent* PlayerCombatComp = PlayerCombat.Get();
	const UCombatComponent* BossCombatComp = BossCombat.Get();

	if (!IsValid(ClashPlayer) || !IsValid(ClashBoss) || !PlayerCombatComp || !BossCombatComp
		|| !PlayerCombatComp->IsInCinematic() || !BossCombatComp->IsInCinematic())
	{
		EndClash(true);
		return;
	}

	// Real (undilated) time for effects, so slow-mo and hitstop don't freeze them
	const float RealDeltaTime = static_cast<float>(FApp::GetDeltaTime());

	UpdateTimeDilation(RealDeltaTime);
	UpdateCamera(DeltaTime, RealDeltaTime);
}

// ============================================================
// Camera
// ============================================================

void UCinematicClashComponent::SpawnCinematicCamera(APlayerController* PC)
{
	if (!PC || Shots.Num() == 0)
	{
		return;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = GetOwner();
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	CinematicCamera = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!CinematicCamera)
	{
		return;
	}

	UCameraComponent* Camera = CinematicCamera->GetCameraComponent();
	Camera->SetConstraintAspectRatio(bLetterbox);
	Camera->SetAspectRatio(LetterboxAspectRatio);

	// Shot order: establishing shot first, the rest shuffled
	ShotOrder.Reset();
	for (int32 i = 0; i < Shots.Num(); ++i)
	{
		ShotOrder.Add(i);
	}

	if (bShuffleShots && ShotOrder.Num() > 2)
	{
		for (int32 i = ShotOrder.Num() - 1; i > 1; --i)
		{
			ShotOrder.Swap(i, FMath::RandRange(1, i));
		}
	}

	ShotCursor = 0;
	ShotTime = 0.f;
	CameraNoiseTime = FMath::FRandRange(0.f, 100.f);
	bHasBlendSource = false;
	SmoothedFightYaw = (ClashBoss->GetActorLocation() - ClashPlayer->GetActorLocation()).Rotation().Yaw;

	UpdateCamera(0.f, 0.f);
	PC->SetViewTargetWithBlend(CinematicCamera, CameraBlendInTime, VTBlend_Cubic);
}

void UCinematicClashComponent::AdvanceShot()
{
	BlendFromLocation = LastBaseLocation;
	BlendFromRotation = LastBaseRotation;
	BlendFromFOV = LastBaseFOV;
	bHasBlendSource = true;

	ShotCursor = (ShotCursor + 1) % ShotOrder.Num();
	ShotTime = 0.f;
}

void UCinematicClashComponent::ComputeShotPose(const FClashCameraShot& Shot, float Alpha,
	FVector& OutLocation, FRotator& OutRotation, float& OutFOV) const
{
	const float A = Ease(Alpha);

	const float Angle = FMath::Lerp(Shot.StartAngle, Shot.EndAngle, A);
	float Distance = FMath::Lerp(Shot.StartDistance, Shot.EndDistance, A);
	const float Height = FMath::Lerp(Shot.StartHeight, Shot.EndHeight, A);
	OutFOV = FMath::Lerp(Shot.StartFieldOfView, Shot.EndFieldOfView, A);

	const FVector PlayerLocation = ClashPlayer->GetActorLocation();
	const FVector BossLocation = ClashBoss->GetActorLocation();
	const FVector Focus = (PlayerLocation + BossLocation) * 0.5f + FVector(0.f, 0.f, CameraFocusHeight);

	// Direction from the focus to the camera (0 = behind the player)
	const float CameraYaw = SmoothedFightYaw + 180.f + Angle;
	const FVector OutDirection = FRotator(0.f, CameraYaw, 0.f).Vector();
	const FVector CameraRight = FRotator(0.f, CameraYaw + 180.f, 0.f).RotateVector(FVector::RightVector);

	// Auto framing: never closer than needed to fit both full bodies
	if (bAutoFrame)
	{
		const float Separation = FMath::Abs(FVector::DotProduct(BossLocation - PlayerLocation, CameraRight));
		const float HalfHorizontal = FMath::DegreesToRadians(OutFOV * 0.5f);
		const float Aspect = bLetterbox ? LetterboxAspectRatio : (16.f / 9.f);
		const float HalfVertical = FMath::Atan(FMath::Tan(HalfHorizontal) / Aspect);

		const float WidthDistance = ((Separation + FramingPadding * 2.f) * 0.5f) / FMath::Tan(HalfHorizontal);
		const float HeightDistance = (FramingHeight * 0.5f) / FMath::Tan(HalfVertical);

		Distance = FMath::Max(Distance, FMath::Max(WidthDistance, HeightDistance) * AutoFrameMargin);
	}

	FVector CameraLocation = Focus + OutDirection * Distance + FVector(0.f, 0.f, Height);

	// Pull in if a wall is in the way
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ClashCamera), false, ClashBoss);
	Params.AddIgnoredActor(ClashPlayer);
	Params.AddIgnoredActor(CinematicCamera);

	FHitResult Hit;
	if (GetWorld()->SweepSingleByChannel(Hit, Focus, CameraLocation, FQuat::Identity, ECC_Camera,
		FCollisionShape::MakeSphere(12.f), Params))
	{
		CameraLocation = Hit.Location;
	}

	const FVector LookAt = Focus + CameraRight * Shot.LookAtSideOffset;

	OutLocation = CameraLocation;
	OutRotation = (LookAt - CameraLocation).Rotation();
}

void UCinematicClashComponent::UpdateCamera(float DeltaTime, float RealDeltaTime)
{
	if (!CinematicCamera || !ClashPlayer || !ClashBoss || ShotOrder.Num() == 0)
	{
		return;
	}

	// Follow the fight line smoothly as the fighters circle each other
	const FVector FightLine = (ClashBoss->GetActorLocation() - ClashPlayer->GetActorLocation()).GetSafeNormal2D();
	if (!FightLine.IsNearlyZero())
	{
		const float TargetYaw = FightLine.Rotation().Yaw;
		SmoothedFightYaw = (DeltaTime > 0.f)
			? FMath::RInterpTo(FRotator(0.f, SmoothedFightYaw, 0.f), FRotator(0.f, TargetYaw, 0.f), DeltaTime, FightLineSmoothing).Yaw
			: TargetYaw;
	}

	// Shot progression (game time, so slow-mo slows the camera move too)
	ShotTime += DeltaTime;
	if (ShotTime >= Shots[ShotOrder[ShotCursor]].Duration)
	{
		AdvanceShot();
	}

	const FClashCameraShot& Shot = Shots[ShotOrder[ShotCursor]];

	FVector Location;
	FRotator Rotation;
	float FOV;
	ComputeShotPose(Shot, ShotTime / Shot.Duration, Location, Rotation, FOV);

	// Smooth swing from the previous shot (0 blend = hard cut)
	if (bHasBlendSource && Shot.BlendInTime > 0.f && ShotTime < Shot.BlendInTime)
	{
		const float BlendAlpha = Ease(ShotTime / Shot.BlendInTime);
		Location = FMath::Lerp(BlendFromLocation, Location, BlendAlpha);
		Rotation = FQuat::Slerp(BlendFromRotation.Quaternion(), Rotation.Quaternion(), BlendAlpha).Rotator();
		FOV = FMath::Lerp(BlendFromFOV, FOV, BlendAlpha);
	}

	LastBaseLocation = Location;
	LastBaseRotation = Rotation;
	LastBaseFOV = FOV;

	// Handheld drift + impact shake (real time)
	CameraNoiseTime += RealDeltaTime;

	const float HandheldT = CameraNoiseTime * HandheldFrequency;
	FVector LocalOffset(
		FMath::PerlinNoise1D(HandheldT + 3.1f),
		FMath::PerlinNoise1D(HandheldT + 17.3f),
		FMath::PerlinNoise1D(HandheldT + 41.9f));
	LocalOffset *= HandheldLocationAmplitude;

	FRotator RotationOffset(
		FMath::PerlinNoise1D(HandheldT + 71.1f) * HandheldRotationAmplitude,
		FMath::PerlinNoise1D(HandheldT + 93.7f) * HandheldRotationAmplitude,
		FMath::PerlinNoise1D(HandheldT + 11.5f) * HandheldRotationAmplitude * 0.5f);

	if (ImpactTrauma > 0.f)
	{
		const float Shake = ImpactTrauma * ImpactTrauma;
		const float ImpactT = CameraNoiseTime * 18.f;

		LocalOffset += FVector(
			FMath::PerlinNoise1D(ImpactT + 5.f),
			FMath::PerlinNoise1D(ImpactT + 25.f),
			FMath::PerlinNoise1D(ImpactT + 45.f)) * ImpactShakeLocation * Shake;

		RotationOffset += FRotator(
			FMath::PerlinNoise1D(ImpactT + 65.f) * ImpactShakeRotation * Shake,
			FMath::PerlinNoise1D(ImpactT + 85.f) * ImpactShakeRotation * Shake,
			FMath::PerlinNoise1D(ImpactT + 105.f) * ImpactShakeRotation * Shake);

		FOV -= ImpactFOVKick * Shake;
		ImpactTrauma = FMath::Max(0.f, ImpactTrauma - ImpactRecoverySpeed * RealDeltaTime);
	}

	Location += Rotation.RotateVector(LocalOffset);
	Rotation += RotationOffset;

	CinematicCamera->SetActorLocationAndRotation(Location, Rotation);
	CinematicCamera->GetCameraComponent()->SetFieldOfView(FOV);
}

void UCinematicClashComponent::ReleaseCamera(APlayerController* PC)
{
	if (PC && ClashPlayer)
	{
		if (ClashBoss)
		{
			FRotator LookAtBoss = (ClashBoss->GetActorLocation() - ClashPlayer->GetActorLocation()).Rotation();
			LookAtBoss.Pitch = -10.f;
			LookAtBoss.Roll = 0.f;
			PC->SetControlRotation(LookAtBoss);
		}

		PC->SetViewTargetWithBlend(ClashPlayer, CameraBlendOutTime, VTBlend_Cubic);
	}

	if (CinematicCamera)
	{
		CinematicCamera->SetLifeSpan(CameraBlendOutTime + 0.2f);
		CinematicCamera = nullptr;
	}
}

// ============================================================
// Impacts
// ============================================================

void UCinematicClashComponent::BindImpactNotifies(bool bBind)
{
	if (bBind)
	{
		BoundPlayerAnim = (ClashPlayer && ClashPlayer->GetMesh()) ? ClashPlayer->GetMesh()->GetAnimInstance() : nullptr;
		BoundBossAnim = (ClashBoss && ClashBoss->GetMesh()) ? ClashBoss->GetMesh()->GetAnimInstance() : nullptr;

		if (UAnimInstance* PlayerAnim = BoundPlayerAnim.Get())
		{
			PlayerAnim->OnPlayMontageNotifyBegin.AddUniqueDynamic(this, &UCinematicClashComponent::OnFighterMontageNotify);
		}
		if (UAnimInstance* BossAnim = BoundBossAnim.Get())
		{
			BossAnim->OnPlayMontageNotifyBegin.AddUniqueDynamic(this, &UCinematicClashComponent::OnFighterMontageNotify);
		}
	}
	else
	{
		if (UAnimInstance* PlayerAnim = BoundPlayerAnim.Get())
		{
			PlayerAnim->OnPlayMontageNotifyBegin.RemoveDynamic(this, &UCinematicClashComponent::OnFighterMontageNotify);
		}
		if (UAnimInstance* BossAnim = BoundBossAnim.Get())
		{
			BossAnim->OnPlayMontageNotifyBegin.RemoveDynamic(this, &UCinematicClashComponent::OnFighterMontageNotify);
		}

		BoundPlayerAnim = nullptr;
		BoundBossAnim = nullptr;
	}
}

void UCinematicClashComponent::OnFighterMontageNotify(FName NotifyName, const FBranchingPointNotifyPayload& BranchingPointPayload)
{
	if (!bClashActive)
	{
		return;
	}

	if (NotifyName == HeavyImpactNotifyName)
	{
		TriggerImpact(true);
	}
	else if (NotifyName == LightImpactNotifyName)
	{
		TriggerImpact(false);
	}
}

void UCinematicClashComponent::TriggerImpact(bool bHeavy)
{
	ImpactTrauma = FMath::Max(ImpactTrauma, bHeavy ? 1.f : 0.6f);
	HitstopRemaining = FMath::Max(HitstopRemaining, bHeavy ? HeavyHitstopDuration : LightHitstopDuration);
	ApplyTimeDilation();
}

// ============================================================
// Time dilation
// ============================================================

void UCinematicClashComponent::UpdateTimeDilation(float RealDeltaTime)
{
	SlowMoRemaining = FMath::Max(0.f, SlowMoRemaining - RealDeltaTime);
	HitstopRemaining = FMath::Max(0.f, HitstopRemaining - RealDeltaTime);
	ApplyTimeDilation();
}

void UCinematicClashComponent::ApplyTimeDilation()
{
	float Scale = 1.f;

	if (SlowMoRemaining > 0.f)
	{
		Scale = FMath::Min(Scale, IntroSlowMoTimeScale);
	}
	if (HitstopRemaining > 0.f)
	{
		Scale = FMath::Min(Scale, HitstopTimeScale);
	}

	// Compare against the real global value, so anything else touching it gets corrected every frame
	if (!FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(this), Scale))
	{
		UGameplayStatics::SetGlobalTimeDilation(this, Scale);
	}
}

void UCinematicClashComponent::ResetTimeDilation()
{
	SlowMoRemaining = 0.f;
	HitstopRemaining = 0.f;

	if (!FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(this), 1.f))
	{
		UGameplayStatics::SetGlobalTimeDilation(this, 1.f);
	}
}
