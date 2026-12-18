// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/Components/WishCraftMoverAdapterComponent.h"

#include "DefaultMovementSet/InstantMovementEffects/BasicInstantMovementEffects.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Match/HealthComponent.h"
#include "MoverComponent.h"
#include "MoverDataModelTypes.h"

UMoverComponent* UWishCraftMoverAdapterComponent::GetMover() const
{
	const AActor* Owner = GetOwner();
	return Owner ? Owner->FindComponentByClass<UMoverComponent>() : nullptr;
}

void UWishCraftMoverAdapterComponent::StopMovement(bool bDisable)
{
	if (UMoverComponent* Mover = GetMover())
	{
		// Zero the simulated velocity while keeping the current mode, so a grounded body stays grounded
		// rather than falling out from under itself.
		TSharedPtr<FApplyVelocityEffect> StopEffect = MakeShared<FApplyVelocityEffect>();
		StopEffect->VelocityToApply = FVector::ZeroVector;
		StopEffect->bAdditiveVelocity = false;
		StopEffect->ForceMovementMode = Mover->GetMovementModeName();
		Mover->QueueInstantMovementEffect(FQueueInstantMovementEffectParams(StopEffect));
	}

	if (bDisable)
	{
		bMovementDisabled = true;
	}
}

void UWishCraftMoverAdapterComponent::Launch(const FVector& Impulse)
{
	UMoverComponent* Mover = GetMover();
	if (!Mover)
	{
		return;
	}

	// A horizontal impulse, like CharacterMovement's LaunchCharacter: replace the planar velocity and keep
	// whatever vertical speed the body already has, so a grounded pawn skims rather than being lifted.
	const FVector CurrentVelocity = Mover->GetVelocity();

	TSharedPtr<FApplyVelocityEffect> LaunchEffect = MakeShared<FApplyVelocityEffect>();
	LaunchEffect->VelocityToApply = FVector(Impulse.X, Impulse.Y, CurrentVelocity.Z);
	LaunchEffect->bAdditiveVelocity = false;
	LaunchEffect->ForceMovementMode = Mover->GetMovementModeName();
	Mover->QueueInstantMovementEffect(FQueueInstantMovementEffectParams(LaunchEffect));
}

void UWishCraftMoverAdapterComponent::Look(float Yaw, float Pitch)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !Pawn->GetController())
	{
		return;
	}

	// The framing camera is aimed at the midpoint between two players, so it is not ours to rotate:
	// look input is ignored while it owns the view.
	if (GetActiveSharedCamera(Pawn->GetController()) != nullptr)
	{
		return;
	}

	Pawn->AddControllerYawInput(Yaw);
	Pawn->AddControllerPitchInput(Pitch);
}

void UWishCraftMoverAdapterComponent::ProduceInput_Implementation(int32 SimTimeMs, FMoverInputCmdContext& InputCmdResult)
{
	FCharacterDefaultInputs* CharacterInputs = InputCmdResult.InputCollection.FindMutableDataByType<FCharacterDefaultInputs>();
	if (!CharacterInputs)
	{
		return;
	}

	AActor* Owner = GetOwner();
	APawn* Pawn = Cast<APawn>(Owner);

	// Health replicates, so every machine agrees the body is dead even though bDead itself is server state.
	const UHealthComponent* Health = Owner ? Owner->FindComponentByClass<UHealthComponent>() : nullptr;
	const bool bDead = bMovementDisabled || (Health && Health->GetHealth() <= 0.f);

	if (bDead)
	{
		// A corpse stays possessed until it respawns, so its stick input has to be ignored here as well.
		CharacterInputs->SetMoveInput(EMoveInputType::DirectionalIntent, FVector::ZeroVector);
		CharacterInputs->bIsJumpJustPressed = false;
		CharacterInputs->bIsJumpPressed = false;
		return;
	}

	if (bInputLocked)
	{
		// A swing, dodge or stagger owns the body: steering and jump are cut, existing velocity carries on.
		CharacterInputs->SetMoveInput(EMoveInputType::DirectionalIntent, FVector::ZeroVector);
		if (Pawn)
		{
			// Hold the facing the action started with instead of letting a stale move input turn the pawn.
			const FVector Facing = Pawn->GetActorForwardVector().GetSafeNormal2D(0.0001f);
			if (!Facing.IsNearlyZero())
			{
				CharacterInputs->OrientationIntent = Facing;
			}
		}
		CharacterInputs->bIsJumpJustPressed = false;
		CharacterInputs->bIsJumpPressed = false;
		return;
	}
}
