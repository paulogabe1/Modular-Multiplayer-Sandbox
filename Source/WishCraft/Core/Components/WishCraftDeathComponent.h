// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "WishCraftDeathComponent.generated.h"

class UNiagaraSystem;
class USoundBase;
class UAnimSequence;

/**
 * The pawn's death: server-side handling (stop movement, tell the match flow), the death clip and
 * feedback multicast, and handing the corpse to physics before the respawn replaces it.
 */
UCLASS(ClassGroup = (WishCraft), meta = (BlueprintSpawnableComponent))
class UWishCraftDeathComponent : public UActorComponent
{
	GENERATED_BODY()
	friend class AWishCraftCharacter;

public:
	UWishCraftDeathComponent();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

protected:
	virtual void BeginPlay() override;

	/** Server-side death notification. */
	UFUNCTION()
	void HandleDeath(AActor* Killer);

	/**
	 * Replicates the death dissolve and the fall, so the other player sees them too, not only the server.
	 * The animation index travels as a parameter so both machines play the same one.
	 */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastDeathFeedback(int32 DeathAnimIndex);

	/** Hands the corpse to physics on every machine that played the clip. */
	void EnterDeathRagdoll();

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<UNiagaraSystem> DeathEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<USoundBase> DeathSound;

	/**
	 * One is picked at random when this character dies and played on every machine. Single-node playback,
	 * so it lands whether or not the AnimBP carries a slot for it.
	 */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	TArray<TObjectPtr<UAnimSequence>> DeathAnimations;

	/**
	 * How long before the end of the death clip the body goes limp. The respawn timer outlasts the
	 * animation, so without this the corpse holds its last frame until the pawn is replaced.
	 */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DeathRagdollLeadTime = 0.25f;

	FTimerHandle DeathRagdollTimer;
};
