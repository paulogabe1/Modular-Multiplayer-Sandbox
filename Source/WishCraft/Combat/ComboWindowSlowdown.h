// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ComboWindowSlowdown.generated.h"

/** A playback rate envelope measured in game seconds from the first Combo Window notify. */
USTRUCT(BlueprintType)
struct FComboWindowSlowdown
{
	GENERATED_BODY()

	/** Multiplier on the attack's normal play rate. Set to 1 to disable the slowdown. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combo Window", meta = (ClampMin = "0.05", ClampMax = "1.0"))
	float RateScale = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combo Window", meta = (ClampMin = "0.0", Units = "s"))
	float EaseInSeconds = 0.08f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combo Window", meta = (ClampMin = "0.0", Units = "s"))
	float HoldSeconds = 0.10f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combo Window", meta = (ClampMin = "0.0", Units = "s"))
	float EaseOutSeconds = 0.12f;

	bool IsEnabled() const;

	// Map between game seconds and montage position, both relative to the notify's start.
	// Divide montage seconds by the unmodified combined play rate before calling ToGameSeconds.
	double ToNormalizedMontageSeconds(double GameSeconds) const;
	double ToGameSeconds(double NormalizedMontageSeconds) const;
};
