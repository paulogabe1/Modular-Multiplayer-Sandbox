#include "Core/RecipeSettings.h"

#include "Data/RecipeCosmeticsDataAsset.h"
#include "Delivery/RecipeProjectile.h"
#include "Abilities/RecipeTypes.h"
#include "Data/RulesetDataAsset.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "NiagaraSystem.h"
#include "Materials/MaterialInterface.h"
#include "UI/WorldLabelWidget.h"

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

UNiagaraSystem* URecipeSettings::GetTextEffect()
{
	const URecipeSettings& Settings = Get();

	if (Settings.TextEffect.IsNull())
	{
		UE_LOG(LogRecipe, Warning,
			TEXT("No text effect is set. Project Settings > Game > WishCraft Recipes > Text Effect."));
		return nullptr;
	}

	UNiagaraSystem* Loaded = Settings.TextEffect.LoadSynchronous();
	if (!Loaded)
	{
		UE_LOG(LogRecipe, Error, TEXT("RecipeSettings names text effect \"%s\", but it failed to load."),
			*Settings.TextEffect.ToString());
	}

	return Loaded;
}

UFont* URecipeSettings::GetTextFont()
{
	const URecipeSettings& Settings = Get();

	if (!Settings.TextFont.IsNull())
	{
		if (UFont* Loaded = Settings.TextFont.LoadSynchronous())
		{
			return Loaded;
		}

		UE_LOG(LogRecipe, Error, TEXT("RecipeSettings names text font \"%s\", but it failed to load."),
			*Settings.TextFont.ToString());
	}

	// Never null: text that cannot be measured cannot be painted, and the engine owns a font on every build.
	return GEngine ? GEngine->GetLargeFont() : nullptr;
}

TSubclassOf<UWorldLabelWidget> URecipeSettings::GetWorldLabelClass()
{
	const URecipeSettings& Settings = Get();

	if (Settings.WorldLabelClass.IsNull())
	{
		UE_LOG(LogRecipe, Warning,
			TEXT("No world label class is set. Project Settings > Game > WishCraft Recipes > World Label Class."));
		return nullptr;
	}

	UClass* Loaded = Settings.WorldLabelClass.LoadSynchronous();
	if (!Loaded)
	{
		UE_LOG(LogRecipe, Error, TEXT("RecipeSettings names world label class \"%s\", but it failed to load."),
			*Settings.WorldLabelClass.ToString());
	}

	// No native fallback: there is no engine widget that draws a string, and a label that silently draws nothing
	// would read as the number never having spawned.
	return Loaded;
}

UMaterialInterface* URecipeSettings::GetTextMaterial()
{
	const URecipeSettings& Settings = Get();

	if (Settings.TextMaterial.IsNull())
	{
		UE_LOG(LogRecipe, Warning,
			TEXT("No text material is set. Project Settings > Game > WishCraft Recipes > Text Material."));
		return nullptr;
	}

	UMaterialInterface* Loaded = Settings.TextMaterial.LoadSynchronous();
	if (!Loaded)
	{
		UE_LOG(LogRecipe, Error, TEXT("RecipeSettings names text material \"%s\", but it failed to load."),
			*Settings.TextMaterial.ToString());
	}

	return Loaded;
}

USoundBase* URecipeSettings::GetMusicBed()
{
	const URecipeSettings& Settings = Get();

	if (Settings.MusicBed.IsNull())
	{
		// Not an error: a match with no bed is a legitimate choice, so this says nothing.
		return nullptr;
	}

	USoundBase* Loaded = Settings.MusicBed.LoadSynchronous();
	if (!Loaded)
	{
		UE_LOG(LogRecipe, Error, TEXT("RecipeSettings names music bed \"%s\", but it failed to load."),
		*Settings.MusicBed.ToString());
	}

	return Loaded;
}

float URecipeSettings::GetMusicBedVolume()
{
	return Get().MusicBedVolume;
}
