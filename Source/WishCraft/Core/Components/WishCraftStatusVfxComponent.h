// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Abilities/RecipeTypes.h"
#include "WishCraftStatusVfxComponent.generated.h"

class UNiagaraComponent;

/**
 * The effects a pawn wears because of statuses: the absorb shell while a shield holds, and one worn
 * component per running status (plus its ground ring when it covers a radius). Polled from replicated
 * status state, so it runs identically on the server and on every client without sending anything.
 */
UCLASS(ClassGroup = (WishCraft), meta = (BlueprintSpawnableComponent))
class UWishCraftStatusVfxComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UWishCraftStatusVfxComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	/** The pawn's lowest point: the capsule origin is the middle of the body, so the floor is half a height below it. */
	FVector ShieldFeetOffset() const;

	/** Keeps the shield aura in step with the absorb pools. Absorb is replicated state, not an event. */
	void UpdateShieldAura();

	/** Wears one effect per running status. Polled from replicated status state for the same reason the shield is. */
	void UpdateStatusVfx();

	/**
	 * The absorb aura, created on demand and retired when the last pool drains. Held here rather than spawned
	 * per cast because a shield outlives the cast.
	 */
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> ShieldAura;

	/** Tint currently pushed to ShieldAura, so an unchanged colour is not written every Tick. */
	FLinearColor LastShieldTint = FLinearColor(0.f, 0.f, 0.f, 0.f);

	/** Element ShieldAura was last painted with, so a recast repaints and an idle Tick does not. */
	EElement LastShieldElement = EElement::None;

	/** Whether the last shield poll saw a live pool, so raising one plays its sound exactly once. */
	bool bShieldWasUp = false;

	/**
	 * One worn component per running status, by template name. Held by name rather than spawned once per tick,
	 * because a looping system restarted every Tick reads as an effect that never stops.
	 */
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UNiagaraComponent>> StatusVfx;

	/** The same, for the ground ring a status draws when it covers a radius. */
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UNiagaraComponent>> StatusRadiusVfx;
};
