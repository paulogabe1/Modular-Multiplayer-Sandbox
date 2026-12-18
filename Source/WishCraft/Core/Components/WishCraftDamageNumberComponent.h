// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "WishCraftDamageNumberComponent.generated.h"

class UWorldLabelWidget;

/**
 * The floating damage total above a pawn: pops in on the first hit, tallies every amount that lands
 * while it is up, then settles and fades. Reads the health delta another component hands it, so it
 * owns no gameplay and sends nothing.
 */
UCLASS(ClassGroup = (WishCraft), meta = (BlueprintSpawnableComponent))
class UWishCraftDamageNumberComponent : public UActorComponent
{
	GENERATED_BODY()
	friend class AWishCraftCharacter;

public:
	UWishCraftDamageNumberComponent();

	/** Adds Amount to the live number, spawning one if none is up. */
	void ShowDamage(float Amount);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	FLinearColor DamageNumberColor = FLinearColor(1.f, 0.82f, 0.3f, 1.f);

	/** Colour the amount reaches once it is at or above DamageNumberHeavyAmount, so a big hit reads redder. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	FLinearColor DamageNumberHeavyColor = FLinearColor(0.85f, 0.05f, 0.02f, 1.f);

	/** The amount that fully reaches DamageNumberHeavyColor. Anything smaller leans on DamageNumberColor. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberHeavyAmount = 40.f;

	/** How far above the capsule's top the amount sits. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberHeightOffset = 30.f;

	/**
	 * Widget the amount is drawn with. Its SetPose is driven every Tick, which is what turns a spawned label into
	 * one that pops in, tilts and fades. Empty falls back to Project Settings > Game > WishCraft Recipes >
	 * World Label Class.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TSubclassOf<UWorldLabelWidget> DamageNumberLabelClass;

	/** Scale a fresh number appears at, growing to 1 over DamageNumberAppearSeconds. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberAppearScale = 0.65f;

	/** How long that grow takes. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberAppearSeconds = 0.12f;

	/** Seconds without a new amount before the number settles: a slight grow and a tilt. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberSettleDelay = 0.5f;

	/** How long the settle takes from there. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberSettleSeconds = 0.25f;

	/** What the settle grows the number to, as a multiple of full size. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberSettleScale = 1.15f;

	/** Degrees the settle tilts the number by. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberSettleTilt = 15.f;

	/** Seconds without a new amount before the number starts to fade. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberLifetime = 2.f;

	/** How long the fade takes. The number is gone when it ends. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberFadeSeconds = 0.2f;

	/** The label the amount is shown on, held from the first amount until the fade ends. */
	UPROPERTY(Transient)
	TObjectPtr<UWorldLabelWidget> DamageNumberLabel;

	/** Everything the live number has added up to. */
	float DamageNumberTotal = 0.f;

	/** Seconds since the last amount was added. Drives the settle and the fade. */
	float DamageNumberSinceHit = 0.f;

	/** Seconds the live number has been up, for the scale it appears with. */
	float DamageNumberAge = 0.f;

	/** Where the live number was born, pinned at the first amount so it does not follow the pawn. */
	FVector DamageNumberOrigin = FVector::ZeroVector;

	/** Pops a fresh number in, settles it once the amounts stop, and retires it when the fade ends. */
	void UpdateDamageNumber(float DeltaSeconds);
};
