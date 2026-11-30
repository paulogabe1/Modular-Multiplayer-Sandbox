#include "Abilities/RecipeTypes.h"

#include "Core/RecipeSettings.h"
#include "Data/RulesetDataAsset.h"
#include "Delivery/DeliveryBehavior.h"

DEFINE_LOG_CATEGORY(LogRecipe);

namespace
{
	/** Sorts and compares on (EffectType, Template), which is enough to make the comparison a multiset one. */
	bool EffectLess(const FEffectSpec& A, const FEffectSpec& B)
	{
		if (A.EffectType != B.EffectType)
		{
			return static_cast<uint8>(A.EffectType) < static_cast<uint8>(B.EffectType);
		}

		return A.Template.LexicalLess(B.Template);
	}

	/**
	 * One category's label array: an entry per enum value, left empty where Reachable says the value is out
	 * of reach. Sized from the reflected enum, so appending a value needs no change here.
	 */
	template <typename TEnum>
	void BuildLabels(TArray<FString>& Out, TFunctionRef<FString(TEnum)> Name, TFunctionRef<bool(TEnum)> Reachable)
	{
		const UEnum* Meta = StaticEnum<TEnum>();
		const int32 Count = Meta ? Meta->NumEnums() - 1 : 0;

		Out.Reset();
		Out.SetNum(FMath::Max(Count, 0));

		for (int32 Index = 0; Index < Out.Num(); ++Index)
		{
			const TEnum Value = static_cast<TEnum>(Index);
			if (Reachable(Value))
			{
				Out[Index] = RecipeText::WireLabel(Name(Value));
			}
		}
	}
}

FString RecipeText::Element(EElement Value)
{
	switch (Value)
	{
	case EElement::Fire:      return TEXT("Fire");
	case EElement::Water:     return TEXT("Water");
	case EElement::Ice:       return TEXT("Ice");
	case EElement::Lightning: return TEXT("Lightning");
	case EElement::None:
	default:                  return TEXT("None");
	}
}

FString RecipeText::Delivery(EDelivery Value)
{
	switch (Value)
	{
	case EDelivery::Projectile: return TEXT("Projectile");
	case EDelivery::Self:       return TEXT("Self");
	case EDelivery::Melee:      return TEXT("Melee");
	case EDelivery::Placed:     return TEXT("Placed");
	default:                    return TEXT("Unknown delivery");
	}
}

FString RecipeText::Shape(EShape Value)
{
	switch (Value)
	{
	case EShape::Single: return TEXT("Single");
	case EShape::Cone:   return TEXT("Cone");
	case EShape::Orb:    return TEXT("Orb");
	case EShape::Wall:   return TEXT("Wall");
	default:             return TEXT("Unknown shape");
	}
}

FString RecipeText::EffectType(EEffectType Value)
{
	switch (Value)
	{
	case EEffectType::Damage:      return TEXT("Damage");
	case EEffectType::Status:      return TEXT("Status");
	case EEffectType::Absorb:      return TEXT("Absorb");
	case EEffectType::SpeedChange: return TEXT("Speed Change");
	case EEffectType::Impulse:     return TEXT("Impulse");
	case EEffectType::Visibility:  return TEXT("Visibility");
	default:                       return TEXT("Unknown effect");
	}
}

FString RecipeText::WireLabel(const FString& InText)
{
	FString Out;
	Out.Reserve(InText.Len() + 4);

	bool bInGap = false;
	for (const TCHAR Character : InText)
	{
		if (FChar::IsAlnum(Character))
		{
			Out.AppendChar(FChar::ToUpper(Character));
			bInGap = false;
		}
		else if (!bInGap && !Out.IsEmpty())
		{
			// One underscore per run of separators, and never a leading one: "Speed Change" -> SPEED_CHANGE.
			Out.AppendChar(TEXT('_'));
			bInGap = true;
		}
	}

	return Out;
}

