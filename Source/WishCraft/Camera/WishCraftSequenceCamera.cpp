#include "Camera/WishCraftSequenceCamera.h"

#include "Camera/CameraComponent.h"

AWishCraftSequenceCamera::AWishCraftSequenceCamera()
{
	if (UCameraComponent* Camera = GetCameraComponent())
	{
		Camera->SetFieldOfView(FieldOfView);
	}
}

void AWishCraftSequenceCamera::SetFieldOfView(float InFieldOfView)
{
	FieldOfView = FMath::Clamp(InFieldOfView, 5.f, 170.f);
	if (UCameraComponent* Camera = GetCameraComponent())
	{
		Camera->SetFieldOfView(FieldOfView);
	}
}
