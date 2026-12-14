#include "WishCraftHUDWidget.h"

#include "Abilities/AbilityLoadoutManager.h"
#include "Abilities/RecipeAbilityComponent.h"
#include "Components/Border.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Core/RecipeSettings.h"
#include "Core/WishCraftPlayerController.h"
#include "Data/RecipeDefinitions.h"
#include "Data/RulesetDataAsset.h"
#include "Effects/StatusEffectComponent.h"
#include "GameFramework/Pawn.h"

namespace
{
	/** Panel behind a pip and a status chip: the same near-black the health bar and the score panel use. */
	const FLinearColor PanelColor(0.012f, 0.014f, 0.02f, 0.78f);

	/** How far a cooling readout is pulled back from its ready colour, so "ready" is legible at a glance. */
	constexpr float DimFactor = 0.4f;

	/** Text for a readout the ruleset cannot name, so nothing ever draws blank. */
	const FLinearColor NeutralColor(0.72f, 0.78f, 0.88f, 1.f);

	/** How long a pip takes to arrive once the kit has put a different ability in its slot. */
	constexpr float SwapSeconds = 0.45f;

	/** Where in that time the pip is at its biggest, as a fraction of the whole. */
	constexpr float SwapOvershootAt = 0.55f;

	/** The scale the swap starts from, and the size it overshoots to before settling at 1. */
	constexpr float SwapFromScale = 0.55f;
	constexpr float SwapPeakScale = 1.12f;
}

void UWishCraftHUDWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	CacheWidgets();
}

void UWishCraftHUDWidget::CacheWidgets()
{
	Slots.Reset();
	Slots.SetNum(AbilitySlotCount);

	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		FWishCraftHUDSlot& Pip = Slots[Index];
		Pip.Group = GetWidgetFromName(*FString::Printf(TEXT("Slot%dGroup"), Index));
		Pip.Frame = Cast<UBorder>(GetWidgetFromName(*FString::Printf(TEXT("Slot%dFrame"), Index)));
		Pip.Bar = Cast<UProgressBar>(GetWidgetFromName(*FString::Printf(TEXT("Slot%dBar"), Index)));
		Pip.Cooldown = Cast<UTextBlock>(GetWidgetFromName(*FString::Printf(TEXT("Slot%dCooldown"), Index)));
		Pip.NameLabel = Cast<UTextBlock>(GetWidgetFromName(*FString::Printf(TEXT("Slot%dName"), Index)));

		// Named lookups rather than BindWidget: there are three identical pips, and a mismatch then costs one
		// warning here instead of three hand-written property declarations.
		if (!Pip.Bar || !Pip.NameLabel)
		{
			UE_LOG(LogRecipe, Warning,
				TEXT("%s: ability pip %d is missing Slot%dBar or Slot%dName, so that slot cannot draw."),
				*GetName(), Index, Index, Index);
		}
	}

	StatusChips.Reset();
	StatusChips.SetNum(StatusChipCount);

	for (int32 Index = 0; Index < StatusChips.Num(); ++Index)
	{
		FWishCraftHUDStatus& Chip = StatusChips[Index];
		Chip.Frame = Cast<UBorder>(GetWidgetFromName(*FString::Printf(TEXT("Status%dFrame"), Index)));
		Chip.Label = Cast<UTextBlock>(GetWidgetFromName(*FString::Printf(TEXT("Status%dText"), Index)));
	}
}

void UWishCraftHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// Resolved once per frame rather than once per pip and once per chip: every readout needs the same rows.
	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();

	RefreshSlots(Rules, InDeltaTime);
	RefreshStatuses(Rules);
}

