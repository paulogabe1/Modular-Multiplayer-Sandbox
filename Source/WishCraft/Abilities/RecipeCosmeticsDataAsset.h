// What each delivery looks like, and how an element recolours it.
//
// One Niagara system per delivery, never one per element. The element supplies a colour through the
// system's user parameter, so adding an element is a row in a data asset rather than a system per
// combination - four deliveries across three elements would otherwise be twelve systems doing the same
// job. The systems live here rather than on the ruleset because this is the VFX side of authoring: the
// ruleset decides what is legal, this decides what it looks like.
//
// Everything a delivered recipe looks like is a field on a row here. Nothing about a projectile's body,
// trail, impact, sound or shake is named in code, so repointing a delivery at different art is a details
// panel edit rather than a rebuild.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Templates/SubclassOf.h"
#include "Abilities/RecipeTypes.h"
#include "RecipeCosmeticsDataAsset.generated.h"

class UCameraShakeBase;
class UMaterialInterface;
class UNiagaraSystem;
class USoundBase;
class UStaticMesh;

struct FResolvedDeliveryCosmetics;

/**
 * What a delivery looks like in flight and where it lands: the body, the trail, the light it casts and
 * the hit reaction. Every reference is soft, so pointing a delivery at an asset costs nothing until
 * something is actually cast.
 */
USTRUCT(BlueprintType)
struct FDeliveryCosmetics
{
	GENERATED_BODY()

	/** Mesh the projectile is drawn with. Empty draws nothing at all. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body")
	TSoftObjectPtr<UStaticMesh> BodyMesh;

	/** Material for slot 0 of the body. Empty keeps the mesh's own material. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body")
	TSoftObjectPtr<UMaterialInterface> BodyMaterial;

	/** Uniform scale of the body mesh, so one sphere can be a marble or a boulder. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body")
	float BodyScale = 1.f;

	/** World-space trail streaming behind the flight. Empty plays no trail. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trail")
	TSoftObjectPtr<UNiagaraSystem> TrailEffect;

	/** Colour the flight lights the arena with. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trail")
	FLinearColor GlowColor = FLinearColor::White;

	/** Zero leaves the room unlit, which is the right default for a delivery that does not glow. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trail")
	float GlowIntensity = 0.f;

	/** How far the glow reaches, in centimetres. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trail")
	float GlowRadius = 0.f;

	/** Spawned where the delivery lands. Empty plays nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact")
	TSoftObjectPtr<UNiagaraSystem> ImpactEffect;

	/** Played where the delivery lands. Empty plays nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact")
	TSoftObjectPtr<USoundBase> ImpactSound;

	/** Camera shake the local players feel on impact. Empty shakes nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact")
	TSoftClassPtr<UCameraShakeBase> ImpactShake;

	/** Loads every soft reference here and copies the result into Out. An empty field resolves to null. */
	void Resolve(FResolvedDeliveryCosmetics& Out) const;
};

/** A row after its soft references have been loaded. Runtime only: nothing authors this. */
USTRUCT()
struct FResolvedDeliveryCosmetics
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> BodyMesh = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> BodyMaterial = nullptr;

	UPROPERTY(Transient)
	float BodyScale = 1.f;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> TrailEffect = nullptr;

	UPROPERTY(Transient)
	FLinearColor GlowColor = FLinearColor::White;

	UPROPERTY(Transient)
	float GlowIntensity = 0.f;

	UPROPERTY(Transient)
	float GlowRadius = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> ImpactEffect = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> ImpactSound = nullptr;

	UPROPERTY(Transient)
	TSubclassOf<UCameraShakeBase> ImpactShake;
};

UCLASS(BlueprintType)
class URecipeCosmeticsDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/**
	 * The shared cast effect for each delivery. An absent row means that delivery plays nothing, which is
	 * how an unimplemented delivery stays silent instead of borrowing another one's look.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	TMap<EDelivery, TObjectPtr<UNiagaraSystem>> DeliveryEffects;

	/**
	 * The body, trail and impact each delivery uses. An absent row is loud in the log and invisible on
	 * screen: a delivery that flies with no body reads as a bug, so the absence is reported rather than
	 * papered over with another delivery's art.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	TMap<EDelivery, FDeliveryCosmetics> DeliveryBodies;

	/**
	 * Used when the recipe's element has no ruleset row, so a misconfigured element is visible rather than
	 * invisible. An element that names no colour at all is the one failure a player would blame on the game.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	FLinearColor FallbackColor = FLinearColor::White;

	/** The user parameter to drive when the element names none. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	FName FallbackColorParameter = TEXT("ElementColor");

	/**
	 * Drawn once per cast for a shape that has a radius, so the area an Orb really covers is visible
	 * instead of implied. Sized from RecipeSettings, not from the system's own scale.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	TObjectPtr<UNiagaraSystem> ShapeRadiusEffect;

	/** Float user parameter on ShapeRadiusEffect that receives the radius, in centimetres. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	FName ShapeRadiusParameter = TEXT("User.Radius");

	/** Linear-colour user parameter on ShapeRadiusEffect that receives the element's colour. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	FName ShapeRadiusColorParameter = TEXT("User.Color");

	/**
	 * Worn by a pawn for as long as it still has absorb left. Not tinted by the element on purpose: a
	 * shield outlives the cast that made it, and its element is not state anything records.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	TObjectPtr<UNiagaraSystem> ShieldEffect;

	/** Tint for ShieldEffect. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	FLinearColor ShieldColor = FLinearColor(0.55f, 0.85f, 1.f, 1.f);

	/** Linear-colour user parameter on ShieldEffect that receives ShieldColor. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	FName ShieldColorParameter = TEXT("User.Color");

	/** Null when this delivery has no row. */
	UNiagaraSystem* FindEffect(EDelivery Delivery) const;

	/** Null when this delivery has no body row. */
	const FDeliveryCosmetics* FindBody(EDelivery Delivery) const;
};
