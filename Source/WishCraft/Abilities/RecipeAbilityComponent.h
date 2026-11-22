// The pawn's equipped recipe: server-authoritative activation and a cooldown.
//
// This is the seam the loadout migration will eventually replace. Until then it runs beside the token
// components, driven by its own key, so the token build keeps playing exactly as it did.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RecipeAbilityComponent.generated.h"

class UAbilityRecipeDataAsset;
class UDeliveryBehavior;

UCLASS(ClassGroup = (Abilities), meta = (BlueprintSpawnableComponent))
class URecipeAbilityComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	URecipeAbilityComponent();

	/** What this pawn casts. When empty, BeginPlay falls back to URecipeSettings::DefaultRecipe. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Recipe")
	TObjectPtr<UAbilityRecipeDataAsset> EquippedRecipe = nullptr;

	/**
	 * Called from input on the owning client. Routes to the server, which is the only machine that may
	 * spawn a projectile or apply damage.
	 */
	void RequestActivate();

	/** Server only. Returns true when the recipe was actually delivered. */
	bool ActivateOnServer();

	bool IsCoolingDown() const { return bCoolingDown; }

	UAbilityRecipeDataAsset* GetEquippedRecipe() const { return EquippedRecipe; }

protected:
	virtual void BeginPlay() override;

	UFUNCTION(Server, Reliable)
	void ServerActivate();

	void ClearCooldown();

	UPROPERTY()
	TObjectPtr<UDeliveryBehavior> CachedDelivery = nullptr;

	bool bCoolingDown = false;
	FTimerHandle CooldownTimer;
};
