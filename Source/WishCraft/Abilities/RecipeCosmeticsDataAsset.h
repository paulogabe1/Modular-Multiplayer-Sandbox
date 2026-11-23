// What each delivery looks like, and how an element recolours it.
//
// One Niagara system per delivery, never one per element. The element supplies a colour through the
// system's user parameter, so adding an element is a row in a data asset rather than a system per
// combination - four deliveries across three elements would otherwise be twelve systems doing the same
// job. The systems live here rather than on the ruleset because this is the VFX side of authoring: the
// ruleset decides what is legal, this decides what it looks like.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Abilities/RecipeTypes.h"
#include "RecipeCosmeticsDataAsset.generated.h"

class UNiagaraSystem;

UCLASS(BlueprintType)
class URecipeCosmeticsDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/**
	 * The shared cast effect for each delivery. An absent row means that delivery plays nothing, which is
	 * how an unimplemented delivery stays silent instead of borrowing another one's look.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	TMap<EDelivery, TObjectPtr<UNiagaraSystem>> DeliveryEffects;

	/**
	 * Used when the recipe's element has no ruleset row, so a misconfigured element is visible rather than
	 * invisible. An element that names no colour at all is the one failure a player would blame on the game.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	FLinearColor FallbackColor = FLinearColor::White;

	/** The user parameter to drive when the element names none. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cosmetics")
	FName FallbackColorParameter = TEXT("ElementColor");

	/** Null when this delivery has no row. */
	UNiagaraSystem* FindEffect(EDelivery Delivery) const;
};
