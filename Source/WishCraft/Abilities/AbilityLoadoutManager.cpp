#include "Abilities/AbilityLoadoutManager.h"

#include "Abilities/AbilityRecipeDataAsset.h"
#include "Abilities/RecipeAbilityComponent.h"
#include "Data/RulesetDataAsset.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Core/RecipeSettings.h"
#include "Core/WishCraftGameState.h"

namespace
{
	/** A whole number with no trailing decimal, so a card reads "Damage 15" rather than "Damage 15.0". */
	FString CardNumber(float Value)
	{
		return FMath::IsNearlyEqual(Value, FMath::RoundToFloat(Value))
			? FString::Printf(TEXT("%.0f"), Value)
			: FString::Printf(TEXT("%.1f"), Value);
	}
}

UAbilityLoadoutManager::UAbilityLoadoutManager()
{
	PrimaryComponentTick.bCanEverTick = false;

	// No replicated properties of its own any more: the ruleset lives on the GameState and the loadout is a
	// local mirror. It still replicates so its server RPC, which carries a proposed ruleset up from the host's
	// own client, has a channel to arrive on.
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

FString UAbilityLoadoutManager::DescribeRecipe(const FAbilityRecipe& Recipe)
{
	TArray<FString> Tokens;

	Tokens.Add(RecipeText::Element(Recipe.Element));
	Tokens.Add(RecipeText::Delivery(Recipe.Delivery));

	// Shape and form only when they say something: Single and "no form" are what a plain projectile already is,
	// so naming them would put three words of boilerplate in front of the part worth reading.
	if (Recipe.Shape != EShape::Single)
	{
		Tokens.Add(RecipeText::Shape(Recipe.Shape));
	}

	if (!Recipe.Form.IsNone())
	{
		Tokens.Add(Recipe.Form.ToString());
	}

	for (const FEffectSpec& Effect : Recipe.Effects)
	{
		FString Token;

		switch (Effect.EffectType)
		{
		case EEffectType::Status:
			// Named by its template, because that is the word the rule itself said: "Burn", never "Status".
			Token = Effect.Template.IsNone() ? RecipeText::EffectType(Effect.EffectType) : Effect.Template.ToString();
			if (Effect.Duration > 0.f)
			{
				Token += FString::Printf(TEXT(" %ss"), *CardNumber(Effect.Duration));
			}
			break;

		case EEffectType::Absorb:
			Token = FString::Printf(TEXT("%s %s"), *RecipeText::EffectType(Effect.EffectType),
				*CardNumber(Effect.Amount));
			if (Effect.Duration > 0.f)
			{
				Token += FString::Printf(TEXT(" / %ss"), *CardNumber(Effect.Duration));
			}
			break;

		case EEffectType::SpeedChange:
			Token = FString::Printf(TEXT("%s x%s"), *RecipeText::EffectType(Effect.EffectType),
				*CardNumber(Effect.Multiplier));
			break;

		case EEffectType::Visibility:
			Token = RecipeText::EffectType(Effect.EffectType);
			if (Effect.Duration > 0.f)
			{
				Token += FString::Printf(TEXT(" %ss"), *CardNumber(Effect.Duration));
			}
			break;

		default:
			Token = FString::Printf(TEXT("%s %s"), *RecipeText::EffectType(Effect.EffectType),
				*CardNumber(Effect.Amount));
			break;
		}

		if (Effect.Recipient == EEffectRecipient::CasterOnly)
		{
			Token += TEXT(" (caster)");
		}
		else if (Effect.Recipient == EEffectRecipient::OthersOnly)
		{
			Token += TEXT(" (others)");
		}

		Tokens.Add(Token);
	}

	return FString::Join(Tokens, TEXT(", "));
}

void UAbilityLoadoutManager::PullRulesetFromGameState()
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// A plain Cast rather than GetGameState<T>(), which returns null when the level's GameStateClass is not this
	// type: that failure belongs in the log instead of being swallowed.
	const AWishCraftGameState* GameState = Cast<AWishCraftGameState>(World->GetGameState());
	if (!GameState)
	{
		UE_LOG(LogRecipe, Warning, TEXT("Ruleset unavailable: this level's GameState is not AWishCraftGameState"));
		return;
	}

	// Gated on the published flag rather than on a non-empty array: a match whose kit was cleared still has rules,
	// and a pawn born after that must not keep the seed recipe it fell back to at BeginPlay.
	if (GameState->bRulesetPublished)
	{
		ApplyRuleset(GameState->Ruleset);
	}
}

