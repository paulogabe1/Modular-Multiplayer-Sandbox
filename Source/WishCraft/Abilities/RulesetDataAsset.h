// What a ruleset can express, and the structural validator that says so.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Abilities/AbilityTypes.h"
#include "Abilities/RecipeTypes.h"
#include "RulesetDataAsset.generated.h"

class UElementDefinition;
class UEffectDefinition;
class UStatusTemplate;

/** What one delivery may combine with. */
USTRUCT(BlueprintType)
struct FDeliveryConstraints
{
	GENERATED_BODY()

	/** Allow-list: a shape absent here is rejected for this delivery, so an unfilled row expresses nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TArray<EShape> AllowedShapes;

	/** Tags this delivery may not carry. Empty is permissive, which is the right default for descriptive tags. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TArray<EEffectTag> ForbiddenTags;

	bool Allows(EShape InShape, const TArray<EEffectTag>& InTags, FString& OutReason) const;
};

/**
 * The composition model's rules, as data.
 *
 * Section 5.6 is structural, so a hand-filled combination matrix would be 240 rows of which a handful
 * are legal, and would drift the moment a value was added. Four delivery rows plus one tag cap express
 * every rule exactly.
 */
UCLASS(BlueprintType)
class URulesetDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Elements this ruleset can express. An element absent here is rejected, never guessed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ruleset")
	TMap<EElement, TObjectPtr<UElementDefinition>> Elements;

	/** Every effect the ruleset can validate. A spec naming an effect absent here is rejected. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ruleset")
	TMap<EEffectType, TObjectPtr<UEffectDefinition>> Effects;

	/** Status templates, by name. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ruleset")
	TMap<FName, TObjectPtr<UStatusTemplate>> Statuses;

	/** What each delivery may combine with. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ruleset")
	TMap<EDelivery, FDeliveryConstraints> DeliveryRules;

	/** Per-tag cap. An absent tag is unlimited, bounded only by MaxAbilities. "At most one Defense" lives here. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ruleset")
	TMap<EEffectTag, int32> TagCaps;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ruleset")
	int32 MaxAbilities = 3;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ruleset")
	int32 MaxEffectsPerAbility = 6;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ruleset")
	int32 MaxStatusChildren = 4;

	/** Reuses FAbilityParamRange from AbilityTypes.h - do not duplicate it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ruleset")
	FAbilityParamRange CooldownRange;

	/**
	 * The recipes a fresh match starts with, seeded into AWishCraftGameState at BeginPlay.
	 *
	 * Authored here rather than in project settings because this is a DataAsset: its details panel edits an
	 * array of recipes directly, where a config array in an ini is awkward to write and its CDO does not
	 * refresh without a restart. The three prototype abilities live here, next to the rules that validate
	 * them, so a recipe and the ruleset it must satisfy cannot drift apart.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ruleset")
	TArray<FAbilityRecipe> DefaultLoadout;

	const UElementDefinition* FindElement(EElement InElement) const;
	const UEffectDefinition* FindEffect(EEffectType InEffect) const;
	const UStatusTemplate* FindStatus(FName InTemplate) const;
	const FDeliveryConstraints* FindDelivery(EDelivery InDelivery) const;

	/**
	 * The derivation that replaces a hand-assigned role: the union of the tags of the recipe's effects,
	 * where a Status contributes its template's tags and every other effect its definition's tags.
	 * Fails when an effect or a status template has no row, which is how "unknown is rejected" holds.
	 */
	bool CollectTags(const FAbilityRecipe& Recipe, TArray<EEffectTag>& OutTags, FString& OutError) const;

	/** Element, delivery, effect count, tags and the delivery's shape and tag constraints. Does not clamp. */
	bool IsRecipeStructurallyValid(const FAbilityRecipe& Recipe, FString& OutError) const;

	/** Every recipe check above, plus MaxAbilities and every tag cap. */
	bool IsLoadoutValid(const TArray<FAbilityRecipe>& Recipes, TArray<FString>& OutErrors) const;

	/** Clamps one spec against its UEffectDefinition ranges. Deliberately not called by the validators. */
	bool ClampEffectSpec(FEffectSpec& Effect) const;
};
