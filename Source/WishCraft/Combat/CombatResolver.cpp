// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/CombatResolver.h"

ECombatHitResult FCombatResolver::ResolveIncomingHit(const FCombatDefenderSnapshot& Defender, double HitServerTime)
{
	const double Elapsed = HitServerTime - Defender.PhaseStartServerTime;

	switch (Defender.Phase)
	{
	case ECombatPhase::Dodge:
		if (Elapsed >= Defender.DodgeInvulnerableStartSeconds && Elapsed <= Defender.DodgeInvulnerableEndSeconds)
		{
			return ECombatHitResult::Dodged;
		}
		return ECombatHitResult::Hit;

	case ECombatPhase::Parry:
	{
		// A guard press counts as a parry for its opening window, widened by the defender's latency pad.
		const double Pad = FMath::Max(0.f, Defender.LatencyPadSeconds);
		if (HitServerTime < Defender.PhaseStartServerTime - Pad)
		{
			// The blade landed before guard went up: a clean hit, even if guard is held now.
			return ECombatHitResult::Hit;
		}
		if (HitServerTime <= Defender.ParryEndServerTime + Pad)
		{
			return ECombatHitResult::Parried;
		}
		// The window has closed: a held guard is a block, a released one is a clean hit.
		return Defender.bGuardHeld ? ECombatHitResult::Blocked : ECombatHitResult::Hit;
	}

	case ECombatPhase::Block:
		return Defender.bGuardHeld ? ECombatHitResult::Blocked : ECombatHitResult::Hit;

	default:
		return ECombatHitResult::Hit;
	}
}
