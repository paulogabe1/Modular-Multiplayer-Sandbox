// The ruleset's authored vocabulary: what an element is, what an effect is, and what a status is.
// All three are rows a URulesetDataAsset points at by name. Nothing here decides anything - the ruleset
// reads these and the effect runner acts on them.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Abilities/RecipeTypes.h"
#include "RecipeDefinitions.generated.h"

class UMaterialInterface;
class UNiagaraDataInterfaceColorCurve;
class UNiagaraSystem;
class USoundBase;

/**
 * One flat colour an element paints, paired with the Niagara user parameter that receives it.
 * Same shape as FElementMaterialParameter, so colours and materials are authored the same way.
 */
USTRUCT(BlueprintType)
struct FElementColorParameter
{
	GENERATED_BODY()

	/** The Niagara user parameter this colour drives, e.g. User.ElementColor. None means this entry paints nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName Parameter = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FLinearColor Color = FLinearColor::White;
};

/**
 * One material an element wears, paired with the Niagara parameter that receives it. A renderer whose material
 * comes from a parameter is repainted per element, so the system carries one material per slot, not per element.
 */
USTRUCT(BlueprintType)
struct FElementMaterialParameter
{
	GENERATED_BODY()

	/** The Niagara user parameter this material goes to, e.g. User.TrailMaterial. None means this entry writes nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName Parameter = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TObjectPtr<UMaterialInterface> Material = nullptr;
};

/**
 * One colour curve an element owns, paired with the Niagara parameter that samples it.
 *
 * The curve IS the Niagara data interface, because that is what the parameter holds. Instanced is what makes the
 * Details panel expand the interface in place - RGBA curves edited on the row - instead of offering a subobject
 * dropdown.
 */
USTRUCT(BlueprintType)
struct FElementColorCurve
{
	GENERATED_BODY()

	/** The Niagara user parameter this curve drives, e.g. User.FallingEmberColor. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName Parameter = NAME_None;

	/**
	 * No curve assigned means "this element does not touch the parameter", so the system keeps what the effect was
	 * authored with.
	 *
	 * AllowEditInlineCustomization runs Niagara's own class customization on the inlined interface, so the row shows
	 * Epic's toolbar, Curves/Gradient switch and Advanced settings.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Instanced, meta = (AllowEditInlineCustomization))
	TObjectPtr<UNiagaraDataInterfaceColorCurve> Curve = nullptr;
};

/**
 * One element's data. Never replicated, so a TMap is safe here - do not copy this struct onto the wire.
 */
UCLASS(BlueprintType)
class UElementDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Identity. Must agree with this asset's key in URulesetDataAsset::Elements. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Element")
	EElement Element = EElement::None;

	/** The UStatusTemplate this element applies on hit. NAME_None means the element applies no status. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Element")
	FName DefaultStatus = NAME_None;

	/** Scales the delivery's base damage. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Element")
	float DamageMultiplier = 1.f;

	/**
	 * Every flat colour this element paints, one entry per parameter a system declares: shell (User.ElementColor),
	 * glyph band (User.GlyphColor), and so on. An entry left at NAME_None paints nothing.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VFX")
	TArray<FElementColorParameter> Colors;

	/**
	 * Every material this element wears, one entry per material parameter a system declares (User.TrailMaterial,
	 * User.CoreMaterial). Authored here rather than on the delivery because the systems are shared: the same trail
	 * serves every element, and the material is the one thing it cannot work out for itself.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VFX")
	TArray<FElementMaterialParameter> Materials;

	/**
	 * The curves themselves, owned by this element. A gradient cannot travel as a colour, so a system that wants one
	 * reads it from a colour-curve parameter. CopyColorCurvesFromSystem seeds them.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VFX", meta = (TitleProperty = "Parameter"))
	TArray<FElementColorCurve> ColorCurves;

	/** The system this element authors its colours against - normally the system the signature colour drives. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VFX")
	TObjectPtr<UNiagaraSystem> CurveSourceSystem = nullptr;

	/** Other scalar user parameters, e.g. spawn count or scale. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VFX")
	TMap<FName, float> ScalarOverrides;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	TObjectPtr<USoundBase> CastSound;

	/**
	 * Played where a recipe of this element lands. The element decides it rather than the delivery, because
	 * fire and water arriving the same way still land differently; a delivery with no element sound falls back
	 * to its own row.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	TObjectPtr<USoundBase> ImpactSound;

	/** Played once when an Absorb of this element goes up on the caster. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	TObjectPtr<USoundBase> ShieldSound;

	/** Section 5.7 element interactions. Carried but unpopulated: interactions are post-prototype. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Element")
	TArray<FName> InteractionTags;

	/** Used in validation messages. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Element")
	FText DisplayName;

	/**
	 * A name as authored on a row, turned into the parameter Niagara addresses: "elementcolor" becomes
	 * "User.elementcolor". Authored bare so no row can be written half-qualified; None stays None.
	 */
	static FName QualifyParameterName(FName AuthoredName);

