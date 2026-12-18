// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Combat/CombatTypes.h"

/** How one incoming sword hit was answered by the defender. */
enum class ECombatHitResult : uint8
{
	/** Clean hit: full damage and knockback. */
	Hit,
	/** Guard held after the parry window: reduced damage. */
	Blocked,
	/** Guard pressed inside the parry window: no damage, the attacker is staggered. */
	Parried,
	/** Rolling through the invulnerable part of a dodge: the hit whiffs entirely. */
	Dodged
};

/** What the resolver needs to know about the defender at the moment the blade lands. */
struct FCombatDefenderSnapshot
{
	ECombatPhase Phase = ECombatPhase::Idle;
	/** Server state: true while the defender is holding guard. */
	bool bGuardHeld = false;
	/** Server time the current phase began. */
	double PhaseStartServerTime = 0.0;
	/** Server time the parry window closes. */
	double ParryEndServerTime = 0.0;
	/** Seconds into a dodge during which the defender is invulnerable. */
	float DodgeInvulnerableStartSeconds = 0.05f;
	float DodgeInvulnerableEndSeconds = 0.36f;
	/** Extra parry leeway for the defender's latency, in seconds. */
	float LatencyPadSeconds = 0.f;
};

/** Pure timing rules for parry, block and dodge. No world access, so it is trivially testable. */
class FCombatResolver
{
public:
	static ECombatHitResult ResolveIncomingHit(const FCombatDefenderSnapshot& Defender, double HitServerTime);
};
