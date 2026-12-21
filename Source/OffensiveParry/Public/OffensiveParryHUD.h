// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "OffensiveParryHUD.generated.h"

class USteelEmberHUDWidget;

/**
 * Creates and owns the Steel & Ember HUD widget for the local player.
 * Set a Blueprint of this class as the HUD Class on the game mode.
 */
UCLASS()
class OFFENSIVEPARRY_API AOffensiveParryHUD : public AHUD
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "HUD")
	USteelEmberHUDWidget* GetHUDWidget() const { return HUDWidget.Get(); }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// The Widget Blueprint (child of Steel Ember HUD Widget) to show
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD")
	TSubclassOf<USteelEmberHUDWidget> HUDWidgetClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD")
	int32 HUDZOrder = 0;

private:
	UPROPERTY()
	TObjectPtr<USteelEmberHUDWidget> HUDWidget;
};
