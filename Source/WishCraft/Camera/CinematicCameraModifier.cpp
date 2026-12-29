#include "Camera/CinematicCameraModifier.h"

UCinematicCameraModifier::UCinematicCameraModifier()
{
	// Highest priority so camera shake and other lower-priority modifiers still layer on top of the shot.
	Priority = 0;
	AlphaInTime = 0.f;
	AlphaOutTime = 0.f;
}

void UCinematicCameraModifier::SetShotTarget(const FVector& InLocation, const FRotator& InRotation, float InFOV, const FVector& InFocusPoint,
	float InTargetAlpha, float InBlendSeconds)
{
	ShotLocation = InLocation;
	ShotRotation = InRotation;
	ShotFOV = InFOV;
	ShotFocusPoint = InFocusPoint;
	StartAlphaBlend(InTargetAlpha, InBlendSeconds);
}

void UCinematicCameraModifier::StartAlphaBlend(float InTargetAlpha, float InBlendSeconds)
{
	const float ClampedTarget = FMath::Clamp(InTargetAlpha, 0.f, 1.f);
	if (!bHasTargetAlpha || !FMath::IsNearlyEqual(TargetAlpha, ClampedTarget, 0.001f))
	{
		BlendFromAlpha = CurrentAlpha;
		TargetAlpha = ClampedTarget;
		BlendDuration = FMath::Max(0.f, InBlendSeconds);
		BlendElapsed = 0.f;
		bHasTargetAlpha = true;
	}

	if (TargetAlpha > 0.f && IsDisabled())
	{
		EnableModifier();
	}
}

void UCinematicCameraModifier::ClearShot()
{
	bHasTargetAlpha = false;
	TargetAlpha = 0.f;
	CurrentAlpha = 0.f;
	BlendFromAlpha = 0.f;
	BlendDuration = 0.f;
	BlendElapsed = 0.f;
	DisableModifier(true);
}

bool UCinematicCameraModifier::ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV)
{
	if (!bHasTargetAlpha)
	{
		return false;
	}

	if (BlendDuration > 0.f)
	{
		BlendElapsed = FMath::Min(BlendElapsed + FMath::Max(0.f, DeltaTime), BlendDuration);
		const float T = BlendElapsed / BlendDuration;
		const float Eased = T * T * (3.f - 2.f * T);
		CurrentAlpha = FMath::Lerp(BlendFromAlpha, TargetAlpha, Eased);
	}
	else
	{
		CurrentAlpha = TargetAlpha;
	}

	if (CurrentAlpha > 0.0001f)
	{
		const float Weight = FMath::Clamp(CurrentAlpha, 0.f, 1.f);

		// Orbit the camera around the focus point rather than sliding it along the straight line between the two
		// positions. The view stays on the subject for the whole blend, so a wide angle change neither sweeps the
		// subject out of frame nor drives the camera through it.
		const FVector BaseOffset = InOutPOV.Location - ShotFocusPoint;
		const FVector ShotOffset = ShotLocation - ShotFocusPoint;
		const float BaseRadius = BaseOffset.Size();
		const float ShotRadius = ShotOffset.Size();
		if (BaseRadius > 1.f && ShotRadius > 1.f)
		{
			const FRotator BaseAround = BaseOffset.Rotation();
			const FRotator ShotAround = ShotOffset.Rotation();
			const float YawDelta = FMath::Fmod(ShotAround.Yaw - BaseAround.Yaw + 540.f, 360.f) - 180.f;
			const FRotator Around(
				FMath::Lerp(BaseAround.Pitch, ShotAround.Pitch, Weight),
				BaseAround.Yaw + YawDelta * Weight,
				0.f);
			InOutPOV.Location = ShotFocusPoint + Around.Vector() * FMath::Lerp(BaseRadius, ShotRadius, Weight);
		}
		else
		{
			InOutPOV.Location = FMath::Lerp(InOutPOV.Location, ShotLocation, Weight);
		}

		const FQuat BaseRotation = InOutPOV.Rotation.Quaternion();
		const FQuat ShotQuat = ShotRotation.Quaternion();
		InOutPOV.Rotation = FQuat::Slerp(BaseRotation, ShotQuat, Weight).Rotator();

		InOutPOV.FOV = FMath::Lerp(InOutPOV.FOV, ShotFOV, Weight);
	}

	if (TargetAlpha <= 0.f && CurrentAlpha <= 0.0001f)
	{
		bHasTargetAlpha = false;
		CurrentAlpha = 0.f;
		DisableModifier(true);
	}

	return false;
}
