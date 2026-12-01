// Starts the local composition service when a loading screen asks it to, and stops it when the game ends.
//
// Editor only. A packaged build cannot start a Python service, so it talks to whatever RecipeServiceURL points at
// and falls back to the phrase book when nothing is there.
#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "RecipeServiceSubsystem.generated.h"

/** Fires when a start attempt resolves: true once the service answered, false when it gave up. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnRecipeServiceStateChanged, bool, bReady);

UCLASS()
class URecipeServiceSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/**
	 * Starts the service when nothing answers RecipeServiceURL. Returns immediately: the model takes seconds to
	 * load its checkpoint, so listen to OnServiceStateChanged instead of waiting on this call.
	 */
	UFUNCTION(BlueprintCallable, Category = "Recipes")
	void StartService();

	/** Stops a service this game started. One that was already running belongs to whoever started it and is left
	 * alone. */
	UFUNCTION(BlueprintCallable, Category = "Recipes")
	void StopService();

	/** True once the service answered its health probe. False means a rule the phrase book cannot name falls back
	 * to the keyword parser. */
	UFUNCTION(BlueprintPure, Category = "Recipes")
	bool IsServiceReady() const { return bServiceReady; }

	/** Broadcast when a start attempt resolves, so a loading screen can end on the answer rather than poll. */
	UPROPERTY(BlueprintAssignable, Category = "Recipes")
	FOnRecipeServiceStateChanged OnServiceStateChanged;

private:
	void QueryHealth();
	void HandleHealthResponse(bool bAnswered);
	void LaunchService();
	bool PollStartup(float DeltaSeconds);
	void ShutdownService();

	FString HealthURL;
	FTSTicker::FDelegateHandle PollHandle;
	float SecondsWaited = 0.f;
	bool bServiceReady = false;
	bool bHealthInFlight = false;
	bool bLaunchAttempted = false;
	bool bStartRequested = false;
};
