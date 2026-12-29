#pragma once

#include "CoreMinimal.h"
#include "Camera/CinematicCameraTypes.h"
#include "Engine/DataAsset.h"
#include "CinematicShotLibrary.generated.h"

/**
 * One shared array of every authored cinematic shot.
 * Assigned to CinematicShots on the shared camera Blueprint so shots are discoverable without folder scans.
 */
UCLASS(BlueprintType)
class UCinematicShotLibrary : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cinematic")
	TArray<FCinematicShotDefinition> Shots;
};
