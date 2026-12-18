// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/WishCraftGameState.h"

#include "Abilities/AbilityLoadoutManager.h"
#include "Abilities/AbilityRecipeDataAsset.h"
#include "Components/AudioComponent.h"
#include "Core/RecipeSettings.h"
#include "Core/WishCraft.h"
#include "Core/Components/WishCraftCameraComponent.h"
#include "Core/Components/WishCraftIdentityComponent.h"
#include "Core/WishCraftPlayerController.h"
#include "Data/RulesetDataAsset.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

AWishCraftGameState::AWishCraftGameState()
{
	// GameStateBase already replicates and is always relevant. Stated explicitly because the whole
	// design depends on it: a ruleset that does not reach every client would strand their loadouts.
	bReplicates = true;
	bAlwaysRelevant = true;
}

void AWishCraftGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AWishCraftGameState, Ruleset);
	DOREPLIFETIME(AWishCraftGameState, bRulesetPublished);
	DOREPLIFETIME(AWishCraftGameState, Scores);
	DOREPLIFETIME(AWishCraftGameState, MaxRounds);
	DOREPLIFETIME(AWishCraftGameState, bMatchOver);
	DOREPLIFETIME(AWishCraftGameState, MatchWinner);
}

void AWishCraftGameState::BeginPlay()
{
	Super::BeginPlay();

	// The bed is started here rather than on the GameMode, which exists on the server alone: a GameState is on
	// every machine, so each client hears its own copy and the server does not have to send one.
	if (USoundBase* Bed = URecipeSettings::GetMusicBed())
	{
		UAudioComponent* Started = UGameplayStatics::SpawnSound2D(this, Bed, URecipeSettings::GetMusicBedVolume());
		if (Started)
		{
			// UI sound: no attenuation and no spatialisation, so it sits the same wherever the player looks.
			Started->SetUISound(true);
			MusicBedComponent = Started;
		}
	}

	if (!HasAuthority() || Ruleset.Num() > 0)
	{
		return;
	}

	// A fresh match has no rules yet, so the ability keys would do nothing. The ruleset carries the
	// authored loadout, which is where the prototype's three abilities live; let the normal broadcast
	// path carry it to every player.
	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();
	if (Rules && Rules->DefaultLoadout.Num() > 0)
	{
		// Reported rather than rejected: a loadout that no longer satisfies its own rules is a data bug
		// worth seeing in the log, and the match still needs abilities to test the rest of the game with.
		TArray<FString> Errors;
		if (!Rules->IsLoadoutValid(Rules->DefaultLoadout, Errors))
		{
			UE_LOG(LogRecipe, Warning, TEXT("The ruleset's default loadout does not validate: %s"),
			       *FString::Join(Errors, TEXT(" ")));
		}

		ServerSetRuleset(Rules->DefaultLoadout);
		return;
	}

	// Fallback for a ruleset that has no authored loadout: the single recipe in project settings.
	const URecipeSettings* Settings = GetDefault<URecipeSettings>();
	const UAbilityRecipeDataAsset* Seeded = Settings && !Settings->DefaultRecipe.IsNull()
		                                        ? Settings->DefaultRecipe.LoadSynchronous()
		                                        : nullptr;

	if (!Seeded)
	{
		UE_LOG(LogRecipe, Warning, TEXT("No seed recipe is set; the match starts with an empty loadout. "
			       "Project Settings > Game > WishCraft Recipes > Default Recipe."));
		return;
	}

	TArray<FAbilityRecipe> Seed;
	Seed.Add(Seeded->Recipe);
	ServerSetRuleset(Seed);
}

void AWishCraftGameState::ServerSetRuleset(const TArray<FAbilityRecipe>& InRecipes)
{
	if (!HasAuthority())
	{
		return;
	}

	Ruleset = InRecipes;

	// Emptiness is not information on the wire: a client's Ruleset starts empty, so "no abilities" and "nothing
	// published yet" look identical. This flag is what tells a late joiner which one it is looking at.
	bRulesetPublished = true;

	// The server never receives its own replication callback, so drive it manually here.
	OnRep_Ruleset();
}

void AWishCraftGameState::OnRep_Ruleset()
{
	UE_LOG(LogRecipe, Log, TEXT("Ruleset replicated: %s"),
	       *FString::JoinBy(Ruleset, TEXT(", "), [](const FAbilityRecipe& Recipe) { return Recipe.ToString(); }));

	BroadcastRulesetChanged();
}

void AWishCraftGameState::OnRep_RulesetPublished()
{
	// The array itself may not have changed on the wire - empty is what a client starts with - so this callback is
	// what tells a machine that joined after a clear that the match does have rules, and has none of them.
	BroadcastRulesetChanged();
}

