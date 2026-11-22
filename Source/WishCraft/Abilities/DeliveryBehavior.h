// Who a recipe's effects land on, and how the recipe reaches them.
//
// Shape is resolved here rather than in each delivery, so a Self and a Projectile recipe that share a shape
// share the selection code as well.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Abilities/RecipeTypes.h"
#include "DeliveryBehavior.generated.h"

class AActor;
class URulesetDataAsset;
class UWorld;

/** Shape resolution. Server only: overlap queries here decide who takes damage. */
namespace RecipeShape
{
	/** Radius of an Orb, in centimetres. */
	extern const float OrbRadius;

	/**
	 * Fills OutTargets for Shape. Single takes DirectHit and nothing else; Orb takes every pawn within
	 * OrbRadius of Origin. Cone and Wall are not implemented yet and log a warning rather than pretending
	 * to hit something.
	 *
	 * Ignored is normally the caster, so a recipe cannot hit the pawn that cast it.
	 */
	void GatherTargets(UWorld* World, EShape Shape, const FVector& Origin, const FVector& Direction,
		AActor* DirectHit, const AActor* Ignored, TArray<AActor*>& OutTargets);
}

/** How a recipe reaches its targets. One instance per equipped recipe, owned by the ability component. */
UCLASS(Abstract)
class UDeliveryBehavior : public UObject
{
	GENERATED_BODY()

public:
	/** Builds the behaviour for a delivery. Cheap, so the caller may rebuild rather than cache. */
	static UDeliveryBehavior* MakeFor(EDelivery Delivery, UObject* Outer);

	/**
	 * Server only. Returns false when nothing could be delivered.
	 *
	 * Takes a bare recipe rather than an authored asset: the replicated ruleset carries FAbilityRecipe
	 * values, so the delivery layer must not need anything the struct does not hold.
	 */
	virtual bool Execute(AActor* Caster, const FAbilityRecipe& Recipe, const URulesetDataAsset* Rules);

	virtual EDelivery GetDelivery() const;
};

/** Applies the effects to the caster, and to everyone the shape catches around them. */
UCLASS()
class USelfDelivery : public UDeliveryBehavior
{
	GENERATED_BODY()

public:
	virtual bool Execute(AActor* Caster, const FAbilityRecipe& Recipe, const URulesetDataAsset* Rules) override;
	virtual EDelivery GetDelivery() const override { return EDelivery::Self; }
};

/** Spawns a projectile that applies the effects on impact. */
UCLASS()
class UProjectileDelivery : public UDeliveryBehavior
{
	GENERATED_BODY()

public:
	virtual bool Execute(AActor* Caster, const FAbilityRecipe& Recipe, const URulesetDataAsset* Rules) override;
	virtual EDelivery GetDelivery() const override { return EDelivery::Projectile; }
};
