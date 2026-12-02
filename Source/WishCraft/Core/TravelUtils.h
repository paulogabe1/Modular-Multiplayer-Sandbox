// Map changes that keep connected players connected.
//
// OpenLevel only sets this world's pending travel URL, which a listen server then loads by itself: every client
// is dropped and left running an unconnected copy of the map. ServerTravel goes through the game mode, which
// tells each connected player where to go.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TravelUtils.generated.h"

class UWorld;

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

	/**
	 * The same travel, from a soft level reference.
	 *
	 * Soft on purpose: a hard UWorld pointer on a Blueprint class default keeps that map's world and
	 * package alive, and the editor then fails the next map load with "World Memory Leaks". The map URL
	 * only wants the asset name, which the soft path already holds, so nothing has to be loaded to read it.
	 */
	UFUNCTION(BlueprintCallable, Category = "WishCraft|Travel", meta = (WorldContext = "WorldContextObject"))
	static void ServerTravelToLevel(const UObject* WorldContextObject, TSoftObjectPtr<UWorld> Level);
};
