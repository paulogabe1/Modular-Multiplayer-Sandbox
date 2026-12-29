// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Core/WishCraftAnimationPlayback.h"
#include "Abilities/RecipeTypes.h"
#include "Engine/TimerHandle.h"
#include "WishCraftCastAnimationComponent.generated.h"

class UAnimSequenceBase;

/** A cast began or finished on this machine, with what was cast. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FWishCraftCastAnimationEvent, EDelivery, Delivery, EElement, Element);

/**
 * The avatar's half of a cast: the element's cast sound and the upper-body clip. Cosmetic only; the outcome
 * is already decided on the server.
 */
UCLASS(ClassGroup = (WishCraft), meta = (BlueprintSpawnableComponent))
class UWishCraftCastAnimationComponent : public UActorComponent
{
	GENERATED_BODY()
	friend class AWishCraftCharacter;

public:
	UWishCraftCastAnimationComponent();

	/**
	 * Plays this machine's copy of a cast clip through the AnimBP's upper-body slot, and raises OnCastStarted
	 * and OnCastFinished around it.
	 */
	void PlayCastAnimation(EDelivery Delivery, EElement Element = EElement::None);

	/** True from the moment a cast starts until its clip finishes. */
	UFUNCTION(BlueprintPure, Category = "Cast")
	bool IsCastInProgress() const { return bCastInProgress; }

	/** Delivery of the cast in flight. Meaningful while IsCastInProgress() is true. */
	UFUNCTION(BlueprintPure, Category = "Cast")
	EDelivery GetActiveCastDelivery() const { return ActiveCastDelivery; }

	/**
	 * Procedural aim warp for the cast in flight. While a cast that warps is playing, OutHandTarget is where the
	 * right hand should be, in the avatar mesh's component space, to point the cast clip's fully stretched arm
	 * along the aim direction (the same direction the projectile flies), and OutAlpha is how far to blend the warp
	 * in (0..1, ramped in at the start of the cast and out before its end).
	 *
	 * Returns false when no warp applies this frame. Drive the AnimBP's full-body IK hand effector with it.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cast")
	bool GetCastWarpTarget(FTransform& OutHandTarget, float& OutAlpha) const;

	/**
	 * Broadcast on every machine when a cast begins, before its clip starts. Pair it with OnCastFinished to hold
	 * something, such as an aim target, for exactly the cast's duration.
	 */
	UPROPERTY(BlueprintAssignable, Category = "Cast")
	FWishCraftCastAnimationEvent OnCastStarted;

	/**
	 * Broadcast on every machine when the cast's clip has run its course. Also fires at once for a delivery with
	 * no clip, and for a cast still in flight when a new cast begins.
	 */
	UPROPERTY(BlueprintAssignable, Category = "Cast")
	FWishCraftCastAnimationEvent OnCastFinished;

protected:
	/** The clip thrown deliveries play through the upper-body slot. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	FWishCraftAnimationPlayback ProjectileCastAnimation;

	/** The clip self recipes play through the upper-body slot. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	FWishCraftAnimationPlayback SelfCastAnimation;

	/**
	 * AnimBP slot the cast plays through. The cast graphs layer 'UpperBody' over spine_01, so a cast moves the
	 * torso and both arms and leaves the legs to locomotion.
	 */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	FName CastSlot = TEXT("UpperBody");

	/** Fraction of the clip's full reach the hand is aimed at: just inside it, so the IK solver reaches cleanly. */
	UPROPERTY(EditAnywhere, Category = "Cast Warp", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float CastWarpReachScale = 0.97f;

	/** Seconds the aim warp takes to blend in once a cast starts. */
	UPROPERTY(EditAnywhere, Category = "Cast Warp", meta = (ClampMin = "0.0"))
	float CastWarpBlendIn = 0.08f;

	/** Seconds before a cast clip ends that the aim warp blends back out into the clip's own pose. */
	UPROPERTY(EditAnywhere, Category = "Cast Warp", meta = (ClampMin = "0.0"))
	float CastWarpBlendOut = 0.14f;

	/** Whether thrown casts turn the clip's stretched arm toward the aim direction. */
	UPROPERTY(EditAnywhere, Category = "Cast Warp")
	bool bWarpProjectileCast = true;

	/** Whether self casts turn the clip's arm toward the aim direction (the self clip holds the arm at the chest). */
	UPROPERTY(EditAnywhere, Category = "Cast Warp")
	bool bWarpSelfCast = false;

	/** Arm chain of the cast warp on the avatar skeleton. */
	UPROPERTY(EditAnywhere, Category = "Cast Warp")
	FName CastWarpUpperArmBone = TEXT("upperarm_r");

	UPROPERTY(EditAnywhere, Category = "Cast Warp")
	FName CastWarpHandBone = TEXT("hand_r");

private:
	/** The cast clip's arm at its fullest extension, in avatar component space. */
	struct FCastWarpReference
	{
		FVector Shoulder = FVector::ZeroVector;
		/** Shoulder to hand at full reach: the direction the clip's arm points. */
		FVector Direction = FVector::ForwardVector;
		FQuat HandRotation = FQuat::Identity;
		float Reach = 0.f;
	};

	/** Samples Clip across its length and keeps the pose where the arm reaches furthest from the shoulder. */
	bool BuildCastWarpReference(UAnimSequenceBase* Clip);

	/** Poses the cast clip in flight at ClipTime and returns the shoulder position in the clip's component space. */
	bool SampleCastWarpShoulder(float ClipTime, FVector& OutShoulder) const;

	/** Closes the cast in flight: clears its timer and broadcasts OnCastFinished once. */
	void FinishCast();

	FTimerHandle CastFinishTimer;

	EDelivery ActiveCastDelivery = EDelivery::Projectile;
	EElement ActiveCastElement = EElement::None;

	bool bCastInProgress = false;

	/** The stretched-arm reference sampled from the clip the valid reference was taken from. */
	FCastWarpReference CastWarpReference;

	TWeakObjectPtr<UAnimSequenceBase> CastWarpReferenceClip;
	bool bCastWarpReferenceValid = false;

	/** Set while the cast in flight wants its arm warped toward the aim direction. */
	bool bActiveCastWarp = false;

	/** Length of the cast clip in flight and when it started, for the warp's fade in and out. */
	float ActiveCastSeconds = 0.f;
	float ActiveCastPlayRate = 1.f;
	double CastStartTime = 0.0;
};
