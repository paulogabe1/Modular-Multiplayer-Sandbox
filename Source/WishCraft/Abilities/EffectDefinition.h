// What an effect means (its tags and argument ranges) and what a status is (a timed container of children).
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Abilities/AbilityTypes.h"
#include "Abilities/RecipeTypes.h"
#include "EffectDefinition.generated.h"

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
