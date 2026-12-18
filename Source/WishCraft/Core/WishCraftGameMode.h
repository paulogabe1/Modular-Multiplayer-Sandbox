// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "WishCraftGameMode.generated.h"

/** First-to-N kill loop for the rules sandbox. */
UCLASS(abstract)
class AWishCraftGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	
	AWishCraftGameMode();

	/** Rounds in the match. A player wins on a majority of them, not on all of them. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Match")
	int32 MaxRounds = 3;

	/** Seconds between a death and the respawn */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Match")
	float RespawnDelay = 2.f;

	/** Set once someone takes the majority; respawns stop */
	UPROPERTY(BlueprintReadOnly, Category="Match")
	bool bMatchOver = false;

	/** Server only: called by the character when its health reaches zero */
	void HandlePlayerDeath(APawn* DeadPawn, AActor* Killer);

	/** Server only: swaps the dead pawn for a fresh one at a PlayerStart */
	void RespawnPlayer(APlayerController* PlayerController);

	/** Server only: clears the tally and respawns everyone, so the same session plays another match */
	void RestartMatch();

protected:

	/**
	 * Pins GameStateClass before the engine spawns the GameState.
	 *
	 * BP_ThirdPersonGameMode sets GameStateClass explicitly, and a Blueprint property override beats
	 * a C++ constructor default. This override runs after the Blueprint has applied its values but
	 * before AGameModeBase reads the property to spawn the GameState, so it is the one place a
	 * Blueprint cannot override.
	 */
	virtual void PreInitializeComponents() override;

	virtual void BeginPlay() override;

	/** Places players on the PlayerStart farthest from the other players so they never share a corner. */
	virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;

	/** Timer callback wrapper so each pending respawn keeps its own handle */
	void HandleRespawn(APlayerController* PlayerController);
};
