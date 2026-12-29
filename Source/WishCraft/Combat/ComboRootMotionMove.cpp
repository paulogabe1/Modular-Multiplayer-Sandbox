// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/ComboRootMotionMove.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "MotionWarpingComponent.h"
#include "MoverComponent.h"

bool FComboRootMotionMove::GenerateMove(const FLayeredMoveGenerateMoveParams& Params, FProposedMove& OutProposedMove)
{
	const UMoverComponent* Mover = Cast<UMoverComponent>(Params.SimContext.SimulationOwner);
	const UAnimMontage* Montage = MontageState.Montage;
	if (!Mover || !Montage)
	{
		DurationMs = 0.f;
		return false;
	}

	const FMoverTimeStep& TimeStep = Params.TimeStep;
	if (!TimeStep.bIsResimulating)
	{
		const USkeletalMeshComponent* Mesh = Cast<USkeletalMeshComponent>(Mover->GetPrimaryVisualComponent());
		const UAnimInstance* Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
		const FAnimMontageInstance* Instance = Anim ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
		if (!Instance || !Instance->IsPlaying()
			|| (LocalMontageInstanceId != INDEX_NONE && Instance->GetInstanceID() != LocalMontageInstanceId))
		{
			DurationMs = 0.f;
			return false;
		}
	}

	const FMoverDefaultSyncState* Sync = Params.StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	const float DeltaSeconds = TimeStep.StepMs / 1000.f;
	if (!Sync || DeltaSeconds <= UE_SMALL_NUMBER)
	{
		return false;
	}

	const double PositionRate = BasePlayRate * Montage->RateScale;
	const double TimeSinceNotify = (TimeStep.BaseSimTimeMs - StartSimTimeMs) / 1000.0
		+ Slowdown.ToGameSeconds((MontageState.StartingMontagePosition - WindowStart) / PositionRate);
	const double StartPosition = WindowStart + PositionRate * Slowdown.ToNormalizedMontageSeconds(TimeSinceNotify);
	const double EndPosition = WindowStart + PositionRate * Slowdown.ToNormalizedMontageSeconds(TimeSinceNotify + DeltaSeconds);
	const float PlayLength = Montage->GetPlayLength();
	const float ExtractStart = FMath::Clamp(static_cast<float>(StartPosition), 0.f, PlayLength);
	const float ExtractEnd = FMath::Clamp(static_cast<float>(EndPosition), ExtractStart, PlayLength);
	const float EffectivePlayRate = (EndPosition - StartPosition) / (DeltaSeconds * Montage->RateScale);

	const FTransform LocalMotion = UMotionWarpingUtilities::ExtractRootMotionFromAnimation(Montage, ExtractStart, ExtractEnd);
	const FTransform SimTransform(Sync->GetOrientation_WorldSpace().Quaternion(), Sync->GetLocation_WorldSpace());
	FMotionWarpingUpdateContext WarpingContext;
	WarpingContext.Animation = MontageState.Montage;
	WarpingContext.PreviousPosition = ExtractStart;
	WarpingContext.CurrentPosition = ExtractEnd;
	WarpingContext.PlayRate = EffectivePlayRate * Montage->RateScale;
	WarpingContext.Weight = 1.f;
	const FTransform WorldMotion = Mover->ConvertLocalRootMotionToWorld(LocalMotion, DeltaSeconds, &SimTransform, &WarpingContext);

	OutProposedMove = FProposedMove();
	OutProposedMove.MixMode = MixMode;
	OutProposedMove.LinearVelocity = WorldMotion.GetTranslation() / DeltaSeconds;
	const FQuat Rotation = WorldMotion.GetRotation().GetShortestArcWith(FQuat::Identity);
	OutProposedMove.AngularVelocityDegrees = FMath::RadiansToDegrees(Rotation.ToRotationVector() / DeltaSeconds);
	MontageState.CurrentPosition = ExtractEnd;
	MontageState.PlayRate = EffectivePlayRate;
	return true;
}

FLayeredMoveBase* FComboRootMotionMove::Clone() const
{
	return new FComboRootMotionMove(*this);
}

void FComboRootMotionMove::NetSerialize(FArchive& Ar)
{
	Super::NetSerialize(Ar);
	Ar << WindowStart << BasePlayRate;
	Ar << Slowdown.RateScale << Slowdown.EaseInSeconds << Slowdown.HoldSeconds << Slowdown.EaseOutSeconds;
}

UScriptStruct* FComboRootMotionMove::GetScriptStruct() const
{
	return StaticStruct();
}