void UWishCraftHUDWidget::RefreshSlots(const URulesetDataAsset* Rules, float DeltaSeconds)
{
	const AWishCraftPlayerController* Controller = Cast<AWishCraftPlayerController>(GetOwningPlayer());
	const UAbilityLoadoutManager* Loadout = Controller ? Controller->GetLoadoutManager() : nullptr;

	const APawn* Pawn = GetOwningPlayerPawn();
	const URecipeAbilityComponent* Caster = Pawn ? Pawn->FindComponentByClass<URecipeAbilityComponent>() : nullptr;

	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		FWishCraftHUDSlot& Pip = Slots[Index];

		// A pip the loadout does not reach - a kit shorter than the pip count - draws nothing at all rather than
		// an empty frame, so a half-filled HUD reads as "that many abilities" rather than as something missing.
		const bool bHasRecipe = Loadout && Loadout->Loadout.IsValidIndex(Index);
		if (Pip.Group)
		{
			Pip.Group->SetVisibility(bHasRecipe ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		}

		if (!bHasRecipe)
		{
			Pip.bRecipeKnown = false;
			Pip.SwapRemaining = 0.f;
			continue;
		}

		const FAbilityRecipe& Recipe = Loadout->Loadout[Index];
		const FLinearColor Tint = ElementTint(Recipe.Element, Rules);

		// A kit that changed is a pip that has to say so: a typed phrase taking this slot is otherwise a silent
		// edit to a readout the player is already looking at. Compared whole, so rechoosing a phrase that lands
		// on the ability already here does not replay the swap.
		if (!Pip.bRecipeKnown || Pip.Recipe != Recipe)
		{
			Pip.Recipe = Recipe;
			Pip.bRecipeKnown = true;
			Pip.SwapRemaining = SwapSeconds;
		}

		// The cooldown is the server's fact; the fraction recovered is what the pip draws, so a client watches the
		// same recharge the casting machine is held to.
		const float Cooldown = FMath::Max(0.f, Recipe.Cooldown);
		const float Remaining = Caster ? Caster->GetSlotCooldownRemaining(Index) : 0.f;
		const bool bCooling = Remaining > 0.f;
		const float Recovered = Cooldown > UE_KINDA_SMALL_NUMBER
			? FMath::Clamp(1.f - Remaining / Cooldown, 0.f, 1.f)
			: 1.f;

		if (Pip.Bar)
		{
			Pip.Bar->SetPercent(Recovered);
			Pip.Bar->SetFillColorAndOpacity(bCooling ? Tint * DimFactor : Tint);
		}

		if (Pip.Cooldown)
		{
			Pip.Cooldown->SetText(bCooling
				? FText::FromString(FString::Printf(TEXT("%.1f"), Remaining))
				: FText::GetEmpty());
		}

		if (Pip.NameLabel)
		{
			// The same name the cast label above the caster shows, from the same ruleset rows, so the two cannot
			// disagree about what was just cast.
			Pip.NameLabel->SetText(FText::FromString(AbilityName(Recipe, Rules).ToUpper()));
			Pip.NameLabel->SetColorAndOpacity(FSlateColor(bCooling ? Tint * DimFactor : Tint));
		}

		// The swap: the pip arrives out of scale and flashes the element's own colour, then settles into the
		// ordinary look. Everything else on this pip is already written, so the flash rides on top of it.
		const float Progress = Pip.SwapRemaining > 0.f
			? 1.f - FMath::Clamp(Pip.SwapRemaining / SwapSeconds, 0.f, 1.f)
			: 1.f;
		const float Flash = 1.f - Progress;

		if (Pip.SwapRemaining > 0.f)
		{
			Pip.SwapRemaining = FMath::Max(0.f, Pip.SwapRemaining - DeltaSeconds);
		}

		if (Pip.Group)
		{
			const float Scale = Progress >= 1.f
				? 1.f
				: (Progress < SwapOvershootAt
					? FMath::Lerp(SwapFromScale, SwapPeakScale, Progress / SwapOvershootAt)
					: FMath::Lerp(SwapPeakScale, 1.f, (Progress - SwapOvershootAt) / (1.f - SwapOvershootAt)));

			Pip.Group->SetRenderScale(FVector2D(Scale, Scale));
		}

		if (Pip.Frame)
		{
			Pip.Frame->SetBrushColor(Flash > 0.f ? FMath::Lerp(PanelColor, Tint, 0.55f * Flash) : PanelColor);
		}

		if (Pip.NameLabel && Flash > 0.f)
		{
			Pip.NameLabel->SetColorAndOpacity(FSlateColor(
				FMath::Lerp(bCooling ? Tint * DimFactor : Tint, FLinearColor::White, Flash)));
		}
	}
}

