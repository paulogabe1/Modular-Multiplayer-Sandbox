// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "AnimNotifyState_BladeTrace.generated.h"

/**
 * Marks the span of a sword attack montage during which the blade is live.
 * While it is active the sword combat component samples the blade on a fixed-rate timer (Blade Trace Frequency)
 * and sweeps a box around the sword from the previous sample's pose to the current pose, following the swing arc,
 * applying a hit to the first target it touches.
 */
UCLASS(meta = (DisplayName = "Blade Trace"))
class UAnimNotifyState_BladeTrace : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;

	virtual FString GetNotifyName_Implementation() const override;
};
