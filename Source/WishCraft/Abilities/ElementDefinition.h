// What an element means: its default status, how it recolours a shared VFX system, and its sound.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Abilities/RecipeTypes.h"
#include "ElementDefinition.generated.h"

class USoundBase;

/**
 * One element's data. A DataAsset is never replicated, so a TMap is safe here - do not copy this struct
 * into anything that travels over the wire.
 */
UCLASS(BlueprintType)
class UElementDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Identity. Must agree with this asset's key in URulesetDataAsset::Elements. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Element")
	EElement Element = EElement::None;

	/** The UStatusTemplate this element applies on hit. NAME_None means the element applies no status. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Element")
	FName DefaultStatus = NAME_None;

	/** Scales the delivery's base damage. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Element")
	float DamageMultiplier = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VFX")
	FLinearColor Color = FLinearColor::White;

	/** The Niagara user parameter the colour drives, so one shared system recolours per element. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VFX")
	FName ColorParameter = TEXT("ElementColor");

	/** Other scalar user parameters, e.g. spawn count or scale. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "VFX")
	TMap<FName, float> ScalarOverrides;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	TObjectPtr<USoundBase> CastSound;

	/** Section 5.7 element interactions. Carried but unpopulated: interactions are post-prototype. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Element")
	TArray<FName> InteractionTags;

	/** Used in validation messages. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Element")
	FText DisplayName;
};
