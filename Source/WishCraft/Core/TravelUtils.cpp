#include "Core/TravelUtils.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

namespace
{
	constexpr int32 WishCraftDefaultPort = 7777;

	UWorld* GetWorldForTravel(const UObject* WorldContextObject)
	{
		return WorldContextObject
			? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull)
			: nullptr;
	}
}

void UTravelStatics::ServerTravelTo(const UObject* WorldContextObject, FName MapName)
{
	UWorld* World = WorldContextObject
		? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull)
		: nullptr;

	if (!World || MapName.IsNone() || World->GetNetMode() == NM_Client)
	{
		return;
	}

	// Relative, so every client merges the map into its own URL and keeps the address it is connected to.
	World->ServerTravel(MapName.ToString(), /*bAbsolute=*/false);
}

void UTravelStatics::ServerTravelToLevel(const UObject* WorldContextObject, TSoftObjectPtr<UWorld> Level)
{
	const FString MapName = Level.ToSoftObjectPath().GetAssetName();

	if (MapName.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("ServerTravelToLevel: no level set, staying put."));
		return;
	}

	ServerTravelTo(WorldContextObject, FName(*MapName));
}

bool UTravelStatics::HostMap(const UObject* WorldContextObject, FName MapName, FString& OutError, int32 Port)
{
	UWorld* World = GetWorldForTravel(WorldContextObject);

	if (!World)
	{
		OutError = TEXT("There is no world to host from.");
		return false;
	}

	if (MapName.IsNone())
	{
		OutError = TEXT("No arena level is set, so there is nothing to host.");
		return false;
	}

	if (World->GetNetMode() == NM_Client)
	{
		OutError = TEXT("Only the host machine can start a match.");
		return false;
	}

	const int32 ListenPort = Port > 0 ? Port : WishCraftDefaultPort;

	FString TravelURL = MapName.ToString();
	TravelURL += TEXT("?listen");

	// 7777 is the net driver's own default, so only a deliberate port needs to be on the URL.
	if (ListenPort != WishCraftDefaultPort)
	{
		TravelURL += FString::Printf(TEXT("?Port=%d"), ListenPort);
	}

	UE_LOG(LogTemp, Log, TEXT("HostMap: opening %s so other machines can join."), *TravelURL);

	// Relative, for the same reason ServerTravelTo is: every client merges the map into its own URL.
	World->ServerTravel(TravelURL, /*bAbsolute=*/false);
	return true;
}

bool UTravelStatics::HostMapFromLevel(const UObject* WorldContextObject, TSoftObjectPtr<UWorld> Level, FString& OutError, int32 Port)
{
	const FString MapName = Level.ToSoftObjectPath().GetAssetName();

	if (MapName.IsEmpty())
	{
		OutError = TEXT("No arena level is set, so there is nothing to host.");
		return false;
	}

	return HostMap(WorldContextObject, FName(*MapName), OutError, Port);
}

bool UTravelStatics::JoinServer(APlayerController* PlayerController, const FString& Address, FString& OutError, int32 Port)
{
	if (!PlayerController)
	{
		OutError = TEXT("There is no player to join with.");
		return false;
	}

	FString HostAddress = Address.TrimStartAndEnd();

	if (HostAddress.IsEmpty())
	{
		OutError = TEXT("Type the host's address, for example 192.168.1.20.");
		return false;
	}

	// An address typed with a port keeps it; one without gets the default appended.
	if (!HostAddress.Contains(TEXT(":")))
	{
		HostAddress += FString::Printf(TEXT(":%d"), Port > 0 ? Port : WishCraftDefaultPort);
	}

	UE_LOG(LogTemp, Log, TEXT("JoinServer: connecting to %s."), *HostAddress);

	PlayerController->ClientTravel(HostAddress, TRAVEL_Absolute);
	return true;
}
