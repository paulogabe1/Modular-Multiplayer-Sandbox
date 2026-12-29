// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/Components/WishCraftLocomotionComponent.h"
#include "MoverInputCmdContext.h"
#include "WishCraftMoverAdapterComponent.generated.h"

class UMoverComponent;

/**
 * Locomotion adapter for a Mover-driven pawn (the GASP SandboxCharacter_Mover family).
 *
 * The GASP parent already drives movement, jump and aim from its own Enhanced Input mappings and Mover
 * input producer, so Move/Jump stay empty here. Look is forwarded to the controller because the project's
 * mouse mapping (IMC_MouseLook -> IA_MouseLook) takes the mouse away from the GASP mapping before
 * IMC_Sandbox's look action can see it. This adapter also wires the gameplay systems into Mover: stopping
 * on death, launch impulses and cutting input on a dead body.
 */
UCLASS(ClassGroup = (Movement), meta = (BlueprintSpawnableComponent))
class UWishCraftMoverAdapterComponent : public UWishCraftLocomotionComponent, public IMoverInputProducerInterface
{
	GENERATED_BODY()

public:
	virtual void Look(float Yaw, float Pitch) override;
	virtual void StopMovement(bool bDisable) override;
	virtual void Launch(const FVector& Impulse) override;
	virtual void FaceToward(const FVector& WorldLocation) override;
	virtual void SetInputLocked(bool bLocked) override { bInputLocked = bLocked; }
	virtual bool IsInputLocked() const override { return bInputLocked; }

	/**
	 * True while a Launch is driving the body without locomotion input. The animation graph uses this to
	 * release foot pinning and reset its foot plants, then pin again once the knockback settles.
	 */
	UFUNCTION(BlueprintPure, Category = "Locomotion")
	bool IsKnockbackActive() const;

	/** Upper bound on how long a Launch keeps the animation graph out of foot pinning. */
	UPROPERTY(EditAnywhere, Category = "Locomotion", meta = (ClampMin = "0.05", ClampMax = "1.0"))
	float KnockbackActiveSeconds = 0.35f;

	/**
	 * Mover input producer. Runs after the pawn's own producer, so it edits the inputs GASP already
	 * filled in: cutting input on a dead body.
	 */
	virtual void ProduceInput_Implementation(int32 SimTimeMs, FMoverInputCmdContext& InputCmdResult) override;

protected:
	UMoverComponent* GetMover() const;

	/** Set once StopMovement(true) has shut the body down: death stops movement for good. */
	bool bMovementDisabled = false;

	/** Set while a swing, dodge or stagger owns the body: the Mover input producer zeroes steering and jump. */
	bool bInputLocked = false;

	double KnockbackStartTime = 0.0;
	double KnockbackEndTime = 0.0;
	bool bKnockbackActive = false;
};
