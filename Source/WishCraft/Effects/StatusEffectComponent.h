// The state a recipe's effects leave on a pawn: statuses, shields, stat modifiers and visibility.
//
// Deliberately pure state plus timers: it applies nothing except the children of its own statuses, which are
// guaranteed non-Status because a status inside a status is banned. That keeps it testable without a world
// and the effect logic in one place, URecipeEffectRunner.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Data/RecipeDefinitions.h"
#include "StatusEffectComponent.generated.h"

class UStatusTemplate;
class UHealthComponent;

/** Broadcast on the server each time a status reaches a tick. */
DECLARE_MULTICAST_DELEGATE_OneParam(FOnStatusTicked, FName /*Template*/);

/** One status running on a pawn. Children are copied from the template so a later data edit cannot
 *  change a status already in flight. */
USTRUCT()
struct FActiveStatus
{
	GENERATED_BODY()

	UPROPERTY()
	FName Template = NAME_None;

	UPROPERTY()
	float Remaining = 0.f;

	/** 0 means this status does not tick. */
	UPROPERTY()
	float TickInterval = 0.f;

	UPROPERTY()
	float TimeToNextTick = 0.f;

	UPROPERTY()
	TArray<FStatusChildEffect> Children;

	/** Who applied it, so a tick's damage is attributed rather than anonymous. */
	UPROPERTY()
	TObjectPtr<AActor> Source = nullptr;
};

/** One shield soaking damage before health. Consumed oldest first. */
USTRUCT()
struct FAbsorbPool
{
	GENERATED_BODY()

	UPROPERTY()
	float Remaining = 0.f;

	/** Seconds left. Ignored when bTimed is false. */
	UPROPERTY()
	float RemainingSeconds = 0.f;

	UPROPERTY()
	bool bTimed = false;

	/** What this shield paints with. Opaque zero alpha means the source carried no element, which lets
	 *  the caller fall back to its own colour instead of showing black. */
	UPROPERTY()
	FLinearColor Color = FLinearColor(0.f, 0.f, 0.f, 0.f);

	/** The element that laid this shield down. None means the source carried none, so the wearer shows
	 *  whatever the effect was authored with rather than being repainted with element data. */
	UPROPERTY()
	EElement Element = EElement::None;
};

/** One movement multiplier contributed by one source. */
USTRUCT()
struct FStatModifier
{
	GENERATED_BODY()

	/** A status template name for a status's child, or None for a top-level SpeedChange effect. */
	UPROPERTY()
	FName SourceId = NAME_None;

	UPROPERTY()
	float Multiplier = 1.f;

	UPROPERTY()
	float RemainingSeconds = 0.f;

	UPROPERTY()
	bool bTimed = false;
};

/**
 * Everything a recipe leaves behind on a pawn.
 *
 * Absorb, visibility and modifiers live here alongside statuses because all four persist over time and have
 * to be undone. Instant effects (Damage, Impulse) never persist and are handled by URecipeEffectRunner.
 */
UCLASS(ClassGroup = (Abilities), meta = (BlueprintSpawnableComponent))
class UStatusEffectComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UStatusEffectComponent();

	/** Server only. Adds the status, or refreshes the duration of one already running. */
	void ApplyStatus(const UStatusTemplate& Template, AActor* Source);

	/** Server only. Adds a shield. A non-positive duration means it lasts until consumed. */
	void ApplyAbsorb(float Amount, float Seconds,
		FLinearColor Color = FLinearColor(0.f, 0.f, 0.f, 0.f), EElement Element = EElement::None);

	/** Consumes shields oldest first and returns the damage still looking for health. */
	float ConsumeAbsorb(float Incoming);

	/** Server only. Replaces any modifier with the same id, so a refreshed status cannot stack with itself. */
	void AddStatModifier(FName SourceId, float Multiplier, float Seconds);

	void RemoveStatModifier(FName SourceId);

	/** Server only. Alpha 0 hides the pawn; restored to 1 when the timer runs out. */
	void SetVisibilityAlpha(float Alpha, float Seconds);

	/** Product of every active modifier. 1 when nothing is modifying speed. */
	float GetSpeedMultiplier() const;

	float GetVisibilityAlpha() const { return VisibilityAlpha; }

	float GetAbsorbRemaining() const;

	/** Colour of the newest shield, or zero alpha when no shield carried one. */
	FLinearColor GetShieldColor() const;

	/** Element of the newest shield, or None when no shield is up. Same newest-wins rule as the colour. */
	EElement GetShieldElement() const;

	bool HasStatus(FName Template) const;

	float GetStatusRemaining(FName Template) const;

	/**
	 * Names of every status running now, so a viewer can wear one effect per status. Read from replicated state,
	 * not from a broadcast, which is what lets it answer on the server and on every client alike.
	 */
	void GetActiveStatusNames(TArray<FName>& OutNames) const;

	int32 GetStatusCount() const { return Statuses.Num(); }

	/**
	 * Server only by contract, but not guarded here: guard the caller. TickComponent is the guarded caller,
	 * and keeping this unguarded is what lets the automation tests drive it without a world.
	 */
	void AdvanceTime(float DeltaSeconds);

	/** Fires on the server only, and only when the owner has authority. */
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Server-side notification that a status ticked. The owner uses it for feedback. */
	FOnStatusTicked OnStatusTicked;

protected:
	UPROPERTY(Replicated)
	TArray<FActiveStatus> Statuses;

	UPROPERTY(Replicated)
	TArray<FAbsorbPool> AbsorbPools;

	UPROPERTY(Replicated)
	TArray<FStatModifier> StatModifiers;

	UPROPERTY(Replicated)
	float VisibilityAlpha = 1.f;

	float VisibilityRemaining = 0.f;

	bool bVisibilityTimed = false;
};
