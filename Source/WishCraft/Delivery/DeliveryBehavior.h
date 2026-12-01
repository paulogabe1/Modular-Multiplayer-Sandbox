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
	/**
	 * Fills OutTargets for Shape. Single takes DirectHit only; Orb every pawn within Orb Radius of Origin; Cone
	 * DirectHit plus every pawn within Cone Range and Cone Half Angle; Wall is not implemented and logs a
	 * warning rather than pretending to hit something.
	 *
	 * Every size comes from Project Settings > Game > WishCraft Recipes > Delivery: how far a shape reaches is
	 * balance, and balance should not need a rebuild.
	 *
	 * Ignored is normally the caster, so a recipe cannot hit the pawn that cast it. A delivery that wants the
	 * caster in the selection passes nullptr and adds the caster itself.
	 */
	void GatherTargets(UWorld* World, EShape Shape, const FVector& Origin, const FVector& Direction,
		AActor* DirectHit, const AActor* Ignored, TArray<AActor*>& OutTargets);

	/**
	 * Whether GatherTargets has a case for Shape. A shape with no case hits nothing, so asking the switch is the
	 * only honest way to say which shapes a recipe may name: a hand-kept list is one more thing to forget.
	 */
	bool IsImplemented(EShape Shape);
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
	 * Whether MakeFor can build this delivery: false for a delivery with no behaviour class yet. The wire
	 * vocabulary reads this rather than a list, so a delivery becomes nameable the moment its behaviour exists
	 * and stays unreachable until then.
	 */
	static bool IsImplemented(EDelivery Delivery);

	/**
	 * Server only. Returns false when nothing could be delivered.
	 *
	 * Takes a bare recipe because the replicated ruleset carries FAbilityRecipe values, so the delivery layer
	 * must not need anything the struct does not hold.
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

	/**
	 * Which way a shot leaves the caster, out to SpawnOrigin: the controller's view when there is one,
	 * otherwise the pawn's facing - and while the framing camera owns the view, the straight line to the other
	 * player, since that camera ignores mouse look.
	 *
	 * Public because the cast effect aims by the same call; two copies of this rule would drift apart.
	 */
	static FRotator ResolveAimRotation(const AActor* Caster, const FVector& SpawnOrigin);
};
