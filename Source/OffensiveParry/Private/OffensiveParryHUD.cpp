// Fill out your copyright notice in the Description page of Project Settings.

#include "OffensiveParryHUD.h"
#include "SteelEmberHUDWidget.h"
#include "GameFramework/PlayerController.h"
#include "Blueprint/UserWidget.h"

void AOffensiveParryHUD::BeginPlay()
{
	Super::BeginPlay();

	APlayerController* PC = GetOwningPlayerController();
	if (!HUDWidgetClass || !PC || !PC->IsLocalController())
	{
		return;
	}

	HUDWidget = CreateWidget<USteelEmberHUDWidget>(PC, HUDWidgetClass);
	if (HUDWidget)
	{
		HUDWidget->AddToViewport(HUDZOrder);
	}
}

void AOffensiveParryHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HUDWidget)
	{
		HUDWidget->RemoveFromParent();
		HUDWidget = nullptr;
	}

	Super::EndPlay(EndPlayReason);
}
