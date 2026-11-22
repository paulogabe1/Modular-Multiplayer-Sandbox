// One authored prototype ability: a recipe, plus how it is delivered.
//
// Deliberately separate from DA_AbilityTokens. The token table is frozen until the loadout migration
// lands, so the recipe path is proven by running beside it rather than by replacing it.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Abilities/RecipeTypes.h"
#include "AbilityRecipeDataAsset.generated.h"

class ARecipeProjectile;

/** A recipe and the handful of delivery parameters the recipe itself does not carry. */
UCLASS(BlueprintType)
class UAbilityRecipeDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Shown in the log and in UI. Purely for humans. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recipe")
	FText DisplayName;

	/** The ability's whole identity. Validated against the ruleset before it is ever cast. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recipe")
	FAbilityRecipe Recipe;

	/** EDelivery::Projectile only. Empty falls back to ARecipeProjectile. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recipe")
	TSubclassOf<ARecipeProjectile> ProjectileClass;

	/** EDelivery::Projectile only. Unreal units per second. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recipe")
	float ProjectileSpeed = 2500.f;
};
