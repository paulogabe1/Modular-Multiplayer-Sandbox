// Fill out your copyright notice in the Description page of Project Settings.


#include "SharedCameraComponent.h"
#include "Kismet/GameplayStatics.h"
#include "SharedCameraManager.h"

USharedCameraComponent::USharedCameraComponent() : PlayerControllerComp(nullptr), SharedCameraManager(nullptr)
{
	PrimaryComponentTick.bCanEverTick = false;
}

void USharedCameraComponent::BeginPlay()
{
	Super::BeginPlay();

	ASharedCameraManager* TargetCamera = Cast<ASharedCameraManager>(
		UGameplayStatics::GetActorOfClass(this, ASharedCameraManager::StaticClass()));

	if (TargetCamera)
	{
		SharedCameraManager = TargetCamera;
		if (const APawn* Player = Cast<APawn>(GetOwner())) PlayerControllerComp = Cast<APlayerController>(
			Player->GetController());

			/** The view target is deliberately NOT set here: a pawn's BeginPlay runs before Possess on the
			 *  server and before the controller has replicated on a client, so the controller usually does not
			 *  exist yet. The owning game sets the view from its camera mode at possession instead. */
	}

	/** Register on the authority only. Players replicates, so a client-side push would
	 *  also RPC ServerSetPlayer and register the same character a second time. */
	if (SharedCameraManager && GetOwner() && GetOwner()->HasAuthority())
	{
		SharedCameraManager->SetPlayer(GetOwner());
	}
}

void USharedCameraComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                           FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
}
