// The ruleset's authored vocabulary: what an element is, what an effect is, and what a status is.
//
// All three are rows a URulesetDataAsset points at by name, so they live together: an element names a
// status, an effect declares the argument ranges a recipe is clamped to, and a status carries effect
// children. Nothing here decides anything - the ruleset reads these and the effect runner acts on them.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Abilities/RecipeTypes.h"
#include "Curves/LinearColorRamp.h"
#include "RecipeDefinitions.generated.h"

class UMaterialInterface;
class UNiagaraDataInterfaceColorCurve;
class UNiagaraSystem;
class USoundBase;

/**
 * One flat colour an element paints, paired with the Niagara user parameter that receives it. Same shape as
 * FElementMaterialParameter, so a colour and a material are authored the same way: name the parameter, supply the value.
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
 * One material an element wears, paired with the Niagara user parameter that receives it. A renderer whose
 * material comes from a parameter is repainted per element, so the system carries one material per slot rather
 * than one material per element.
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
 * One gradient an element owns, paired with the colour-curve parameter that samples it.
 *
 * The curve is stored as a colour ramp, not as a value: a ramp is the one type the Details panel draws as a gradient
 * with draggable colour stops, so a row says what it does on its own. Niagara addresses a colour curve by data
 * interface, so the runtime path builds that interface out of the ramp rather than the asset storing one.
 *
 * Deliberately a plain USTRUCT rather than a BlueprintType one: UHT refuses a curve-holding member inside anything
 * Blueprint-exposed, which is the same reason UNiagaraDataInterfaceColorCurve is declared plain.
 */
USTRUCT()
struct FElementColorCurve
{
	GENERATED_BODY()

	/** The Niagara user parameter this curve drives, e.g. User.FallingEmberColor. */
	UPROPERTY(EditAnywhere)
	FName Parameter = NAME_None;

	/**
	 * An empty ramp means "this element does not touch the parameter", so the system keeps whatever
	 * the effect was authored with rather than being repainted with element data.
	 */
	UPROPERTY(EditAnywhere)
	FLinearColorRamp Gradient;

	/**
	 * Nothing writes this any more. It is the property this row used to store - a Niagara colour-curve data interface
	 * object, which the Details panel could only offer as a dropdown of subobjects - kept under its original name so
	 * existing assets still deserialize, and emptied into Gradient by PostLoad the first time they load.
	 */
	UPROPERTY()
	TObjectPtr<UNiagaraDataInterfaceColorCurve> Curve = nullptr;
};

/**
 * One element's data. A DataAsset is never replicated, so a TMap is safe here - do not copy this struct
 * into anything that travels over the wire.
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
	 * Every flat colour this element paints, one entry per button the shared systems expose: the shell colour
	 * (User.ElementColor), the glyph band (User.GlyphColor), and any other flat parameter a system declares.
	 *
	 * An entry left at NAME_None paints nothing, which is how an element leaves part of a system authored.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VFX")
	TArray<FElementColorParameter> Colors;

	/**
	 * Every material this element wears, one entry per material parameter a system declares: the trail
	 * (User.TrailMaterial), the core particle (User.CoreMaterial), and anything else that takes one.
	 *
	 * Authored here rather than on the delivery because the systems that wear an element are shared: the same
	 * trail system serves every element, and the material is the one thing it cannot work out for itself.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VFX")
	TArray<FElementMaterialParameter> Materials;

	/**
	 * The curves themselves, owned by this element asset.
	 *
	 * A gradient cannot travel as a colour, so a system that wants one per element reads it from a colour-curve
	 * parameter, and this is where the gradient that lands there is authored. CopyColorCurvesFromSystem seeds them
	 * from CurveSourceSystem. Not Blueprint-read because FElementColorCurve carries a ramp.
	 */
	UPROPERTY(EditAnywhere, Category = "VFX")
	TArray<FElementColorCurve> ColorCurves;

	/** The system this element authors its colours against - normally the system the signature colour drives. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VFX")
	TObjectPtr<UNiagaraSystem> CurveSourceSystem = nullptr;

	/**
	 * Parameter on the radius-ring system that receives a shape's radius in centimetres, authored bare - "radius" -
	 * because QualifyParameterName() adds the User. namespace. It is the one name here that is not element-specific.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VFX")
	FName ShapeRadiusParameter = TEXT("radius");

	/** Other scalar user parameters, e.g. spawn count or scale. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VFX")
	TMap<FName, float> ScalarOverrides;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	TObjectPtr<USoundBase> CastSound;

	/** Section 5.7 element interactions. Carried but unpopulated: interactions are post-prototype. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Element")
	TArray<FName> InteractionTags;

	/** Used in validation messages. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Element")
	FText DisplayName;

	/**
	 * A name as it is authored on a row, turned into the parameter Niagara addresses: "elementcolor" becomes
	 * "User.elementcolor".
	 *
	 * Names are authored bare because every system declares the same ones, so the namespace is added in one place
	 * and no row can be written half-qualified. None stays None: an entry with no name paints nothing.
	 */
	static FName QualifyParameterName(FName AuthoredName);

#if WITH_EDITOR
	/** Moves any row still holding a colour-curve data interface object into its gradient. */
	virtual void PostLoad() override;
#endif

	/**
	 * The name every element's signature colour is written to, qualified already.
	 *
	 * It is the one name that is not element-specific, so it is also the name used when a recipe names an element
	 * the ruleset has no row for: the fallback colour still lands somewhere visible.
	 */
	static FName DefaultColorParameter();

	/** The qualified name the shared radius-ring system reads a shape's radius from. */
	static FName DefaultShapeRadiusParameter();

	/**
	 * The entry named DefaultColorParameter() is this element's signature colour - the one gameplay also uses for
	 * the effect context, the projectile tint and the shield tint - so an element should always carry it.
	 *
	 * Null when this element authors no such entry, which is what leaves a system on its own authored colour.
	 */
	const FElementColorParameter* FindSignatureColor() const;

	/**
	 * Reads every other element asset and adds the entries this one is missing - colours, colour curves and
	 * materials - taking the value from the first element that carries each one.
	 *
	 * The vocabulary an element carries is the union of what the project already uses, so this reads the other
	 * rows rather than a central list: a system that starts exposing a new parameter only has to be authored once.
	 */
	UFUNCTION(CallInEditor, Category = "Element")
	void SyncMissingEntriesFromOtherElements();

	/**
	 * Fills this element's curves out of CurveSourceSystem, so the element starts from the values the VFX already
	 * uses instead of from an empty gradient. An entry that already has a curve is left alone.
	 */
	UFUNCTION(CallInEditor, Category = "Element")
	void CopyColorCurvesFromSystem();
};

/**
 * One effect type's data.
 *
 * Tags are the whole point: an ability's tags are the union of the tags of its effects, so nothing is
 * tagged by hand per ability. This asset is what replaces the role axis the first draft of the plan had.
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
	 * Valid argument ranges. A range left at Min == Max == Default == 0 means this effect has no such
	 * argument, and ClampValue then forces that field to zero.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Effect")
	FAbilityParamRange AmountRange;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Effect")
	FAbilityParamRange DurationRange;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Effect")
	FAbilityParamRange MultiplierRange;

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
 * Two rules the type enforces rather than documents:
 * - No status inside a status. That is what removes depth limits and cycle checks, and it is why tag
 *   derivation only ever looks one level deep.
 * - Revert is a property of the effect, not of the child row. A SpeedChange child applied OnApply leaves
 *   a stat modifier carrying this status's source id, removed when the status ends. There is
 *   deliberately no bRevertOnExpire field.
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

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Status")
	FText DisplayName;
};
