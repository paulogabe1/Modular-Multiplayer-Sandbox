#include "Abilities/RecipeAbilityComponent.h"

#include "Abilities/AbilityRecipeDataAsset.h"
#include "Abilities/DeliveryBehavior.h"
#include "Abilities/RecipeEffectRunner.h"
#include "Abilities/RecipeTypes.h"
#include "Abilities/RulesetDataAsset.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "RecipeSettings.h"
#include "TimerManager.h"

URecipeAbilityComponent::URecipeAbilityComponent()
{
	PrimaryComponentTick.bCanEverTick = false;

	// Component RPCs route through the owning actor's connection, so the component has to replicate.
	SetIsReplicatedByDefault(true);
}

void URecipeAbilityComponent::BeginPlay()
{
	Super::BeginPlay();

	if (!EquippedRecipe)
	{
		const URecipeSettings* Settings = GetDefault<URecipeSettings>();
		if (Settings && !Settings->DefaultRecipe.IsNull())
		{
			EquippedRecipe = Settings->DefaultRecipe.LoadSynchronous();
		}
	}

	if (!EquippedRecipe)
	{
		UE_LOG(LogRecipe, Warning,
			TEXT("%s has no equipped recipe; the recipe ability key will do nothing."), *GetNameSafe(GetOwner()));
	}
}

void URecipeAbilityComponent::RequestActivate()
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	if (Owner->HasAuthority())
	{
		ActivateOnServer();
		return;
	}

	ServerActivate();
}

void URecipeAbilityComponent::ServerActivate_Implementation()
{
	ActivateOnServer();
}

bool URecipeAbilityComponent::ActivateOnServer()
{
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		return false;
	}

	if (bCoolingDown || !EquippedRecipe)
	{
		return false;
	}

	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();
	if (!Rules)
	{
		UE_LOG(LogRecipe, Error, TEXT("No ruleset configured; %s cannot be cast."), *EquippedRecipe->GetName());
		return false;
	}

	// Validated at the moment of use, not only where the recipe was authored: an asset edited by hand
	// after authoring must not be able to bypass the ruleset.
	FString Error;
	if (!Rules->IsRecipeStructurallyValid(EquippedRecipe->Recipe, Error))
	{
		UE_LOG(LogRecipe, Error, TEXT("%s is not a valid recipe: %s"), *EquippedRecipe->GetName(), *Error);
		return false;
	}

	if (!CachedDelivery || CachedDelivery->GetDelivery() != EquippedRecipe->Recipe.Delivery)
	{
		CachedDelivery = UDeliveryBehavior::MakeFor(EquippedRecipe->Recipe.Delivery, this);
	}

	if (!CachedDelivery || !CachedDelivery->Execute(Owner, *EquippedRecipe, Rules))
	{
		return false;
	}

	const float Cooldown = FMath::Max(0.f, EquippedRecipe->Recipe.Cooldown);
	if (Cooldown > 0.f)
	{
		bCoolingDown = true;
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(CooldownTimer, this, &URecipeAbilityComponent::ClearCooldown, Cooldown, false);
		}
	}

	return true;
}

void URecipeAbilityComponent::ClearCooldown()
{
	bCoolingDown = false;
}
