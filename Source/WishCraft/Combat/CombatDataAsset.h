// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Combat/ComboWindowSlowdown.h"
#include "Combat/CombatTypes.h"
#include "Engine/DataAsset.h"
#include "CombatDataAsset.generated.h"

/**
 * Everything the sword combat component tunes: the combo chain with its timings, and the guard,
 * parry and dodge windows. One asset, one fighter's feel.
 */
UCLASS(BlueprintType)
class UCombatDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attacks")
	TArray<FCombatAttackDefinition> Attacks;

	/** Action the first attack press of a neutral fighter starts. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attacks")
	FName FirstAttack;

	/** Anim slot the full-body attack, dodge and stun clips play through. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation")
	FName FullBodySlot = TEXT("DefaultSlot");

	/** Global speed multiplier applied to every sword combat animation clip (attacks, dodge and stun), and to exclusive hit reactions. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation", meta = (ClampMin = "0.05", ClampMax = "4.0", UIMin = "0.25", UIMax = "2.0"))
	float GlobalAnimRateScale = 1.f;

	/** Ease down, hold and recover starting at an attack montage's first Combo Window notify. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation")
	FComboWindowSlowdown ComboWindowSlowdown;

	/** How long an attack press made while unable to act stays queued. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input", meta = (ClampMin = "0.0"))
	float InputBufferSeconds = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dodge")
	FWishCraftAnimationPlayback DodgeAnimation;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dodge", meta = (ClampMin = "0.0"))
	float DodgeDurationSeconds = 0.667f;

	/** Fallback launch speed in cm/s, used only when the dodge clip is not a montage on a Mover character. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dodge")
	float DodgeSpeed = 1000.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dodge", meta = (ClampMin = "0.0"))
	float DodgeInvulnerableStartSeconds = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dodge", meta = (ClampMin = "0.0"))
	float DodgeInvulnerableEndSeconds = 0.36f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dodge", meta = (ClampMin = "0.0"))
	float DodgeCooldownSeconds = 0.65f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard", meta = (ClampMin = "0.0"))
	float ParryWindowSeconds = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard", meta = (ClampMin = "0.0"))
	float ParryCooldownSeconds = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard", meta = (ClampMin = "0.0"))
	float ParryStaggerSeconds = 1.3f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float BlockDamageScale = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard")
	float BlockKnockbackImpulse = 220.f;

	/** Most extra parry leeway granted for the defender's latency, in seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard", meta = (ClampMin = "0.0"))
	float MaxLatencyPadSeconds = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stun")
	FWishCraftAnimationPlayback StunAnimation;

	const FCombatAttackDefinition* FindAttack(FName ActionId) const;
	int32 FindAttackIndex(FName ActionId) const;
};