void RecipeText::BuildWireLabels(TArray<FString>& OutElements, TArray<FString>& OutDeliveries,
	TArray<FString>& OutShapes, TArray<FString>& OutEffects)
{
	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();

	// None is expressible whatever the ruleset holds: an elementless recipe is a real recipe, not a gap.
	BuildLabels<EElement>(OutElements, &RecipeText::Element, [Rules](EElement Value)
	{
		return Value == EElement::None || !Rules || Rules->FindElement(Value) != nullptr;
	});

	// Deliveries and shapes are asked of the switches that run them, never of the ruleset: the ruleset
	// authors constraint rows for Melee and Placed and lets Placed allow Wall, and all three hit nothing yet.
	BuildLabels<EDelivery>(OutDeliveries, &RecipeText::Delivery, &UDeliveryBehavior::IsImplemented);
	BuildLabels<EShape>(OutShapes, &RecipeText::Shape, &RecipeShape::IsImplemented);

	BuildLabels<EEffectType>(OutEffects, &RecipeText::EffectType, [Rules](EEffectType Value)
	{
		return !Rules || Rules->FindEffect(Value) != nullptr;
	});
}

FString RecipeText::Tag(EEffectTag Value)
{
	switch (Value)
	{
	case EEffectTag::Offense:  return TEXT("Offense");
	case EEffectTag::Defense:  return TEXT("Defense");
	case EEffectTag::Utility:  return TEXT("Utility");
	case EEffectTag::Stealth:  return TEXT("Stealth");
	case EEffectTag::Control:  return TEXT("Control");
	case EEffectTag::Mobility: return TEXT("Mobility");
	case EEffectTag::Debuff:   return TEXT("Debuff");
	default:                   return TEXT("Unknown tag");
	}
}

bool FEffectSpec::operator==(const FEffectSpec& Other) const
{
	return EffectType == Other.EffectType
		&& Template == Other.Template
		&& FMath::IsNearlyEqual(Amount, Other.Amount)
		&& FMath::IsNearlyEqual(Duration, Other.Duration)
		&& FMath::IsNearlyEqual(Multiplier, Other.Multiplier)
		&& FMath::IsNearlyEqual(TickInterval, Other.TickInterval)
		&& Recipient == Other.Recipient;
}

FString FEffectSpec::ToString() const
{
	FString Result = RecipeText::EffectType(EffectType);

	if (EffectType == EEffectType::Status && !Template.IsNone())
	{
		Result += FString::Printf(TEXT(" %s"), *Template.ToString());
	}

	if (!FMath::IsNearlyZero(Amount))
	{
		Result += FString::Printf(TEXT(" %.1f"), Amount);
	}

	if (!FMath::IsNearlyZero(Multiplier))
	{
		Result += FString::Printf(TEXT(" x%.2f"), Multiplier);
	}

	if (!FMath::IsNearlyZero(Duration))
	{
		Result += FString::Printf(TEXT(" %.1fs"), Duration);
	}

	// Printed only when it is not the default, so the common effect reads the way it always has.
	if (Recipient == EEffectRecipient::CasterOnly)
	{
		Result += TEXT(" on the caster");
	}
	else if (Recipient == EEffectRecipient::OthersOnly)
	{
		Result += TEXT(" on others");
	}

	return Result;
}

bool FAbilityRecipe::operator==(const FAbilityRecipe& Other) const
{
	if (Element != Other.Element || Delivery != Other.Delivery || Shape != Other.Shape || Form != Other.Form)
	{
		return false;
	}

	if (!FMath::IsNearlyEqual(Cooldown, Other.Cooldown))
	{
		return false;
	}

	if (Effects.Num() != Other.Effects.Num())
	{
		return false;
	}

	TArray<FEffectSpec> Mine = Effects;
	TArray<FEffectSpec> Theirs = Other.Effects;
	Mine.Sort(EffectLess);
	Theirs.Sort(EffectLess);

	for (int32 Index = 0; Index < Mine.Num(); ++Index)
	{
		if (!(Mine[Index] == Theirs[Index]))
		{
			return false;
		}
	}

	return true;
}

FString FAbilityRecipe::ToString() const
{
	FString Result = FString::Printf(TEXT("%s %s %s"),
		*RecipeText::Element(Element), *RecipeText::Delivery(Delivery), *RecipeText::Shape(Shape));

	if (!Form.IsNone())
	{
		Result += FString::Printf(TEXT(" (%s)"), *Form.ToString());
	}

	for (const FEffectSpec& Effect : Effects)
	{
		Result += FString::Printf(TEXT("[%s]"), *Effect.ToString());
	}

	return Result;
}
