// The one place an FEffectSpec becomes something that happens to a target.
//
// Two rules hold here: effects run on the server only, and a Status is the only effect that may add a status -
// a status's own children are applied with bAllowStatus false, so "no status inside a status" is enforced by
// construction rather than by a check that could be forgotten.
#pragma once

#include "CoreMinimal.h"
#include "Abilities/RecipeTypes.h"
#include "RecipeEffectRunner.generated.h"

class AActor;
class UHealthComponent;
class UStatusEffectComponent;
class URulesetDataAsset;

/** Everything one effect needs to know about where it is landing. */
USTRUCT()
struct FEffectContext
{
	GENERATED_BODY()

	/** Who caused it, for damage attribution and knockback direction. */
	UPROPERTY()
	TObjectPtr<AActor> Instigator = nullptr;

	UPROPERTY()
	TObjectPtr<AActor> Target = nullptr;

	UPROPERTY()
	TObjectPtr<UStatusEffectComponent> TargetState = nullptr;

	UPROPERTY()
	TObjectPtr<UHealthComponent> TargetHealth = nullptr;

	/** False while a status's children are applied: a status inside a status is banned. */
	bool bAllowStatus = true;

	/** True for a status's own children, whose damage ticks rather than hits. */
	bool bStatusChild = false;

	/** Modifier id a SpeedChange uses. A status child passes its template; a top-level spec passes None. */
	FName ModifierSourceId = NAME_None;

	/**
	 * The colour the casting element paints with, carried here so an effect that outlives its cast - an
	 * Absorb - can still show which element made it. White means no element was involved.
	 */
	FLinearColor SourceColor = FLinearColor(1.f, 1.f, 1.f, 1.f);

	/**
	 * The element the recipe named, carried for the same reason as the colour: an Absorb stores it on the
	 * shield it creates, so the wearer can show that element's colour curves. None means no element.
	 */
	EElement SourceElement = EElement::None;
};

/** Resolves effects against a target. Server only. */
class URecipeEffectRunner
{
public:
	/** Builds a context for Target, looking its components up, and attaches the recipe's element colour. */
	static FEffectContext MakeContext(AActor* Target, AActor* Instigator, const FAbilityRecipe& Recipe,
		const URulesetDataAsset* Rules);

	/**
	 * Applies one spec and returns the effect's headline number, which is what the tests assert on:
	 * Damage returns the amount that reached health after shields, every other effect returns what it set.
	 *
	 * Rules is only read for a Status, so a status child can pass null.
	 */
	static float Apply(const FEffectContext& Context, const FEffectSpec& Spec, const URulesetDataAsset* Rules);

	/** Applies an effect list in order. */
	static void ApplyAll(const FEffectContext& Context, const TArray<FEffectSpec>& Effects, const URulesetDataAsset* Rules);

	/** False when this spec cannot be applied to this target, with a reason for the log. */
	static bool CanApply(const FEffectContext& Context, const FEffectSpec& Spec, FString& OutReason);
};
