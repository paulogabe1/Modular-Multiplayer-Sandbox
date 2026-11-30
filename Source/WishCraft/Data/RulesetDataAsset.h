// What a ruleset can express, and the structural validator that says so.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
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
 * One ability as a player might name it, and the recipe that name means.
 *
 * This is the intent layer's first, deterministic step. A sentence layer can come later, but a phrase
 * like "water shield" has to become a recipe before anything can be said about parameters. Synonyms are
 * a list on the row rather than a separate asset, so a word that turns out to be wrong is corrected in
 * the one row it belongs to and cannot drift away from the recipe it names.
 */
USTRUCT(BlueprintType)
struct FRecipePhrase
{
	GENERATED_BODY()

	/** Every spelling a player might type. Compared normalised, so case, spacing and punctuation are free. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TArray<FString> Phrases;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FAbilityRecipe Recipe;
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

	/** Reuses FAbilityParamRange from RecipeTypes.h - do not duplicate it. */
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

	/**
	 * The phrases the intent layer understands, and the recipe each one names.
	 *
	 * An array rather than a map for the same reason the loadout is: a map's iteration order is not stable
	 * enough to say which row wins a tie, and a comment is cheaper than a tie-break rule nobody can see.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ruleset")
	TArray<FRecipePhrase> PhraseBook;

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

	/** Lowercase, every run of punctuation or space to one space, trimmed: "Water-Shield!" -> "water shield". */
	static FString NormalizePhrase(const FString& InPhrase);

	/**
	 * Resolves a typed phrase to the recipe it names.
	 *
	 * An exact normalised match wins outright, so a verbatim phrase is never overruled by a longer row that
	 * merely shares a word with it. Otherwise the longest row whose words all appear in the input is used,
	 * which is what makes "a water shield please" land on "water shield". A miss fails loudly and lists the
	 * vocabulary, because a closed set that says nothing teaches the player nothing.
	 */
	bool ResolvePhrase(const FString& InPhrase, FAbilityRecipe& OutRecipe, FString& OutError) const;

	/**
	 * The phrase a recipe is best named by, for the readout that shows what the loadout already holds.
	 *
	 * Recipe equality ignores effect order, so a row still names this recipe after its effects were reordered -
	 * the same comparison the loadout uses to refuse a duplicate. A row that names the recipe but offers no
	 * spelling is skipped rather than ending the search, and a recipe no row names reports false with an empty
	 * phrase, which is what leaves the caller to describe it some other way.
	 */
	bool FindPhrase(const FAbilityRecipe& Recipe, FString& OutPhrase) const;

#if WITH_EDITOR
	/**
	 * Writes Tools/intent_model/recipe_labels.json: every value this build can be asked for, in the wire
	 * spelling the composition service speaks.
	 *
	 * Here rather than in a script because this asset is what decides the answer. Elements and Effects say
	 * which of those exist, the delivery and shape switches say which of them run, and the cosmetics asset
	 * says which forms are authored, so the file is a reading of the project rather than a list to keep in
	 * step with it. A value added to the game cannot be missing from the service's vocabulary.
	 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Ruleset")
	void ExportWireLabels();
#endif
};
