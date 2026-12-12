// The local player's own readout: one pip per ability slot, one chip per status running on their pawn.
//
// Ticked, because a cooldown sweep and a status countdown are both continuous - a fraction has no event to
// hang off. Everything it reads is already replicated, so a client answers the same as the server: the
// loadout mirror on the controller, and the status list on the pawn.
#pragma once

#include "CoreMinimal.h"
#include "Abilities/RecipeTypes.h"
#include "Blueprint/UserWidget.h"
#include "WishCraftHUDWidget.generated.h"

class UBorder;
class UProgressBar;
class UTextBlock;
class UWidget;
class URulesetDataAsset;

/** One ability pip's widgets, resolved from the widget blueprint by name. */
USTRUCT()
struct FWishCraftHUDSlot
{
	GENERATED_BODY()

	/** The whole pip, collapsed while the loadout does not reach this index. */
	UPROPERTY()
	TObjectPtr<UWidget> Group = nullptr;

	UPROPERTY()
	TObjectPtr<UBorder> Frame = nullptr;

	UPROPERTY()
	TObjectPtr<UProgressBar> Bar = nullptr;

	UPROPERTY()
	TObjectPtr<UTextBlock> Cooldown = nullptr;

	UPROPERTY()
	TObjectPtr<UTextBlock> NameLabel = nullptr;

	/** The recipe this pip drew last Tick, so a kit that changed is a pip that visibly changes. */
	FAbilityRecipe Recipe;

	/** False until a recipe has been drawn here, so an empty pip never compares equal to another empty one. */
	bool bRecipeKnown = false;

	/** Seconds left of the swap animation. Zero once the pip has settled. */
	float SwapRemaining = 0.f;
};

/** One status chip's widgets. */
USTRUCT()
struct FWishCraftHUDStatus
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UBorder> Frame = nullptr;

	UPROPERTY()
	TObjectPtr<UTextBlock> Label = nullptr;
};

/**
 * What this player can cast, and what is currently being done to them.
 *
 * Deliberately a plain UUserWidget subclass rather than a Blueprint: the slot cooldown lives on the pawn's
 * URecipeAbilityComponent and the running statuses on its UStatusEffectComponent, and neither status call is
 * exposed to Blueprint. The widget blueprint holds only the look.
 */
UCLASS()
class UWishCraftHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Ability pips the widget tree holds. Must agree with the number of bound ability keys. */
	UPROPERTY(EditDefaultsOnly, Category = "HUD")
	int32 AbilitySlotCount = 3;

	/** Status chips the widget tree holds. A status beyond this many at once is not shown. */
	UPROPERTY(EditDefaultsOnly, Category = "HUD")
	int32 StatusChipCount = 4;

	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

protected:
	virtual void NativeOnInitialized() override;

	/** Resolves every widget the tick writes to, once, by name. */
	void CacheWidgets();

	void RefreshSlots(const URulesetDataAsset* Rules, float DeltaSeconds);
	void RefreshStatuses(const URulesetDataAsset* Rules);

	/** Signature colour of the element, or white when the ruleset has no row for it. */
	static FLinearColor ElementTint(EElement Element, const URulesetDataAsset* Rules);

	/** The colour a status is read as, taken from the first tag that says what it does. */
	static FLinearColor StatusTint(FName Template, const URulesetDataAsset* Rules);

	/** The phrase the ruleset names this recipe by, or a plain "FIRE SELF" when no row names it. */
	static FString AbilityName(const FAbilityRecipe& Recipe, const URulesetDataAsset* Rules);

	UPROPERTY()
	TArray<FWishCraftHUDSlot> Slots;

	UPROPERTY()
	TArray<FWishCraftHUDStatus> StatusChips;
};
