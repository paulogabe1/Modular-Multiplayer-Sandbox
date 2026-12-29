#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraActor.h"
#include "WishCraftSequenceCamera.generated.h"

/**
 * Camera actor spawned by a cinematic Level Sequence. Sequencer drives FieldOfView through SetFieldOfView so the
 * value is copied onto the camera component (the generic property path cannot reach a component's FOV).
 */
UCLASS(Blueprintable)
class AWishCraftSequenceCamera : public ACameraActor
{
	GENERATED_BODY()

public:
	AWishCraftSequenceCamera();

	/** Horizontal field of view in degrees, authored by the sequence's float track. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float FieldOfView = 60.f;

	UFUNCTION(BlueprintCallable, Category = "Camera")
	void SetFieldOfView(float InFieldOfView);
};