void AWishCraftGameState::BroadcastRulesetChanged()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		AWishCraftPlayerController* PlayerController = Cast<AWishCraftPlayerController>(It->Get());
		if (!PlayerController)
		{
			continue;
		}

		if (UAbilityLoadoutManager* Manager = PlayerController->GetLoadoutManager())
		{
			Manager->ApplyRuleset(Ruleset);
		}
	}
}

void AWishCraftGameState::ServerResetScores(int32 InMaxRounds)
{
	if (!HasAuthority())
	{
		return;
	}

	MaxRounds = FMath::Max(1, InMaxRounds);
	Scores.Reset();
	bMatchOver = false;
	MatchWinner = nullptr;

	// The server never receives its own replication callback, so drive the change here.
	OnRep_MatchState();
}

bool AWishCraftGameState::ServerRecordKill(APlayerState* Killer)
{
	if (!HasAuthority() || !Killer || bMatchOver)
	{
		return false;
	}

	FMatchScore* Entry = Scores.FindByPredicate([Killer](const FMatchScore& Score) { return Score.Player == Killer; });
	if (!Entry)
	{
		Entry = &Scores.AddDefaulted_GetRef();
		Entry->Player = Killer;
	}

	Entry->Kills++;

	if (Entry->Kills >= GetRoundsToWin())
	{
		bMatchOver = true;
		MatchWinner = Killer;
	}

	OnRep_MatchState();

	return bMatchOver;
}

int32 AWishCraftGameState::GetRoundsToWin() const
{
	// One past half: a 3 round match is won at 2, a 10 round match at 6.
	return MaxRounds / 2 + 1;
}

int32 AWishCraftGameState::GetKills(APlayerState* Player) const
{
	const FMatchScore* Entry = Player
		                           ? Scores.FindByPredicate([Player](const FMatchScore& Score)
		                           {
			                           return Score.Player == Player;
		                           })
		                           : nullptr;

	return Entry ? Entry->Kills : 0;
}

void AWishCraftGameState::GetOrderedPlayers(TArray<APlayerState*>& OutPlayers) const
{
	OutPlayers.Reset();

	for (APlayerState* Entry : PlayerArray)
	{
		if (Entry)
		{
			OutPlayers.Add(Entry);
		}
	}

	// PlayerArray fills in the order the states replicated, which is not the same on every machine.
	// PlayerId is assigned by the server, so ordering by it numbers the players identically everywhere.
	OutPlayers.Sort([](const APlayerState& A, const APlayerState& B) { return A.GetPlayerId() < B.GetPlayerId(); });
}

int32 AWishCraftGameState::GetPlayerKillsAt(int32 Index) const
{
	TArray<APlayerState*> Ordered;
	GetOrderedPlayers(Ordered);

	return Ordered.IsValidIndex(Index) ? GetKills(Ordered[Index]) : 0;
}

int32 AWishCraftGameState::IndexOfPlayer(const APlayerState* Player) const
{
	if (!Player)
	{
		return INDEX_NONE;
	}

	TArray<APlayerState*> Ordered;
	GetOrderedPlayers(Ordered);

	return Ordered.IndexOfByPredicate([Player](const APlayerState* Entry) { return Entry == Player; });
}

FText AWishCraftGameState::GetPlayerLabel(int32 Index) const
{
	TArray<APlayerState*> Ordered;
	GetOrderedPlayers(Ordered);

	if (!Ordered.IsValidIndex(Index))
	{
		return FText::GetEmpty();
	}

	return FText::FromString(FString::Printf(TEXT("Player %d"), Index + 1));
}

FLinearColor AWishCraftGameState::GetPlayerColor(int32 Index) const
{
	TArray<APlayerState*> Ordered;
	GetOrderedPlayers(Ordered);

	if (!Ordered.IsValidIndex(Index))
	{
		return FLinearColor::White;
	}

	// The pawn's identity component owns the palette the body is painted with, so the card reads the same values
	// rather than a copy. Read through the component so either pawn type answers.
	const APawn* Pawn = Ordered[Index] ? Ordered[Index]->GetPawn() : nullptr;
	const UWishCraftIdentityComponent* Identity = Pawn ? Pawn->FindComponentByClass<UWishCraftIdentityComponent>() : nullptr;

	return Identity ? Identity->GetPlayerTint() : FLinearColor::White;
}

FText AWishCraftGameState::GetPlayerDeviceName(int32 Index) const
{
	TArray<APlayerState*> Ordered;
	GetOrderedPlayers(Ordered);

	if (!Ordered.IsValidIndex(Index))
	{
		return FText::GetEmpty();
	}

	return FText::FromString(Ordered[Index]->GetPlayerName());
}

