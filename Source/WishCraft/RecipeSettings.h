// The only place an asset path lives. Nothing in .cpp names the ruleset, so a rename cannot silently
// break it the way AbilityProjectile's impact-system literal already has once.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "RecipeSettings.generated.h"

class ARecipeProjectile;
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
	 * Seeds the match loadout when no rules have been published yet, so a fresh match is castable
	 * without any player typing anything. Set to DA_Recipe_Fireball.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Recipes",
		meta = (AllowedClasses = "/Script/WishCraft.AbilityRecipeDataAsset"))
	TSoftObjectPtr<UAbilityRecipeDataAsset> DefaultRecipe;

	/**
	 * Projectile spawned by an EDelivery::Projectile recipe. Empty falls back to ARecipeProjectile.
	 * These two live here rather than on each recipe because a recipe's identity is its tuple plus its
	 * effect list: how fast its projectile flies is a delivery setting, not part of what the ability is.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Recipes",
		meta = (AllowedClasses = "/Script/WishCraft.RecipeProjectile"))
	TSoftClassPtr<ARecipeProjectile> ProjectileClass;

	/** Launch speed for a projectile recipe, in unreal units per second. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Recipes")
	float ProjectileSpeed = 2500.f;

	/** Resolves DefaultRuleset, logging an error when it is unset or fails to load. May return null. */
	static const URulesetDataAsset* GetRuleset();

	/** Resolved projectile class. Never returns null: an unset or unloadable value falls back. */
	static UClass* GetProjectileClass();

	/** Resolved projectile launch speed. */
	static float GetProjectileSpeed();

	virtual FName GetCategoryName() const override { return TEXT("Game"); }
};
