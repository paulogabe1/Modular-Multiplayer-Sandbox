#include "Abilities/RecipeProjectile.h"

#include "Abilities/DeliveryBehavior.h"
#include "Abilities/RecipeEffectRunner.h"
#include "Abilities/RulesetDataAsset.h"
#include "GameFramework/Actor.h"

void ARecipeProjectile::SetRecipe(const FAbilityRecipe& InRecipe, URulesetDataAsset* InRules)
{
	Recipe = InRecipe;
	Rules = InRules;

	// Which look this shot wears is a property of the recipe. Setting it here replicates the delivery id,
	// so every machine resolves the same cosmetic row and no asset reference is ever sent over the wire.
	SetDelivery(Recipe.Delivery);
}

void ARecipeProjectile::Explode(AActor* DirectHitActor)
{
	if (!HasAuthority())
	{
		return;
	}

	TArray<AActor*> Targets;
	RecipeShape::GatherTargets(GetWorld(), Recipe.Shape, GetActorLocation(), GetActorForwardVector(),
		DirectHitActor, GetOwner(), Targets);

	for (AActor* Target : Targets)
	{
		const FEffectContext Context = URecipeEffectRunner::MakeContext(Target, GetInstigator());
		URecipeEffectRunner::ApplyAll(Context, Recipe.Effects, Rules);
	}

	// The cosmetic half is the base class's: the impact system, the sound, the shake and the destroy.
	MulticastExplode();
	Destroy();
}
