// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/Components/WishCraftMoverAdapterComponent.h"

#include "DefaultMovementSet/InstantMovementEffects/BasicInstantMovementEffects.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Match/HealthComponent.h"
#include "MoverComponent.h"
#include "MoverDataModelTypes.h"
#include "UObject/UnrealType.h"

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
	bKnockbackActive = false;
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

	if (const UWorld* World = GetWorld())
	{
		KnockbackStartTime = World->GetTimeSeconds();
		KnockbackEndTime = KnockbackStartTime + KnockbackActiveSeconds;
		bKnockbackActive = true;
	}
}

bool UWishCraftMoverAdapterComponent::IsKnockbackActive() const
{
	if (!bKnockbackActive)
	{
		return false;
	}

	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	const double Now = World->GetTimeSeconds();
	if (Now >= KnockbackEndTime)
	{
		return false;
	}

	// Let the launch drive the first few frames even before Mover reports its new velocity, then stop
	// holding the animation graph once the walking deceleration has settled.
	const UMoverComponent* Mover = GetMover();
	const bool bSettled = Mover && (Now - KnockbackStartTime) > 0.05 && Mover->GetVelocity().Size2D() <= 10.f;
	return !bSettled;
}

void UWishCraftMoverAdapterComponent::FaceToward(const FVector& WorldLocation)
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	FVector ToTarget = WorldLocation - Owner->GetActorLocation();
	ToTarget.Z = 0.0;
	if (ToTarget.IsNearlyZero())
	{
		return;
	}

	const FRotator Facing(0.f, ToTarget.Rotation().Yaw, 0.f);
	Owner->SetActorRotation(Facing);

	// Mover owns the simulated transform, so tell it about the turn as well or its next simulation
	// would write the old facing back over the actor.
	if (UMoverComponent* Mover = GetMover())
	{
		TSharedPtr<FTeleportEffect> FaceEffect = MakeShared<FTeleportEffect>();
		FaceEffect->TargetLocation = Owner->GetActorLocation();
		FaceEffect->bUseActorRotation = false;
		FaceEffect->TargetRotation = Facing;
		Mover->QueueInstantMovementEffect(FQueueInstantMovementEffectParams(FaceEffect));
	}

	// The GASP Mover character caches its last produced input in a Blueprint variable and, while standing in
	// OrientToMovement, keeps feeding that input's OrientationIntent back as the way it wants to face. Move the
	// cached intent onto the new facing so the simulation holds the turn instead of turning back to where it
	// faced before. Other Mover pawns have no such variable and simply keep the actor rotation set above.
	if (FStructProperty* InputsProperty = FindFProperty<FStructProperty>(Owner->GetClass(), TEXT("MoverDefaultInputs_PreSim")))
	{
		if (InputsProperty->Struct == FCharacterDefaultInputs::StaticStruct())
		{
			if (FCharacterDefaultInputs* Inputs = InputsProperty->ContainerPtrToValuePtr<FCharacterDefaultInputs>(Owner))
			{
				Inputs->OrientationIntent = Facing.Vector();
			}
		}
	}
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
