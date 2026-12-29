// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Abilities/RecipeTypes.h"
#include "Core/WishCraftAnimationPlayback.h"
#include "WishCraftCombatFeedbackComponent.generated.h"

class UAnimMontage;
class UCameraShakeBase;
class UMaterialInterface;
class UNiagaraSystem;
class UPlayMoverMontageCallbackProxy;
class USkeletalMeshComponent;
class USoundBase;

/** One reaction strength's clips: how the victim answers a hit from each side. */
USTRUCT(BlueprintType)
struct FHitReactionClipSet
{
	GENERATED_BODY()

	/** Hit came from in front of the defender. */
	UPROPERTY(EditAnywhere, Category = "Hit Reaction")
	FWishCraftAnimationPlayback Front;

	/** Hit came from behind the defender. */
	UPROPERTY(EditAnywhere, Category = "Hit Reaction")
	FWishCraftAnimationPlayback Back;

	/** Hit came from the defender's left side. */
	UPROPERTY(EditAnywhere, Category = "Hit Reaction")
	FWishCraftAnimationPlayback Left;

	/** Hit came from the defender's right side. */
	UPROPERTY(EditAnywhere, Category = "Hit Reaction")
	FWishCraftAnimationPlayback Right;

	const FWishCraftAnimationPlayback* Find(EHitReactionDirection Direction) const;
};

