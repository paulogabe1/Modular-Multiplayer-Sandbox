// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/Components/WishCraftDamageNumberComponent.h"

#include "Abilities/RecipeTypes.h"
#include "Components/CapsuleComponent.h"
#include "Core/RecipeSettings.h"
#include "Engine/World.h"
#include "UI/WorldLabelWidget.h"

UWishCraftDamageNumberComponent::UWishCraftDamageNumberComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
}

void UWishCraftDamageNumberComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	// A label lives in the viewport, outered to the player controller rather than to this pawn, so nothing about the
	// pawn going away takes it with it. The timeline that fades the number and then removes it is this component's
	// own tick, so a number still up when the corpse is destroyed would hold its last pose on screen for good. The
	// corpse is replaced two seconds after death, which lands mid-fade, so this is the case that actually happens.
	if (DamageNumberLabel)
	{
		DamageNumberLabel->RemoveFromParent();
		DamageNumberLabel = nullptr;
	}

	DamageNumberTotal = 0.f;
}

void UWishCraftDamageNumberComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	UpdateDamageNumber(DeltaTime);
}

void UWishCraftDamageNumberComponent::ShowDamage(float Amount)
{
	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !World || Amount <= 0.f)
	{
		return;
	}

	const UCapsuleComponent* Capsule = Owner->FindComponentByClass<UCapsuleComponent>();
	const float HalfHeight = Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 96.f;

	// Above the head rather than at the origin, so the number does not sit inside the body. Read on every hit
	// rather than once at birth: a knockback between two hits would otherwise leave a growing total hanging in the
	// air the pawn has already left.
	DamageNumberOrigin = Owner->GetActorLocation() + FVector(0.f, 0.f, HalfHeight + DamageNumberHeightOffset);

	// One number per hit series. Damage landing while a number is up adds to it, so a Burn's fifty ticks read as a
	// total that keeps climbing rather than fifty digits stacked into an unreadable pile. The total is carried even
	// before there is a label to write it on, because a status tick is worth a fraction of a point.
	DamageNumberTotal += Amount;
	DamageNumberSinceHit = 0.f;

	// A Burn tick is worth 0.3, so a fresh series waits until it is worth reading: a label spawned on the first tick
	// would pop up saying "0" and climb from there. The fraction is not lost, it sits in the total until it rounds up.
	if (!DamageNumberLabel && FMath::RoundToInt(DamageNumberTotal) < 1)
	{
		return;
	}

	// The total decides how hot the number reads: a graze stays the flat colour, a heavy hit goes red, and
	// everything between blends. One range, so two numbers on screen are comparable at a glance.
	const float Weight = FMath::Clamp(DamageNumberTotal / FMath::Max(1.f, DamageNumberHeavyAmount), 0.f, 1.f);
	const FLinearColor Tint = FMath::Lerp(DamageNumberColor, DamageNumberHeavyColor, Weight);
	const FString Text = FString::Printf(TEXT("%d"), FMath::RoundToInt(DamageNumberTotal));

	if (DamageNumberLabel)
	{
		// The same label, re-lettered and re-anchored: the string and the place change, the label does not, so an
		// amount landing mid-life neither blinks the number out and back in nor leaves it where the pawn used to be.
		DamageNumberLabel->SetLabel(FText::FromString(Text), Tint);
		DamageNumberLabel->SetAnchorLocation(DamageNumberOrigin);
		return;
	}

	// The Blueprint's own class first, the project setting second: a pawn with no override still shows a number.
	const TSubclassOf<UWorldLabelWidget> LabelClass = DamageNumberLabelClass.Get()
		? DamageNumberLabelClass
		: URecipeSettings::GetWorldLabelClass();

	DamageNumberAge = 0.f;
	DamageNumberLabel = UWorldLabelWidget::Spawn(World, LabelClass, DamageNumberOrigin, FText::FromString(Text), Tint);

	if (!DamageNumberLabel)
	{
		DamageNumberTotal = 0.f;
		UE_LOG(LogSandbox, Warning, TEXT("Damage number could not spawn: no world label class "
			"(Feedback > Damage Number Label Class, or Project Settings > Game > WishCraft Recipes > "
			"World Label Class)."));
		return;
	}

	// The pose the number appears at, written before the first frame so it does not flash up at full size.
	DamageNumberLabel->SetPose(DamageNumberAppearScale, 0.f, 1.f);
}

void UWishCraftDamageNumberComponent::UpdateDamageNumber(float DeltaSeconds)
{
	if (!DamageNumberLabel)
	{
		return;
	}

	DamageNumberSinceHit += DeltaSeconds;
	DamageNumberAge += DeltaSeconds;

	// Appear: the number pops up to full size, which is what makes it read as arriving rather than as being there.
	const float Appearance = FMath::Clamp(DamageNumberAge / FMath::Max(KINDA_SMALL_NUMBER, DamageNumberAppearSeconds),
		0.f, 1.f);
	float Scale = FMath::Lerp(DamageNumberAppearScale, 1.f, Appearance);
	float Tilt = 0.f;
	float Alpha = 1.f;

	// Settle: once nothing has landed for a moment, a slight grow and a tilt carry the eye off the pawn. The pose
	// holds through the fade, so the number leaves bigger and leaning rather than shrinking away.
	if (DamageNumberSinceHit >= DamageNumberSettleDelay)
	{
		const float Settle = FMath::Clamp(
			(DamageNumberSinceHit - DamageNumberSettleDelay) / FMath::Max(KINDA_SMALL_NUMBER, DamageNumberSettleSeconds),
			0.f, 1.f);

		Scale = FMath::Lerp(1.f, DamageNumberSettleScale, Settle);
		Tilt = DamageNumberSettleTilt * Settle;
	}

	// Fade last, timed from the last amount rather than from the birth: a long Burn keeps the same number up for as
	// long as it ticks. Both timings restart the moment another amount lands, in ShowDamage.
	if (DamageNumberSinceHit >= DamageNumberLifetime)
	{
		const float Fade = FMath::Clamp(
			(DamageNumberSinceHit - DamageNumberLifetime) / FMath::Max(KINDA_SMALL_NUMBER, DamageNumberFadeSeconds),
			0.f, 1.f);

		Alpha = 1.f - Fade;

		if (Fade >= 1.f)
		{
			DamageNumberLabel->RemoveFromParent();
			DamageNumberLabel = nullptr;
			DamageNumberTotal = 0.f;
			return;
		}
	}

	// The label owns how the words look, this owns when: a pop in, a lean once the amounts stop, then the fade. These
	// are literal now, so the tilt and the grow show at the angle and size written above.
	DamageNumberLabel->SetPose(Scale, Tilt, Alpha);
}
