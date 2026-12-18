// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/Components/WishCraftCMCAdapterComponent.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"

void UWishCraftCMCAdapterComponent::Move(float Right, float Forward)
{
	if (bInputLocked)
	{
		return;
	}

	APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !Pawn->GetController())
	{
		return;
	}

	const FRotator Rotation = GetInputRotation(Pawn);
	const FRotator YawRotation(0, Rotation.Yaw, 0);
	const FVector ForwardDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
	const FVector RightDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

	Pawn->AddMovementInput(ForwardDirection, Forward);
	Pawn->AddMovementInput(RightDirection, Right);
}

void UWishCraftCMCAdapterComponent::Look(float Yaw, float Pitch)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !Pawn->GetController())
	{
		return;
	}

	// The framing camera is aimed at the midpoint between two players, so it is not ours to
	// rotate: mouse look is ignored while it owns the view.
	if (GetActiveSharedCamera(Pawn->GetController()) != nullptr)
	{
		return;
	}

	Pawn->AddControllerYawInput(Yaw);
	Pawn->AddControllerPitchInput(Pitch);
}

void UWishCraftCMCAdapterComponent::JumpStart()
{
	if (bInputLocked)
	{
		return;
	}

	if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
	{
		Character->Jump();
	}
}

void UWishCraftCMCAdapterComponent::JumpEnd()
{
	if (bInputLocked)
	{
		return;
	}

	if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
	{
		Character->StopJumping();
	}
}

void UWishCraftCMCAdapterComponent::StopMovement(bool bDisable)
{
	if (const ACharacter* Character = Cast<ACharacter>(GetOwner()))
	{
		if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
		{
			Movement->StopMovementImmediately();
			if (bDisable)
			{
				Movement->DisableMovement();
			}
		}
	}
}

void UWishCraftCMCAdapterComponent::Launch(const FVector& Impulse)
{
	if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
	{
		Character->LaunchCharacter(Impulse, true, false);
	}
}
