// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Combat/ComboWindowSlowdown.h"
#include "DefaultMovementSet/LayeredMoves/AnimRootMotionLayeredMove.h"
#include "ComboRootMotionMove.generated.h"

/** Mover root motion sampled on the same variable-rate clock as a sword attack montage. */
USTRUCT()
struct FComboRootMotionMove : public FLayeredMove_AnimRootMotion
{
	GENERATED_BODY()

	FComboWindowSlowdown Slowdown;
	float WindowStart = 0.f;
	float BasePlayRate = 1.f;
	int32 LocalMontageInstanceId = INDEX_NONE;

	virtual bool GenerateMove(const FLayeredMoveGenerateMoveParams& Params, FProposedMove& OutProposedMove) override;
	virtual FLayeredMoveBase* Clone() const override;
	virtual void NetSerialize(FArchive& Ar) override;
	virtual UScriptStruct* GetScriptStruct() const override;
};

template<>
struct TStructOpsTypeTraits<FComboRootMotionMove> : TStructOpsTypeTraitsBase2<FComboRootMotionMove>
{
	enum { WithCopy = true };
};
