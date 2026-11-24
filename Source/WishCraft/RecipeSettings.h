// The only place an asset path lives. Nothing in .cpp names the ruleset, the cosmetics asset, the token
// table or any cosmetic effect, so a rename cannot silently break one the way AbilityProjectile's impact
// system literal already had once.
//
// Delivery and shape tuning lives here for the same reason: a cone that reaches further is a balance
// change, and balance should not need a rebuild.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "RecipeSettings.generated.h"

class ARecipeProjectile;
class UAbilityRecipeDataAsset;
class UAbilityTokenTable;
class URecipeCosmeticsDataAsset;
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

	/**
	 * What each delivery looks like. A separate asset from the ruleset because the ruleset answers "may I do
	 * this?" and this answers "what does it look like?": a cosmetic change must never be able to alter
	 * what a recipe is allowed to do.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Cosmetics",
		meta = (AllowedClasses = "/Script/WishCraft.RecipeCosmeticsDataAsset"))
	TSoftObjectPtr<URecipeCosmeticsDataAsset> Cosmetics;

	/** Radius of an Orb shape, in centimetres. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Delivery")
	float OrbRadius = 250.f;

	/** Reach of a Cone from its origin, in centimetres. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Delivery")
	float ConeRange = 500.f;

	/** Half-angle of a Cone, in degrees: the wedge is this wide either side of the direction it faces. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Delivery")
	float ConeHalfAngleDegrees = 45.f;

	/** How far ahead of the caster a projectile spawns, so it cannot overlap its own caster on the first tick. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Delivery")
	float ProjectileSpawnOffset = 80.f;

	/** Where on a pawn's height a projectile is spawned and aimed, as a fraction of its collision half height. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Delivery")
	float AimHeightFraction = 0.6f;

	/**
	 * The retired token-vocabulary table. Nothing in the cast path reads it now, but the character still
	 * plays a token's configured VFX and audio when one is asked for, so its path lives here rather than in
	 * code where a rename would break it silently.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Compatibility",
		meta = (AllowedClasses = "/Script/WishCraft.AbilityTokenTable"))
	TSoftObjectPtr<UAbilityTokenTable> TokenTable;

	/** The settings CDO. Never null once the module is loaded. */
	static const URecipeSettings& Get();

	/** Resolves DefaultRuleset, logging an error when it is unset or fails to load. May return null. */
	static const URulesetDataAsset* GetRuleset();

	/** Resolved projectile class. Never returns null: an unset or unloadable value falls back. */
	static UClass* GetProjectileClass();

	/** Resolved projectile launch speed. */
	static float GetProjectileSpeed();

	/** Resolves Cosmetics, logging an error when it is unset or fails to load. May return null. */
	static const URecipeCosmeticsDataAsset* GetCosmetics();

	/** Resolves TokenTable, logging an error when it is unset or fails to load. May return null. */
	static UAbilityTokenTable* GetTokenTable();

	virtual FName GetCategoryName() const override { return TEXT("Game"); }
};
