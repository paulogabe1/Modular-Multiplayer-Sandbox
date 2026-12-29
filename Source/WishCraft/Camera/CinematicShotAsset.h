#pragma once

#include "CoreMinimal.h"
#include "Camera/CinematicCameraTypes.h"
#include "Engine/DataAsset.h"
#include "CinematicShotAsset.generated.h"

/**
 * Legacy single-shot data asset. Cinematic shots now live in UCinematicShotLibrary, linked from the
 * shared camera Blueprint's CinematicShots property.
 */
UCLASS(BlueprintType)
class UCinematicShotAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic")
	FCinematicShotDefinition Shot;
};
