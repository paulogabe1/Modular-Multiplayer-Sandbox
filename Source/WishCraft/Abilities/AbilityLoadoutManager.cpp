#include "Abilities/AbilityLoadoutManager.h"

#include "Abilities/RecipeAbilityComponent.h"
#include "Data/RulesetDataAsset.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Core/RecipeSettings.h"
#include "Core/WishCraftGameState.h"

UAbilityLoadoutManager::UAbilityLoadoutManager()
{
	PrimaryComponentTick.bCanEverTick = false;

	// The component has no replicated properties of its own any more: the ruleset lives on the
	// GameState and the loadout is a local mirror. It still has to replicate so its server RPC, which
	// carries a proposed ruleset up from the host's own client, has a channel to arrive on.
	SetIsReplicatedByDefault(true);
}

void UAbilityLoadoutManager::BeginPlay()
{
	Super::BeginPlay();

	// A fresh match starts from the authored seed again, so the first typed phrase replaces it rather
	// than appending a fourth ability to a three-slot kit.
	bPhraseKitStarted = false;

	// The ruleset lives on the GameState, not here. Pull it before pushing anything, so the pawn is
	// never handed an empty loadout in place of the one it seeded for itself.
	PullRulesetFromGameState();
}

APawn* UAbilityLoadoutManager::GetOwningPawn() const
{
	if (const APlayerController* PC = Cast<APlayerController>(GetOwner()))
	{
		return PC->GetPawn();
	}
	return Cast<APawn>(GetOwner());
}

URecipeAbilityComponent* UAbilityLoadoutManager::GetPawnCaster() const
{
	const APawn* Pawn = GetOwningPawn();
	return Pawn ? Pawn->FindComponentByClass<URecipeAbilityComponent>() : nullptr;
}

FString UAbilityLoadoutManager::GetLoadoutSummary() const
{
	TArray<FString> Lines;
	Lines.Reserve(Loadout.Num());

	for (int32 Slot = 0; Slot < Loadout.Num(); ++Slot)
	{
		// 1-based on purpose: the number shown is the number the player presses.
		Lines.Add(FString::Printf(TEXT("%d. %s"), Slot + 1, *Loadout[Slot].ToString()));
	}

	return FString::Join(Lines, TEXT("\n"));
}

void UAbilityLoadoutManager::PullRulesetFromGameState()
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// A plain Cast rather than the GetGameState<T>() template: the template quietly returns null
	// when the level's GameStateClass is not this type, which is exactly the failure we want to see
	// in the log instead of silently swallowing.
	const AWishCraftGameState* GameState = Cast<AWishCraftGameState>(World->GetGameState());
	if (!GameState)
	{
		UE_LOG(LogRecipe, Warning, TEXT("Ruleset unavailable: this level's GameState is not AWishCraftGameState"));
		return;
	}

	if (GameState->Ruleset.Num() > 0)
	{
		ApplyRuleset(GameState->Ruleset);
	}
}

void UAbilityLoadoutManager::ApplyRuleset(const TArray<FAbilityRecipe>& InRecipes)
{
	Loadout = InRecipes;

	UE_LOG(LogRecipe, Log, TEXT("Ruleset applied on %s (%d recipe(s))."),
		*GetNameSafe(GetOwner()), Loadout.Num());

	PushLoadoutToPawn();
}

void UAbilityLoadoutManager::PushLoadoutToPawn()
{
	// Guarded on a non-empty mirror: an empty ruleset means "nothing has been published yet", and
	// overwriting the pawn's fallback with it would leave the player unable to cast at all.
	if (Loadout.Num() == 0)
	{
		return;
	}

	if (URecipeAbilityComponent* Caster = GetPawnCaster())
	{
		Caster->SetRecipes(Loadout);
	}
}

void UAbilityLoadoutManager::RequestActivateSlot(int32 Slot)
{
	// Routed through the pawn, which owns the server RPC and the cooldown.
	if (URecipeAbilityComponent* Caster = GetPawnCaster())
	{
		Caster->RequestActivateSlot(Slot);
	}
}

