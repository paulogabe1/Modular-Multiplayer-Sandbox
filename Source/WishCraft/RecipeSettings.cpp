#include "RecipeSettings.h"

#include "Abilities/AbilityTokenTable.h"
#include "Abilities/RecipeCosmeticsDataAsset.h"
#include "Abilities/RecipeProjectile.h"
#include "Abilities/RecipeTypes.h"
#include "Abilities/RulesetDataAsset.h"

const URecipeSettings& URecipeSettings::Get()
{
	// The config-backed CDO always exists once this module is loaded, so every accessor below reads it
	// directly instead of carrying a second copy of each default as a fallback constant.
	const URecipeSettings* Settings = GetDefault<URecipeSettings>();
	check(Settings);
	return *Settings;
}

const URulesetDataAsset* URecipeSettings::GetRuleset()
{
	const URecipeSettings& Settings = Get();

	if (Settings.DefaultRuleset.IsNull())
	{
		UE_LOG(LogRecipe, Warning,
			TEXT("No default ruleset is set. Project Settings > Game > WishCraft Recipes > Default Ruleset."));
		return nullptr;
	}

	const URulesetDataAsset* Loaded = Settings.DefaultRuleset.LoadSynchronous();
	if (!Loaded)
	{
		UE_LOG(LogRecipe, Error, TEXT("RecipeSettings names ruleset \"%s\", but it failed to load."),
			*Settings.DefaultRuleset.ToString());
	}

	return Loaded;
}

const URecipeCosmeticsDataAsset* URecipeSettings::GetCosmetics()
{
	const URecipeSettings& Settings = Get();

	if (Settings.Cosmetics.IsNull())
	{
		UE_LOG(LogRecipe, Warning,
			TEXT("No cosmetics asset is set. Project Settings > Game > WishCraft Recipes > Cosmetics."));
		return nullptr;
	}

	const URecipeCosmeticsDataAsset* Loaded = Settings.Cosmetics.LoadSynchronous();
	if (!Loaded)
	{
		UE_LOG(LogRecipe, Error, TEXT("RecipeSettings names cosmetics \"%s\", but it failed to load."),
			*Settings.Cosmetics.ToString());
	}

	return Loaded;
}

UAbilityTokenTable* URecipeSettings::GetTokenTable()
{
	const URecipeSettings& Settings = Get();

	if (Settings.TokenTable.IsNull())
	{
		UE_LOG(LogRecipe, Warning,
			TEXT("No token table is set. Project Settings > Game > WishCraft Recipes > Token Table."));
		return nullptr;
	}

	UAbilityTokenTable* Loaded = Settings.TokenTable.LoadSynchronous();
	if (!Loaded)
	{
		UE_LOG(LogRecipe, Error, TEXT("RecipeSettings names token table \"%s\", but it failed to load."),
			*Settings.TokenTable.ToString());
	}

	return Loaded;
}

UClass* URecipeSettings::GetProjectileClass()
{
	const URecipeSettings& Settings = Get();

	if (!Settings.ProjectileClass.IsNull())
	{
		if (UClass* Loaded = Settings.ProjectileClass.LoadSynchronous())
		{
			return Loaded;
		}

		UE_LOG(LogRecipe, Error, TEXT("RecipeSettings names projectile class \"%s\", but it failed to load."),
			*Settings.ProjectileClass.ToString());
	}

	// Never null: a recipe must not become uncastable because a setting was left empty.
	return ARecipeProjectile::StaticClass();
}

float URecipeSettings::GetProjectileSpeed()
{
	return FMath::Max(0.f, Get().ProjectileSpeed);
}
