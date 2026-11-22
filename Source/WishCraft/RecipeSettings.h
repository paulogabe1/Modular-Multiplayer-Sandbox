// The only place an asset path lives. Nothing in .cpp names the ruleset, so a rename cannot silently
// break it the way AbilityProjectile's impact-system literal already has once.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "RecipeSettings.generated.h"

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

	/** Resolves DefaultRuleset, logging an error when it is unset or fails to load. May return null. */
	static const URulesetDataAsset* GetRuleset();

	virtual FName GetCategoryName() const override { return TEXT("Game"); }
};
