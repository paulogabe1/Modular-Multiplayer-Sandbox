#include "Core/TravelUtils.h"

#include "Engine/Engine.h"
#include "Engine/World.h"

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
