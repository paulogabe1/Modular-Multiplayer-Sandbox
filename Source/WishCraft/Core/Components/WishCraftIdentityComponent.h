// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "WishCraftIdentityComponent.generated.h"

/**
 * A pawn's identity and visibility: the colour that names its player, invisibility, and hiding the body
 * while a visibility status has faded it out.
 */
UCLASS(ClassGroup = (WishCraft), meta = (BlueprintSpawnableComponent))
class UWishCraftIdentityComponent : public UActorComponent
{
	GENERATED_BODY()
	friend class AWishCraftCharacter;

public:
	UWishCraftIdentityComponent();

	/** Vector parameter the body's materials recolour themselves with. The mannequin's own is "Paint Tint". */
	UPROPERTY(EditDefaultsOnly, Category = "Readability")
	FName PlayerTintParameter = TEXT("Paint Tint");

	/**
	 * Body colours, picked by roster position so every screen agrees on which body is which player. Wrapped by
	 * modulo, so a third player reuses the first colour. Empty leaves the body untinted and the score card white.
	 */
	UPROPERTY(EditAnywhere, Category = "Readability")
	TArray<FLinearColor> PlayerTintColors;

	/** This player's body colour, by roster position: what the body is painted with and the score card draws. */
	UFUNCTION(BlueprintPure, Category = "Readability")
	FLinearColor GetPlayerTint() const;

	/** Server only: replicates so every machine hides the same avatar. */
	UFUNCTION(BlueprintCallable, Category = "Ability")
	void SetInvisible(bool bNewInvisible);

	/** True while the invisibility ability is running, on the server and on every client. */
	UFUNCTION(BlueprintPure, Category = "Ability")
	bool IsInvisible() const { return bInvisible; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	void OnRep_Invisible();

	void ApplyInvisibleVisual();

	/**
	 * Tints this player's body with the colour the score card names them in. Retried every Tick until the
	 * roster knows which player this is: a client's remote pawn has no PlayerState on its first frames, and
	 * the roster order is what stops the two bodies swapping colours between screens.
	 */
	void ApplyPlayerIdentity();

	/** Replicated so every client hides the correct avatar, not only the one it owns. */
	UPROPERTY(ReplicatedUsing = OnRep_Invisible, BlueprintReadOnly, Category = "Ability")
	bool bInvisible = false;

	/** Set once the tint is up, so the per-frame retry stops looking. */
	bool bIdentityApplied = false;
};
