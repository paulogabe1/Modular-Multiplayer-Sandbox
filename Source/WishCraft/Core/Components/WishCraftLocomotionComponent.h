// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "WishCraftLocomotionComponent.generated.h"

class AController;
class APawn;

/**
 * The movement surface gameplay talks to on a WishCraft pawn.
 *
 * Subclasses wrap one concrete movement system (CharacterMovement today, Mover next) so abilities,
 * feedback and input never cast to a specific pawn class or movement component.
 */
UCLASS(Abstract, ClassGroup = (Movement), meta = (BlueprintSpawnableComponent))
class UWishCraftLocomotionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UWishCraftLocomotionComponent();

	/** Feeds stick input to the movement system. Right is the strafe axis, Forward the walk axis. */
	virtual void Move(float Right, float Forward) {}

	/** Adds look input to the controller while this pawn owns the view. */
	virtual void Look(float Yaw, float Pitch) {}

	virtual void JumpStart() {}
	virtual void JumpEnd() {}

	/** Stops the pawn at once. bDisable also shuts movement down, which death needs. */
	virtual void StopMovement(bool bDisable) {}

	/** Applies a horizontal impulse, in cm/s, to the movement system. */
	virtual void Launch(const FVector& Impulse) {}

	/** Turns the pawn in place to face WorldLocation in yaw, holding that facing once standing. */
	virtual void FaceToward(const FVector& WorldLocation);

	/** Cuts steering and jump input while locked, without stopping velocity already in effect (swings, dodges, staggers). */
	virtual void SetInputLocked(bool bLocked) {}

	virtual bool IsInputLocked() const { return false; }

	/** Finds the locomotion component on any pawn that carries one. */
	static UWishCraftLocomotionComponent* Find(const AActor* Actor);

protected:
	/** The shared framing camera when it is the view target of Controller, else null. */
	static const AActor* GetActiveSharedCamera(const AController* Controller);

	/**
	 * Rotation move input is expressed in: the shared camera's view while it owns the view, else the
	 * controller's control rotation. Every adapter steers by the same rule.
	 */
	static FRotator GetInputRotation(const APawn* Pawn);
};
