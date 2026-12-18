// The only place an asset path lives: nothing in .cpp names the ruleset, the cosmetics asset, the token table
// or any cosmetic effect, so a rename cannot silently break one.
//
// Delivery and shape tuning lives here for the same reason: a cone that reaches further is a balance change,
// and balance should not need a rebuild.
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
class USoundBase;
class UWorldLabelWidget;

UCLASS(config = Game, defaultconfig, meta = (DisplayName = "WishCraft Recipes"))
class URecipeSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** The ruleset the recipe layer validates against. Project Settings > Game > WishCraft Recipes. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Recipes",
		meta = (AllowedClasses = "/Script/WishCraft.RulesetDataAsset"))
	TSoftObjectPtr<URulesetDataAsset> DefaultRuleset;

	/** Seeds the match loadout when no rules have been published yet, so a fresh match is castable without
	 * anyone typing anything. Set to DA_Recipe_Fireball. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Recipes",
		meta = (AllowedClasses = "/Script/WishCraft.AbilityRecipeDataAsset"))
	TSoftObjectPtr<UAbilityRecipeDataAsset> DefaultRecipe;

	/**
	 * Projectile spawned by an EDelivery::Projectile recipe. Empty falls back to ARecipeProjectile. A delivery
	 * setting rather than part of a recipe: how fast it flies is not part of what the ability is.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Recipes",
		meta = (AllowedClasses = "/Script/WishCraft.RecipeProjectile"))
	TSoftClassPtr<ARecipeProjectile> ProjectileClass;

	/** Launch speed for a projectile recipe, in unreal units per second. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Recipes")
	float ProjectileSpeed = 2500.f;

	/**
	 * What each delivery looks like. A separate asset from the ruleset because a cosmetic change must never be
	 * able to alter what a recipe is allowed to do.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Cosmetics",
		meta = (AllowedClasses = "/Script/WishCraft.RecipeCosmeticsDataAsset"))
	TSoftObjectPtr<URecipeCosmeticsDataAsset> Cosmetics;

	/**
	 * The system that shows runtime-generated text: one billboard whose material carries the string as a
	 * texture. Niagara has no text renderer, hence this pairing of system and material.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Text",
		meta = (AllowedClasses = "/Script/Niagara.NiagaraSystem"))
	TSoftObjectPtr<UNiagaraSystem> TextEffect;

	/** Font runtime text is painted with. Empty falls back to the engine's large font. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Text",
		meta = (AllowedClasses = "/Script/Engine.Font"))
	TSoftObjectPtr<UFont> TextFont;

	/**
	 * Widget every runtime label is drawn with: a damage number, an ability name and a typed message all use the
	 * one class. A screen-space widget is rasterised by Slate at the screen's own resolution, which is what keeps
	 * text sharp; the font, its size and its outline are authored in the widget blueprint, not here.
	 *
	 * Empty shows no runtime text at all, so a missing value reads as nothing happening rather than as a fallback.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Text",
		meta = (AllowedClasses = "/Script/WishCraft.WorldLabelWidget"))
	TSoftClassPtr<UWorldLabelWidget> WorldLabelClass;

	/**
	 * Quiet music bed every machine starts as the match begins. Here rather than on a level actor so a bed can
	 * be swapped from project settings, and so a match that reloads a level does not start a second copy.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Audio",
		meta = (AllowedClasses = "/Script/Engine.SoundBase"))
	TSoftObjectPtr<USoundBase> MusicBed;

	/** How loud that bed sits. Low on purpose: it is a floor under the effects, not a track. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Audio",
		meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MusicBedVolume = 0.3f;

	/**
	 * Base material for the per-spawn text instance: its TextTexture parameter receives the painted string, and
	 * the instance reaches the sprite through the system's User.TextMaterial parameter.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Text",
		meta = (AllowedClasses = "/Script/Engine.MaterialInterface"))
	TSoftObjectPtr<UMaterialInterface> TextMaterial;

	/**
	 * The local composition service's endpoint: the model that turns a typed sentence into a recipe when the
	 * phrase book has no row that names it. Here rather than an asset because the model runs outside the
	 * project, so moving it must not need a rebuild.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Intent")
	FString RecipeServiceURL = TEXT("http://127.0.0.1:8077/rules_recipe");

	/**
	 * What the game starts when nothing answers RecipeServiceURL, and stops when the match ends. A .bat or .cmd is
	 * run through cmd, so the launch command stays in a script that can still be run by hand. Relative paths
	 * resolve against the project directory in the editor, and against the folder holding the executable in a
	 * packaged build. Empty leaves starting the service to the developer.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Intent")
	FString RecipeServiceExecutable;

	/** Command line passed to RecipeServiceExecutable. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Intent")
	FString RecipeServiceArguments;

	/** Directory RecipeServiceExecutable starts in. Empty means the project directory. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Intent")
	FString RecipeServiceWorkingDirectory;

	/**
	 * Seconds to wait for the service's health probe before giving up. The model imports torch and loads its
	 * checkpoint at startup, so this is seconds rather than frames.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Intent")
	float RecipeServiceStartupTimeout = 90.f;

	/** Radius of an Orb shape, in centimetres. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Delivery")
	float OrbRadius = 250.f;

	/**
	 * Parameter every radius effect reads its size from, authored bare because QualifyParameterName() adds the User.
	 * namespace. One name for all of them: the same radius system is worn by an Orb's ring, a shield's floor and a
	 * status's, so the name cannot differ per effect. None writes no radius at all.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Delivery")
	FName RadiusParameter = TEXT("radius");

	/** Reach of a Cone from its origin, in centimetres. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Delivery")
	float ConeRange = 500.f;

	/** Half-angle of a Cone, in degrees: the wedge is this wide either side of the direction it faces. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Delivery")
	float ConeHalfAngleDegrees = 45.f;

	/** How far ahead of the caster a projectile spawns, so it cannot overlap its own caster on the first tick. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Delivery")
	float ProjectileSpawnOffset = 80.f;

	/**
	 * How close a target has to be for a projectile recipe to land as a melee instead of spawning one. A projectile
	 * created inside its target reads as passing through it, so a point-blank shot is applied directly. Zero
	 * disables the check and every shot spawns a projectile.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Delivery")
	float PointBlankRange = 200.f;

	/** Radius swept ahead of the caster to find a target inside PointBlankRange. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Delivery")
	float PointBlankProbeRadius = 30.f;

	/** Where on a pawn's height a projectile is spawned and aimed, as a fraction of its collision half height. */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Delivery")
	float AimHeightFraction = 0.6f;

	/**
	 * Maximum turn toward the opposing player while a projectile is in flight, in degrees per second.
	 * A small value bends a shot enough to punish a lazy side-step without making it unavoidable; zero flies straight.
	 */
	UPROPERTY(config, EditAnywhere, BlueprintReadOnly, Category = "Delivery", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "180.0"))
	float ProjectileHomingTurnRate = 18.f;

	/**
	 * The retired token-vocabulary table. Nothing in the cast path reads it now, but the character still plays
	 * a token's configured VFX and audio, so its path lives here rather than in code.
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

	/** Resolved label widget class. Null when unset or unloadable: no runtime text is then shown. */
	static TSubclassOf<UWorldLabelWidget> GetWorldLabelClass();

	/** Resolved music bed. Null when unset or unloadable: the match then plays without one. */
	static USoundBase* GetMusicBed();

	/** Volume the bed is started at. Authored beside the bed so the two cannot drift apart. */
	static float GetMusicBedVolume();

	/** Resolved text material. Null when unset or unloadable: no text can then be shown. */
	static UMaterialInterface* GetTextMaterial();

	virtual FName GetCategoryName() const override { return TEXT("Game"); }
};