FText AWishCraftGameState::GetPlayerScoreText(int32 Index) const
{
	const FText Label = GetPlayerLabel(Index);
	if (Label.IsEmpty())
	{
		return FText::GetEmpty();
	}

	const int32 PlayerKills = GetPlayerKillsAt(Index);

	// The two cards mirror around the divider, so the score always sits beside it.
	return FText::FromString(FString::FromInt(PlayerKills));
}

FText AWishCraftGameState::GetScoreText() const
{
	TArray<APlayerState*> Ordered;
	GetOrderedPlayers(Ordered);

	// Driven by the roster rather than the tally: the board has to read 0 - 0 before the first kill lands.
	if (Ordered.Num() == 0)
	{
		return FText::FromString(FString::Printf(TEXT("%d rounds"), MaxRounds));
	}

	TArray<FString> Parts;
	for (int32 Index = 0; Index < Ordered.Num(); ++Index)
	{
		const FText Line = GetPlayerScoreText(Index);
		if (!Line.IsEmpty())
		{
			Parts.Add(Line.ToString());
		}
	}

	return FText::FromString(FString::Join(Parts, TEXT("   |   ")));
}

FText AWishCraftGameState::GetResultText() const
{
	if (!bMatchOver)
	{
		return FText::GetEmpty();
	}

	return FText::FromString(FString::Printf(TEXT("MATCH OVER  -  %s"), *GetWinnerText().ToString()));
}

FText AWishCraftGameState::GetScoreLine(int32 Index) const
{
	return GetPlayerScoreText(Index);
}

FText AWishCraftGameState::GetWinnerText() const
{
	if (!bMatchOver)
	{
		return FText::GetEmpty();
	}

	const int32 WinnerIndex = IndexOfPlayer(MatchWinner);
	if (WinnerIndex == INDEX_NONE)
	{
		return FText::FromString(TEXT("Nobody wins"));
	}

	return FText::FromString(FString::Printf(TEXT("%s wins"), *GetPlayerLabel(WinnerIndex).ToString()));
}

void AWishCraftGameState::AddPlayerState(APlayerState* PlayerState)
{
	Super::AddPlayerState(PlayerState);

	RefreshLocalCameras();

	// The board is driven by the roster, so joining is a change. A remote PlayerState arrives without
	// its name - that replicates a moment later - hence the second broadcast.
	OnMatchStateChanged.Broadcast();

	if (UWorld* World = GetWorld())
	{
		FTimerHandle DeferredRefresh;
		World->GetTimerManager().SetTimer(DeferredRefresh,
		                                  FTimerDelegate::CreateWeakLambda(this, [this]()
		                                  {
			                                  OnMatchStateChanged.Broadcast();
		                                  }), 0.75f, false);
	}
}

void AWishCraftGameState::RemovePlayerState(APlayerState* PlayerState)
{
	Super::RemovePlayerState(PlayerState);

	RefreshLocalCameras();

	OnMatchStateChanged.Broadcast();
}

bool AWishCraftGameState::IsSharedCameraAvailable() const
{
	// The framing camera is a two-player shot. A solo session, or a third player, gets the follow camera instead.
	return PlayerArray.Num() == 2;
}

APawn* AWishCraftGameState::GetOpponentPawn(const APawn* OfPawn) const
{
	if (!OfPawn)
	{
		return nullptr;
	}

	for (APlayerState* Player : PlayerArray)
	{
		APawn* Pawn = Player ? Player->GetPawn() : nullptr;
		if (Pawn && Pawn != OfPawn)
		{
			return Pawn;
		}
	}

	return nullptr;
}

void AWishCraftGameState::RefreshLocalCameras()
{
	UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown)
	{
		return;
	}

	// AddPlayerState and RemovePlayerState run on every machine (a client's when a PlayerState replicates in or
	// out), so each screen re-checks its own view without anything extra being sent.
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PlayerController = It->Get();
		if (!PlayerController || !PlayerController->IsLocalController())
		{
			continue;
		}

		if (APawn* Pawn = PlayerController->GetPawn())
		{
			if (UWishCraftCameraComponent* CameraMode = Pawn->FindComponentByClass<UWishCraftCameraComponent>())
			{
				CameraMode->RefreshCamera();
			}
		}
	}
}

void AWishCraftGameState::OnRep_MatchState()
{
	UE_LOG(LogRecipe, Log, TEXT("Match state: %s%s"), *GetScoreText().ToString(),
	       bMatchOver ? TEXT(" (over)") : TEXT(""));

	OnMatchStateChanged.Broadcast();
}
