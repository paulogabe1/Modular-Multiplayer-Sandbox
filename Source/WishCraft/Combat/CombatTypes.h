// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/WishCraftAnimationPlayback.h"
#include "CombatTypes.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogCombat, Log, All);

/** What a sword fighter is doing right now. Server-authoritative; replicated to every machine for presentation. */
UENUM(BlueprintType)
enum class ECombatPhase : uint8
{
	/** Free to move, attack, guard or dodge. */
	Idle,
	/** The swing has started; the hit sweep has not run yet. */
	AttackWindup,
	/** The hit sweep runs at the start of this phase: the blade is live. */
	AttackActive,
	/** The blade has passed; movement is free and a buffered attack may chain in. */
	AttackRecovery,
	/** The opening of a guard press: incoming hits inside this window are parried. */
	Parry,
	/** Guard held after the parry window: incoming hits are blocked for reduced damage. */
	Block,
	/** Dodging: invulnerable for the middle of the roll. */
	Dodge,
	/** Reeling from a parried attack: cannot act for the stagger duration. */
	Stunned
};

/** One step of the sword combo: its timings, reach, damage and clip. */
USTRUCT(BlueprintType)
struct FCombatAttackDefinition
{
	GENERATED_BODY()

	/** Stable key the combo chain and input buffering refer to this attack by. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack")
	FName ActionId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0"))
	float WindupSeconds = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0"))
	float ActiveSeconds = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0"))
	float RecoverySeconds = 0.4f;

	/** How far into recovery a pressed or buffered attack may chain straight into the next swing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0"))
	float CancelOpenIntoRecoverySeconds = 0.08f;

	/** Action the next attack press chains into. None restarts the chain at the data asset's FirstAttack. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combo")
	FName ComboNext;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combo", meta = (ClampMin = "0.0"))
	float CooldownSeconds = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "0.0"))
	float Damage = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "0.0"))
	float KnockbackImpulse = 250.f;

	/** Distance in cm from the attacker's centre to the end of the blade's reach. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "1.0"))
	float Reach = 220.f;

	/** Half-angle of the swing's horizontal arc. 180 hits all around. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "0.0", ClampMax = "180.0"))
	float ArcHalfAngleDegrees = 65.f;

	/** Radius of the swept blade in cm. Also the radius around the attacker where the arc test is skipped. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "0.0"))
	float HitRadius = 35.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation")
	FWishCraftAnimationPlayback Animation;
};
