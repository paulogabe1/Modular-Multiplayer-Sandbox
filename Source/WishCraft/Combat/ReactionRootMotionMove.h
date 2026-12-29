// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "DefaultMovementSet/LayeredMoves/AnimRootMotionLayeredMove.h"
#include "ReactionRootMotionMove.generated.h"

/**
 * Root motion for a hit-reaction montage, carried through Mover.
 *
 * FLayeredMove_AnimRootMotion reports Mover.AnimRootMotion. In a movement mode that carries
 * Mover.SkipVerticalAnimRootMotion (the default Falling mode does), Mover answers that tag by dropping the move's
 * vertical root motion and keeping the mode's own vertical velocity, so once the clip lifts the capsule off the floor
 * the take-off speed turns into a ballistic launch. A reaction clip owns its whole arc, height included, so this move
 * reports only the montage tag and its vertical root motion is applied in the air as well.
 */
USTRUCT()
struct FReactionRootMotionMove : public FLayeredMove_AnimRootMotion
{
	GENERATED_BODY()

	virtual bool GenerateMove(const FLayeredMoveGenerateMoveParams& Params, FProposedMove& OutProposedMove) override;
	virtual bool HasGameplayTag(FGameplayTag TagToFind, bool bExactMatch) const override;
	virtual FLayeredMoveBase* Clone() const override;
	virtual UScriptStruct* GetScriptStruct() const override;
};

template<>
struct TStructOpsTypeTraits<FReactionRootMotionMove> : public TStructOpsTypeTraitsBase2<FReactionRootMotionMove>
{
	enum { WithCopy = true };
};
