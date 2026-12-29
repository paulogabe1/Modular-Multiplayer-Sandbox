#include "Camera/CinematicFramingSolver.h"

namespace
{
	/** The line the fight sits on: attacker to opponent, or straight ahead when there is nobody to face. */
	FVector GetPlanarForward(const FCinematicFramingTargets& Targets)
	{
		FVector Forward = Targets.bHasOpponent ? (Targets.OpponentLocation - Targets.AttackerLocation) : Targets.AttackerForward;
		Forward.Z = 0.f;
		if (!Forward.Normalize())
		{
			Forward = FVector::ForwardVector;
		}
		return Forward;
	}

	/** The way the attacker's visible body points; falls back to the fight line if no mesh facing was supplied. */
	FVector GetAttackerFacing(const FCinematicFramingTargets& Targets)
	{
		FVector Facing = Targets.AttackerFacing;
		Facing.Z = 0.f;
		if (!Facing.Normalize())
		{
			Facing = GetPlanarForward(Targets);
		}
		return Facing;
	}

	/** The point a frame is built around before any projectile pull: the midpoint, or a spot just ahead of a lone caster. */
	FVector GetBaseFocus(const FCinematicShotDefinition& Shot, const FCinematicFramingTargets& Targets, const FVector& Forward)
	{
		const FVector AttackerFocus = Targets.AttackerLocation + FVector(0.f, 0.f, Shot.FocusHeight);
		if (Targets.bHasOpponent)
		{
			return (AttackerFocus + Targets.OpponentLocation + FVector(0.f, 0.f, Shot.FocusHeight)) * 0.5f;
		}
		return AttackerFocus + Forward * 120.f;
	}
}

float FCinematicFramingSolver::GetProjectileFrameRadius(const FCinematicShotDefinition& Shot)
{
	return FMath::Max(150.f, Shot.Distance * 0.75f);
}

bool FCinematicFramingSolver::IsProjectileInFrame(const FCinematicShotDefinition& Shot, const FCinematicFramingTargets& Targets)
{
	if (!Targets.bHasProjectile)
	{
		return false;
	}

	const FVector BaseFocus = GetBaseFocus(Shot, Targets, GetPlanarForward(Targets));
	return FVector::Dist(Targets.ProjectileLocation, BaseFocus) <= GetProjectileFrameRadius(Shot);
}

float FCinematicFramingSolver::ComputeFitDistance(const FVector& Focus, const TArray<FVector>& Points, float FOVDegrees, float Padding)
{
	float Radius = 0.f;
	for (const FVector& Point : Points)
	{
		Radius = FMath::Max(Radius, FVector::Dist(Point, Focus));
	}

	const float HalfFOVRadians = FMath::DegreesToRadians(FMath::Clamp(FOVDegrees, 5.f, 170.f) * 0.5f);
	const float TanHalfFOV = FMath::Max(0.05f, FMath::Tan(HalfFOVRadians));
	return (Radius / TanHalfFOV) * (1.f + FMath::Max(0.f, Padding));
}

