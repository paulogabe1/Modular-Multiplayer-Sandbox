#include "Abilities/StatusEffectComponent.h"
#include "Abilities/RecipeEffectRunner.h"
#include "Abilities/EffectDefinition.h"
#include "Abilities/RulesetDataAsset.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	UStatusTemplate* MakeTemplate(FName Name, float Duration, float TickInterval,
		const TArray<FStatusChildEffect>& Children = TArray<FStatusChildEffect>())
	{
		UStatusTemplate* Template = NewObject<UStatusTemplate>();
		Template->TemplateName = Name;
		Template->Duration = Duration;
		Template->TickInterval = TickInterval;
		Template->Children = Children;
		return Template;
	}

	FStatusChildEffect MakeChild(EEffectType Type, EEffectTiming Timing, float Amount = 0.f, float Multiplier = 0.f)
	{
		FStatusChildEffect Child;
		Child.Effect.EffectType = Type;
		Child.Effect.Amount = Amount;
		Child.Effect.Multiplier = Multiplier;
		Child.Timing = Timing;
		return Child;
	}

	FEffectSpec MakeSpec(EEffectType Type, float Amount = 0.f, float Duration = 0.f, float Multiplier = 0.f)
	{
		FEffectSpec Spec;
		Spec.EffectType = Type;
		Spec.Amount = Amount;
		Spec.Duration = Duration;
		Spec.Multiplier = Multiplier;
		return Spec;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftEffectsStatusesTest,
	"WishCraft.Effects.Statuses", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftEffectsStatusesTest::RunTest(const FString& Parameters)
{
	UStatusEffectComponent* State = NewObject<UStatusEffectComponent>();

	// A bare component has no owner and no world, which is what keeps this test independent of both.
	UStatusTemplate* Burn = MakeTemplate(TEXT("Burn"), 5.f, 1.f, { MakeChild(EEffectType::Damage, EEffectTiming::OnTick, 3.f) });

	int32 Ticks = 0;
	State->OnStatusTicked.AddLambda([&Ticks](FName) { ++Ticks; });

	State->ApplyStatus(*Burn, nullptr);
	TestEqual(TEXT("Applying a status adds it"), State->GetStatusCount(), 1);
	TestTrue(TEXT("The status is present by name"), State->HasStatus(TEXT("Burn")));
	TestTrue(TEXT("Its duration is the template's"), FMath::IsNearlyEqual(State->GetStatusRemaining(TEXT("Burn")), 5.f));

	State->AdvanceTime(3.f);
	TestTrue(TEXT("Time advances the status"), FMath::IsNearlyEqual(State->GetStatusRemaining(TEXT("Burn")), 2.f));
	TestEqual(TEXT("A 1s tick over 3s ticks three times"), Ticks, 3);
	TestTrue(TEXT("The status is still running at 2s"), State->HasStatus(TEXT("Burn")));

	State->AdvanceTime(2.f);
	TestEqual(TEXT("The status expires"), State->GetStatusCount(), 0);
	TestFalse(TEXT("An expired status is gone by name"), State->HasStatus(TEXT("Burn")));

	// Reapplying refreshes rather than stacking, and does not re-fire OnApply.
	UStatusTemplate* Slow = MakeTemplate(TEXT("Slow"), 3.f, 0.f,
		{ MakeChild(EEffectType::SpeedChange, EEffectTiming::OnApply, 0.f, 0.6f) });
	State->ApplyStatus(*Slow, nullptr);
	State->AdvanceTime(2.f);
	State->ApplyStatus(*Slow, nullptr);
	TestEqual(TEXT("Reapplying does not stack"), State->GetStatusCount(), 1);
	TestTrue(TEXT("Reapplying refreshes the duration"), FMath::IsNearlyEqual(State->GetStatusRemaining(TEXT("Slow")), 3.f));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftEffectsAbsorbTest,
	"WishCraft.Effects.Absorb", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftEffectsAbsorbTest::RunTest(const FString& Parameters)
{
	UStatusEffectComponent* State = NewObject<UStatusEffectComponent>();

	State->ApplyAbsorb(30.f, 8.f);
	TestTrue(TEXT("The shield is recorded"), FMath::IsNearlyEqual(State->GetAbsorbRemaining(), 30.f));

	TestTrue(TEXT("A shield covering the hit absorbs all of it"), FMath::IsNearlyZero(State->ConsumeAbsorb(20.f)));
	TestTrue(TEXT("The shield is reduced by what it soaked"), FMath::IsNearlyEqual(State->GetAbsorbRemaining(), 10.f));

	TestTrue(TEXT("A shield smaller than the hit lets the remainder through"),
		FMath::IsNearlyEqual(State->ConsumeAbsorb(20.f), 10.f));
	TestTrue(TEXT("A spent shield is removed"), FMath::IsNearlyZero(State->GetAbsorbRemaining()));

	TestTrue(TEXT("With no shield the whole hit passes through"), FMath::IsNearlyEqual(State->ConsumeAbsorb(12.f), 12.f));

	// A timed shield expires; an untimed one lasts until consumed.
	State->ApplyAbsorb(15.f, 2.f);
	State->ApplyAbsorb(25.f, 0.f);
	
	State->AdvanceTime(2.5f);
	TestTrue(TEXT("The timed shield expired and the untimed one did not"),
		FMath::IsNearlyEqual(State->GetAbsorbRemaining(), 25.f));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftEffectsModifiersTest,
	"WishCraft.Effects.Modifiers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftEffectsModifiersTest::RunTest(const FString& Parameters)
{
	UStatusEffectComponent* State = NewObject<UStatusEffectComponent>();

	TestTrue(TEXT("Nothing modifying speed means 1"), FMath::IsNearlyEqual(State->GetSpeedMultiplier(), 1.f));

	State->AddStatModifier(TEXT("Slow"), 0.5f, 3.f);
	State->AddStatModifier(TEXT("Haste"), 2.f, 3.f);
	TestTrue(TEXT("Modifiers multiply"), FMath::IsNearlyEqual(State->GetSpeedMultiplier(), 1.f));

	State->RemoveStatModifier(TEXT("Slow"));
	TestTrue(TEXT("Removing one leaves the other"), FMath::IsNearlyEqual(State->GetSpeedMultiplier(), 2.f));

	// Removing a modifier that was never added is not an error.
	State->RemoveStatModifier(TEXT("Nonsense"));
	TestTrue(TEXT("Removing an absent modifier changes nothing"), FMath::IsNearlyEqual(State->GetSpeedMultiplier(), 2.f));

	State->AdvanceTime(3.5f);
	TestTrue(TEXT("A timed modifier expires"), FMath::IsNearlyEqual(State->GetSpeedMultiplier(), 1.f));

	// Visibility is the same shape: set, then restored by its own timer.
	State->SetVisibilityAlpha(0.f, 10.f);
	TestTrue(TEXT("Visibility alpha is applied"), FMath::IsNearlyZero(State->GetVisibilityAlpha()));
	State->AdvanceTime(9.f);
	TestTrue(TEXT("Visibility is still applied before it expires"), FMath::IsNearlyZero(State->GetVisibilityAlpha()));
	State->AdvanceTime(1.5f);
	TestTrue(TEXT("Visibility is restored when it expires"), FMath::IsNearlyEqual(State->GetVisibilityAlpha(), 1.f));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftEffectsRunnerTest,
	"WishCraft.Effects.Runner", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftEffectsRunnerTest::RunTest(const FString& Parameters)
{
	UStatusEffectComponent* State = NewObject<UStatusEffectComponent>();

	FEffectContext Context;
	Context.TargetState = State;
	Context.Target = NewObject<AActor>(); // CanApply requires somewhere for the effect to land; the component under test is passed explicitly.
	Context.TargetHealth = nullptr;

	// With no health component the whole hit is reported as reaching health, which is the assertion the
	// damage path is tested on: absorb is our logic, ApplyDamage is the existing component's.
	TestTrue(TEXT("Damage with no health component reports the full amount"),
		FMath::IsNearlyEqual(URecipeEffectRunner::Apply(Context, MakeSpec(EEffectType::Damage, 20.f), nullptr), 20.f));

	State->ApplyAbsorb(30.f, 8.f);
	TestTrue(TEXT("A shield reports nothing reaching health"),
		FMath::IsNearlyZero(URecipeEffectRunner::Apply(Context, MakeSpec(EEffectType::Damage, 20.f), nullptr)));
	TestTrue(TEXT("The shield absorbed exactly the hit"), FMath::IsNearlyEqual(State->GetAbsorbRemaining(), 10.f));

	// A status needs the ruleset to resolve its template.
	FEffectSpec StatusSpec = MakeSpec(EEffectType::Status);
	StatusSpec.Template = TEXT("Burn");
	AddExpectedErrorPlain(TEXT("cannot be applied without a ruleset"), EAutomationExpectedErrorFlags::Contains, 1);
	TestTrue(TEXT("A status with no ruleset is refused, not guessed"),
		FMath::IsNearlyZero(URecipeEffectRunner::Apply(Context, StatusSpec, nullptr)));
	TestFalse(TEXT("Nothing was added by the refused status"), State->HasStatus(TEXT("Burn")));

	// A status child may never be a status: the context a status builds has bAllowStatus false.
	FEffectContext ChildContext = Context;
	ChildContext.bAllowStatus = false;
	FString Reason;
	TestFalse(TEXT("A status inside a status is rejected"),
		URecipeEffectRunner::CanApply(ChildContext, StatusSpec, Reason));
	TestTrue(TEXT("The rejection says why"), Reason.Contains(TEXT("status")));

	// SpeedChange and Absorb write state through the context, so they are observable without a world.
	ChildContext.bAllowStatus = true;
	URecipeEffectRunner::Apply(ChildContext, MakeSpec(EEffectType::SpeedChange, 0.f, 4.f, 1.5f), nullptr);
	TestTrue(TEXT("A top-level SpeedChange lands as a modifier"), FMath::IsNearlyEqual(State->GetSpeedMultiplier(), 1.5f));

	URecipeEffectRunner::Apply(Context, MakeSpec(EEffectType::Absorb, 12.f, 0.f), nullptr);
	TestTrue(TEXT("A second Absorb stacks on the first"), FMath::IsNearlyEqual(State->GetAbsorbRemaining(), 22.f));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
