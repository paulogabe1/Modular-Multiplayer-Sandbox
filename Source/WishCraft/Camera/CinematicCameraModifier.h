#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraModifier.h"
#include "Camera/CameraTypes.h"
#include "CinematicCameraModifier.generated.h"

/**
 * Blends the view from whatever camera owns it (shared framing camera or follow camera) to the cinematic
 * shot's pose and back. The base camera keeps ticking underneath, so the blend out lands on a live camera
 * with no snap. One modifier lives on each local player's camera manager for the whole session.
 */
UCLASS(NotBlueprintable)
class UCinematicCameraModifier : public UCameraModifier
{
	GENERATED_BODY()

public:
	UCinematicCameraModifier();

	/** The engine entry point: updates the blend and applies the shot pose over the camera POV. */
	virtual bool ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV) override;

	/**
	 * Sets the pose the shot wants this frame and the weight to blend to. A new target weight starts a fresh
	 * blend from wherever the modifier currently is, so an interrupted blend eases from its real position.
	 * InFocusPoint is the point the shot is framing: the blend orbits the camera around it, so the subject stays
	 * in frame through the whole transition instead of being passed through on a straight line.
	 */
	void SetShotTarget(const FVector& InLocation, const FRotator& InRotation, float InFOV, const FVector& InFocusPoint,
		float InTargetAlpha, float InBlendSeconds);

	/** Drops the current target and disables the modifier until the next shot starts. */
	void ClearShot();

	/** Current blend weight of the shot over the base camera (0 = base, 1 = fully the shot). */
	float GetBlendAlpha() const { return CurrentAlpha; }

private:
	FVector ShotLocation = FVector::ZeroVector;
	FRotator ShotRotation = FRotator::ZeroRotator;
	FVector ShotFocusPoint = FVector::ZeroVector;
	float ShotFOV = 60.f;

	bool bHasTargetAlpha = false;
	float TargetAlpha = 0.f;
	float CurrentAlpha = 0.f;
	float BlendFromAlpha = 0.f;
	float BlendDuration = 0.f;
	float BlendElapsed = 0.f;

	void StartAlphaBlend(float InTargetAlpha, float InBlendSeconds);
};
