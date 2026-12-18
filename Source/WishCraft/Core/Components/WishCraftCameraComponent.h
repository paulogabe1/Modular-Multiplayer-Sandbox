// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "WishCraftCameraComponent.generated.h"

class AController;

/**
 * Per-machine view policy for a pawn: the shared two-player framing camera versus this pawn's follow camera.
 *
 * The camera components themselves stay on the pawn (or its Blueprint); this owns the preference hand-off to
 * the controller, the retry until the shared camera actor replicates in, and the view target blend.
 */
UCLASS(ClassGroup = (Camera), meta = (BlueprintSpawnableComponent))
class UWishCraftCameraComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UWishCraftCameraComponent();

	/**
	 * Swaps the view between the ASharedCameraManager in the level and this pawn's own follow camera.
	 * A per-machine preference, so it stays local and never replicates.
	 */
	UFUNCTION(BlueprintCallable, Category = "Camera")
	void ToggleSharedCamera();

	/** Re-points this machine's view after something outside the pawn changed which camera is allowed (the roster). */
	void RefreshCamera();

	/** Called by the pawn when its controller changes: possession lands after BeginPlay on both machines. */
	void HandleControllerChanged();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** True while the shared framing camera owns the view on THIS machine: the preference, and exactly two players. */
	UPROPERTY(BlueprintReadOnly, Category = "Camera")
	bool bUsingSharedCamera = true;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Points this machine's controller at the camera this player prefers. Local controllers only. */
	void ApplyPreferredCamera();

	/** Retries until the shared camera actor exists here: it is a separate actor and replicates apart. */
	FTimerHandle CameraApplyTimer;

	/** The controller last seen on the owner, so a Blueprint pawn's possession is noticed without a C++ hook. */
	TWeakObjectPtr<AController> LastController;
};
