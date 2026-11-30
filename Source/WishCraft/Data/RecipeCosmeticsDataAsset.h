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
class UElementDefinition;
class UMaterialInterface;
class UNiagaraComponent;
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

	/**
	 * This row names no Niagara parameter at all. Every name a system is written through - colours, the trail and
	 * core materials, the ring radius - lives on UElementDefinition, so one shared system declares the same names
	 * for every element instead of a set per delivery.
	 */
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

/**
 * One alternative look for a delivery, picked by a recipe's Form. The ordinary look stays in DeliveryBodies.
 * A row here is a whole row, so it names its own body, trail and impact.
 */
USTRUCT(BlueprintType)
struct FDeliveryFormCosmetics
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Form")
	EDelivery Delivery = EDelivery::Projectile;

	/** Matches FAbilityRecipe::Form. None here would shadow the ordinary look, so such a row is ignored. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Form")
	FName Form = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Form")
	FDeliveryCosmetics Cosmetics;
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

/**
 * What the ability's name is measured from.
 *
 * Two things a label can sensibly belong to: the effect that just appeared, so the word sits over its own VFX,
 * or the pawn that cast it, so the word reads as belonging to a player rather than to a burst of particles.
 * They disagree most for a projectile, whose cast effect starts at the muzzle and then travels away.
 */
UENUM(BlueprintType)
enum class EAbilityTextAnchor : uint8
{
	/** The spawned cast effect's own location, plus AbilityTextHeight above it. */
	CastEffect	UMETA(DisplayName = "Above the cast effect"),

	/** The caster's location, plus AbilityTextCasterOffset. */
	Caster		UMETA(DisplayName = "Relative to the caster")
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
	 * Alternative looks, one row per delivery and form. A recipe whose Form has a row here wears it; any other
	 * recipe, or a form with no row, wears the delivery's ordinary look from DeliveryBodies, so a form that
	 * has not been authored yet shows the ordinary body instead of flying invisible.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	TArray<FDeliveryFormCosmetics> DeliveryForms;

	/**
	 * Used when the recipe's element has no ruleset row, so a misconfigured element is visible rather than
	 * invisible. An element that names no colour at all is the one failure a player would blame on the game.
	 * Its parameter name is not authored here: colour names belong to the element, and this paints the name
	 * every element's signature colour is written to.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	FLinearColor FallbackColor = FLinearColor::White;

	/**
	 * Drawn once per cast for a shape that has a radius, so the area an Orb really covers is visible
	 * instead of implied. Sized from RecipeSettings, not from the system's own scale.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	TObjectPtr<UNiagaraSystem> ShapeRadiusEffect;

	/**
	 * Worn by a pawn for as long as it still has absorb left. Its colours follow the element the newest
	 * absorb pool recorded (see AWishCraftCharacter::UpdateShieldAura), not the cast that made it: a shield
	 * outlives the cast that made it.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	TObjectPtr<UNiagaraSystem> ShieldEffect;

	/** Tint for ShieldEffect. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	FLinearColor ShieldColor = FLinearColor(0.55f, 0.85f, 1.f, 1.f);

	/**
	 * Whether a cast draws its ability's name above the effect at all.
	 *
	 * On by default, because a prototype that lets you type an ability wants to show you which one it built.
	 * Turning it off removes the label everywhere and costs nothing else: the cast effect, the radius ring and
	 * the trail are unaffected, and no text is painted or spawned.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Text")
	bool bShowAbilityText = true;

	/**
	 * What the name is placed against: the effect it labels, or the pawn that cast it.
	 *
	 * The effect is the default because that is what the name is describing; the caster is the choice to make
	 * when the label should read as a player's own callout and stay with them instead of being left behind.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Text")
	EAbilityTextAnchor AbilityTextAnchor = EAbilityTextAnchor::CastEffect;

	/**
	 * Where the name sits relative to the spawned cast effect or the caster, in centimetres.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Text")
	FVector AbilityTextOffset = FVector(0.f, 0.f, 100.f);

	/**
	 * Holds every label's letters at the same size, whatever the word is.
	 *
	 * On, a line is drawn at a fixed size relative to its texture, so ICESHIELD and FIRE PROJECTILE read at the
	 * same height and the only thing that scales a label is the sprite's world size in NS_TextVfx. Off, the line
	 * is blown up to fill the texture instead, which is why a short word's letters come out larger than a long
	 * word's. Either way a line too long to fit still shrinks rather than being clipped.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Text")
	bool bUniformAbilityTextSize = true;

	/**
	 * Where ShieldEffect sits, measured from the wearer's lowest point rather than from its root.
	 *
	 * The root is the capsule and a capsule's origin is the middle of the body, so the character drops this
	 * by the collision half height before attaching. Zero therefore puts the effect on the ground plane the
	 * pawn stands on, which is what a system authored with no height offset of its own expects.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	FVector ShieldOffset = FVector::ZeroVector;

	/** Null when this delivery has no row. */
	UNiagaraSystem* FindEffect(EDelivery Delivery) const;

	/** The form's row when there is one, otherwise the delivery's ordinary row. Null when neither exists. */
	const FDeliveryCosmetics* FindBody(EDelivery Delivery, FName Form = NAME_None) const;

	/**
	 * The one call every spawned element effect makes: writes the element's flat colours, its materials and its
	 * own gradient for every colour-curve parameter it names, onto one spawned component.
	 *
	 * Done on the component, never on the shared system, so two casts of different elements disagree here and
	 * nowhere else. Parameters the element does not name are left alone, which is how a system keeps its
	 * authored colours on the parts the element does not paint. A gradient only reaches a running instance
	 * when the instance is rebuilt, so this restarts the effect when it overrode at least one of them.
	 *
	 * Element may be null, which is what a recipe naming an element the ruleset has no row for resolves to:
	 * FallbackColor is then written to the default colour parameter and nothing else is painted. Every effect
	 * that spawns off a recipe goes through this, so adding a new one is a single call rather than a new copy
	 * of the palette loop.
	 */
	static void ApplyElementLook(UNiagaraComponent* Effect, const UElementDefinition* Element,
		const FLinearColor& FallbackColor = FLinearColor::White);
};
