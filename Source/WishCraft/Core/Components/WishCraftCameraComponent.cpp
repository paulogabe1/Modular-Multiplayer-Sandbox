// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/Components/WishCraftCameraComponent.h"

#include "Core/WishCraft.h"
#include "Core/WishCraftCharacter.h"
#include "Core/WishCraftGameState.h"
#include "Core/WishCraftPlayerController.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "SharedCameraManager.h"
#include "TimerManager.h"

UWishCraftCameraComponent::UWishCraftCameraComponent()
{
	// Ticks so possession is noticed on a Blueprint pawn too: only a C++ pawn can override NotifyControllerChanged.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
}

void UWishCraftCameraComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const APawn* Pawn = Cast<APawn>(GetOwner());
	AController* Controller = Pawn ? Pawn->GetController() : nullptr;
	if (Controller == LastController.Get())
	{
		return;
	}

	if (Controller)
	{
		HandleControllerChanged();
	}
	else
	{
		LastController = nullptr;
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(CameraApplyTimer);
		}
	}
}

void UWishCraftCameraComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CameraApplyTimer);
	}
}

void UWishCraftCameraComponent::ToggleSharedCamera()
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	APlayerController* PlayerController = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!PlayerController || !PlayerController->IsLocalController())
	{
		return;
	}

	// Read the live view target, not the stored flag: the flag says what was asked for.
	ASharedCameraManager* SharedCamera = Cast<ASharedCameraManager>(
		UGameplayStatics::GetActorOfClass(GetOwner(), ASharedCameraManager::StaticClass()));

	const bool bIsSharedNow = SharedCamera && PlayerController->GetViewTarget() == SharedCamera;
	const bool bWantsShared = !bIsSharedNow && SharedCamera != nullptr;

	// The controller outlives the pawn, so the choice belongs there.
	if (AWishCraftPlayerController* WishController = Cast<AWishCraftPlayerController>(PlayerController))
	{
		WishController->bPrefersSharedCamera = bWantsShared;

		// The server resolves aim from this choice, and a client's local edit never arrives by itself.
		WishController->ServerSetPrefersSharedCamera(bWantsShared);
	}

	bUsingSharedCamera = bWantsShared;
	ApplyPreferredCamera();
}

void UWishCraftCameraComponent::ApplyPreferredCamera()
{
	AActor* Owner = GetOwner();
	APawn* Pawn = Cast<APawn>(Owner);
	APlayerController* PlayerController = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!Owner || !PlayerController || !PlayerController->IsLocalController())
	{
		// Not this machine's screen, or between pawns: nothing to aim, so stop retrying.
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(CameraApplyTimer);
		}
		return;
	}

	bool bWantsShared = bUsingSharedCamera;
	if (const AWishCraftPlayerController* WishController = Cast<AWishCraftPlayerController>(PlayerController))
	{
		bWantsShared = WishController->bPrefersSharedCamera;
	}

	// The preference is kept, but the framing shot needs exactly two duelists: anything else falls back to the
	// follow camera until the roster changes again (AWishCraftGameState::RefreshLocalCameras re-runs this).
	const AWishCraftGameState* WishGameState = GetWorld() ? GetWorld()->GetGameState<AWishCraftGameState>() : nullptr;
	const bool bSharedAvailable = WishGameState && WishGameState->IsSharedCameraAvailable();
	bWantsShared = bWantsShared && bSharedAvailable;

	ASharedCameraManager* SharedCamera = Cast<ASharedCameraManager>(
		UGameplayStatics::GetActorOfClass(Owner, ASharedCameraManager::StaticClass()));

	// Otherwise the controller re-targets this pawn on possession and undoes the choice.
	PlayerController->bAutoManageActiveCameraTarget = false;

	if (bWantsShared && !SharedCamera)
	{
		// Separate level actor: on a client it can arrive after possession, so the timer keeps calling
		// back until it exists.
		return;
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CameraApplyTimer);
	}

	bUsingSharedCamera = bWantsShared;

	// Kept in step for existing Blueprint references to the pawn's old camera flag.
	if (AWishCraftCharacter* Character = Cast<AWishCraftCharacter>(Owner))
	{
		Character->bUsingSharedCamera = bWantsShared;
	}

	AActor* NewViewTarget = bWantsShared ? Cast<AActor>(SharedCamera) : Owner;
	if (NewViewTarget)
	{
		PlayerController->SetViewTargetWithBlend(NewViewTarget, 0.35f, VTBlend_Cubic);
	}

	UE_LOG(LogWishCraft, Log, TEXT("Camera mode -> %s (local, %s)"),
		bWantsShared ? TEXT("shared") : TEXT("follow"), *GetNameSafe(PlayerController));
}

void UWishCraftCameraComponent::RefreshCamera()
{
	ApplyPreferredCamera();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(CameraApplyTimer,
			FTimerDelegate::CreateUObject(this, &UWishCraftCameraComponent::ApplyPreferredCamera), 0.1f, true);
	}
}

void UWishCraftCameraComponent::HandleControllerChanged()
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	LastController = Pawn ? Pawn->GetController() : nullptr;
	RefreshCamera();
}
