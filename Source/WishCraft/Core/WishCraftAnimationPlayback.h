// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "WishCraftAnimationPlayback.generated.h"

class UAnimSequenceBase;

/**
 * One animation plus the settings it plays with. Every entry carries its own blend in and out, play
 * rate and loop count, so a clip can be re-timed from the Blueprint without touching code.
 */
USTRUCT(BlueprintType)
struct FWishCraftAnimationPlayback
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Animation")
	TObjectPtr<UAnimSequenceBase> Animation;

	/** Seconds to blend from the pose underneath into this clip. */
	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ClampMin = "0.0"))
	float BlendIn = 0.1f;

	/** Seconds to blend back out to the pose underneath once the clip ends. */
	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ClampMin = "0.0"))
	float BlendOut = 0.15f;

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ClampMin = "0.0"))
	float PlayRate = 1.f;

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ClampMin = "1"))
	int32 LoopCount = 1;
};
