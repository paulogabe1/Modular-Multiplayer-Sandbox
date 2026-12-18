// Bends a projectile toward its caster's opponent while it flies.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ProjectileHomingComponent.generated.h"

/**
 * Steers a flying projectile toward the opposing player at a bounded turn rate.
 *
 * Runs on the server only: the resulting direction is written back into the projectile's movement
 * component, so clients keep receiving the same replicated motion with no extra state. The turn rate
 * lives in URecipeSettings so the amount of bend is a balance knob rather than a rebuild.
 */
UCLASS(ClassGroup = (WishCraft), meta = (BlueprintSpawnableComponent))
class UProjectileHomingComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UProjectileHomingComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/**
	 * Rotates CurrentDirection toward DesiredDirection by at most TurnRateDegreesPerSecond * DeltaTime.
	 * Both directions are normalized first; the returned vector is unit length.
	 */
	static FVector SteerToward(const FVector& CurrentDirection, const FVector& DesiredDirection,
		float TurnRateDegreesPerSecond, float DeltaTime);
};
