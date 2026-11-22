// One authored prototype ability: a display name and its recipe.
//
// The delivery settings a projectile needs (class, speed) are project-wide, in URecipeSettings, so a
// recipe that arrives from a parsed sentence is exactly as castable as an authored one.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Abilities/RecipeTypes.h"
#include "AbilityRecipeDataAsset.generated.h"

/** One authored recipe. Everything that varies per cast is inside FAbilityRecipe. */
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
};
