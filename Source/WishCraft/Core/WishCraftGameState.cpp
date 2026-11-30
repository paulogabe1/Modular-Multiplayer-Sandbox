// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/WishCraftGameState.h"

#include "Abilities/AbilityLoadoutManager.h"
#include "Abilities/AbilityRecipeDataAsset.h"
#include "Core/RecipeSettings.h"
#include "Core/WishCraft.h"
#include "Core/WishCraftPlayerController.h"
#include "Data/RulesetDataAsset.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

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
}

void AWishCraftGameState::BeginPlay()
{
	Super::BeginPlay();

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

	// The server never receives its own replication callback, so drive it manually here.
	OnRep_Ruleset();
}

void AWishCraftGameState::OnRep_Ruleset()
{
	UE_LOG(LogRecipe, Log, TEXT("Ruleset replicated: %s"),
		*FString::JoinBy(Ruleset, TEXT(", "), [](const FAbilityRecipe& Recipe) { return Recipe.ToString(); }));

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