FCinematicFramingResult FCinematicFramingSolver::ComputePOV(const FCinematicShotDefinition& Shot, const FCinematicFramingTargets& Targets, float ElapsedSeconds)
{
	const FVector AttackerFocus = Targets.AttackerLocation + FVector(0.f, 0.f, Shot.FocusHeight);
	const FVector OpponentFocus = Targets.OpponentLocation + FVector(0.f, 0.f, Shot.FocusHeight);

	// The line the fight sits on: attacker to opponent, or straight ahead when there is nobody to face.
	const FVector Forward = GetPlanarForward(Targets);
	// Head-on framing must look at the character's actual front. A mesh rotated relative to the actor root otherwise
	// turns the shot into a profile.
	const FVector CameraForward = Shot.FramingMode == ECinematicFramingMode::AttackerHeadOn ? GetAttackerFacing(Targets) : Forward;

	if (Shot.FramingMode == ECinematicFramingMode::GunPOV && Targets.bHasGun)
	{
		return ComputeGunPOV(Shot, Targets, ElapsedSeconds);
	}

	FVector Focus = AttackerFocus;
	TArray<FVector> Points;

	switch (Shot.FramingMode)
	{
	case ECinematicFramingMode::Attacker:
		Focus = AttackerFocus + Forward * 35.f;
		Points.Add(AttackerFocus);
		if (Targets.bHasOpponent)
		{
			Points.Add(OpponentFocus);
		}
		break;

	case ECinematicFramingMode::AttackerHeadOn:
		// Straight back at the attacker from in front of them. Only the attacker is fitted, so a lifted or far
		// opponent does not pull the head-on shot back into a wide two-shot.
		Focus = AttackerFocus;
		Points.Add(AttackerFocus);
		break;

	case ECinematicFramingMode::Opponent:
	case ECinematicFramingMode::GunPOV:
		// GunPOV with no weapon pose to sit behind falls back to the opponent framing.
		// Mirror of Attacker: the camera sits on the attacker's side of the fight line, looking across the
		// attacker at the opponent so the opponent holds the centre of the frame.
		Focus = Targets.bHasOpponent ? (OpponentFocus - Forward * 35.f) : (AttackerFocus + Forward * 120.f);
		Points.Add(AttackerFocus);
		if (Targets.bHasOpponent)
		{
			Points.Add(OpponentFocus);
		}
		break;

	case ECinematicFramingMode::ProjectileSide:
	{
		// Build the frame around the caster (or both fighters). The projectile joins it only while it is still
		// near the action; once it has flown past the framing range the camera stays on the fighters instead
		// of sliding off after it and losing the subject.
		Focus = GetBaseFocus(Shot, Targets, Forward);
		Points.Add(AttackerFocus);
		if (Targets.bHasOpponent)
		{
			Points.Add(OpponentFocus);
		}
		if (Targets.bHasProjectile)
		{
			const float FrameRadius = GetProjectileFrameRadius(Shot);
			const float ProjectileDistance = FVector::Dist(Targets.ProjectileLocation, Focus);
			if (ProjectileDistance <= FrameRadius)
			{
				const float Weight = 0.4f * (1.f - FMath::SmoothStep(FrameRadius * 0.5f, FrameRadius, ProjectileDistance));
				Focus = FMath::Lerp(Focus, Targets.ProjectileLocation, Weight);
				Points.Add(Targets.ProjectileLocation);
			}
		}
		break;
	}

	case ECinematicFramingMode::Midpoint:
	default:
		Focus = Targets.bHasOpponent ? (AttackerFocus + OpponentFocus) * 0.5f : AttackerFocus + Forward * 120.f;
		Points.Add(AttackerFocus);
		if (Targets.bHasOpponent)
		{
			Points.Add(OpponentFocus);
		}
		if (Targets.bHasProjectile)
		{
			Points.Add(Targets.ProjectileLocation);
		}
		break;
	}

	const float FitDistance = ComputeFitDistance(Focus, Points, Shot.FOV, Shot.TargetPadding);
	const float BaseDistance = FMath::Clamp(FMath::Max(Shot.Distance, FitDistance), Shot.MinDistance, FMath::Max(Shot.MinDistance, Shot.MaxDistance));

	// Push-in: eased from the base distance toward PushInEndScale over the front part of the hold.
	const float PushDenominator = FMath::Max(0.25f, Shot.MaxHoldSeconds * 0.6f);
	const float PushT = FMath::Clamp(ElapsedSeconds / PushDenominator, 0.f, 1.f);
	const float PushEase = PushT * PushT * (3.f - 2.f * PushT);
	const float Distance = BaseDistance * FMath::Lerp(1.f, Shot.PushInEndScale, PushEase);

	// FOV punch: a gentle widen through the middle of the shot.
	const float PulseT = FMath::Clamp(ElapsedSeconds / FMath::Max(0.25f, Shot.MaxHoldSeconds), 0.f, 1.f);
	const float Pulse = FMath::Sin(PulseT * PI);
	const float FOV = FMath::Clamp(Shot.FOV + Shot.FOVPunch * Pulse, 10.f, 120.f);

	const float BaseYaw = FMath::RadiansToDegrees(FMath::Atan2(CameraForward.Y, CameraForward.X));
	const float CameraYaw = BaseYaw + Shot.SideAngleDegrees;
	const FVector ToCamera2D = FRotator(0.f, CameraYaw, 0.f).Vector();

	// PitchDegrees is the camera's pitch: negative looks down, so the camera rises above the focus point.
	const float DownAngle = FMath::DegreesToRadians(-Shot.PitchDegrees);
	const FVector CameraOffset = ToCamera2D * (Distance * FMath::Cos(DownAngle)) + FVector(0.f, 0.f, Distance * FMath::Sin(DownAngle));

	FCinematicFramingResult Result;
	Result.FocusPoint = Focus;
	Result.Location = Focus + CameraOffset;
	Result.Location.Z = FMath::Max(Result.Location.Z, Focus.Z - 40.f);
	Result.Rotation = (Focus - Result.Location).Rotation();
	Result.FOV = FOV;
	return Result;
}