bool UAbilityLoadoutManager::ServerSetLoadout(const TArray<FAbilityRecipe>& Recipes, FString& OutError)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		OutError = TEXT("Only the host can change the rules.");
		return false;
	}

	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();
	if (!Rules)
	{
		OutError = TEXT("No ruleset is loaded, so the rules cannot be applied.");
		LastError = OutError;
		UE_LOG(LogRecipe, Error, TEXT("%s"), *OutError);
		OnLoadoutMessage.Broadcast(OutError);
		return false;
	}

	// Clamp before validating, so a proposal that only exceeds an authored range is corrected rather
	// than rejected. Structural problems are still rejected: IsLoadoutValid never clamps.
	TArray<FAbilityRecipe> Clamped = Recipes;
	for (FAbilityRecipe& Recipe : Clamped)
	{
		for (FEffectSpec& Effect : Recipe.Effects)
		{
			Rules->ClampEffectSpec(Effect);
		}
	}

	TArray<FString> Errors;
	if (!Rules->IsLoadoutValid(Clamped, Errors))
	{
		OutError = FString::Join(Errors, TEXT(" "));
		LastError = OutError;
		UE_LOG(LogRecipe, Warning, TEXT("Loadout rejected: %s"), *OutError);
		OnLoadoutMessage.Broadcast(OutError);
		return false;
	}

	LastError.Empty();

	// Publish to the replicated GameState instead of writing the result here. The GameState is the
	// one thing every machine can see, so this is what makes the rules match-wide, and it calls back
	// into ApplyRuleset on every manager, this one included.
	if (AWishCraftGameState* GameState = GetWorld() ? Cast<AWishCraftGameState>(GetWorld()->GetGameState()) : nullptr)
	{
		GameState->ServerSetRuleset(Clamped);
	}
	else
	{
		// No rules GameState in this world (a unit-test map, say). Fall back to this player only so
		// the host still plays with the rules it just proposed.
		UE_LOG(LogRecipe, Warning, TEXT("No AWishCraftGameState found - applying the rules to this player only"));
		ApplyRuleset(Clamped);
	}

	const FString Message = FString::Printf(TEXT("Rules applied: %s"),
		*FString::JoinBy(Clamped, TEXT(", "), [](const FAbilityRecipe& Recipe) { return Recipe.ToString(); }));
	UE_LOG(LogRecipe, Log, TEXT("%s"), *Message);
	OnLoadoutMessage.Broadcast(Message);
	return true;
}

bool UAbilityLoadoutManager::ServerAddPhrase(const FString& Phrase, FString& OutError)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		OutError = TEXT("Only the host can choose abilities.");
		return false;
	}

	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();
	if (!Rules)
	{
		OutError = TEXT("No ruleset is loaded, so a phrase cannot be resolved.");
		LastError = OutError;
		UE_LOG(LogRecipe, Error, TEXT("%s"), *OutError);
		OnLoadoutMessage.Broadcast(OutError);
		return false;
	}

	FAbilityRecipe Named;
	if (!Rules->ResolvePhrase(Phrase, Named, OutError))
	{
		LastError = OutError;
		UE_LOG(LogRecipe, Warning, TEXT("Phrase rejected: %s"), *OutError);
		OnLoadoutMessage.Broadcast(OutError);
		return false;
	}

	return AppendRecipeToKit(Named, OutError);
}

bool UAbilityLoadoutManager::ServerAddComposedRecipe(const FAbilityRecipe& Recipe, FString& OutError)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		OutError = TEXT("Only the host can choose abilities.");
		return false;
	}

	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();
	if (!Rules)
	{
		OutError = TEXT("No ruleset is loaded, so a composed recipe cannot be checked.");
		LastError = OutError;
		UE_LOG(LogRecipe, Error, TEXT("%s"), *OutError);
		OnLoadoutMessage.Broadcast(OutError);
		return false;
	}

	// Structure first, so a rejection names what the model got wrong rather than how many slots are in the
	// kit. This is the same order an authored recipe goes through, minus the phrase book it never saw.
	if (!Rules->IsRecipeStructurallyValid(Recipe, OutError))
	{
		LastError = OutError;
		UE_LOG(LogRecipe, Warning, TEXT("Composed recipe rejected: %s"), *OutError);
		OnLoadoutMessage.Broadcast(OutError);
		return false;
	}

	return AppendRecipeToKit(Recipe, OutError);
}

bool UAbilityLoadoutManager::AppendRecipeToKit(const FAbilityRecipe& Recipe, FString& OutError)
{
	// The first phrase replaces the authored seed. Appending to it instead would put a fourth ability on
	// a three-slot loadout, and the rejection would be about the slot count rather than about the phrase.
	TArray<FAbilityRecipe> Kit = bPhraseKitStarted ? Loadout : TArray<FAbilityRecipe>();

	// Two identical recipes would be two keys casting the same ability, which is never what was meant.
	if (Kit.Contains(Recipe))
	{
		OutError = FString::Printf(TEXT("%s is already in your kit."), *Recipe.ToString());
		LastError = OutError;
		UE_LOG(LogRecipe, Log, TEXT("Recipe ignored: %s"), *OutError);
		OnLoadoutMessage.Broadcast(OutError);
		return false;
	}

	Kit.Add(Recipe);

	// The same gate an authored loadout passes: clamp, validate, publish. A recipe that arrived from a
	// phrase or from the model has no easier route into the match than one written by hand.
	if (!ServerSetLoadout(Kit, OutError))
	{
		return false;
	}

	bPhraseKitStarted = true;

	const FString Message = FString::Printf(TEXT("%s is now slot %d."), *Recipe.ToString(), Kit.Num());
	UE_LOG(LogRecipe, Log, TEXT("%s"), *Message);
	OnLoadoutMessage.Broadcast(Message);
	return true;
}

void UAbilityLoadoutManager::RequestSetLoadout(const TArray<FAbilityRecipe>& Recipes)
{
	// Server RPCs invoked on the authority run locally, so this is correct for host and clients.
	ServerSetLoadoutRPC(Recipes);
}

void UAbilityLoadoutManager::ServerSetLoadoutRPC_Implementation(const TArray<FAbilityRecipe>& Recipes)
{
	FString Error;
	ServerSetLoadout(Recipes, Error);
}
