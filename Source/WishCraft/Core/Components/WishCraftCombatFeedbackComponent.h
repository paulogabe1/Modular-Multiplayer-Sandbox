// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Abilities/RecipeTypes.h"
#include "Core/WishCraftAnimationPlayback.h"
#include "WishCraftCombatFeedbackComponent.generated.h"

class UCameraShakeBase;
class UMaterialInterface;
class UNiagaraSystem;
class USoundBase;

/**
 * Everything a player sees and hears when a hit, a spawn or a delivery lands: hit flash, VFX, sound,
 * camera shake, the flinch played through the avatar's slot, and the delivery impact multicast.
 */
UCLASS(ClassGroup = (WishCraft), meta = (BlueprintSpawnableComponent))
class UWishCraftCombatFeedbackComponent : public UActorComponent
{
	GENERATED_BODY()
	friend class AWishCraftCharacter;

public:
	UWishCraftCombatFeedbackComponent();

	/** Note that the death pose now owns the avatar, so no flinch may pull the AnimBP back over it. */
	void SetDeathPoseActive(bool bActive);

	bool IsDeathPoseActive() const { return bDeathPoseActive; }

	/**
	 * Played by the caster on every machine, because the projectile is destroyed in the frame it lands and an RPC
	 * sent from it would be thrown away with its channel. Delivery, element and form travel as identities, so each
	 * machine resolves the same cosmetic row and the same element colours.
	 */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayDeliveryImpact(FVector ImpactLocation, FRotator ImpactRotation, EDelivery Delivery,
		EElement Element, FName Form, float ShakeScale);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/**
	 * Bound to the health component's OnHealthChanged, which fires on the server from ApplyDamage and on
	 * every client from OnRep_Health, so the reaction needs no extra replication.
	 */
	UFUNCTION()
	void HandleHealthChanged(float NewHealth, float MaxHealth);

	/** One is picked per hit by the server and played on every machine, so both screens flinch alike. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastHitReaction(int32 AnimIndex);

	/** Played by the caster on every machine that can see this character. */
	void PlaySpawnFeedback();

	/** One-shot impact reaction, played on every machine that can see this character. */
	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<UNiagaraSystem> HitEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<USoundBase> HitSound;

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<UNiagaraSystem> SpawnEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<USoundBase> SpawnSound;

	/**
	 * One is picked per hit by the server and played on every machine, so both screens flinch alike.
	 * Played through the AnimBP's slot rather than single-node, so locomotion carries on underneath.
	 */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	TArray<FWishCraftAnimationPlayback> HitReactionAnimations;

	/** AnimBP slot the flinch plays through. ABP_Unarmed carries DefaultSlot between its states and the pose. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	FName HitReactionSlot = TEXT("DefaultSlot");

	/** Shake the local players feel when this character is hit. Empty shakes nobody. */
	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TSubclassOf<UCameraShakeBase> ImpactShakeClass;

	/** How hard that shake is felt. Zero shakes nobody. */
	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	float HitShakeScale = 0.6f;

	/** Brief flash over the whole body when a hit lands. */
	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<UMaterialInterface> HitFlashMaterial;

	/** How long the flash stays on. Short enough to read as an impact, not as a state. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float HitFlashSeconds = 0.12f;

	FTimerHandle HitFlashTimer;

	/** Counts down on Tick; a flinch may only start again once it reaches zero. */
	float HitReactionRemaining = 0.f;

	/** Set once the death clip owns the pose, so a flinch cannot pull the AnimBP back over a corpse. */
	bool bDeathPoseActive = false;

	/**
	 * Last health value this machine saw. A hit is a decrease; OnRep_Health also fires for a respawn
	 * refill and for the first replicated value, and neither should spawn an impact effect.
	 */
	float LastKnownHealth = -1.f;

	void BeginHitFlash();
	void EndHitFlash();
};
