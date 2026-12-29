// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CombatMontageAuthoring.generated.h"

class UAnimMontage;

/**
 * Editor helper that writes the combat notify states (Blade Trace, Gun Fire and Combo Window) onto attack montages.
 * The timings live on the montage assets; this only replaces the matching state with the window asked for.
 */
UCLASS()
class UCombatMontageAuthoring : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Replaces any Blade Trace state on Montage with one covering StartTime..EndTime (seconds of montage play). */
	UFUNCTION(BlueprintCallable, Category = "Combat|Authoring")
	static bool SetBladeTraceWindow(UAnimMontage* Montage, float StartTime, float EndTime);

	/** Replaces any Combo Window state on Montage with one covering StartTime..EndTime (seconds of montage play). */
	UFUNCTION(BlueprintCallable, Category = "Combat|Authoring")
	static bool SetComboWindow(UAnimMontage* Montage, float StartTime, float EndTime);

	/** Replaces any Gun Fire state on Montage with one covering StartTime..EndTime (seconds of montage play). */
	UFUNCTION(BlueprintCallable, Category = "Combat|Authoring")
	static bool SetGunFireWindow(UAnimMontage* Montage, float StartTime, float EndTime);

	/** Readable list of the combat notify states currently on Montage, with their start and end times. */
	UFUNCTION(BlueprintCallable, Category = "Combat|Authoring")
	static FString DescribeCombatNotifies(UAnimMontage* Montage);
};