/** One named reaction a sword attack can ask for by name instead of the HitReaction type and side. */
USTRUCT(BlueprintType)
struct FNamedHitReaction
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Hit Reaction")
	FWishCraftAnimationPlayback Playback;

	/**
	 * True when this clip is the whole reaction for a multi-hit attack: while it plays, a later hit of the same
	 * attack cannot restart it and no other reaction interrupts it. False lets the next hit replace it.
	 * An exclusive clip's PlayRate is multiplied by the attacking animation's rate.
	 */
	UPROPERTY(EditAnywhere, Category = "Hit Reaction")
	bool bExclusive = false;

	/**
	 * For an exclusive reaction: when the clip has played out, the victim goes limp into the GASP ragdoll
	 * (the Mover Ragdoll pawn's TriggerRagdoll event) and then gets up again through its get-up montage.
	 * Use on the final hit of a combo so the finisher ends in a ragdoll instead of a flinch.
	 */
	UPROPERTY(EditAnywhere, Category = "Hit Reaction")
	bool bRagdollAfter = false;
};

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

	/** True while a hit reaction is still playing through the avatar's slot. */
	UFUNCTION(BlueprintPure, Category = "Feedback|Hit Reaction")
	bool IsHitReactionActive() const;

	void HandleRagdollNotify(USkeletalMeshComponent& AvatarMesh, const UAnimMontage& Montage);

	/**
	 * Played by the caster on every machine, because the projectile is destroyed in the frame it lands and an RPC
	 * sent from it would be thrown away with its channel. Delivery, element and form travel as identities, so each
	 * machine resolves the same cosmetic row and the same element colours.
	 */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayDeliveryImpact(FVector ImpactLocation, FRotator ImpactRotation, EDelivery Delivery,
		EElement Element, FName Form, float ShakeScale);

	/**
	 * Server only: called by an attack just before its damage lands, so the victim's next damage feedback
	 * plays the matching directional reaction instead of drawing one at random from the generic pool.
	 * ReactionRateScale is the attacking animation's effective rate; exclusive reactions multiply their
	 * PlayRate by it so a clip covering the whole attack stays in step with the attacker.
	 * AttackerLocation is where the hit turns the victim to face (left at the origin when there is no attacker,
	 * as with a blocked blow or a status tick).
	 */
	void SetPendingHitReaction(EHitReactionType ReactionType, EHitReactionDirection Direction, FName NamedReaction = NAME_None,
		float ReactionRateScale = 1.f, FVector AttackerLocation = FVector::ZeroVector);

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

	/** The server picks the reaction per hit; every machine resolves and plays the same clip. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastHitReaction(EHitReactionType ReactionType, EHitReactionDirection Direction, int32 AnimIndex,
		FName NamedReaction, float ReactionRateScale, FVector AttackerLocation);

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
	 * Generic pool: one is picked at random per hit by the server for damage that has no directional reaction,
	 * and for any directional slot a victim leaves empty. Played through the AnimBP's slot, so locomotion
	 * carries on underneath.
	 */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	TArray<FWishCraftAnimationPlayback> HitReactionAnimations;

	/** Directional answers to body hits (light combo steps). */
	UPROPERTY(EditAnywhere, Category = "Feedback|Hit Reaction")
	FHitReactionClipSet BodyHitReactions;

	/** Directional answers to blows that snap the head. */
	UPROPERTY(EditAnywhere, Category = "Feedback|Hit Reaction")
	FHitReactionClipSet HeadHitReactions;

	/** Directional answers to finishers and heavy blows: a longer stagger. */
	UPROPERTY(EditAnywhere, Category = "Feedback|Hit Reaction")
	FHitReactionClipSet HeavyHitReactions;

	/** Launched into the air by a rising blow: a root-motion montage the Mover carries the capsule along. */
	UPROPERTY(EditAnywhere, Category = "Feedback|Hit Reaction")
	FWishCraftAnimationPlayback LaunchHitReaction;

	/**
	 * Reactions an attack can ask for by name through FCombatAttackDefinition::HitReactionOverrides, for example a
	 * bespoke clip or sequence for a combo finisher. A name with no entry here falls back to the HitReaction
	 * type and side.
	 */
	UPROPERTY(EditAnywhere, Category = "Feedback|Hit Reaction")
	TMap<FName, FNamedHitReaction> NamedHitReactions;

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

	/** Keeps alive the Mover montage proxy that plays a root-motion reaction and moves the body along it. */
	UPROPERTY(Transient)
	TObjectPtr<UPlayMoverMontageCallbackProxy> HitReactionMontageProxy;

	/** Set while a launch or an exclusive named reaction owns the body: nothing else may interrupt it. */
	bool bReactionLockActive = false;

	/** Set when the current exclusive reaction hands the body over to the ragdoll once its clip ends. */
	bool bRagdollPending = false;

	/**
	 * World transforms of the avatar's physics bodies' bones, sampled each frame while a hit reaction plays.
	 * The ragdoll notify fires after the animation has advanced, so the step from this pose to the pose at the
	 * notify is the velocity each body was already moving at when physics takes over.
	 */
	TMap<FName, FTransform> ReactionPoseCache;

	/** Set once the death clip owns the pose, so a flinch cannot pull the AnimBP back over a corpse. */
	bool bDeathPoseActive = false;

	/** Server-only: reaction requested for the hit about to land; consumed by the next health-change feedback. */
	EHitReactionType PendingHitReaction = EHitReactionType::Generic;
	EHitReactionDirection PendingHitReactionDirection = EHitReactionDirection::Front;
	FName PendingNamedHitReaction = NAME_None;
	float PendingReactionRateScale = 1.f;
	FVector PendingAttackerLocation = FVector::ZeroVector;
	bool bHasPendingHitReaction = false;

	/**
	 * Last health value this machine saw. A hit is a decrease; OnRep_Health also fires for a respawn
	 * refill and for the first replicated value, and neither should spawn an impact effect.
	 */
	float LastKnownHealth = -1.f;

	void BeginHitFlash();
	void EndHitFlash();
	void EnterReactionRagdoll(TOptional<float> MontageTailSeconds = {});
	void SampleReactionPose(USkeletalMeshComponent& AvatarMesh);
	void ApplyReactionVelocityToRagdoll(USkeletalMeshComponent& AvatarMesh, const TMap<FName, FTransform>& CurrentPoses,
		float DeltaSeconds, const FVector& RootVelocity) const;
	const FWishCraftAnimationPlayback* FindDirectionalHitReaction(EHitReactionType ReactionType, EHitReactionDirection Direction) const;
};
