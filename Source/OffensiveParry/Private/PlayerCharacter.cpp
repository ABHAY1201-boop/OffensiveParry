// Fill out your copyright notice in the Description page of Project Settings.

#include "PlayerCharacter.h"
#include "PlayerCombatComponent.h"
#include "LockOnComponent.h"
#include "HealthComponent.h"
#include "OffensiveParryGameMode.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "Engine/World.h"

APlayerCharacter::APlayerCharacter()
{
	PrimaryActorTick.bCanEverTick = false;

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	GetCharacterMovement()->bOrientRotationToMovement = true;
	GetCharacterMovement()->RotationRate = FRotator(0.f, 540.f, 0.f);

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 400.f;
	CameraBoom->SocketOffset = FVector(0.f, 0.f, 60.f);
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 10.f;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	CombatComponent = CreateDefaultSubobject<UPlayerCombatComponent>(TEXT("CombatComponent"));
	LockOnComponent = CreateDefaultSubobject<ULockOnComponent>(TEXT("LockOnComponent"));
	HealthComponent = CreateDefaultSubobject<UHealthComponent>(TEXT("HealthComponent"));
}

void APlayerCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (LockOnComponent)
	{
		LockOnComponent->OnTargetChanged.AddUniqueDynamic(this, &APlayerCharacter::OnLockOnTargetChanged);
	}

	if (HealthComponent)
	{
		HealthComponent->OnDeath.AddUniqueDynamic(this, &APlayerCharacter::OnHealthDepleted);
	}

	UpdateMovementSpeed();

	if (APlayerController* PlayerController = Cast<APlayerController>(Controller))
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem =
			ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PlayerController->GetLocalPlayer()))
		{
			Subsystem->AddMappingContext(DefaultMappingContext, 0);
		}
	}
}

void APlayerCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (!EnhancedInput)
	{
		return;
	}

	EnhancedInput->BindAction(MoveAction, ETriggerEvent::Triggered, this, &APlayerCharacter::Move);
	EnhancedInput->BindAction(LookAction, ETriggerEvent::Triggered, this, &APlayerCharacter::Look);
	EnhancedInput->BindAction(JumpAction, ETriggerEvent::Started, this, &APlayerCharacter::StartJump);
	EnhancedInput->BindAction(JumpAction, ETriggerEvent::Completed, this, &ACharacter::StopJumping);
	EnhancedInput->BindAction(RunAction, ETriggerEvent::Started, this, &APlayerCharacter::StartRun);
	EnhancedInput->BindAction(RunAction, ETriggerEvent::Completed, this, &APlayerCharacter::StopRun);

	if (LockOnAction)
	{
		EnhancedInput->BindAction(LockOnAction, ETriggerEvent::Started, this, &APlayerCharacter::ToggleLockOn);
	}

	if (CombatComponent)
	{
		TArray<const UInputAction*> PrimaryActions;
		TArray<const UInputAction*> ModifierActions;
		CombatComponent->GetInputActions(PrimaryActions, ModifierActions);

		for (const UInputAction* Action : PrimaryActions)
		{
			EnhancedInput->BindAction(Action, ETriggerEvent::Started, this, &APlayerCharacter::OnCombatPrimaryStarted);
			EnhancedInput->BindAction(Action, ETriggerEvent::Completed, this, &APlayerCharacter::OnCombatPrimaryCompleted);
		}

		for (const UInputAction* Action : ModifierActions)
		{
			EnhancedInput->BindAction(Action, ETriggerEvent::Started, this, &APlayerCharacter::OnCombatModifierStarted);
			EnhancedInput->BindAction(Action, ETriggerEvent::Completed, this, &APlayerCharacter::OnCombatModifierCompleted);
		}
	}
}

bool APlayerCharacter::IsCombatBusy() const
{
	return CombatComponent && CombatComponent->IsBusy();
}

void APlayerCharacter::UpdateMovementSpeed()
{
	const bool bLockedOn = LockOnComponent && LockOnComponent->IsLockedOn();

	const float NewSpeed = bIsRunning
		? (bLockedOn ? LockedOnRunSpeed : RunSpeed)
		: (bLockedOn ? LockedOnWalkSpeed : WalkSpeed);

	GetCharacterMovement()->MaxWalkSpeed = NewSpeed;
}

void APlayerCharacter::OnLockOnTargetChanged(ULockOnTargetComponent* NewTarget)
{
	UpdateMovementSpeed();
}

void APlayerCharacter::OnHealthDepleted(UHealthComponent* Health, AActor* DamageInstigator)
{
	bIsRunning = false;

	if (LockOnComponent)
	{
		LockOnComponent->ClearLockOn();
	}

	APlayerController* PC = Cast<APlayerController>(Controller);
	if (PC)
	{
		DisableInput(PC);
	}

	if (AOffensiveParryGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AOffensiveParryGameMode>() : nullptr)
	{
		GameMode->HandlePlayerDeath(PC);
	}
}

void APlayerCharacter::Move(const FInputActionValue& Value)
{
	if (IsCombatBusy() || !Controller)
	{
		return;
	}

	const FVector2D Input = Value.Get<FVector2D>();

	const FRotator YawRotation(0.f, Controller->GetControlRotation().Yaw, 0.f);
	const FVector Forward = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
	const FVector Right = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

	AddMovementInput(Forward, Input.Y);
	AddMovementInput(Right, Input.X);
}

void APlayerCharacter::Look(const FInputActionValue& Value)
{
	const FVector2D Input = Value.Get<FVector2D>();

	if (LockOnComponent)
	{
		LockOnComponent->HandleLookInput(Input);

		if (LockOnComponent->IsLockedOn())
		{
			return;
		}
	}

	AddControllerYawInput(Input.X);
	AddControllerPitchInput(Input.Y);
}

void APlayerCharacter::StartRun()
{
	bIsRunning = true;
	UpdateMovementSpeed();
}

void APlayerCharacter::StopRun()
{
	bIsRunning = false;
	UpdateMovementSpeed();
}

void APlayerCharacter::StartJump()
{
	if (!IsCombatBusy())
	{
		Jump();
	}
}

void APlayerCharacter::ToggleLockOn()
{
	if (CombatComponent && (CombatComponent->IsGrabbed() || CombatComponent->IsDead()))
	{
		return;
	}

	if (LockOnComponent)
	{
		LockOnComponent->ToggleLockOn();
	}
}

void APlayerCharacter::OnCombatPrimaryStarted(const FInputActionInstance& Instance)
{
	if (CombatComponent)
	{
		CombatComponent->HandlePrimaryPressed(Instance.GetSourceAction());
	}
}

void APlayerCharacter::OnCombatPrimaryCompleted(const FInputActionInstance& Instance)
{
	if (CombatComponent)
	{
		CombatComponent->HandlePrimaryReleased(Instance.GetSourceAction());
	}
}

void APlayerCharacter::OnCombatModifierStarted(const FInputActionInstance& Instance)
{
	if (CombatComponent)
	{
		CombatComponent->SetModifierHeld(Instance.GetSourceAction(), true);
	}
}

void APlayerCharacter::OnCombatModifierCompleted(const FInputActionInstance& Instance)
{
	if (CombatComponent)
	{
		CombatComponent->SetModifierHeld(Instance.GetSourceAction(), false);
	}
}
