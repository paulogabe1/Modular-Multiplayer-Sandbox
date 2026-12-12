// A string shown at a point in the world, drawn by Slate instead of painted into a texture.
//
// The old text path painted glyphs into a render target and put that on a Niagara sprite. The atlas was a fixed
// canvas with the line laid out into a ninth of its height, so the sampler minified a mostly empty texture and the
// words went soft however large the target got. A widget has no texture and no mip chain: Slate rasterises the text
// at whatever size the screen gives it, so it stays sharp at any camera distance, and the pose is a render
// transform whose scale and angle are exactly the numbers set.
//
// One class serves a damage number, an ability name and a typed message: SetLabel writes the content, SetPose is
// what the damage number's timeline drives every tick, and Spawn places the label and can retire it by itself.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Engine/EngineTypes.h"
#include "WorldLabelWidget.generated.h"

class UTextBlock;

UCLASS()
class UWorldLabelWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/**
	 * Creates LabelClass for the local player and pins it to WorldLocation, where it stays as the camera moves.
	 *
	 * Seconds above zero retires the label after that long. Zero leaves it up for the caller to remove, which is
	 * what a damage number wants because its own timeline decides when the number is over.
	 *
	 * FadeSeconds above zero dims the label over the last stretch of that lifetime, so it leaves by going faint
	 * rather than by disappearing between two frames. Zero removes it at full opacity.
	 *
	 * Null when the class is unset, or when this machine has no local controller to project against: a label is
	 * something a screen shows, so a dedicated machine places none.
	 */
	static UWorldLabelWidget* Spawn(UWorld* World, TSubclassOf<UWorldLabelWidget> LabelClass,
		const FVector& WorldLocation, const FText& Text, const FLinearColor& Color, float Seconds = 0.f,
		float FadeSeconds = 0.f);

	/** Replaces the string and its colour. Every change goes through here rather than through a property. */
	void SetLabel(const FText& InText, const FLinearColor& InColor);

	/**
	 * Moves the label to a new world point. A damage number that keeps growing uses this: a pawn knocked back
	 * between two hits would otherwise leave its running total hanging where the first hit landed.
	 */
	void SetAnchorLocation(const FVector& WorldLocation);

	/**
	 * Uniform scale, tilt in degrees and opacity of the text. The damage number's timeline drives these every tick,
	 * which is what turns a label into one that pops in, leans and fades out. The fade above multiplies the opacity
	 * rather than overwriting it, so a pose written mid-fade cannot bring the label back.
	 */
	void SetPose(float Scale, float TiltDegrees, float Opacity);

	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

protected:
	/** The lifetime ran out: the label removes itself. */
	void Expire();

	/** Re-projects the anchor, so the label holds still in the world while the camera moves. */
	void UpdateScreenPosition();

	/** Where the label belongs in the world. Fixed at spawn: the number does not follow the pawn that was hit. */
	UPROPERTY(Transient)
	FVector AnchorLocation = FVector::ZeroVector;

	/** Set when a lifetime was asked for, so the label retires itself instead of waiting to be removed. */
	FTimerHandle ExpireTimer;

	/** How long the label lives in total, and how much of that tail it spends fading. Zero means the caller decides. */
	float LifetimeSeconds = 0.f;
	float FadeOutSeconds = 0.f;

	/** Time since spawn, which is what the fade is measured against. */
	float ElapsedSeconds = 0.f;

	/** Opacity the caller last asked for through SetPose, kept so the fade dims it instead of replacing it. */
	float PoseOpacity = 1.f;

	/** Current fade multiplier: one until the last FadeOutSeconds of the lifetime, zero at the end of it. */
	float FadeAlpha = 1.f;

	/** The text this label draws. Named in the widget blueprint, which is also where the font and size are authored. */
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> LabelText;
};
