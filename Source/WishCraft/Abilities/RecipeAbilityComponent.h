// The pawn's equipped loadout: server-authoritative activation and a per-slot cooldown.
//
// The recipes live here rather than on the loadout manager because this is the component that owns the RPC
// and the cooldown, and it exists on the machine that casts.
#pragma once

#include "CoreMinimal.h"
#include "Abilities/RecipeTypes.h"
#include "Components/ActorComponent.h"
#include "RecipeAbilityComponent.generated.h"

class UDeliveryBehavior;
class UNiagaraComponent;
class UWorldLabelWidget;

UCLASS(ClassGroup = (Abilities), meta = (BlueprintSpawnableComponent))
class URecipeAbilityComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	URecipeAbilityComponent();

	/**
	 * This pawn's loadout, published by UAbilityLoadoutManager from the replicated ruleset.
	 *
	 * Index is the ability slot. Positional on purpose: a recipe's tags are derived from its effects, so one
	 * that both damages and slows carries two, and no single tag could name its key without a tie-break the
	 * player would have to be told.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Recipe")
	TArray<FAbilityRecipe> Recipes;

	/**
	 * Called from input on the owning client; routes to the server, the only machine that may spawn a
	 * projectile or apply damage.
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
	 * Plays the delivery's shared cast effect on every machine, and draws the shape's radius where it has one:
	 * the only place a player can learn how far an Orb reaches.
	 *
	 * The element travels as an identity so every machine resolves the same ruleset row, and AbilityName as
	 * text because only the caster holds the recipe: a machine receiving a delivery, shape and element cannot
	 * tell two abilities of the same shape apart.
	 *
	 * Cosmetic only, and deliberately Unreliable: the outcome is already decided, so a dropped effect costs a
	 * visual and never a rule.
	 */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayCastEffect(EDelivery Delivery, EShape Shape, EElement Element, FVector Location,
		FRotator Rotation, const FString& AbilityName);

	/**
	 * Plays the caster's cast clip on every machine. Separate from the effect above rather than folded into it,
	 * because the effect is skipped for a delivery with no cast system authored and the body should still move.
	 *
	 * FacingYaw travels with it so each machine holds the body on the aim for the length of the clip; the shot
	 * leaves along the view, and a body facing its movement direction would animate the other way.
	 *
	 * Cosmetic only, so Unreliable on the same terms: a dropped packet costs a visual and never a rule.
	 */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayCastAnimation(EDelivery Delivery, float FacingYaw, EElement Element);

protected:
	virtual void BeginPlay() override;

	UFUNCTION(Server, Reliable)
	void ServerActivateSlot(int32 Slot);

	/** Cached per delivery; rebuilt whenever the delivery being cast changes. */
	UPROPERTY()
	TObjectPtr<UDeliveryBehavior> CachedDelivery = nullptr;

	/**
	 * The name this pawn is showing right now, so the next cast can clear it. Per machine, since each spawns
	 * its own label. Weak, because the label removes itself and this must not keep a dead widget alive.
	 */
	TWeakObjectPtr<UWorldLabelWidget> ActiveAbilityText;

	/**
	 * Server world time at which each slot is usable again, parallel to Recipes. A plain float rather than a
	 * timer per slot: a cooldown is a fact about a moment, and nothing needs cleaning up when the loadout
	 * changes.
	 *
	 * Replicated because the pip that draws the sweep reads it on the client, where the only other record of a
	 * cast is a projectile already in flight: without it every slot there reads ready. An absolute server time
	 * travels rather than a countdown, so a client that joins or stalls mid-cooldown lands on the same fraction
	 * the casting machine is held to instead of restarting it.
	 */
	UPROPERTY(Replicated)
	TArray<float> SlotReadyServerTime;

	float GetServerTimeSeconds() const;
	void EnsureSlotStorage();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
};
