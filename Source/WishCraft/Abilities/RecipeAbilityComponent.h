// The pawn's equipped loadout: server-authoritative activation and a per-slot cooldown.
//
// The recipes live here, rather than on the PlayerController's loadout manager, because this is the
// component that owns the RPC and the cooldown, and it exists on the machine that casts.
#pragma once

#include "CoreMinimal.h"
#include "Abilities/RecipeTypes.h"
#include "Components/ActorComponent.h"
#include "RecipeAbilityComponent.generated.h"

class UDeliveryBehavior;

UCLASS(ClassGroup = (Abilities), meta = (BlueprintSpawnableComponent))
class URecipeAbilityComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	URecipeAbilityComponent();

	/**
	 * This pawn's loadout, published by UAbilityLoadoutManager from the replicated ruleset.
	 *
	 * Index is the ability slot: slot 0 is the first ability key, slot 1 the second, and so on. The
	 * mapping is positional on purpose. A recipe's tags are derived from its effects, so a recipe that
	 * both damages and slows carries two of them, and no single tag could name its key without a
	 * tie-break that the player would have to be told.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Recipe")
	TArray<FAbilityRecipe> Recipes;

	/**
	 * Called from input on the owning client. Routes to the server, which is the only machine that may
	 * spawn a projectile or apply damage.
	 */
	UFUNCTION(BlueprintCallable, Category = "Recipe")
	void RequestActivateSlot(int32 Slot);

	/** Server only. Returns true when the recipe in Slot was actually delivered. */
	bool ActivateSlotOnServer(int32 Slot);

	UFUNCTION(BlueprintPure, Category = "Recipe")
	int32 GetSlotCount() const { return Recipes.Num(); }

	UFUNCTION(BlueprintPure, Category = "Recipe")
	bool IsSlotCoolingDown(int32 Slot) const { return GetSlotCooldownRemaining(Slot) > 0.f; }

	/** Seconds until Slot is usable again. 0 when it is ready, or when the slot is empty. */
	UFUNCTION(BlueprintPure, Category = "Recipe")
	float GetSlotCooldownRemaining(int32 Slot) const;

	/** Replaces the loadout. Server cooldowns are cleared, because the recipes they measured are gone. */
	void SetRecipes(const TArray<FAbilityRecipe>& InRecipes);

	/**
	 * Plays the delivery's shared cast effect on every machine, recoloured by the recipe's element.
	 * Also draws the shape's radius for shapes that have one, which is the only place a player can
	 * learn how far an Orb reaches.
	 *
	 * Cosmetic only, and deliberately Unreliable: the server has already decided the outcome by the time
	 * this runs, so a dropped effect costs a visual and never a rule.
	 */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayCastEffect(EDelivery Delivery, EShape Shape, FLinearColor ElementColor,
		FName ColorParameter, FVector Location, FRotator Rotation);

protected:
	virtual void BeginPlay() override;

	UFUNCTION(Server, Reliable)
	void ServerActivateSlot(int32 Slot);

	/** Cached per delivery; rebuilt whenever the delivery being cast changes. */
	UPROPERTY()
	TObjectPtr<UDeliveryBehavior> CachedDelivery = nullptr;

	/**
	 * Server world time at which each slot is usable again, parallel to Recipes.
	 *
	 * A plain float rather than a timer per slot: a cooldown is a fact about a moment, not something
	 * that needs a callback, and nothing has to be cleaned up when the loadout changes.
	 */
	TArray<float> SlotReadyServerTime;

	float GetServerTimeSeconds() const;
	void EnsureSlotStorage();
};
