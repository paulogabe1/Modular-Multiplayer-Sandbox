// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/WorldLabelWidget.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"

UWorldLabelWidget* UWorldLabelWidget::Spawn(UWorld* World, TSubclassOf<UWorldLabelWidget> LabelClass,
	const FVector& WorldLocation, const FText& Text, const FLinearColor& Color, float Seconds, float FadeSeconds)
{
	if (!World || !LabelClass)
	{
		return nullptr;
	}

	// Whose screen this label belongs on. A dedicated machine has no local controller and so shows no labels.
	APlayerController* Player = World->GetFirstPlayerController();
	if (!Player || !Player->IsLocalController())
	{
		return nullptr;
	}

	UWorldLabelWidget* Label = CreateWidget<UWorldLabelWidget>(Player, LabelClass);
	if (!Label)
	{
		return nullptr;
	}

	// Not focusable and not hit-testable: a label sits over the game and must never take a click from it.
	Label->SetVisibility(ESlateVisibility::HitTestInvisible);
	Label->AnchorLocation = WorldLocation;
	Label->AddToViewport();

	// The alignment belongs to the viewport slot, which exists only once the widget is in the viewport. Centred, so
	// the anchor is the middle of the words rather than their top-left corner.
	Label->SetAlignmentInViewport(FVector2D(0.5f, 0.5f));
	Label->SetLabel(Text, Color);

	// Stored rather than handed to a timer: the widget dims itself against these in its own tick. A fade asked for
	// without a lifetime has nothing to end at, so it is dropped.
	Label->LifetimeSeconds = Seconds;
	Label->FadeOutSeconds = FMath::Clamp(FadeSeconds, 0.f, Seconds);

	// Placed before the first frame is drawn, so the label never shows at the viewport origin and then jumps.
	Label->UpdateScreenPosition();

	if (Seconds > 0.f)
	{
		World->GetTimerManager().SetTimer(Label->ExpireTimer, Label, &UWorldLabelWidget::Expire, Seconds, false);
	}

	return Label;
}

void UWorldLabelWidget::SetLabel(const FText& InText, const FLinearColor& InColor)
{
	if (!LabelText)
	{
		return;
	}

	LabelText->SetText(InText);
	LabelText->SetColorAndOpacity(FSlateColor(InColor));
}

void UWorldLabelWidget::SetAnchorLocation(const FVector& WorldLocation)
{
	AnchorLocation = WorldLocation;

	// Projected at once rather than left to the next tick, so the number sits over the head it belongs to on the
	// frame its value changes instead of lagging a frame behind the hit.
	UpdateScreenPosition();
}

void UWorldLabelWidget::SetPose(float Scale, float TiltDegrees, float Opacity)
{
	if (!LabelText)
	{
		return;
	}

	// The pivot is the text's own centre, so a grow happens around the anchor instead of sliding the number away
	// from it, and the tilt leans the same words the fade then takes away.
	LabelText->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	LabelText->SetRenderScale(FVector2D(Scale, Scale));
	LabelText->SetRenderTransformAngle(TiltDegrees);

	// Recorded rather than applied on its own, so a pose written while the label is fading does not undo the fade.
	PoseOpacity = FMath::Clamp(Opacity, 0.f, 1.f);
	LabelText->SetRenderOpacity(PoseOpacity * FadeAlpha);
}

void UWorldLabelWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	UpdateScreenPosition();

	// A label with a fade spends the last FadeOutSeconds of its life dimming, so the expire timer takes away words that
	// are already at zero opacity instead of cutting them off mid-sentence. A label with no fade keeps the opacity its
	// caller set.
	if (LifetimeSeconds > 0.f && FadeOutSeconds > 0.f)
	{
		ElapsedSeconds += InDeltaTime;

		FadeAlpha = FMath::Clamp((LifetimeSeconds - ElapsedSeconds) / FadeOutSeconds, 0.f, 1.f);

		if (LabelText)
		{
			LabelText->SetRenderOpacity(PoseOpacity * FadeAlpha);
		}
	}
}

void UWorldLabelWidget::UpdateScreenPosition()
{
	APlayerController* Player = GetOwningPlayer();
	if (!Player)
	{
		return;
	}

	FVector2D ScreenPosition = FVector2D::ZeroVector;

	// Projected through the viewport-aware helper rather than the raw projection: it returns the point already in
	// the units the viewport slot is positioned in, so DPI scaling is applied once instead of twice.
	if (!UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Player, AnchorLocation, ScreenPosition, false))
	{
		// Behind the camera. Hidden rather than pinned to the edge of the screen, which would read as a label
		// belonging to something the player cannot see.
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	SetVisibility(ESlateVisibility::HitTestInvisible);
	SetPositionInViewport(ScreenPosition, /*bRemoveDPIScale*/ false);
}

void UWorldLabelWidget::Expire()
{
	RemoveFromParent();
}
