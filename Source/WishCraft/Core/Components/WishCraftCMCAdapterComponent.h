// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/Components/WishCraftLocomotionComponent.h"
#include "WishCraftCMCAdapterComponent.generated.h"

/**
 * Locomotion adapter for a Character-owned CharacterMovementComponent.
 *
 * Owns everything that touches CMC directly: move input, look input, jump, stopping on death and
 * launch impulses. Swapping the pawn to Mover means replacing this component, not rewriting the
 * gameplay components beside it.
 */
UCLASS(ClassGroup = (Movement), meta = (BlueprintSpawnableComponent))
class UWishCraftCMCAdapterComponent : public UWishCraftLocomotionComponent
{
	GENERATED_BODY()

public:
	virtual void Move(float Right, float Forward) override;
	virtual void Look(float Yaw, float Pitch) override;
	virtual void JumpStart() override;
	virtual void JumpEnd() override;
	virtual void StopMovement(bool bDisable) override;
	virtual void Launch(const FVector& Impulse) override;
	virtual void SetInputLocked(bool bLocked) override { bInputLocked = bLocked; }
	virtual bool IsInputLocked() const override { return bInputLocked; }

protected:
	bool bInputLocked = false;
};
