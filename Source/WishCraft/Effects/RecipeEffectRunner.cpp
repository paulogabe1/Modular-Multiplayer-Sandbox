#include "Effects/RecipeEffectRunner.h"

#include "Data/RecipeDefinitions.h"
#include "Match/HealthComponent.h"
#include "Data/RulesetDataAsset.h"
#include "Effects/StatusEffectComponent.h"
#include "Data/RecipeCosmeticsDataAsset.h"
#include "Core/RecipeSettings.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Actor.h"

FEffectContext URecipeEffectRunner::MakeContext(AActor* Target, AActor* Instigator,
	const FAbilityRecipe& Recipe, const URulesetDataAsset* Rules)
{
	FEffectContext Context;
	Context.Target = Target;
	Context.Instigator = Instigator;

	if (Target)
	{
		Context.TargetState = Target->FindComponentByClass<UStatusEffectComponent>();
		Context.TargetHealth = Target->FindComponentByClass<UHealthComponent>();
	}

	// Resolved once, here, so every effect the recipe applies agrees on the colour and nothing downstream
	// has to know cosmetics exist. An element the ruleset does not carry falls back to the cosmetics default.
	const URecipeCosmeticsDataAsset* Cosmetics = URecipeSettings::GetCosmetics();
	const UElementDefinition* Element = Rules ? Rules->FindElement(Recipe.Element) : nullptr;
	const FElementColorParameter* Signature = Element ? Element->FindSignatureColor() : nullptr;
	Context.SourceColor = Signature ? Signature->Color
		: (Cosmetics ? Cosmetics->FallbackColor : FLinearColor(1.f, 1.f, 1.f, 1.f));
	Context.SourceElement = Recipe.Element;

	return Context;
}

bool URecipeEffectRunner::CanApply(const FEffectContext& Context, const FEffectSpec& Spec, FString& OutReason)
{
	OutReason.Reset();

	if (!Context.Target)
	{
		OutReason = TEXT("no target");
		return false;
	}

	// Everything except Damage and Impulse writes state, so it needs the state component.
	const bool bNeedsState = Spec.EffectType != EEffectType::Damage && Spec.EffectType != EEffectType::Impulse;
	if (bNeedsState && !Context.TargetState)
	{
		OutReason = FString::Printf(TEXT("target has no UStatusEffectComponent, needed by %s"),
			*RecipeText::EffectType(Spec.EffectType));
		return false;
	}

	if (Spec.EffectType == EEffectType::Status && !Context.bAllowStatus)
	{
		// Section 5.2: a status inside a status is banned in the prototype. It removes depth limits and
		// cycle checks, and it is what lets tag derivation look one level deep.
		OutReason = TEXT("a status may not contain a status");
		return false;
	}

	return true;
}

float URecipeEffectRunner::Apply(const FEffectContext& Context, const FEffectSpec& Spec, const URulesetDataAsset* Rules)
{
	FString Reason;
	if (!CanApply(Context, Spec, Reason))
	{
		UE_LOG(LogRecipe, Warning, TEXT("Skipped %s: %s."), *RecipeText::EffectType(Spec.EffectType), *Reason);
		return 0.f;
	}

	switch (Spec.EffectType)
	{
	case EEffectType::Damage:
	{
		// Shields soak before health, and only the remainder is handed on. This is the whole reason
		// Absorb is resolved here rather than inside UHealthComponent, which stays untouched.
		const float Unabsorbed = Context.TargetState ? Context.TargetState->ConsumeAbsorb(Spec.Amount) : Spec.Amount;
		if (Context.TargetHealth && Unabsorbed > 0.f)
		{
			// A status child's damage is a tick, and a tick must not read as a hit to the victim's feedback.
			Context.TargetHealth->ApplyDamage(Unabsorbed, Context.Instigator, /*bIsHit*/ !Context.bStatusChild);
		}

		return Unabsorbed;
	}

	case EEffectType::Status:
	{
		if (!Rules)
		{
			UE_LOG(LogRecipe, Error, TEXT("Status \"%s\" cannot be applied without a ruleset."),
				*Spec.Template.ToString());
			return 0.f;
		}

		const UStatusTemplate* Template = Rules->FindStatus(Spec.Template);
		if (!Template)
		{
			UE_LOG(LogRecipe, Error, TEXT("Status \"%s\" is not in the ruleset."), *Spec.Template.ToString());
			return 0.f;
		}

		Context.TargetState->ApplyStatus(*Template, Context.Instigator);
		return Template->Duration;
	}

	case EEffectType::Absorb:
	{
		Context.TargetState->ApplyAbsorb(Spec.Amount, Spec.Duration, Context.SourceColor,
			Context.SourceElement);
		return Spec.Amount;
	}

	case EEffectType::SpeedChange:
	{
		Context.TargetState->AddStatModifier(Context.ModifierSourceId, Spec.Multiplier, Spec.Duration);
		return Spec.Multiplier;
	}

	case EEffectType::Impulse:
	{
		ACharacter* Character = Cast<ACharacter>(Context.Target);
		if (!Character || Spec.Amount <= 0.f)
		{
			return 0.f;
		}

		// Away from the source. A top-down arena has no use for a vertical pop, so the direction is
		// flattened and only the magnitude is applied along it.
		FVector Direction = FVector::ForwardVector;
		if (Context.Instigator)
		{
			Direction = Character->GetActorLocation() - Context.Instigator->GetActorLocation();
			Direction.Z = 0.f;
			Direction = Direction.GetSafeNormal();
		}

		Character->LaunchCharacter(Direction * Spec.Amount, true, false);
		return Spec.Amount;
	}

	case EEffectType::Visibility:
	{
		Context.TargetState->SetVisibilityAlpha(Spec.Amount, Spec.Duration);
		return Spec.Amount;
	}

	default:
		return 0.f;
	}
}

void URecipeEffectRunner::ApplyAll(const FEffectContext& Context, const TArray<FEffectSpec>& Effects, const URulesetDataAsset* Rules)
{
	// The caster is the instigator at every hit site, including a Self delivery, where the shape gathers the
	// caster along with everyone around them. Resolving the recipient here rather than in each delivery is
	// what lets one recipe carry a shield for its caster and a slow for everyone else.
	const bool bTargetIsCaster = Context.Instigator != nullptr && Context.Instigator == Context.Target;

	for (const FEffectSpec& Spec : Effects)
	{
		if (Spec.Recipient == EEffectRecipient::CasterOnly && !bTargetIsCaster)
		{
			continue;
		}

		if (Spec.Recipient == EEffectRecipient::OthersOnly && bTargetIsCaster)
		{
			continue;
		}

		Apply(Context, Spec, Rules);
	}
}
