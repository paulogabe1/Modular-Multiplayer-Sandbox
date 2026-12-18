// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/CombatDataAsset.h"

const FCombatAttackDefinition* UCombatDataAsset::FindAttack(FName ActionId) const
{
	const int32 Index = FindAttackIndex(ActionId);
	return Attacks.IsValidIndex(Index) ? &Attacks[Index] : nullptr;
}

int32 UCombatDataAsset::FindAttackIndex(FName ActionId) const
{
	if (ActionId.IsNone())
	{
		return INDEX_NONE;
	}

	for (int32 Index = 0; Index < Attacks.Num(); ++Index)
	{
		if (Attacks[Index].ActionId == ActionId)
		{
			return Index;
		}
	}

	return INDEX_NONE;
}
