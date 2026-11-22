// The only place an asset path lives. Nothing in .cpp names the ruleset, so a rename cannot silently
// break it the way AbilityProjectile's impact-system literal already has once.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "RecipeSettings.generated.h"

class UAbilityRecipeDataAsset;
class URulesetDataAsset;

UCLASS(config = Game, defaultconfig, meta = (DisplayName = "WishCraft Recipes"))
class URecipeSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** The ruleset the recipe layer validates against. Project Settings > Game > WishCraft Recipes. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Recipes",
		meta = (AllowedClasses = "/Script/WishCraft.RulesetDataAsset"))
	TSoftObjectPtr<URulesetDataAsset> DefaultRuleset;

	/**
	 * The recipe the prototype pawn casts. Set to DA_Recipe_Fireball so the recipe path runs beside the
	 * token build without either one having to know about the other.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Recipes",
		meta = (AllowedClasses = "/Script/WishCraft.AbilityRecipeDataAsset"))
	TSoftObjectPtr<UAbilityRecipeDataAsset> DefaultRecipe;

	/** Resolves DefaultRuleset, logging an error when it is unset or fails to load. May return null. */
	static const URulesetDataAsset* GetRuleset();

	virtual FName GetCategoryName() const override { return TEXT("Game"); }
};
