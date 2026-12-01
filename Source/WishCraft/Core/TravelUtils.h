// Map changes that keep connected players connected.
//
// OpenLevel only sets this world's pending travel URL, which a listen server then loads by itself: every client
// is dropped and left running an unconnected copy of the map. ServerTravel goes through the game mode, which
// tells each connected player where to go.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TravelUtils.generated.h"

UCLASS()
class UTravelStatics : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Moves an authoritative world to MapName, taking its connected players with it.
	 *
	 * Does nothing on a client, so it is safe to call from logic that runs in every world.
	 */
	UFUNCTION(BlueprintCallable, Category = "WishCraft|Travel", meta = (WorldContext = "WorldContextObject"))
	static void ServerTravelTo(const UObject* WorldContextObject, FName MapName);
};
