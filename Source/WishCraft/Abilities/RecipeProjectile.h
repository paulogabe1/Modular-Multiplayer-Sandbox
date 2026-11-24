// A recipe in flight, driven by a recipe instead of a fixed damage number.
//
// Subclasses AAbilityProjectile so the flight, collision and hit already work, and wears whatever its
// delivery's cosmetic row says: the look is data, not a subclass. Only the impact is replaced, because the
// impact is the part that is gameplay: it resolves the recipe's shape and hands every target to the effect
// runner.
#pragma once

#include "CoreMinimal.h"
#include "Abilities/AbilityProjectile.h"
#include "Abilities/RecipeTypes.h"
#include "RecipeProjectile.generated.h"

class URulesetDataAsset;

UCLASS()
class ARecipeProjectile : public AAbilityProjectile
{
	GENERATED_BODY()

public:
	/** Server only. Must be set before the projectile lands. */
	void SetRecipe(const FAbilityRecipe& InRecipe, URulesetDataAsset* InRules);

protected:
	/** Replaces the base class's fixed damage with the recipe's effect list. */
	virtual void Explode(AActor* DirectHitActor) override;

	UPROPERTY()
	FAbilityRecipe Recipe;

	UPROPERTY()
	TObjectPtr<URulesetDataAsset> Rules = nullptr;
};