FCinematicFramingResult FCinematicFramingSolver::ComputeGunPOV(const FCinematicShotDefinition& Shot, const FCinematicFramingTargets& Targets, float ElapsedSeconds)
{
	const FVector OpponentFocus = Targets.OpponentLocation + FVector(0.f, 0.f, Shot.FocusHeight);
	FVector GunDirection = Targets.GunDirection.GetSafeNormal();
	if (GunDirection.IsNearlyZero())
	{
		GunDirection = GetPlanarForward(Targets);
	}

	// Look at the opponent across the gun. Without an opponent there is no fight line to film across: look
	// along the attacker's heading rather than down the barrel, because the gun is raised overhead and points
	// into the sky during the wind-up.
	FVector AimDirection = GunDirection;
	if (Targets.bHasOpponent)
	{
		const FVector ToOpponent = OpponentFocus - Targets.GunLocation;
		if (!ToOpponent.IsNearlyZero())
		{
			AimDirection = ToOpponent.GetSafeNormal();
		}
	}
	else
	{
		AimDirection = GetPlanarForward(Targets);
	}
	const FVector Focus = Targets.bHasOpponent ? OpponentFocus : Targets.GunLocation + AimDirection * 600.f;

	// Push-in and FOV punch follow the same hold timings as the other framing modes.
	const float PushDenominator = FMath::Max(0.25f, Shot.MaxHoldSeconds * 0.6f);
	const float PushT = FMath::Clamp(ElapsedSeconds / PushDenominator, 0.f, 1.f);
	const float PushEase = PushT * PushT * (3.f - 2.f * PushT);
	const float Distance = FMath::Max(10.f, Shot.Distance) * FMath::Lerp(1.f, Shot.PushInEndScale, PushEase);

	// Build a frame around the full 3D aim line, so a gun pointing up or down is still filmed from behind its
	// barrel instead of from above or beside it: 0 degrees sits straight behind the gun, a positive side angle
	// swings the camera to the right of the aim line (over the attacker's right shoulder) and a negative pitch
	// lifts it above the line. The camera always stays Distance from the rear of the gun.
	FVector AimRight = FVector::CrossProduct(FVector::UpVector, AimDirection).GetSafeNormal();
	if (AimRight.IsNearlyZero())
	{
		// Aiming straight up or down: take the right side from the attacker's facing instead.
		AimRight = FVector::CrossProduct(AimDirection, GetPlanarForward(Targets)).GetSafeNormal();
		if (AimRight.IsNearlyZero())
		{
			AimRight = FVector::RightVector;
		}
	}
	const FVector AimUp = FVector::CrossProduct(AimDirection, AimRight).GetSafeNormal();
	const float SideRadians = FMath::DegreesToRadians(Shot.SideAngleDegrees);
	const float DownAngle = FMath::DegreesToRadians(-Shot.PitchDegrees);
	const FVector CameraOffset =
		-AimDirection * (Distance * FMath::Cos(DownAngle) * FMath::Cos(SideRadians))
		+ AimRight * (Distance * FMath::Cos(DownAngle) * FMath::Sin(SideRadians))
		+ AimUp * (Distance * FMath::Sin(DownAngle));

	FCinematicFramingResult Result;
	Result.FocusPoint = Focus;
	Result.Location = Targets.GunLocation + CameraOffset;
	Result.Rotation = (Focus - Result.Location).Rotation();

	const float PulseT = FMath::Clamp(ElapsedSeconds / FMath::Max(0.25f, Shot.MaxHoldSeconds), 0.f, 1.f);
	const float Pulse = FMath::Sin(PulseT * PI);
	Result.FOV = FMath::Clamp(Shot.FOV + Shot.FOVPunch * Pulse, 10.f, 120.f);
	return Result;
}
