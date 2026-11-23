#include "RecipeSettings.h"

#include "Abilities/RecipeCosmeticsDataAsset.h"
#include "Abilities/RecipeProjectile.h"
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

const URecipeCosmeticsDataAsset* URecipeSettings::GetCosmetics()
{
	const URecipeSettings* Settings = GetDefault<URecipeSettings>();
	if (!Settings)
	{
		return nullptr;
	}

	if (Settings->Cosmetics.IsNull())
	{
		UE_LOG(LogRecipe, Warning,
			TEXT("No cosmetics asset is set. Project Settings > Game > WishCraft Recipes > Cosmetics."));
		return nullptr;
	}

	const URecipeCosmeticsDataAsset* Loaded = Settings->Cosmetics.LoadSynchronous();
	if (!Loaded)
	{
		UE_LOG(LogRecipe, Error, TEXT("RecipeSettings names cosmetics \"%s\", but it failed to load."),
			*Settings->Cosmetics.ToString());
	}

	return Loaded;
}

UClass* URecipeSettings::GetProjectileClass()
{
	const URecipeSettings* Settings = GetDefault<URecipeSettings>();
	if (Settings && !Settings->ProjectileClass.IsNull())
	{
		if (UClass* Loaded = Settings->ProjectileClass.LoadSynchronous())
		{
			return Loaded;
		}

		UE_LOG(LogRecipe, Error, TEXT("RecipeSettings names projectile class \"%s\", but it failed to load."),
			*Settings->ProjectileClass.ToString());
	}

	// Never null: a recipe must not become uncastable because a setting was left empty.
	return ARecipeProjectile::StaticClass();
}

float URecipeSettings::GetProjectileSpeed()
{
	const URecipeSettings* Settings = GetDefault<URecipeSettings>();
	return Settings ? FMath::Max(0.f, Settings->ProjectileSpeed) : 2500.f;
}
