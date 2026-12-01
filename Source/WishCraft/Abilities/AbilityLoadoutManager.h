// Owns this player's local mirror of the match ruleset, and hands it to the pawn that casts it.
#pragma once

#include "CoreMinimal.h"
#include "Abilities/RecipeTypes.h"
#include "Components/ActorComponent.h"
#include "AbilityLoadoutManager.generated.h"

class APawn;
class URecipeAbilityComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnLoadoutMessage, const FString&, Message);

/**
 * Lives on the PlayerController as a constructor default subobject so it exists on every machine.
 *
 * Loadout is a LOCAL mirror only: the single replicated source of truth is AWishCraftGameState::Ruleset.
 * This component clamps and validates a proposed ruleset on the server, publishes it there, and pushes the
 * mirrored copy onto the pawn that casts it.
 */
UCLASS(BlueprintType)
class UAbilityLoadoutManager : public UActorComponent
{
	GENERATED_BODY()

public:
	UAbilityLoadoutManager();

	/**
	 * Local mirror of the match ruleset; index is the ability slot, so index 0 is the first ability key.
	 *
	 * Deliberately NOT replicated: a copy per player would have to be pushed to each controller individually.
	 * Refreshed from AWishCraftGameState::Ruleset on BeginPlay, on possession and whenever the server
	 * publishes.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Loadout")
	TArray<FAbilityRecipe> Loadout;

	UPROPERTY(BlueprintAssignable, Category = "Loadout")
	FOnLoadoutMessage OnLoadoutMessage;

	UFUNCTION(BlueprintPure, Category = "Loadout")
	FString GetLastError() const { return LastError; }

	UFUNCTION(BlueprintPure, Category = "Loadout")
	int32 GetSlotCount() const { return Loadout.Num(); }

	/**
	 * One "1. Fire Projectile Single [Damage 15][Status Burn]" line per slot, for the HUD, empty when nothing
	 * is equipped. Here rather than in the widget because FAbilityRecipe::ToString describes a recipe and a
	 * Blueprint cannot call a plain C++ method.
	 */
	UFUNCTION(BlueprintPure, Category = "Loadout")
	FString GetLoadoutSummary() const;

	/**
	 * Server only: clamp every effect against the ruleset, validate the loadout, then publish it.
	 * Fills OutError with plain English on rejection.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loadout")
	bool ServerSetLoadout(const TArray<FAbilityRecipe>& Recipes, FString& OutError);

	/**
	 * Server only: resolve a typed phrase against the phrase book and add the recipe to this player's kit.
	 *
	 * The first phrase starts a fresh kit instead of appending to the authored seed, which would otherwise
	 * refuse it for exceeding MaxAbilities. Every phrase after that fills the next slot.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loadout")
	bool ServerAddPhrase(const FString& Phrase, FString& OutError);

	/**
	 * Server only: add a recipe the composition model proposed to this player's kit.
	 *
	 * No phrase book here, but the same gate: the ruleset is asked whether the recipe is legal before it is
	 * clamped, validated and published. The model emits labels only and never a number, so it cannot put a
	 * value into the match the ruleset has not already agreed to.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loadout")
	bool ServerAddComposedRecipe(const FAbilityRecipe& Recipe, FString& OutError);

	/** Client entry point; routes to the server. */
	UFUNCTION(BlueprintCallable, Category = "Loadout")
	void RequestSetLoadout(const TArray<FAbilityRecipe>& Recipes);

	/** Client entry point: asks the server to cast whatever sits in Slot. */
	UFUNCTION(BlueprintCallable, Category = "Loadout")
	void RequestActivateSlot(int32 Slot);

	/** Hands the mirrored loadout to the current pawn's caster. Does nothing without a pawn. */
	void PushLoadoutToPawn();

	/** Copies the match ruleset out of the GameState into this mirror and pushes it to the pawn. */
	void PullRulesetFromGameState();

	/**
	 * Applies an already-validated ruleset to this mirror. Called by the GameState on every player
	 * whenever the rules change, and by PullRulesetFromGameState on spawn.
	 */
	void ApplyRuleset(const TArray<FAbilityRecipe>& InRecipes);

	APawn* GetOwningPawn() const;

protected:
	virtual void BeginPlay() override;

	UFUNCTION(Server, Reliable)
	void ServerSetLoadoutRPC(const TArray<FAbilityRecipe>& Recipes);

	/** The pawn's caster, or null when this player has no pawn or a pawn with no recipe component. */
	URecipeAbilityComponent* GetPawnCaster() const;

	/**
	 * The whole add tail, shared by both ways a recipe can arrive: a duplicate check, the append, then
	 * the clamp/validate/publish gate. Whichever path produced the recipe, it enters the match here.
	 */
	bool AppendRecipeToKit(const FAbilityRecipe& Recipe, FString& OutError);

	UPROPERTY()
	FString LastError;

	/**
	 * Server only, deliberately not replicated: whether this match's kit has been built by typing yet.
	 * False means Loadout is still the authored seed, so the next phrase replaces it rather than appending.
	 */
	bool bPhraseKitStarted = false;
};
