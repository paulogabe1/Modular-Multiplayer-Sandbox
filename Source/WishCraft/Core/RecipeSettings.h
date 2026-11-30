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
class URecipeCosmeticsDataAsset;
class URulesetDataAsset;
class UFont;
class UNiagaraSystem;
class UMaterialInterface;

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

	/**
	 * The system that shows runtime-generated text: one billboard sprite whose material carries the string as a
	 * texture. Niagara has no text renderer, so text typed while the game runs has to arrive as a texture, which
	 * is what this pairing of system and material exists for.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Text",
		meta = (AllowedClasses = "/Script/Niagara.NiagaraSystem"))
	TSoftObjectPtr<UNiagaraSystem> TextEffect;

	/** Font runtime text is painted with. Empty falls back to the engine's large font. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Text",
		meta = (AllowedClasses = "/Script/Engine.Font"))
	TSoftObjectPtr<UFont> TextFont;

	/**
	 * Base material for the per-spawn text instance. Its TextTexture parameter receives the painted string,
	 * and the instance reaches the sprite through the system's User.TextMaterial parameter.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Text",
		meta = (AllowedClasses = "/Script/Engine.MaterialInterface"))
	TSoftObjectPtr<UMaterialInterface> TextMaterial;

	/**
	 * The local composition service's endpoint: the model that turns a typed sentence into a recipe when
	 * the phrase book has no row that names it. A loopback URL rather than an asset path, but it lives here
	 * for the same reason everything else does - the model runs outside the project, so where it answers is
	 * project data, and moving it must not need a rebuild.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Intent")
	FString RecipeServiceURL = TEXT("http://127.0.0.1:8077/rules_recipe");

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

	/** Resolved text effect. Null when unset or unloadable: the text painter then draws nothing. */
	static UNiagaraSystem* GetTextEffect();

	/** Resolved text font. Never null once the engine is up: an unset value falls back to the large font. */
	static UFont* GetTextFont();

	/** Resolved text material. Null when unset or unloadable: no text can then be shown. */
	static UMaterialInterface* GetTextMaterial();

	virtual FName GetCategoryName() const override { return TEXT("Game"); }
};
