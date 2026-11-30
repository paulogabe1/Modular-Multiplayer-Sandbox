// The composition model: element, delivery, shape, and an effect list.
//
// Nothing in this file may carry a TMap. FAbilityRecipe travels inside a replicated array once the
// loadout migration lands, and a replicated TMap serialises to nothing, so the effect list is an array
// of plain scalar specs.
#pragma once

#include "CoreMinimal.h"
#include "RecipeTypes.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogRecipe, Log, All);
DECLARE_LOG_CATEGORY_EXTERN(LogSandbox, Log, All);

/** Allowed numeric range for one named ability parameter. */
USTRUCT(BlueprintType)
struct FAbilityParamRange
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float Min = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float Max = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float Default = 0.f;

	float ClampValue(float InValue) const { return FMath::Clamp(InValue, Min, Max); }
};

/**
 * Element. None is the elementless case and is first on purpose: a default-constructed recipe has no
 * element, and every value here is written into any .uasset that references it, so new elements are
 * APPENDED and never inserted.
 */
UENUM(BlueprintType)
enum class EElement : uint8
{
	None		UMETA(DisplayName = "None"),
	Fire		UMETA(DisplayName = "Fire"),
	Water		UMETA(DisplayName = "Water"),
	Ice			UMETA(DisplayName = "Ice"),
	Lightning	UMETA(DisplayName = "Lightning")
};

/** How an ability reaches its targets. */
UENUM(BlueprintType)
enum class EDelivery : uint8
{
	Projectile	UMETA(DisplayName = "Projectile"),
	Self		UMETA(DisplayName = "Self"),
	Melee		UMETA(DisplayName = "Melee"),
	Placed		UMETA(DisplayName = "Placed")
};

/** Who is hit. */
UENUM(BlueprintType)
enum class EShape : uint8
{
	Single	UMETA(DisplayName = "Single"),
	Cone	UMETA(DisplayName = "Cone"),
	Orb		UMETA(DisplayName = "Orb"),
	Wall	UMETA(DisplayName = "Wall")
};

/** What an ability does to a target. Effects are scripted functions with arguments, not authored assets. */
UENUM(BlueprintType)
enum class EEffectType : uint8
{
	Damage		UMETA(DisplayName = "Damage"),
	Status		UMETA(DisplayName = "Status"),
	Absorb		UMETA(DisplayName = "Absorb"),
	SpeedChange	UMETA(DisplayName = "Speed Change"),
	Impulse		UMETA(DisplayName = "Impulse"),
	Visibility	UMETA(DisplayName = "Visibility")
};

/**
 * Gameplay tags.
 *
 * An ability's tags are DERIVED from its effects; nothing is tagged by hand per ability. That derivation
 * is what lets two recipes share element, delivery and shape and still be different abilities - with a
 * hand-assigned role, Invisibility and Speed Boost would collapse into one.
 */
UENUM(BlueprintType)
enum class EEffectTag : uint8
{
	Offense		UMETA(DisplayName = "Offense"),
	Defense		UMETA(DisplayName = "Defense"),
	Utility		UMETA(DisplayName = "Utility"),
	Stealth		UMETA(DisplayName = "Stealth"),
	Control		UMETA(DisplayName = "Control"),
	Mobility	UMETA(DisplayName = "Mobility"),
	Debuff		UMETA(DisplayName = "Debuff")
};

/** When a status child fires. */
UENUM(BlueprintType)
enum class EEffectTiming : uint8
{
	OnApply		UMETA(DisplayName = "On Apply"),
	OnTick		UMETA(DisplayName = "On Tick"),
	OnExpire	UMETA(DisplayName = "On Expire")
};

/**
 * Who inside a shape's selection an effect is meant for.
 *
 * A shape selects one set of actors, and most recipes act on all of it. Frost Shield (Section 5.4) is the
 * exception the prototype has to express: the shield lands on the caster, the slow on everyone else the orb
 * caught. Rather than give the recipe two target lists, an effect says which side of the shape it is for.
 *
 * The recipient is resolved against the caster, not against a team: a Status aimed at OthersOnly skips the
 * instigator and hits every other target, which is what makes it a debuff rather than a buff.
 */
