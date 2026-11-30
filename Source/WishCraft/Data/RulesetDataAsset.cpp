#include "Data/RulesetDataAsset.h"

#include "Data/RecipeDefinitions.h"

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

namespace
{
	/** True when every word of Needle appears as a whole word in Haystack. Both arguments are normalised. */
	bool ContainsEveryWord(const FString& Haystack, const FString& Needle)
	{
		TArray<FString> Words;
		Needle.ParseIntoArray(Words, TEXT(" "), true);
		if (Words.Num() == 0)
		{
			return false;
		}

		// Padded so a word test is a substring test on whole tokens. Without this, "ice" would be found
		// inside "nice" and a phrase would match text that never mentioned it.
		const FString Padded = FString::Printf(TEXT(" %s "), *Haystack);

		for (const FString& Word : Words)
		{
			if (!Padded.Contains(FString::Printf(TEXT(" %s "), *Word)))
			{
				return false;
			}
		}

		return true;
	}

	int32 CountWords(const FString& Normalized)
	{
		TArray<FString> Words;
		Normalized.ParseIntoArray(Words, TEXT(" "), true);
		return Words.Num();
	}
}

FString URulesetDataAsset::NormalizePhrase(const FString& InPhrase)
{
	const FString Lowered = InPhrase.ToLower();

	FString Out;
	Out.Reserve(Lowered.Len());

	// One space between words, never two, and never at either end: the typed text and the authored phrase
	// have to reduce to the same string, or " Water  shield " would miss "water shield".
	bool bPendingSpace = false;
	for (const TCHAR Character : Lowered)
	{
		if (FChar::IsAlnum(Character))
		{
			if (bPendingSpace && !Out.IsEmpty())
			{
				Out.AppendChar(TEXT(' '));
			}
			bPendingSpace = false;
			Out.AppendChar(Character);
		}
		else
		{
			bPendingSpace = true;
		}
	}

	return Out;
}

bool URulesetDataAsset::ResolvePhrase(const FString& InPhrase, FAbilityRecipe& OutRecipe, FString& OutError) const
{
	OutError.Reset();

	const FString Normalized = NormalizePhrase(InPhrase);
	if (Normalized.IsEmpty())
	{
		OutError = TEXT("Type a phrase naming an ability, for example \"water shield\".");
		return false;
	}

	// Exact match first: a phrase the player typed verbatim is never overruled by a row that merely
	// shares a word with it.
	for (const FRecipePhrase& Row : PhraseBook)
	{
		for (const FString& Phrase : Row.Phrases)
		{
			if (NormalizePhrase(Phrase) == Normalized)
			{
				OutRecipe = Row.Recipe;
				return true;
			}
		}
	}

	// Then containment, longest row wins, so an input naming two abilities resolves to the more specific
	// name rather than to whichever row happened to be authored first.
	const FRecipePhrase* Best = nullptr;
	int32 BestWords = 0;

	for (const FRecipePhrase& Row : PhraseBook)
	{
		for (const FString& Phrase : Row.Phrases)
		{
			const FString NormalizedPhrase = NormalizePhrase(Phrase);
			if (NormalizedPhrase.IsEmpty() || !ContainsEveryWord(Normalized, NormalizedPhrase))
			{
				continue;
			}

			const int32 Words = CountWords(NormalizedPhrase);
			if (Words > BestWords)
			{
				BestWords = Words;
				Best = &Row;
			}
		}
	}

	if (Best)
	{
		OutRecipe = Best->Recipe;
		return true;
	}

	// A closed vocabulary that says nothing teaches the player nothing, so name what is understood.
	TArray<FString> Known;
	Known.Reserve(PhraseBook.Num());
	for (const FRecipePhrase& Row : PhraseBook)
	{
		if (Row.Phrases.Num() > 0)
		{
			Known.Add(Row.Phrases[0]);
		}
	}

	OutError = Known.Num() > 0
		? FString::Printf(TEXT("I don't know \"%s\". Try: %s."), *InPhrase, *FString::Join(Known, TEXT(", ")))
		: FString(TEXT("This ruleset has no phrases authored, so nothing can be typed yet."));

	return false;
}

bool URulesetDataAsset::FindPhrase(const FAbilityRecipe& Recipe, FString& OutPhrase) const
{
	OutPhrase.Reset();

	for (const FRecipePhrase& Row : PhraseBook)
	{
		// Recipe equality ignores effect order, so a row still names this ability after its effects were
		// reordered; that is the same comparison the loadout uses to refuse a duplicate.
		if (Row.Recipe != Recipe)
		{
			continue;
		}

		for (const FString& Phrase : Row.Phrases)
		{
			if (!Phrase.IsEmpty())
			{
				OutPhrase = Phrase;
				return true;
			}
		}

		// The row names this recipe but offers no spelling: keep looking rather than stop on an empty row.
	}

	return false;
}
