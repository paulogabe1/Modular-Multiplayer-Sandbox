#include "RecipeSettings.h"

#include "Abilities/RecipeTypes.h"
#include "Abilities/RulesetDataAsset.h"

const URulesetDataAsset* URecipeSettings::GetRuleset()
{
	const URecipeSettings* Settings = GetDefault<URecipeSettings>();
	if (!Settings)
	{
		return nullptr;
	}

	if (Settings->DefaultRuleset.IsNull())
	{
		UE_LOG(LogRecipe, Warning,
			TEXT("No default ruleset is set. Project Settings > Game > WishCraft Recipes > Default Ruleset."));
		return nullptr;
	}

	const URulesetDataAsset* Loaded = Settings->DefaultRuleset.LoadSynchronous();
	if (!Loaded)
	{
		UE_LOG(LogRecipe, Error, TEXT("RecipeSettings names ruleset \"%s\", but it failed to load."),
			*Settings->DefaultRuleset.ToString());
	}

	return Loaded;
}
