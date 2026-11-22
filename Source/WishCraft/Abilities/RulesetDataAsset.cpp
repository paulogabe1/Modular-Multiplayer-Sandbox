#include "Abilities/RulesetDataAsset.h"

#include "Abilities/EffectDefinition.h"
#include "Abilities/ElementDefinition.h"

bool FDeliveryConstraints::Allows(EShape InShape, const TArray<EEffectTag>& InTags, FString& OutReason) const
{
	if (!AllowedShapes.Contains(InShape))
	{
		OutReason = FString::Printf(TEXT("does not allow the shape \"%s\""), *RecipeText::Shape(InShape));
		return false;
	}

	for (const EEffectTag Tag : InTags)
	{
		if (ForbiddenTags.Contains(Tag))
		{
			OutReason = FString::Printf(TEXT("does not allow the %s tag"), *RecipeText::Tag(Tag));
			return false;
		}
	}

	return true;
}

const UElementDefinition* URulesetDataAsset::FindElement(EElement InElement) const
{
	const TObjectPtr<UElementDefinition>* Found = Elements.Find(InElement);
	return Found ? Found->Get() : nullptr;
}

const UEffectDefinition* URulesetDataAsset::FindEffect(EEffectType InEffect) const
{
	const TObjectPtr<UEffectDefinition>* Found = Effects.Find(InEffect);
	return Found ? Found->Get() : nullptr;
}

const UStatusTemplate* URulesetDataAsset::FindStatus(FName InTemplate) const
{
	const TObjectPtr<UStatusTemplate>* Found = Statuses.Find(InTemplate);
	return Found ? Found->Get() : nullptr;
}

const FDeliveryConstraints* URulesetDataAsset::FindDelivery(EDelivery InDelivery) const
{
	return DeliveryRules.Find(InDelivery);
}

bool URulesetDataAsset::CollectTags(const FAbilityRecipe& Recipe, TArray<EEffectTag>& OutTags, FString& OutError) const
{
	OutTags.Reset();
	OutError.Reset();

	for (const FEffectSpec& Effect : Recipe.Effects)
	{
		if (Effect.EffectType == EEffectType::Status)
		{
			const UStatusTemplate* Status = FindStatus(Effect.Template);
			if (!Status)
			{
				OutError = FString::Printf(TEXT("Status template \"%s\" is not in the ruleset."),
					*Effect.Template.ToString());
				return false;
			}

			for (const EEffectTag Tag : Status->Tags)
			{
				OutTags.AddUnique(Tag);
			}

			continue;
		}

		const UEffectDefinition* Definition = FindEffect(Effect.EffectType);
		if (!Definition)
		{
			OutError = FString::Printf(TEXT("Effect \"%s\" is not in the ruleset."),
				*RecipeText::EffectType(Effect.EffectType));
			return false;
		}

		for (const EEffectTag Tag : Definition->Tags)
		{
			OutTags.AddUnique(Tag);
		}
	}

	return true;
}

bool URulesetDataAsset::IsRecipeStructurallyValid(const FAbilityRecipe& Recipe, FString& OutError) const
{
	OutError.Reset();

	if (Recipe.Effects.Num() == 0)
	{
		OutError = TEXT("An ability needs at least one effect.");
		return false;
	}

	if (Recipe.Effects.Num() > MaxEffectsPerAbility)
	{
		OutError = FString::Printf(TEXT("An ability may carry at most %d effects, and this one carries %d."),
			MaxEffectsPerAbility, Recipe.Effects.Num());
		return false;
	}

	if (Recipe.Element != EElement::None && !FindElement(Recipe.Element))
	{
		OutError = FString::Printf(TEXT("Element \"%s\" is not in the ruleset."),
			*RecipeText::Element(Recipe.Element));
		return false;
	}

	const FDeliveryConstraints* Delivery = FindDelivery(Recipe.Delivery);
	if (!Delivery)
	{
		OutError = FString::Printf(TEXT("Delivery \"%s\" is not in the ruleset."),
			*RecipeText::Delivery(Recipe.Delivery));
		return false;
	}

	TArray<EEffectTag> Tags;
	FString TagError;
	if (!CollectTags(Recipe, Tags, TagError))
	{
		OutError = TagError;
		return false;
	}

	FString Reason;
	if (!Delivery->Allows(Recipe.Shape, Tags, Reason))
	{
		OutError = FString::Printf(TEXT("Delivery \"%s\" %s."),
			*RecipeText::Delivery(Recipe.Delivery), *Reason);
		return false;
	}

	return true;
}

bool URulesetDataAsset::IsLoadoutValid(const TArray<FAbilityRecipe>& Recipes, TArray<FString>& OutErrors) const
{
	OutErrors.Reset();

	if (Recipes.Num() > MaxAbilities)
	{
		OutErrors.Add(FString::Printf(TEXT("A loadout holds at most %d abilities, and this one holds %d."),
			MaxAbilities, Recipes.Num()));
	}

	TMap<EEffectTag, int32> Counts;

	for (const FAbilityRecipe& Recipe : Recipes)
	{
		FString Error;
		if (!IsRecipeStructurallyValid(Recipe, Error))
		{
			OutErrors.Add(Error);
			continue;
		}

		TArray<EEffectTag> Tags;
		FString TagError;
		if (!CollectTags(Recipe, Tags, TagError))
		{
			OutErrors.Add(TagError);
			continue;
		}

		for (const EEffectTag Tag : Tags)
		{
			Counts.FindOrAdd(Tag) += 1;
		}
	}

	for (const TPair<EEffectTag, int32>& Cap : TagCaps)
	{
		const int32* Count = Counts.Find(Cap.Key);
		if (Count && *Count > Cap.Value)
		{
			OutErrors.Add(FString::Printf(TEXT("%d abilities carry the %s tag, but at most %d is allowed."),
				*Count, *RecipeText::Tag(Cap.Key), Cap.Value));
		}
	}

	return OutErrors.Num() == 0;
}

bool URulesetDataAsset::ClampEffectSpec(FEffectSpec& Effect) const
{
	const UEffectDefinition* Definition = FindEffect(Effect.EffectType);
	if (!Definition)
	{
		return false;
	}

	Effect.Amount = Definition->AmountRange.ClampValue(Effect.Amount);
	Effect.Duration = Definition->DurationRange.ClampValue(Effect.Duration);
	Effect.Multiplier = Definition->MultiplierRange.ClampValue(Effect.Multiplier);
	return true;
}
