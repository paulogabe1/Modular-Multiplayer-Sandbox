// What each delivery looks like, and how an element recolours it.
//
// One Niagara system per delivery, never one per element: the element supplies a colour through the
// system's user parameter, so adding an element is a row in a data asset. The systems live here rather
// than on the ruleset because this is the VFX side - the ruleset decides what is legal, this decides what
// it looks like. Nothing about a body, trail, impact, sound or shake is named in code.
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
 * What a delivery looks like in flight and where it lands. Every reference is soft, so pointing a delivery
 * at an asset costs nothing until something is cast.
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

/**
 * One alternative look for a delivery, picked by a recipe's Form. A row here is a whole row, so it names its
 * own body, trail and impact; the ordinary look stays in DeliveryBodies.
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
 * What the ability's name is measured from: the effect that just appeared, so the word sits over its own VFX,
 * or the pawn that cast it, so the word belongs to a player. They disagree most for a projectile, whose cast
 * effect starts at the muzzle and then travels away.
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
	 * The shared cast effect per delivery. An absent row means that delivery plays nothing, which is how an
	 * unimplemented delivery stays silent instead of borrowing another one's look.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	TMap<EDelivery, TObjectPtr<UNiagaraSystem>> DeliveryEffects;

	/**
	 * The body, trail and impact each delivery uses. An absent row is loud in the log and invisible on screen:
	 * a delivery that flies with no body reads as a bug, so the absence is reported rather than papered over.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	TMap<EDelivery, FDeliveryCosmetics> DeliveryBodies;

	/**
	 * Alternative looks, one row per delivery and form. Any other recipe, or a form with no row, wears the
	 * ordinary look from DeliveryBodies, so an unauthored form shows the ordinary body rather than flying
	 * invisible.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	TArray<FDeliveryFormCosmetics> DeliveryForms;

	/**
	 * Used when the recipe's element has no ruleset row, so a misconfigured element is visible rather than
	 * invisible. Names no parameter: colour names belong to the element, and this paints the name every
	 * element's signature colour is written to.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	FLinearColor FallbackColor = FLinearColor::White;

	/**
	 * Drawn once per cast for a shape with a radius, so the area an Orb covers is visible instead of implied.
	 * Sized from RecipeSettings, not from the system's own scale.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	TObjectPtr<UNiagaraSystem> ShapeRadiusEffect;

	/**
	 * Worn by a pawn while it still has absorb left. Its colours follow the element the newest absorb pool
	 * recorded (see AWishCraftCharacter::UpdateShieldAura), not the cast that made it.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	TObjectPtr<UNiagaraSystem> ShieldEffect;

	/** Tint for ShieldEffect. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	FLinearColor ShieldColor = FLinearColor(0.55f, 0.85f, 1.f, 1.f);

	/**
	 * Whether a cast draws its ability's name above the effect. On by default: a prototype that lets you type an
	 * ability wants to show you which one it built. Off removes the label only - cast effect, radius ring and
	 * trail are unaffected.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Text")
	bool bShowAbilityText = true;

	/**
	 * What the name is placed against. The effect is the default because that is what the name describes; the
	 * caster is the choice when the label should read as a player's callout and stay with them.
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
	 * same height. Off, the line is blown up to fill the texture, so a short word's letters come out larger.
	 * Either way a line too long to fit shrinks rather than being clipped.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Text")
	bool bUniformAbilityTextSize = true;

	/**
	 * Where ShieldEffect sits, measured from the wearer's lowest point rather than its root: the root is the
	 * capsule and a capsule's origin is the middle of the body, so the character drops this by the collision
	 * half height. Zero puts the effect on the ground plane the pawn stands on.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	FVector ShieldOffset = FVector::ZeroVector;

	/** Null when this delivery has no row. */
	UNiagaraSystem* FindEffect(EDelivery Delivery) const;

	/** The form's row when there is one, otherwise the delivery's ordinary row. Null when neither exists. */
	const FDeliveryCosmetics* FindBody(EDelivery Delivery, FName Form = NAME_None) const;

	/**
	 * The one call every spawned element effect makes: writes the element's flat colours, materials and its own
	 * gradient for every colour-curve parameter it names, onto one spawned component.
	 *
	 * On the component, never on the shared system, so two casts of different elements disagree nowhere else.
	 * Parameters the element does not name are left alone. A gradient only reaches a running instance when the
	 * instance is rebuilt, so this restarts the effect when it overrode at least one.
	 *
	 * Element may be null - a recipe naming an element the ruleset has no row for - and FallbackColor is then
	 * written to the default colour parameter.
	 */
	static void ApplyElementLook(UNiagaraComponent* Effect, const UElementDefinition* Element,
		const FLinearColor& FallbackColor = FLinearColor::White);
};
