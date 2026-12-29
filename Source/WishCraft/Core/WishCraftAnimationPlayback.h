// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "WishCraftAnimationPlayback.generated.h"

class UAnimSequenceBase;

/**
 * Which reaction a landed attack asks the defender to play.
 * Generic keeps the generic behaviour: pick a random clip from the defender's pool.
 */
UENUM(BlueprintType)
enum class EHitReactionType : uint8
{
	/** Quick flinch from a body blow. */
	Body,
	/** Sharper flinch with the head snapping aside. */
	Head,
	/** Long stagger from a finisher or heavy blow. */
	Heavy,
	/** No directional reaction: pick from the generic pool instead. */
	Generic,
	/** Launched into the air by a rising blow: a root-motion montage the Mover carries the capsule along. */
	Launch,
	/** No reaction: the attack's HitReactionOverrides leaves this hit without one. */
	None
};

/** Which side of the defender an attack came from; picks the matching directional reaction clip. */
UENUM(BlueprintType)
enum class EHitReactionDirection : uint8
{
	Front,
	Back,
	Left,
	Right
};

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
