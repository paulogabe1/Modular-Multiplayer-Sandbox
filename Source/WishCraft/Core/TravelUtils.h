// Map changes that keep connected players connected.
//
// OpenLevel only sets this world's pending travel URL, which a listen server then loads by itself: every client
// is dropped and left running an unconnected copy of the map. ServerTravel goes through the game mode, which
// tells each connected player where to go.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TravelUtils.generated.h"

class APlayerController;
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

	/**
	 * Opens MapName as a listen server, taking any connected player along, so other machines can join it.
	 *
	 * ServerTravel on its own loads the map locally and leaves the world standalone: nothing is listening and
	 * nobody can join. The "listen" URL option is what makes the new world NM_ListenServer, and Port is the
	 * port its net driver binds (7777 is the engine's own default, so that value needs no URL option).
	 *
	 * Returns false, with OutError, on a client, with no map named, or with no world to travel.
	 */
	UFUNCTION(BlueprintCallable, Category = "WishCraft|Travel", meta = (WorldContext = "WorldContextObject"))
	static bool HostMap(const UObject* WorldContextObject, FName MapName, FString& OutError, int32 Port = 7777);

	/** HostMap, from a soft level reference. Soft for the same reason ServerTravelToLevel is. */
	UFUNCTION(BlueprintCallable, Category = "WishCraft|Travel", meta = (WorldContext = "WorldContextObject"))
	static bool HostMapFromLevel(const UObject* WorldContextObject, TSoftObjectPtr<UWorld> Level, FString& OutError, int32 Port = 7777);

	/**
	 * Points a local player at a listen server and travels there.
	 *
	 * Address is whatever the host read out: an IP, a machine name, or a Tailscale or ZeroTier name. Port is
	 * appended only when the address does not already carry one, so "192.168.1.20", "192.168.1.20:7778"
	 * and "wishcraft-host.ts.net" all work as typed.
	 *
	 * Returns false, with OutError, when there is no controller or the address is empty.
	 */
	UFUNCTION(BlueprintCallable, Category = "WishCraft|Travel")
	static bool JoinServer(APlayerController* PlayerController, const FString& Address, FString& OutError, int32 Port = 7777);
};
