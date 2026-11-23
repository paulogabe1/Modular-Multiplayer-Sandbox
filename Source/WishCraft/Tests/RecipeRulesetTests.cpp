#include "Abilities/RulesetDataAsset.h"
#include "Abilities/ElementDefinition.h"
#include "Abilities/EffectDefinition.h"
#include "RecipeSettings.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FEffectSpec MakeDamage(float Amount)
	{
		FEffectSpec Spec;
		Spec.EffectType = EEffectType::Damage;
		Spec.Amount = Amount;
		return Spec;
	}

	FEffectSpec MakeStatus(FName Template, float Duration, float TickInterval)
	{
		FEffectSpec Spec;
		Spec.EffectType = EEffectType::Status;
		Spec.Template = Template;
		Spec.Duration = Duration;
		Spec.TickInterval = TickInterval;
		return Spec;
	}

	FEffectSpec MakeAbsorb(float Amount, float Duration)
	{
		FEffectSpec Spec;
		Spec.EffectType = EEffectType::Absorb;
		Spec.Amount = Amount;
		Spec.Duration = Duration;
		return Spec;
	}

	FEffectSpec MakeSpeedChange(float Multiplier, float Duration)
	{
		FEffectSpec Spec;
		Spec.EffectType = EEffectType::SpeedChange;
		Spec.Multiplier = Multiplier;
		Spec.Duration = Duration;
		return Spec;
	}

	FEffectSpec MakeImpulse(float Strength)
	{
		FEffectSpec Spec;
		Spec.EffectType = EEffectType::Impulse;
		Spec.Amount = Strength;
		return Spec;
	}

	FEffectSpec MakeVisibility(float Alpha, float Duration)
	{
		FEffectSpec Spec;
		Spec.EffectType = EEffectType::Visibility;
		Spec.Amount = Alpha;
		Spec.Duration = Duration;
		return Spec;
	}

	FAbilityRecipe MakeRecipe(EElement InElement, EDelivery InDelivery, EShape InShape, const TArray<FEffectSpec>& Effects)
	{
		FAbilityRecipe Recipe;
		Recipe.Element = InElement;
		Recipe.Delivery = InDelivery;
		Recipe.Shape = InShape;
		Recipe.Effects = Effects;
		return Recipe;
	}

	FAbilityRecipe Fireball()
	{
		return MakeRecipe(EElement::Fire, EDelivery::Projectile, EShape::Single,
			{ MakeDamage(15.f), MakeStatus(TEXT("Burn"), 5.f, 1.f) });
	}

	FAbilityRecipe WaterBlast()
	{
		return MakeRecipe(EElement::Water, EDelivery::Projectile, EShape::Cone,
			{ MakeDamage(8.f), MakeImpulse(600.f) });
	}

	FAbilityRecipe FrostShield()
	{
		// Section 5.4: the shield is for the caster, the slow is for everyone else the orb catches.
		FEffectSpec Shield = MakeAbsorb(30.f, 8.f);
		Shield.Recipient = EEffectRecipient::CasterOnly;

		FEffectSpec Slow = MakeStatus(TEXT("Slow"), 3.f, 0.f);
		Slow.Recipient = EEffectRecipient::OthersOnly;

		return MakeRecipe(EElement::Ice, EDelivery::Self, EShape::Orb, { Shield, Slow });
	}

	FAbilityRecipe Invisibility()
	{
		return MakeRecipe(EElement::None, EDelivery::Self, EShape::Single,
			{ MakeVisibility(0.f, 10.f) });
	}

	FAbilityRecipe SpeedBoost()
	{
		return MakeRecipe(EElement::None, EDelivery::Self, EShape::Single,
			{ MakeSpeedChange(1.5f, 5.f) });
	}

	FAbilityRecipe PoisonDart()
	{
		return MakeRecipe(EElement::None, EDelivery::Projectile, EShape::Single,
			{ MakeDamage(5.f), MakeStatus(TEXT("Poison"), 6.f, 1.f) });
	}

	FAbilityRecipe FrostMine()
	{
		return MakeRecipe(EElement::Ice, EDelivery::Placed, EShape::Orb,
			{ MakeAbsorb(20.f, 6.f), MakeStatus(TEXT("Slow"), 3.f, 0.f) });
	}

	/** Shock Slash exists in the brief's later recipes, and the element has no row, so it must be rejected. */
	FAbilityRecipe ShockSlash()
	{
		return MakeRecipe(EElement::Lightning, EDelivery::Melee, EShape::Cone, { MakeDamage(10.f) });
	}

	UEffectDefinition* AddEffect(URulesetDataAsset* Rules, EEffectType Type, const TArray<EEffectTag>& Tags)
	{
		UEffectDefinition* Definition = NewObject<UEffectDefinition>(Rules);
		Definition->EffectType = Type;
		Definition->Tags = Tags;
		Rules->Effects.Add(Type, Definition);
		return Definition;
	}

	UStatusTemplate* AddStatus(URulesetDataAsset* Rules, FName Name, const TArray<EEffectTag>& Tags)
	{
		UStatusTemplate* Template = NewObject<UStatusTemplate>(Rules);
		Template->TemplateName = Name;
		Template->Tags = Tags;
		Rules->Statuses.Add(Name, Template);
		return Template;
	}

	/**
	 * The ruleset the authored asset is supposed to hold, built in code. Keeping the model's tests
	 * independent of asset authoring is what makes a failing test mean the model is wrong.
	 */
	URulesetDataAsset* BuildTestRuleset()
	{
		URulesetDataAsset* Rules = NewObject<URulesetDataAsset>();

		UElementDefinition* Fire = NewObject<UElementDefinition>(Rules);
		Fire->Element = EElement::Fire;
		Rules->Elements.Add(EElement::Fire, Fire);

		UElementDefinition* Water = NewObject<UElementDefinition>(Rules);
		Water->Element = EElement::Water;
		Rules->Elements.Add(EElement::Water, Water);

		UElementDefinition* Ice = NewObject<UElementDefinition>(Rules);
		Ice->Element = EElement::Ice;
		Rules->Elements.Add(EElement::Ice, Ice);

		AddEffect(Rules, EEffectType::Damage, { EEffectTag::Offense });
		AddEffect(Rules, EEffectType::Status, TArray<EEffectTag>());
		AddEffect(Rules, EEffectType::Absorb, { EEffectTag::Defense });
		AddEffect(Rules, EEffectType::SpeedChange, { EEffectTag::Utility, EEffectTag::Mobility });
		AddEffect(Rules, EEffectType::Impulse, { EEffectTag::Offense, EEffectTag::Control });
		AddEffect(Rules, EEffectType::Visibility, { EEffectTag::Utility, EEffectTag::Stealth });

		AddStatus(Rules, TEXT("Burn"), { EEffectTag::Offense, EEffectTag::Debuff });
		AddStatus(Rules, TEXT("Slow"), { EEffectTag::Utility, EEffectTag::Control, EEffectTag::Debuff });
		AddStatus(Rules, TEXT("Poison"), { EEffectTag::Offense, EEffectTag::Debuff });
		AddStatus(Rules, TEXT("Wet"), { EEffectTag::Debuff });

		FDeliveryConstraints Projectile;
		Projectile.AllowedShapes = { EShape::Single, EShape::Cone };
		Projectile.ForbiddenTags = { EEffectTag::Defense };
		Rules->DeliveryRules.Add(EDelivery::Projectile, Projectile);

		FDeliveryConstraints Self;
		Self.AllowedShapes = { EShape::Single, EShape::Cone, EShape::Orb };
		Rules->DeliveryRules.Add(EDelivery::Self, Self);

		FDeliveryConstraints Melee;
		Melee.AllowedShapes = { EShape::Single, EShape::Cone };
		Melee.ForbiddenTags = { EEffectTag::Defense };
		Rules->DeliveryRules.Add(EDelivery::Melee, Melee);

		FDeliveryConstraints Placed;
		Placed.AllowedShapes = { EShape::Orb, EShape::Wall };
		Rules->DeliveryRules.Add(EDelivery::Placed, Placed);

		Rules->TagCaps.Add(EEffectTag::Defense, 1);

		Rules->MaxAbilities = 3;
		Rules->MaxEffectsPerAbility = 6;
		Rules->MaxStatusChildren = 4;

		FAbilityParamRange Cooldown;
		Cooldown.Min = 0.5f;
		Cooldown.Max = 30.f;
		Cooldown.Default = 3.f;
		Rules->CooldownRange = Cooldown;

		return Rules;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftRecipeRulesTest,
	"WishCraft.Recipe.Rules", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftRecipeRulesTest::RunTest(const FString& Parameters)
{
	URulesetDataAsset* Rules = BuildTestRuleset();
	FString Error;

	const TArray<FAbilityRecipe> Valid = {
		Fireball(), WaterBlast(), FrostShield(), Invisibility(), SpeedBoost(), PoisonDart(), FrostMine() };

	for (const FAbilityRecipe& Recipe : Valid)
	{
		TestTrue(FString::Printf(TEXT("Accepts %s"), *Recipe.ToString()),
			Rules->IsRecipeStructurallyValid(Recipe, Error));
	}

	// Defense requires Self or Placed, and a projectile carries a forbid-row instead of a role check.
	const FAbilityRecipe DefenseProjectile = MakeRecipe(EElement::Ice, EDelivery::Projectile, EShape::Single,
		{ MakeAbsorb(30.f, 8.f) });
	TestFalse(TEXT("Rejects a Defense projectile"), Rules->IsRecipeStructurallyValid(DefenseProjectile, Error));
	TestTrue(TEXT("The Defense rejection names the delivery"), Error.Contains(TEXT("Projectile")));
	TestTrue(TEXT("The Defense rejection names the tag"), Error.Contains(TEXT("Defense")));

	// Melee requires Single or Cone.
	const FAbilityRecipe MeleeOrb = MakeRecipe(EElement::None, EDelivery::Melee, EShape::Orb, { MakeDamage(10.f) });
	TestFalse(TEXT("Rejects a Melee orb"), Rules->IsRecipeStructurallyValid(MeleeOrb, Error));
	TestTrue(TEXT("The Melee rejection names the shape"), Error.Contains(TEXT("Orb")));

	// Lightning is vocabulary without an element row: rejected and reported, never guessed.
	TestFalse(TEXT("Rejects Shock Slash"), Rules->IsRecipeStructurallyValid(ShockSlash(), Error));
	TestTrue(TEXT("The element rejection names Lightning"), Error.Contains(TEXT("Lightning")));

	// A status template that does not exist cannot contribute tags, so the recipe is rejected.
	const FAbilityRecipe UnknownStatus = MakeRecipe(EElement::None, EDelivery::Self, EShape::Single,
		{ MakeStatus(TEXT("Frostbite"), 4.f, 1.f) });
	TestFalse(TEXT("Rejects an unknown status template"), Rules->IsRecipeStructurallyValid(UnknownStatus, Error));
	TestTrue(TEXT("The status rejection names the template"), Error.Contains(TEXT("Frostbite")));

	// Effect count bounds.
	const FAbilityRecipe NoEffects = MakeRecipe(EElement::None, EDelivery::Self, EShape::Single, TArray<FEffectSpec>());
	TestFalse(TEXT("Rejects an ability with no effects"), Rules->IsRecipeStructurallyValid(NoEffects, Error));

	TArray<FEffectSpec> SevenEffects;
	for (int32 Index = 0; Index < 7; ++Index)
	{
		SevenEffects.Add(MakeDamage(1.f));
	}
	const FAbilityRecipe TooManyEffects = MakeRecipe(EElement::None, EDelivery::Self, EShape::Single, SevenEffects);
	TestFalse(TEXT("Rejects seven effects"), Rules->IsRecipeStructurallyValid(TooManyEffects, Error));

	// Loadout-level caps.
	TArray<FString> Errors;
	const TArray<FAbilityRecipe> TwoDefense = { FrostShield(), FrostMine() };
	TestFalse(TEXT("Rejects two Defense abilities"), Rules->IsLoadoutValid(TwoDefense, Errors));
	TestTrue(TEXT("The cap rejection names Defense"), Errors.Num() > 0 && Errors[0].Contains(TEXT("Defense")));

	const TArray<FAbilityRecipe> ThreeLegal = { FrostShield(), Fireball(), WaterBlast() };
	TestTrue(TEXT("Accepts Frost Shield + Fireball + Water Blast"), Rules->IsLoadoutValid(ThreeLegal, Errors));
	TestEqual(TEXT("A valid loadout carries no errors"), Errors.Num(), 0);

	const TArray<FAbilityRecipe> FourAbilities = { Fireball(), WaterBlast(), PoisonDart(), SpeedBoost() };
	TestFalse(TEXT("Rejects four abilities"), Rules->IsLoadoutValid(FourAbilities, Errors));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftRecipeDerivesTagsTest,
	"WishCraft.Recipe.DerivesTags", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftRecipeDerivesTagsTest::RunTest(const FString& Parameters)
{
	URulesetDataAsset* Rules = BuildTestRuleset();
	TArray<EEffectTag> Tags;
	FString Error;

	TestTrue(TEXT("Fireball derives tags"), Rules->CollectTags(Fireball(), Tags, Error));
	TestEqual(TEXT("Fireball derives two tags"), Tags.Num(), 2);
	TestTrue(TEXT("Fireball is Offense"), Tags.Contains(EEffectTag::Offense));
	TestTrue(TEXT("Fireball is Debuff, through its Burn template"), Tags.Contains(EEffectTag::Debuff));

	TestTrue(TEXT("Frost Shield derives tags"), Rules->CollectTags(FrostShield(), Tags, Error));
	TestEqual(TEXT("Frost Shield derives four tags"), Tags.Num(), 4);
	TestTrue(TEXT("Frost Shield is Defense, from Absorb"), Tags.Contains(EEffectTag::Defense));
	TestTrue(TEXT("Frost Shield is Control, from Slow"), Tags.Contains(EEffectTag::Control));

	TestTrue(TEXT("Invisibility derives tags"), Rules->CollectTags(Invisibility(), Tags, Error));
	TestEqual(TEXT("Invisibility derives two tags"), Tags.Num(), 2);
	TestTrue(TEXT("Invisibility is Stealth"), Tags.Contains(EEffectTag::Stealth));
	TestFalse(TEXT("Invisibility is not Defense"), Tags.Contains(EEffectTag::Defense));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftRecipeIdentityTest,
	"WishCraft.Recipe.Identity", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftRecipeIdentityTest::RunTest(const FString& Parameters)
{
	const FAbilityRecipe Cloak = Invisibility();
	const FAbilityRecipe Turbo = SpeedBoost();

	TestTrue(TEXT("Both share the element"), Cloak.Element == Turbo.Element);
	TestTrue(TEXT("Both share the delivery"), Cloak.Delivery == Turbo.Delivery);
	TestTrue(TEXT("Both share the shape"), Cloak.Shape == Turbo.Shape);
	TestFalse(TEXT("They are different abilities because their effects differ"), Cloak == Turbo);

	const FAbilityRecipe Ordered = MakeRecipe(EElement::Fire, EDelivery::Projectile, EShape::Single,
		{ MakeDamage(15.f), MakeStatus(TEXT("Burn"), 5.f, 1.f) });
	const FAbilityRecipe Reversed = MakeRecipe(EElement::Fire, EDelivery::Projectile, EShape::Single,
		{ MakeStatus(TEXT("Burn"), 5.f, 1.f), MakeDamage(15.f) });
	TestTrue(TEXT("Effect order is not part of identity"), Ordered == Reversed);

	// Who an effect lands on is part of what the ability is: the same damage with its debuff on the caster
	// and its debuff on everyone else are two different abilities.
	FEffectSpec BurnOnOthers = MakeStatus(TEXT("Burn"), 5.f, 1.f);
	BurnOnOthers.Recipient = EEffectRecipient::OthersOnly;
	const FAbilityRecipe Split = MakeRecipe(EElement::Fire, EDelivery::Projectile, EShape::Single,
		{ MakeDamage(15.f), BurnOnOthers });
	TestFalse(TEXT("A different recipient is a different ability"), Ordered == Split);

	const FAbilityRecipe OtherStatus = MakeRecipe(EElement::Fire, EDelivery::Projectile, EShape::Single,
		{ MakeDamage(15.f), MakeStatus(TEXT("Slow"), 5.f, 1.f) });
	TestFalse(TEXT("A different status template is a different ability"), Ordered == OtherStatus);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftRecipeClampTest,
	"WishCraft.Recipe.Clamp", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftRecipeClampTest::RunTest(const FString& Parameters)
{
	URulesetDataAsset* Rules = BuildTestRuleset();

	UEffectDefinition* Damage = Rules->Effects.FindRef(EEffectType::Damage);
	if (!Damage)
	{
		AddError(TEXT("The test ruleset has no Damage effect"));
		return false;
	}

	Damage->AmountRange.Min = 1.f;
	Damage->AmountRange.Max = 200.f;
	Damage->AmountRange.Default = 15.f;
	Damage->DurationRange.Min = 0.f;
	Damage->DurationRange.Max = 0.f;
	Damage->DurationRange.Default = 0.f;

	FEffectSpec Overdrawn = MakeDamage(9999.f);
	Overdrawn.Duration = 5.f;
	TestTrue(TEXT("Damage clamps"), Rules->ClampEffectSpec(Overdrawn));
	TestTrue(TEXT("Damage clamps to its maximum"), FMath::IsNearlyEqual(Overdrawn.Amount, 200.f));
	TestTrue(TEXT("An unused argument is forced to zero"), FMath::IsNearlyZero(Overdrawn.Duration));

	FEffectSpec Underdrawn = MakeDamage(0.f);
	Rules->ClampEffectSpec(Underdrawn);
	TestTrue(TEXT("Damage clamps up to its minimum"), FMath::IsNearlyEqual(Underdrawn.Amount, 1.f));

	FEffectSpec Unknown;
	Unknown.EffectType = EEffectType::Visibility;
	Rules->Effects.Remove(EEffectType::Visibility);
	TestFalse(TEXT("A spec naming an effect with no row cannot be clamped"), Rules->ClampEffectSpec(Unknown));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftRecipeSettingsTest,
	"WishCraft.Recipe.Settings", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftRecipeSettingsTest::RunTest(const FString& Parameters)
{
	TestNotNull(TEXT("A default ruleset is configured in project settings"), URecipeSettings::GetRuleset());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftRecipeAssetTablesTest,
	"WishCraft.Recipe.AssetTables", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftRecipeAssetTablesTest::RunTest(const FString& Parameters)
{
	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();
	if (!Rules)
	{
		AddError(TEXT("No default ruleset is configured, so the authored data cannot be checked"));
		return false;
	}

	TestEqual(TEXT("Element rows"), Rules->Elements.Num(), 3);
	TestEqual(TEXT("Effect rows"), Rules->Effects.Num(), 6);
	TestEqual(TEXT("Status rows"), Rules->Statuses.Num(), 4);
	TestEqual(TEXT("Delivery rows"), Rules->DeliveryRules.Num(), 4);

	for (const TPair<EElement, TObjectPtr<UElementDefinition>>& Pair : Rules->Elements)
	{
		if (!Pair.Value)
		{
			AddError(FString::Printf(TEXT("Element row %s is empty"), *RecipeText::Element(Pair.Key)));
			continue;
		}

		TestTrue(FString::Printf(TEXT("Element row %s holds its own element"), *RecipeText::Element(Pair.Key)),
			Pair.Value->Element == Pair.Key);
	}

	for (const TPair<EEffectType, TObjectPtr<UEffectDefinition>>& Pair : Rules->Effects)
	{
		if (!Pair.Value)
		{
			AddError(FString::Printf(TEXT("Effect row %s is empty"), *RecipeText::EffectType(Pair.Key)));
			continue;
		}

		TestTrue(FString::Printf(TEXT("Effect row %s holds its own type"), *RecipeText::EffectType(Pair.Key)),
			Pair.Value->EffectType == Pair.Key);
	}

	for (const TPair<FName, TObjectPtr<UStatusTemplate>>& Pair : Rules->Statuses)
	{
		if (!Pair.Value)
		{
			AddError(FString::Printf(TEXT("Status row %s is empty"), *Pair.Key.ToString()));
			continue;
		}

		TestTrue(FString::Printf(TEXT("Status row %s holds its own name"), *Pair.Key.ToString()),
			Pair.Value->TemplateName == Pair.Key);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftRecipeDefaultLoadoutTest,
	"WishCraft.Recipe.DefaultLoadout", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftRecipeDefaultLoadoutTest::RunTest(const FString& Parameters)
{
	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();
	if (!Rules)
	{
		AddError(TEXT("No default ruleset is configured, so its default loadout cannot be checked"));
		return false;
	}

	// The prototype's three abilities. A match that starts with fewer is a regression, not a preference.
	TestEqual(TEXT("The authored ruleset seeds three abilities"), Rules->DefaultLoadout.Num(), 3);

	// A seed its own rules reject would be a loadout the game cannot play with.
	TArray<FString> Errors;
	TestTrue(TEXT("The authored default loadout validates against the ruleset"),
		Rules->IsLoadoutValid(Rules->DefaultLoadout, Errors));

	for (const FString& Error : Errors)
	{
		AddError(FString::Printf(TEXT("Default loadout: %s"), *Error));
	}

	// An authored value outside its range would change the moment anything clamped it, so the seeded
	// recipe has to already be what the clamp would produce.
	for (const FAbilityRecipe& Recipe : Rules->DefaultLoadout)
	{
		FAbilityRecipe Clamped = Recipe;
		for (FEffectSpec& Effect : Clamped.Effects)
		{
			Rules->ClampEffectSpec(Effect);
		}

		TestTrue(FString::Printf(TEXT("%s is authored within its ranges"), *Recipe.ToString()), Clamped == Recipe);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftRecipePhraseBookTest,
	"WishCraft.Recipe.PhraseBook", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftRecipePhraseBookTest::RunTest(const FString& Parameters)
{
	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();
	if (!Rules)
	{
		AddError(TEXT("No default ruleset is configured, so its phrase book cannot be checked"));
		return false;
	}

	// A phrase book with no rows rejects every phrase, which reads to a player as a broken text box.
	if (Rules->PhraseBook.Num() == 0)
	{
		AddError(TEXT("The ruleset has no phrases authored, so nothing can be typed"));
		return false;
	}

	// Every row has to be a recipe its own ruleset accepts and already what the clamp would produce,
	// for the same reason the seeded default loadout has to be.
	for (const FRecipePhrase& Row : Rules->PhraseBook)
	{
		TestTrue(FString::Printf(TEXT("%s names at least one phrase"), *Row.Recipe.ToString()),
			Row.Phrases.Num() > 0);

		for (const FString& Phrase : Row.Phrases)
		{
			TestFalse(FString::Printf(TEXT("\"%s\" normalises to something typeable"), *Phrase),
				URulesetDataAsset::NormalizePhrase(Phrase).IsEmpty());
		}

		FAbilityRecipe Clamped = Row.Recipe;
		for (FEffectSpec& Effect : Clamped.Effects)
		{
			Rules->ClampEffectSpec(Effect);
		}

		TestTrue(FString::Printf(TEXT("%s is authored within its ranges"), *Row.Recipe.ToString()),
			Clamped == Row.Recipe);
	}

	// One phrase spelled three ways a player might actually type it. The exact match and the
	// word-containment match have to land on the same recipe or the layer has two answers for one wish.
	const TCHAR* Spellings[] = { TEXT("water shield"), TEXT("WATER-SHIELD!"), TEXT("water shield please") };

	FAbilityRecipe First;
	FString FirstError;
	const bool bFirstResolved = Rules->ResolvePhrase(Spellings[0], First, FirstError);
	TestTrue(TEXT("\"water shield\" resolves to a recipe"), bFirstResolved);

	if (bFirstResolved)
	{
		for (const TCHAR* Spelling : Spellings)
		{
			FAbilityRecipe Named;
			FString SpellingError;
			const bool bResolved = Rules->ResolvePhrase(Spelling, Named, SpellingError);

			TestTrue(FString::Printf(TEXT("\"%s\" resolves"), Spelling), bResolved);
			if (bResolved)
			{
				TestTrue(FString::Printf(TEXT("\"%s\" names the same recipe as \"water shield\""), Spelling),
					Named == First);
			}
		}
	}

	// A phrase that names nothing must be refused with a reason, never answered with a default recipe.
	FAbilityRecipe Nothing;
	FString NothingError;
	TestFalse(TEXT("A phrase naming no authored ability does not resolve"),
		Rules->ResolvePhrase(TEXT("banana hammock"), Nothing, NothingError));
	TestFalse(TEXT("A refused phrase explains itself"), NothingError.IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftRecipeAssetRejectsLightningTest,
	"WishCraft.Recipe.AssetRejectsLightning", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftRecipeAssetRejectsLightningTest::RunTest(const FString& Parameters)
{
	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();
	if (!Rules)
	{
		AddError(TEXT("No default ruleset is configured, so the authored data cannot be checked"));
		return false;
	}

	FString Error;
	TestFalse(TEXT("The authored ruleset rejects Shock Slash"),
		Rules->IsRecipeStructurallyValid(ShockSlash(), Error));
	TestTrue(TEXT("The rejection names Lightning"), Error.Contains(TEXT("Lightning")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