UENUM(BlueprintType)
enum class EEffectRecipient : uint8
{
	Anyone		UMETA(DisplayName = "Anyone in the shape"),
	CasterOnly	UMETA(DisplayName = "Caster only"),
	OthersOnly	UMETA(DisplayName = "Everyone but the caster")
};

/**
 * One effect inside a recipe.
 *
 * Every field is a scalar. Which fields an effect actually uses is decided by its UEffectDefinition:
 * an argument whose range is zero-width is clamped to zero by URulesetDataAsset::ClampEffectSpec, so an
 * unused argument cannot smuggle a value through.
 */
USTRUCT(BlueprintType)
struct FEffectSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	EEffectType EffectType = EEffectType::Damage;

	/** Status only: the UStatusTemplate row this spec names. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName Template = NAME_None;

	/** Damage and Absorb amount, Impulse strength, or the Visibility alpha. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float Amount = 0.f;

	/** Status, Absorb, SpeedChange or Visibility duration, in seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float Duration = 0.f;

	/** SpeedChange only: the stat multiplier, e.g. 1.5 or 0.6. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float Multiplier = 0.f;

	/** Status only: seconds between ticks. 0 means the status does not tick. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float TickInterval = 0.f;

	/**
	 * Which part of the shape's selection this effect is for. Anyone by default, so a recipe authored before
	 * this field existed keeps applying to every target it gathers.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	EEffectRecipient Recipient = EEffectRecipient::Anyone;

	bool operator==(const FEffectSpec& Other) const;
	bool operator!=(const FEffectSpec& Other) const { return !(*this == Other); }

	FString ToString() const;
};

/**
 * A composed ability.
 *
 * The ability's identity is this whole struct: element, delivery, shape AND its effect list. Two recipes
 * may agree on the first three and be different abilities, because what they do differs.
 */
USTRUCT(BlueprintType)
struct FAbilityRecipe
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	EElement Element = EElement::None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	EDelivery Delivery = EDelivery::Self;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	EShape Shape = EShape::Single;

	/**
	 * Which look of the delivery this ability wears, such as a spiked projectile instead of a round one.
	 * None is the delivery's ordinary look. A form changes how the ability looks and nothing about what it
	 * does; a form the cosmetics asset has no row for falls back to the ordinary look.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName Form = NAME_None;

	/** An array, never a TMap: this struct travels inside a replicated array. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TArray<FEffectSpec> Effects;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float Cooldown = 3.f;

	/**
	 * Order-insensitive over Effects: the list is compared as a multiset, because [Damage, Burn] and
	 * [Burn, Damage] are the same ability and must not be treated as two.
	 */
	bool operator==(const FAbilityRecipe& Other) const;
	bool operator!=(const FAbilityRecipe& Other) const { return !(*this == Other); }

	/** "Fire Projectile Single [Damage 15][Status Burn]" */
	FString ToString() const;
};

/** Text for validation messages. Kept out of the enums so messages stay plain English. */
namespace RecipeText
{
	FString Element(EElement Value);
	FString Delivery(EDelivery Value);
	FString Shape(EShape Value);
	FString EffectType(EEffectType Value);
	FString Tag(EEffectTag Value);

	/**
	 * The wire spelling of any word above: uppercased, with every run of characters that is not a letter or
	 * a digit collapsed to one underscore. "Speed Change" becomes SPEED_CHANGE, which is the token the
	 * composition service speaks, so no vocabulary is written out a second time to agree with the service.
	 */
	FString WireLabel(const FString& InText);

	/**
	 * The labels this build accepts, one array per category, indexed by enum value.
	 *
	 * An entry is left empty when the value is out of reach, and an empty entry is what the parser refuses,
	 * so a value stays unreachable without a second list saying that it is: an element or effect with no row
	 * on the ruleset, a delivery MakeFor cannot build, and a shape GatherTargets has no case for all come out
	 * empty here. A null ruleset knows of no gaps and labels everything, so a misconfigured project degrades
	 * to the old permissive vocabulary instead of losing its whole element list.
	 */
	void BuildWireLabels(TArray<FString>& OutElements, TArray<FString>& OutDeliveries,
		TArray<FString>& OutShapes, TArray<FString>& OutEffects);
}
