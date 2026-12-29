// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/ReactionRootMotionMove.h"

#include "Animation/AnimMontage.h"
#include "DefaultMovementSet/InstantMovementEffects/BasicInstantMovementEffects.h"
#include "DefaultMovementSet/Settings/CommonLegacyMovementSettings.h"
#include "MoverComponent.h"
#include "MoverSimulation.h"
#include "MotionWarpingComponent.h"

namespace
{
	/** Window at the start of the reaction clip over which a launch is detected. */
	constexpr float ReactionLiftSampleSeconds = 0.35f;

	/** Root-motion lift within that window above which the reaction counts as a launch and needs the air mode. */
	constexpr float ReactionLiftThresholdCm = 20.f;
}

bool FReactionRootMotionMove::GenerateMove(const FLayeredMoveGenerateMoveParams& Params, FProposedMove& OutProposedMove)
{
	if (!FLayeredMove_AnimRootMotion::GenerateMove(Params, OutProposedMove))
	{
		return false;
	}

	const double ElapsedMs = Params.TimeStep.BaseSimTimeMs - StartSimTimeMs;
	if (ElapsedMs >= ReactionLiftSampleSeconds * 1000.0 || !Params.SimContext.Simulation)
	{
		return true;
	}

	const UMoverComponent* Mover = Cast<UMoverComponent>(Params.SimContext.SimulationOwner);
	const UCommonLegacyMovementSettings* MovementSettings = Mover
		? Mover->FindSharedSettings<UCommonLegacyMovementSettings>()
		: nullptr;
	const UAnimMontage* Montage = MontageState.Montage;
	if (!MovementSettings || !Montage || MovementSettings->AirMovementModeName.IsNone()
		|| Params.StartState.SyncState.MovementMode != MovementSettings->GroundMovementModeName
		|| FVector::DotProduct(OutProposedMove.LinearVelocity, Mover->GetUpDirection()) <= UE_KINDA_SMALL_NUMBER)
	{
		return true;
	}

	const float MontageRate = MontageState.PlayRate * Montage->RateScale;
	if (FMath::IsNearlyZero(MontageRate))
	{
		return true;
	}

	const float SampleStart = MontageState.StartingMontagePosition;
	const float SampleEnd = FMath::Min(SampleStart + ReactionLiftSampleSeconds * MontageRate, Montage->GetPlayLength());
	const float Lift = SampleEnd > SampleStart
		? UMotionWarpingUtilities::ExtractRootMotionFromAnimation(Montage, SampleStart, SampleEnd).GetTranslation().Z
		: 0.f;

	if (Lift >= ReactionLiftThresholdCm)
	{
		TSharedPtr<FApplyVelocityEffect> LiftOff = MakeShared<FApplyVelocityEffect>();
		LiftOff->bAdditiveVelocity = true;
		LiftOff->ForceMovementMode = MovementSettings->AirMovementModeName;
		Params.SimContext.Simulation->QueueInstantMovementEffect_Internal(Params.TimeStep, LiftOff);
	}

	return true;
}

bool FReactionRootMotionMove::HasGameplayTag(FGameplayTag TagToFind, bool bExactMatch) const
{
	// The engine move reports its montage tag and every parent of it, Mover.AnimRootMotion included, and that parent is
	// what makes the falling mode's SkipVerticalAnimRootMotion rule drop the clip's vertical arc. Report the montage tag
	// on an exact match only: a new root-motion montage still cancels this move, and no mode-specific rule fires.
	return FLayeredMove_AnimRootMotion::HasGameplayTag(TagToFind, /*bExactMatch*/ true);
}

FLayeredMoveBase* FReactionRootMotionMove::Clone() const
{
	return new FReactionRootMotionMove(*this);
}

UScriptStruct* FReactionRootMotionMove::GetScriptStruct() const
{
	return FReactionRootMotionMove::StaticStruct();
}