	/**
	 * The name every element's signature colour is written to, already qualified. The one name that is not
	 * element-specific, so it is also the fallback when a recipe names an element the ruleset has no row for.
	 */
	static FName DefaultColorParameter();

	/**
	 * The entry named DefaultColorParameter(): the element's signature colour, also used by gameplay for the effect
	 * context, projectile tint and shield tint. Null when the element authors no such entry.
	 */
	const FElementColorParameter* FindSignatureColor() const;

	/**
	 * Reads every other element asset and adds the entries this one is missing - colours, curves, materials -
	 * taking each value from the first element that carries it. A parameter a system starts exposing then only has
	 * to be authored once.
	 */
	UFUNCTION(CallInEditor, Category = "Element")
	void SyncMissingEntriesFromOtherElements();

	/**
	 * Fills this element's curves out of CurveSourceSystem, so it starts from the values the VFX uses rather than an
	 * empty gradient. An entry that already has a curve is left alone.
	 */
	UFUNCTION(CallInEditor, Category = "Element")
	void CopyColorCurvesFromSystem();
};

/**
 * One effect type's data. Tags are the whole point: an ability's tags are the union of its effects' tags, so
 * nothing is tagged by hand per ability. This asset replaces the role axis the first plan draft had.
 */
UCLASS(BlueprintType)
class UEffectDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Identity. Must agree with this asset's key in URulesetDataAsset::Effects. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Effect")
	EEffectType EffectType = EEffectType::Damage;

	/** Derived-tag source. An ability carrying any of these tags inherits them. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Effect")
	TArray<EEffectTag> Tags;

	/**
	 * Valid argument ranges. A range left at Min == Max == Default == 0 means the effect has no such argument,
	 * and ClampValue then forces that field to zero.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Effect")
	FAbilityParamRange AmountRange;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Effect")
	FAbilityParamRange DurationRange;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Effect")
	FAbilityParamRange MultiplierRange;

	/**
	 * Worn while this effect is up: an Absorb's shield shell, and nothing at all for an effect that has no look of
	 * its own. Empty plays nothing, which is the right default for the effects that show themselves through their
	 * delivery instead.
	 *
	 * Here rather than in the cosmetics asset because the effect owns its own body - an Absorb looks like a shield
	 * because it is an Absorb, not because a delivery looks that way in flight.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VFX")
	TObjectPtr<UNiagaraSystem> Effect = nullptr;

	/** Ground ring drawn where this effect covers a radius. Empty draws no ring. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VFX")
	TObjectPtr<UNiagaraSystem> RadiusEffect = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Effect")
	FText DisplayName;
};

/** One leaf effect inside a status, and when it fires. */
USTRUCT(BlueprintType)
struct FStatusChildEffect
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FEffectSpec Effect;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	EEffectTiming Timing = EEffectTiming::OnApply;
};

/**
 * A status is a data template, not an enum value: it carries a duration, a tick interval and children.
 *
 * No status inside a status: that removes depth limits and cycle checks, and is why tag derivation only looks
 * one level deep. Revert is a property of the effect, not of the child row - a SpeedChange child applied OnApply
 * leaves a stat modifier carrying this status's source id, removed when the status ends. There is deliberately
 * no bRevertOnExpire field.
 */
UCLASS(BlueprintType)
class UStatusTemplate : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Identity. Must agree with this asset's key in URulesetDataAsset::Statuses. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Status")
	FName TemplateName = NAME_None;

	/** A status is tagged as a whole (Burn -> Offense, Debuff), never by its children. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Status")
	TArray<EEffectTag> Tags;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Status")
	float Duration = 5.f;

	/** Seconds between ticks. 0 means the status does not tick. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Status")
	float TickInterval = 0.f;

	/** Capped by URulesetDataAsset::MaxStatusChildren. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Status")
	TArray<FStatusChildEffect> Children;

	/**
	 * Spawned once when this status is applied and deactivated when it expires, so a Burn wears its flames for
	 * exactly as long as it burns. Empty plays nothing.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VFX")
	TObjectPtr<UNiagaraSystem> Effect = nullptr;

	/** Ground ring drawn for a status that covers a radius. Empty draws no ring. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VFX")
	TObjectPtr<UNiagaraSystem> RadiusEffect = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Status")
	FText DisplayName;
};
