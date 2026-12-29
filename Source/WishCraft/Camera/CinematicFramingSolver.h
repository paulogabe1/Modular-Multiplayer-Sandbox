#pragma once

#include "CoreMinimal.h"
#include "Camera/CinematicCameraTypes.h"

/** World-space positions the framing solver can draw into a shot. */
struct FCinematicFramingTargets
{
	FVector AttackerLocation = FVector::ZeroVector;
	FVector AttackerForward = FVector::ForwardVector;
	/** Direction the attacker's visible body faces. The animated pose can turn relative to the actor root and mesh. */
	FVector AttackerFacing = FVector::ForwardVector;

	bool bHasOpponent = false;
	FVector OpponentLocation = FVector::ZeroVector;

	bool bHasProjectile = false;
	FVector ProjectileLocation = FVector::ZeroVector;

	/** True when the attacker's weapon pose is known (GunPOV). */
	bool bHasGun = false;
	/** Rear end of the attacker's gun (the hilt), which a GunPOV camera sits just behind. */
	FVector GunLocation = FVector::ZeroVector;
	/** Unit direction the gun points along, from the hilt toward the muzzle / blade tip. */
	FVector GunDirection = FVector::ForwardVector;
};

/** The camera pose a shot wants at one instant. */
struct FCinematicFramingResult
{
	FVector FocusPoint = FVector::ZeroVector;
	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	float FOV = 60.f;
};

/**
 * Pure framing math: turns a shot definition and the positions of its targets into a camera pose.
 * Kept free of world queries so the fit and angle rules can be tested without spawning actors.
 */
class FCinematicFramingSolver
{
public:
	/**
	 * Computes the shot's camera pose at ElapsedSeconds into the shot. The shot's Distance is the minimum;
	 * a wider target spread pushes the camera back just far enough to keep every target in frame, then the
	 * push-in pulls it closer over the first part of the hold and the FOV punch eases in and out.
	 */
	static FCinematicFramingResult ComputePOV(const FCinematicShotDefinition& Shot, const FCinematicFramingTargets& Targets, float ElapsedSeconds);

	/**
	 * GunPOV framing: the camera sits just behind the attacker's gun along the line to the opponent and looks
	 * past the gun at them (or straight down the gun when there is nobody to face). Shot.Distance is the standoff
	 * behind the gun, SideAngleDegrees swings the camera to the right of the aim line (0 is straight behind the gun,
	 * 90 is level with the gun's side) and PitchDegrees raises or lowers the camera above the line.
	 */
	static FCinematicFramingResult ComputeGunPOV(const FCinematicShotDefinition& Shot, const FCinematicFramingTargets& Targets, float ElapsedSeconds);

	/** Distance from the base focus (cm) within which a projectile still shares the frame. */
	static float GetProjectileFrameRadius(const FCinematicShotDefinition& Shot);

	/**
	 * True while the shot's projectile is still close enough to the framed action to be part of the frame.
	 * Once it has flown past that radius the shot holds on the fighters instead of chasing it.
	 */
	static bool IsProjectileInFrame(const FCinematicShotDefinition& Shot, const FCinematicFramingTargets& Targets);

	/** Distance from Focus needed to fit every point within a horizontal FOV, with padding. */
	static float ComputeFitDistance(const FVector& Focus, const TArray<FVector>& Points, float FOVDegrees, float Padding);
};
