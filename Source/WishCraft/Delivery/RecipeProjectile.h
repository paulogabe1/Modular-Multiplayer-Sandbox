// A recipe in flight: the flight, the collision, the hit, and what the impact resolves.
//
// The delivery is a replicated enum; each machine resolves that delivery's row from the cosmetics asset and
// applies it locally, which is why a water shot and a fire shot are the same actor wearing two rows of
// authored data. Only the impact is gameplay: it resolves the recipe's shape and hands every target to the
// effect runner.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Data/RecipeCosmeticsDataAsset.h"
#include "Abilities/RecipeTypes.h"
#include "RecipeProjectile.generated.h"

class AController;
class UPointLightComponent;
class UProjectileMovementComponent;
class UProjectileHomingComponent;
class USphereComponent;
class UStaticMeshComponent;
class UNiagaraComponent;
class UElementDefinition;
class URulesetDataAsset;

UCLASS()
class ARecipeProjectile : public AActor
{
	GENERATED_BODY()

public:
	ARecipeProjectile();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Projectile")
	TObjectPtr<USphereComponent> CollisionComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Projectile")
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Projectile")
	TObjectPtr<UProjectileMovementComponent> ProjectileMovement;

	/** Bends the flight a little toward the opposing player while it is in the air. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Projectile")
	TObjectPtr<UProjectileHomingComponent> HomingComponent;

	/**
	 * Carried by the launch call so the spawned settings stay in one place. The recipe's effect list is what
	 * lands on a hit, not this number.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Projectile")
	float Damage = 20.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Projectile")
	float LifeSeconds = 4.f;

	/** Radius of the overlap sphere, in centimetres. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Projectile")
	float CollisionRadius = 12.f;

	/** How hard the impact is felt by the local players. Zero shakes nobody. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Projectile")
	float ImpactShakeScale = 1.f;

	/** World-space trail that streams behind the flight, driven by the delivery's cosmetic row. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Projectile|Cosmetics")
	TObjectPtr<UNiagaraComponent> TrailComponent;

	/** So the flight lights the arena it travels through, with the delivery's own colour. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Projectile|Cosmetics")
	TObjectPtr<UPointLightComponent> GlowLight;

	/** Server only: sets owner/instigator, speed and damage, then starts the flight. */
	void LaunchProjectile(AController* InInstigatorController, float InSpeed, float InDamage);

	/** Server only. Must be set before the projectile lands. */
	void SetRecipe(const FAbilityRecipe& InRecipe, URulesetDataAsset* InRules);

	/** Sets which delivery's cosmetic row this projectile wears, and applies it here. Server and client. */
	void SetDelivery(EDelivery InDelivery, FName InForm = NAME_None);

	/**
	 * The colour the trail's colour parameter is driven with. Replicated because every machine spawns its own
	 * trail component, and the element is the one thing a shared system cannot work out for itself.
	 */
	void SetTrailColor(const FLinearColor& InColor);

protected:
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Clients only: the delivery arrives after the spawn, so the look is applied when it does. */
	UFUNCTION()
	void OnRep_Delivery();

	UFUNCTION()
	void OnRep_TrailColor();

	/** Clients only: the element arrives after the spawn, so the trail's materials are re-applied when it does. */
	UFUNCTION()
	void OnRep_Element();

	UFUNCTION()
	void HandleOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	/** Resolves the recipe's shape, then applies its effect list to every target it caught. */
	void Explode(AActor* DirectHitActor);

	/** Which delivery this projectile is. Replicated so every machine resolves the same cosmetic row. */
	UPROPERTY(ReplicatedUsing = OnRep_Delivery)
	EDelivery Delivery = EDelivery::Projectile;

	/**
	 * The recipe's form, which picks an alternative look for this delivery. Replicated with the delivery so a form
	 * row resolves on every machine rather than only on the side that cast the shot.
	 */
	UPROPERTY(Replicated)
	FName Form = NAME_None;

	/**
	 * The element that cast this shot. Replicated for the same reason the colour is: every machine resolves the
	 * same materials for its own trail.
	 */
	UPROPERTY(ReplicatedUsing = OnRep_Element)
	EElement Element = EElement::None;

	/** Tint handed to the trail system's element-colour parameter. */
	UPROPERTY(ReplicatedUsing = OnRep_TrailColor)
	FLinearColor TrailColor = FLinearColor::White;

	UPROPERTY(Replicated)
	TObjectPtr<AController> InstigatorController;

	/** The ability this shot is casting. Server only: it is what the impact resolves. */
	UPROPERTY()
	FAbilityRecipe Recipe;

	UPROPERTY()
	TObjectPtr<URulesetDataAsset> Rules = nullptr;

private:
	/** Loads this delivery's row and applies it to this machine's components. Idempotent. */
	void ApplyCosmetics();

	/** Wears the element's whole look on this machine's trail component. No-op until the cosmetics have resolved. */
	void ApplyTrailElement();

	/** The element row this shot paints from: the match ruleset when this side holds one, the project's otherwise. */
	const UElementDefinition* ResolveElementRow(EElement InElement) const;

	/** What this machine resolved the row to. Filled by ApplyCosmetics, read by the impact. */
	UPROPERTY(Transient)
	FResolvedDeliveryCosmetics Cosmetics;

	UPROPERTY(Transient)
	bool bCosmeticsApplied = false;
};
