// Server-authoritative ability projectile: the flight, the collision and the hit, with no opinion about
// what it looks like.
//
// Which delivery it is, is a replicated enum; each machine resolves that delivery's row from the
// cosmetics asset and applies it locally. That is why nothing here names an effect, a sound, a material
// or a mesh: a water shot and a fire shot are the same actor wearing two rows of authored data.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Abilities/RecipeCosmeticsDataAsset.h"
#include "Abilities/RecipeTypes.h"
#include "AbilityProjectile.generated.h"

class UPointLightComponent;
class UProjectileMovementComponent;
class USphereComponent;
class UStaticMeshComponent;
class UNiagaraComponent;

UCLASS()
class AAbilityProjectile : public AActor
{
	GENERATED_BODY()

public:
	AAbilityProjectile();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Projectile")
	TObjectPtr<USphereComponent> CollisionComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Projectile")
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Projectile")
	TObjectPtr<UProjectileMovementComponent> ProjectileMovement;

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

	/** Sets which delivery's cosmetic row this projectile wears, and applies it here. Server and client. */
	void SetDelivery(EDelivery InDelivery);

protected:
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Clients only: the delivery arrives after the spawn, so the look is applied when it does. */
	UFUNCTION()
	void OnRep_Delivery();

	UFUNCTION()
	void HandleOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastExplode();

	virtual void Explode(AActor* DirectHitActor);

	/** Which delivery this projectile is. Replicated so every machine resolves the same cosmetic row. */
	UPROPERTY(ReplicatedUsing = OnRep_Delivery)
	EDelivery Delivery = EDelivery::Projectile;

	UPROPERTY(Replicated)
	TObjectPtr<AController> InstigatorController;

private:
	/** Loads this delivery's row and applies it to this machine's components. Idempotent. */
	void ApplyCosmetics();

	/** What this machine resolved the row to. Filled by ApplyCosmetics, read by the impact. */
	UPROPERTY(Transient)
	FResolvedDeliveryCosmetics Cosmetics;

	UPROPERTY(Transient)
	bool bCosmeticsApplied = false;
};
