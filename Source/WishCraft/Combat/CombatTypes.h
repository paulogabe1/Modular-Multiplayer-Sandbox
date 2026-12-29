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
	/** The swing montage has started; the blade trace notify has not opened yet. */
	AttackWindup,
	/** The Blade Trace notify is active: the sword blade is live and sweeps for hits. */
	AttackActive,
	/** The blade trace has closed; movement is free and the Combo Window notify decides when the next swing may chain. */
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

/**
 * Fallback hit confirmation for one Blade Trace window. When the blade sweep misses, the server checks
 * this reach and cone around the attacker at the impact, so an eligible defender still gets the hit
 * attempt. One entry per Blade Trace in the attack montage, in the order the traces occur (the first
 * trace uses entry 0).
 */
USTRUCT(BlueprintType)
struct FCombatImpactConfirmation
{
	GENERATED_BODY()

	/** Horizontal reach in cm from the attacker's center to the defender's center. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact", meta = (ClampMin = "0.0"))
	float Reach = 200.f;

	/** Half-angle in degrees of the forward cone around the attack direction that an opener must find the opponent in. Follow-ups check only the confirmed defender and ignore the cone. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact", meta = (ClampMin = "0.0", ClampMax = "180.0"))
	float HalfAngleDegrees = 60.f;

	/** Largest vertical distance in cm between the attacker and defender centers, so the finisher can follow an airborne defender. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact", meta = (ClampMin = "0.0"))
	float VerticalTolerance = 120.f;
};

/**
 * One step of the sword combo: the next action, damage, knockback and the montage that plays it.
 * The clip's own anim notifies decide when the blade is live (Blade Trace) and when the next attack may chain
 * (Combo Window); the montage's end returns the fighter to idle.
 */
USTRUCT(BlueprintType)
struct FCombatAttackDefinition
{
	GENERATED_BODY()

	/** Stable key the combo chain and input buffering refer to this attack by. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack")
	FName ActionId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack")
	FText DisplayName;

	/** Action the next attack press chains into during the Combo Window. None ends the chain: the swing plays out, and a buffered press restarts the combo after it finishes. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combo")
	FName ComboNext;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combo", meta = (ClampMin = "0.0"))
	float CooldownSeconds = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "0.0"))
	float Damage = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "0.0"))
	float KnockbackImpulse = 250.f;

	/** Which reaction the defender plays when this attack lands; the defender's side is added from the hit direction. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit")
	EHitReactionType HitReaction = EHitReactionType::Body;

	/**
	 * Optional named reactions for a multi-hit attack, one entry per Blade Trace in the attack montage in the order
	 * they occur (the first trace uses entry 0). Each name is looked up in the defender's NamedHitReactions.
	 * An empty list keeps HitReaction above; a non-empty list replaces it for the whole attack, so a trace whose
	 * entry is empty or past the end of the list plays no reaction (one unified clip needs only entry 0).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit")
	TArray<FName> HitReactionOverrides;

	/**
	 * Fallback hit confirmation, one entry per Blade Trace in the attack montage in the order they occur
	 * (the first trace uses entry 0). An empty list leaves the attack to the blade sweep alone.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit")
	TArray<FCombatImpactConfirmation> ImpactConfirmations;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation")
	FWishCraftAnimationPlayback Animation;
};