void UWishCraftHUDWidget::RefreshStatuses(const URulesetDataAsset* Rules)
{
	const APawn* Pawn = GetOwningPlayerPawn();
	const UStatusEffectComponent* Effects = Pawn ? Pawn->FindComponentByClass<UStatusEffectComponent>() : nullptr;

	TArray<FName> Active;
	if (Effects)
	{
		// Read from replicated state rather than from a broadcast on the server, which is what lets the same call
		// answer on a client.
		Effects->GetActiveStatusNames(Active);
	}

	for (int32 Index = 0; Index < StatusChips.Num(); ++Index)
	{
		FWishCraftHUDStatus& Chip = StatusChips[Index];
		const bool bShown = Effects != nullptr && Active.IsValidIndex(Index);

		if (Chip.Frame)
		{
			Chip.Frame->SetVisibility(bShown ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		}

		if (!bShown)
		{
			continue;
		}

		const FName Template = Active[Index];

		if (Chip.Label)
		{
			Chip.Label->SetText(FText::FromString(FString::Printf(TEXT("%s %.1f"),
				*Template.ToString().ToUpper(), Effects->GetStatusRemaining(Template))));
			Chip.Label->SetColorAndOpacity(FSlateColor(StatusTint(Template, Rules)));
		}
	}
}

FLinearColor UWishCraftHUDWidget::ElementTint(EElement Element, const URulesetDataAsset* Rules)
{
	const UElementDefinition* Definition = Rules ? Rules->FindElement(Element) : nullptr;
	const FElementColorParameter* Signature = Definition ? Definition->FindSignatureColor() : nullptr;
	return Signature ? Signature->Color : FLinearColor::White;
}

FLinearColor UWishCraftHUDWidget::StatusTint(FName Template, const URulesetDataAsset* Rules)
{
	const UStatusTemplate* Status = Rules ? Rules->FindStatus(Template) : nullptr;
	if (!Status)
	{
		return NeutralColor;
	}

	// Ordered by what a player reads a status as doing, not by how the row happens to list its tags: Slow
	// carries Utility, Control and Debuff, and Control is the one it looks like.
	static const EEffectTag Order[] =
	{
		EEffectTag::Control, EEffectTag::Offense, EEffectTag::Defense, EEffectTag::Mobility,
		EEffectTag::Utility, EEffectTag::Stealth, EEffectTag::Debuff
	};

	static const FLinearColor Colors[] =
	{
		FLinearColor(0.25f, 0.75f, 1.00f, 1.f), // Control  - cold blue
		FLinearColor(1.00f, 0.40f, 0.10f, 1.f), // Offense  - ember
		FLinearColor(0.35f, 0.55f, 1.00f, 1.f), // Defense  - steel blue
		FLinearColor(0.45f, 1.00f, 0.55f, 1.f), // Mobility - green
		FLinearColor(0.35f, 0.85f, 0.80f, 1.f), // Utility  - teal
		FLinearColor(0.60f, 0.60f, 0.70f, 1.f), // Stealth  - grey
		FLinearColor(0.70f, 0.45f, 1.00f, 1.f)  // Debuff   - violet
	};

	static_assert(UE_ARRAY_COUNT(Order) == UE_ARRAY_COUNT(Colors), "One colour per tag.");

	for (int32 TagIndex = 0; TagIndex < static_cast<int32>(UE_ARRAY_COUNT(Order)); ++TagIndex)
	{
		if (Status->Tags.Contains(Order[TagIndex]))
		{
			return Colors[TagIndex];
		}
	}

	return NeutralColor;
}

FString UWishCraftHUDWidget::AbilityName(const FAbilityRecipe& Recipe, const URulesetDataAsset* Rules)
{
	// The name the ability was accepted under wins: what the player typed, or the name authored beside it in
	// the default loadout. A slot nothing has named - an authored recipe with an empty name, say - is still
	// named by the phrase book, and a recipe no phrase names is named after what it is.
	if (!Recipe.DisplayName.IsEmpty())
	{
		return Recipe.DisplayName;
	}

	FString Name;
	if (Rules && Rules->FindPhrase(Recipe, Name))
	{
		return Name;
	}

	return FString::Printf(TEXT("%s %s"), *RecipeText::Element(Recipe.Element), *RecipeText::Delivery(Recipe.Delivery));
}
