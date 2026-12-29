// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/Components/WishCraftLocomotionComponent.h"

#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "SharedCameraManager.h"

UWishCraftLocomotionComponent::UWishCraftLocomotionComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

UWishCraftLocomotionComponent* UWishCraftLocomotionComponent::Find(const AActor* Actor)
{
	return Actor ? Actor->FindComponentByClass<UWishCraftLocomotionComponent>() : nullptr;
}

void UWishCraftLocomotionComponent::FaceToward(const FVector& WorldLocation)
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

	Owner->SetActorRotation(FRotator(0.f, ToTarget.Rotation().Yaw, 0.f));
}

const AActor* UWishCraftLocomotionComponent::GetActiveSharedCamera(const AController* Controller)
{
	const APlayerController* PlayerController = Cast<APlayerController>(Controller);
	return PlayerController ? Cast<ASharedCameraManager>(PlayerController->GetViewTarget()) : nullptr;
}

FRotator UWishCraftLocomotionComponent::GetInputRotation(const APawn* Pawn)
{
	const AController* Controller = Pawn ? Pawn->GetController() : nullptr;
	if (!Controller)
	{
		return Pawn ? Pawn->GetActorRotation() : FRotator::ZeroRotator;
	}

	// While the framing camera owns the view, steer by what the camera sees rather than by this
	// pawn's control rotation, which still belongs to the replaced follow camera.
	if (GetActiveSharedCamera(Controller) != nullptr)
	{
		if (const APlayerController* PlayerController = Cast<APlayerController>(Controller))
		{
			FVector ViewLocation;
			FRotator ViewRotation;
			PlayerController->GetPlayerViewPoint(ViewLocation, ViewRotation);
			return ViewRotation;
		}
	}

	return Controller->GetControlRotation();
}