void UAbilityLoadoutManager::ApplyRuleset(const TArray<FAbilityRecipe>& InRecipes)
{
	Loadout = InRecipes;
	bRulesetKnown = true;

	UE_LOG(LogRecipe, Log, TEXT("Ruleset applied on %s (%d recipe(s))."),
		*GetNameSafe(GetOwner()), Loadout.Num());

	PushLoadoutToPawn();
}

void UAbilityLoadoutManager::PushLoadoutToPawn()
{
	// Guarded on a published mirror, not on a non-empty one: before anything is published an empty Loadout means
	// "nothing yet", and overwriting the pawn's fallback with it would leave the player unable to cast at all.
	// Once a ruleset has arrived, an empty one is a cleared kit and the pawn has to hear it.
	if (!bRulesetKnown)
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

	// Publish to the replicated GameState instead of writing the result here: that is what makes the rules
	// match-wide, and it calls back into ApplyRuleset on every manager, this one included.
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

	const FString Message = Clamped.Num() > 0
		? FString::Printf(TEXT("Rules applied: %s"),
			*FString::JoinBy(Clamped, TEXT(", "), [](const FAbilityRecipe& Recipe) { return Recipe.ToString(); }))
		: FString(TEXT("Kit cleared: no abilities equipped."));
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

bool UAbilityLoadoutManager::ServerClearLoadout(FString& OutError)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		OutError = TEXT("Only the host can change the rules.");
		return false;
	}

	// An empty kit passes the same gate as any other: IsLoadoutValid caps the count and nothing else, so this is
	// published like a typed kit and every machine hears the abilities are gone.
	if (!ServerSetLoadout(TArray<FAbilityRecipe>(), OutError))
	{
		return false;
	}

	// The next phrase starts a fresh kit in slot 1 instead of appending to one that no longer exists.
	bPhraseKitStarted = false;
	return true;
}

bool UAbilityLoadoutManager::ServerRestoreDefaultLoadout(FString& OutError)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		OutError = TEXT("Only the host can change the rules.");
		return false;
	}

	// Built from the same two sources the match seeded itself from, in the same order, rather than read back off the
	// GameState: its ruleset is whatever was last typed, which is the thing being discarded here.
	TArray<FAbilityRecipe> Default;
	if (const URulesetDataAsset* Rules = URecipeSettings::GetRuleset())
	{
		Default = Rules->DefaultLoadout;
	}

	if (Default.Num() == 0)
	{
		const URecipeSettings* Settings = GetDefault<URecipeSettings>();
		const UAbilityRecipeDataAsset* Seeded = Settings && !Settings->DefaultRecipe.IsNull()
			? Settings->DefaultRecipe.LoadSynchronous()
			: nullptr;

		if (Seeded)
		{
			Default.Add(Seeded->Recipe);
		}
	}

	if (Default.Num() == 0)
	{
		OutError = TEXT("No default loadout is authored (Ruleset > Default Loadout, or Project Settings > "
			"Game > WishCraft Recipes > Default Recipe).");
		LastError = OutError;
		UE_LOG(LogRecipe, Warning, TEXT("%s"), *OutError);
		OnLoadoutMessage.Broadcast(OutError);
		return false;
	}

	if (!ServerSetLoadout(Default, OutError))
	{
		return false;
	}

	// Restored is the same state a fresh match starts in, so the next phrase replaces the kit rather than
	// appending a fourth ability to three.
	bPhraseKitStarted = false;
	return true;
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
