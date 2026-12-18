// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameStateBase.h"
#include "Abilities/RecipeTypes.h"
#include "WishCraftGameState.generated.h"

class APlayerState;
class APawn;
class UAudioComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMatchStateChanged);

/** One player's kills in the current match. */
USTRUCT(BlueprintType)
struct FMatchScore
{
	GENERATED_BODY()

	/**
	 * The PlayerState, not the controller: a PlayerController is only relevant to its own owner, so a client
	 * would never resolve anyone else's and the opponent's name would arrive empty.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Match")
	TObjectPtr<APlayerState> Player = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Match")
	int32 Kills = 0;
};

/**
 *  Replicated home of the match-wide ruleset.
 *
 *  The GameMode exists on the server only, so it cannot own state the clients need. The GameState
 *  replicates to every client, which makes it the correct single owner of "the rules of this match".
 *  Each player's loadout manager keeps only a local mirror, refreshed whenever this array changes.
 */
UCLASS()
class AWishCraftGameState : public AGameStateBase
{
	GENERATED_BODY()

public:

	AWishCraftGameState();

	/**
	 * The recipes that make up this match's rules, already clamped and validated.
	 * Index is the ability slot: index 0 is the first ability key. */
	UPROPERTY(ReplicatedUsing = OnRep_Ruleset, BlueprintReadOnly, Category = "Rules")
	TArray<FAbilityRecipe> Ruleset;

	/**
	 * True once a ruleset has been published, even an empty one.
	 *
	 * Ruleset alone cannot say this: "no abilities" and "the match has not decided yet" are the same empty array.
	 * Replicated so a player who joins or respawns after the kit was cleared keeps an empty kit instead of falling
	 * back to the seed recipe their pawn was born with.
	 */
	UPROPERTY(ReplicatedUsing = OnRep_RulesetPublished, BlueprintReadOnly, Category = "Rules")
	bool bRulesetPublished = false;

	/** Kill tally for the match. Owned here for the same reason as the ruleset: the GameMode cannot reach a client. */
	UPROPERTY(ReplicatedUsing = OnRep_MatchState, BlueprintReadOnly, Category = "Match")
	TArray<FMatchScore> Scores;

	/** Rounds in the match, replicated so a client can show the length rather than only the final result. */
	UPROPERTY(ReplicatedUsing = OnRep_MatchState, BlueprintReadOnly, Category = "Match")
	int32 MaxRounds = 3;

	UPROPERTY(ReplicatedUsing = OnRep_MatchState, BlueprintReadOnly, Category = "Match")
	bool bMatchOver = false;

	/** Set together with bMatchOver; null while the match is running. */
	UPROPERTY(ReplicatedUsing = OnRep_MatchState, BlueprintReadOnly, Category = "Match")
	TObjectPtr<APlayerState> MatchWinner = nullptr;

	/** Fires on every machine whenever the tally or the match state changes. */
	UPROPERTY(BlueprintAssignable, Category = "Match")
	FMatchStateChanged OnMatchStateChanged;

	/** Server only: credits Killer with one kill. Returns true when that kill ended the match. */
	bool ServerRecordKill(APlayerState* Killer);

	/** Server only: sets the round count and clears the tally for a fresh match. */
	void ServerResetScores(int32 InMaxRounds);

	/** The win point: one past half of the match, so 3 rounds are won at 2 and 10 at 6. */
	UFUNCTION(BlueprintPure, Category = "Match")
	int32 GetRoundsToWin() const;

	/** Kills credited to Player; 0 when they have not scored yet. */
	UFUNCTION(BlueprintPure, Category = "Match")
	int32 GetKills(APlayerState* Player) const;

	/** Index of Player in the ordered roster, INDEX_NONE when they are not in it. The inverse of GetPlayerLabel. */
	int32 IndexOfPlayer(const APlayerState* Player) const;

	/** "Player 1" for the player at Index. Positional, so both screens number the players the same way. */
	UFUNCTION(BlueprintPure, Category = "Match")
	FText GetPlayerLabel(int32 Index) const;

	/**
	 * The colour that names the player at Index, read from that player's own pawn so it is the same palette the body
	 * is painted with. White while nobody is at that index or their pawn has not spawned yet.
	 */
	UFUNCTION(BlueprintPure, Category = "Match")
	FLinearColor GetPlayerColor(int32 Index) const;

	/** The device name behind that label, drawn smaller under it. Empty when nobody is at that index. */
	UFUNCTION(BlueprintPure, Category = "Match")
	FText GetPlayerDeviceName(int32 Index) const;

	/** "Player 1   2" or "2   Player 2": label and kills, the score always on the divider's side. */
	UFUNCTION(BlueprintPure, Category = "Match")
	FText GetPlayerScoreText(int32 Index) const;

	/** The whole tally on one line, zeros included: "Player 1   2   |   2   Player 2". */
	UFUNCTION(BlueprintPure, Category = "Match")
	FText GetScoreText() const;

	/** Empty while the match runs, "MATCH OVER  -  Player 2 wins" once it is over. */
	UFUNCTION(BlueprintPure, Category = "Match")
	FText GetResultText() const;

	/** One row of the end screen: same format as GetPlayerScoreText, empty when there is no player. */
	UFUNCTION(BlueprintPure, Category = "Match")
	FText GetScoreLine(int32 Index) const;

	/** "Player 2 wins", empty while the match runs. */
	UFUNCTION(BlueprintPure, Category = "Match")
	FText GetWinnerText() const;

	/** Server only: replaces the ruleset and re-derives every player's abilities from it. */
	void ServerSetRuleset(const TArray<FAbilityRecipe>& InRecipes);

	/** Re-derives every player's ability components from the current ruleset. */
	void BroadcastRulesetChanged();

	/**
	 * True when the shared framing camera may own a view: it frames the midpoint of two duelists, so with one
	 * player or more than two it has nothing sensible to look at and every screen falls back to the third-person
	 * camera. Read from the replicated roster, so the server (which resolves aim) and each client agree.
	 */
	bool IsSharedCameraAvailable() const;

	/**
	 * The other player's pawn, read from the replicated roster.
	 *
	 * Works on the server and on clients: a PlayerState is replicated to every machine and its Pawn follows
	 * the owner through death and respawn, so gameplay aim and client-side animation get the same answer.
	 * Null when OfPawn is null, there is no other player, or their pawn has not spawned yet.
	 */
	UFUNCTION(BlueprintPure, Category = "Match")
	APawn* GetOpponentPawn(const APawn* OfPawn) const;

	/** The board reads the roster, so a player joining or leaving changes what it shows. */
	virtual void AddPlayerState(APlayerState* PlayerState) override;

	virtual void RemovePlayerState(APlayerState* PlayerState) override;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:

	virtual void BeginPlay() override;

	UFUNCTION()
	void OnRep_Ruleset();

	/**
	 * Fired when the published flag arrives, which an empty ruleset never does on its own: a client's array starts
	 * empty, so only this can tell it the match has rules and has none.
	 */
	UFUNCTION()
	void OnRep_RulesetPublished();

	UFUNCTION()
	void OnRep_MatchState();

	/** Kills for the player at Index, 0 when that slot is empty. */
	int32 GetPlayerKillsAt(int32 Index) const;

	/** The roster in a fixed order, so both screens number the players identically. */
	void GetOrderedPlayers(TArray<APlayerState*>& OutPlayers) const;

	/** Re-points every local player's camera after the roster changed, since that can switch the shared camera on or off. */
	void RefreshLocalCameras();

	/** The bed this machine is playing. One per GameState, so a level reload does not stack a second copy. */
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> MusicBedComponent;
};
