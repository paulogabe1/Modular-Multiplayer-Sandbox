#include "Abilities/RecipeAbilityComponent.h"

#include "Abilities/AbilityRecipeDataAsset.h"
#include "Abilities/DeliveryBehavior.h"
#include "Abilities/ElementDefinition.h"
#include "Abilities/RecipeCosmeticsDataAsset.h"
#include "Abilities/RulesetDataAsset.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameStateBase.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "RecipeSettings.h"

URecipeAbilityComponent::URecipeAbilityComponent()
{
	PrimaryComponentTick.bCanEverTick = false;

	// Component RPCs route through the owning actor's connection, so the component has to replicate.
	SetIsReplicatedByDefault(true);
}

void URecipeAbilityComponent::BeginPlay()
{
	Super::BeginPlay();

	// Last-resort seed. The loadout manager publishes the real match ruleset over the top of this as
	// soon as the pawn is possessed, so this branch only survives when nothing published one.
	if (Recipes.Num() == 0)
	{
		const URecipeSettings* Settings = GetDefault<URecipeSettings>();
		const UAbilityRecipeDataAsset* Seeded = Settings && !Settings->DefaultRecipe.IsNull()
			? Settings->DefaultRecipe.LoadSynchronous()
			: nullptr;

		if (Seeded)
		{
			TArray<FAbilityRecipe> SeedRecipes;
			SeedRecipes.Add(Seeded->Recipe);
			SetRecipes(SeedRecipes);
		}
	}

	EnsureSlotStorage();

	if (Recipes.Num() == 0)
	{
		UE_LOG(LogRecipe, Warning, TEXT("%s has no recipes; the ability keys will do nothing."),
			*GetNameSafe(GetOwner()));
	}
}

void URecipeAbilityComponent::SetRecipes(const TArray<FAbilityRecipe>& InRecipes)
{
	Recipes = InRecipes;
	SlotReadyServerTime.Init(0.f, Recipes.Num());

	UE_LOG(LogRecipe, Log, TEXT("%s loadout: %d slot(s)."), *GetNameSafe(GetOwner()), Recipes.Num());
	for (int32 Slot = 0; Slot < Recipes.Num(); ++Slot)
	{
		UE_LOG(LogRecipe, Log, TEXT("  slot %d: %s"), Slot + 1, *Recipes[Slot].ToString());
	}
}

void URecipeAbilityComponent::EnsureSlotStorage()
{
	// Parallel to Recipes, so an index into one is always an index into the other.
	if (SlotReadyServerTime.Num() != Recipes.Num())
	{
		SlotReadyServerTime.Init(0.f, Recipes.Num());
	}
}

float URecipeAbilityComponent::GetServerTimeSeconds() const
{
	if (const UWorld* World = GetWorld())
	{
		if (const AGameStateBase* GameState = World->GetGameState())
		{
			return GameState->GetServerWorldTimeSeconds();
		}
	}

	return 0.f;
}

float URecipeAbilityComponent::GetSlotCooldownRemaining(int32 Slot) const
{
	if (!Recipes.IsValidIndex(Slot) || !SlotReadyServerTime.IsValidIndex(Slot))
	{
		return 0.f;
	}

	return FMath::Max(0.f, SlotReadyServerTime[Slot] - GetServerTimeSeconds());
}

void URecipeAbilityComponent::RequestActivateSlot(int32 Slot)
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	if (Owner->HasAuthority())
	{
		ActivateSlotOnServer(Slot);
		return;
	}

	ServerActivateSlot(Slot);
}

void URecipeAbilityComponent::ServerActivateSlot_Implementation(int32 Slot)
{
	ActivateSlotOnServer(Slot);
}

bool URecipeAbilityComponent::ActivateSlotOnServer(int32 Slot)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		return false;
	}

	if (!Recipes.IsValidIndex(Slot))
	{
		UE_LOG(LogRecipe, Log, TEXT("Slot %d is empty on %s."), Slot + 1, *GetNameSafe(Owner));
		return false;
	}

	EnsureSlotStorage();

	const float Remaining = GetSlotCooldownRemaining(Slot);
	if (Remaining > 0.f)
	{
		UE_LOG(LogRecipe, Log, TEXT("Slot %d is on cooldown for another %.2fs."), Slot + 1, Remaining);
		return false;
	}

	const FAbilityRecipe Recipe = Recipes[Slot];

	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();
	if (!Rules)
	{
		UE_LOG(LogRecipe, Error, TEXT("No ruleset configured; %s cannot be cast."), *Recipe.ToString());
		return false;
	}

	// Validated at the moment of use, not only where the recipe was authored: a loadout that arrived
	// from a parsed sentence has to pass exactly the same gate as one authored by hand.
	FString Error;
	if (!Rules->IsRecipeStructurallyValid(Recipe, Error))
	{
		UE_LOG(LogRecipe, Error, TEXT("%s is not a valid recipe: %s"), *Recipe.ToString(), *Error);
		return false;
	}

	if (!CachedDelivery || CachedDelivery->GetDelivery() != Recipe.Delivery)
	{
		CachedDelivery = UDeliveryBehavior::MakeFor(Recipe.Delivery, this);
	}

	if (!CachedDelivery || !CachedDelivery->Execute(Owner, Recipe, Rules))
	{
		return false;
	}

	// Cosmetic only, and after Execute on purpose: the server has already decided the outcome, so the
	// effect can be wrong without a rule being wrong. One system per delivery, recoloured from element
	// data, is what keeps 4 deliveries x 3 elements from becoming 12 authored systems.
	if (const URecipeCosmeticsDataAsset* Cosmetics = URecipeSettings::GetCosmetics())
	{
		if (Cosmetics->FindEffect(Recipe.Delivery))
		{
			const UElementDefinition* Element = Rules->FindElement(Recipe.Element);
			const FLinearColor Colour = Element ? Element->Color : Cosmetics->FallbackColor;
			const FName ColorParameter = Element && !Element->ColorParameter.IsNone()
				? Element->ColorParameter
				: Cosmetics->FallbackColorParameter;

				// A projectile leaves the hand; everything else happens on the body.
				const FVector Origin = Owner->GetActorLocation();
				const FVector Offset = Recipe.Delivery == EDelivery::Projectile
					? Owner->GetActorForwardVector() * 60.f + FVector(0.f, 0.f, 40.f)
					: FVector(0.f, 0.f, 90.f);

				MulticastPlayCastEffect(Recipe.Delivery, Recipe.Shape, Colour, ColorParameter,
					Origin + Offset, Owner->GetActorRotation());
				}
		}

	const float Cooldown = FMath::Max(0.f, Recipe.Cooldown);
	if (Cooldown > 0.f)
	{
		SlotReadyServerTime[Slot] = GetServerTimeSeconds() + Cooldown;
	}

	return true;
}

void URecipeAbilityComponent::MulticastPlayCastEffect_Implementation(EDelivery Delivery, EShape Shape,
	FLinearColor ElementColor, FName ColorParameter, FVector Location, FRotator Rotation)
{
	const URecipeCosmeticsDataAsset* Cosmetics = URecipeSettings::GetCosmetics();
	UWorld* World = GetWorld();
	if (!Cosmetics || !World)
	{
		return;
	}

	if (UNiagaraSystem* Effect = Cosmetics->FindEffect(Delivery))
	{
		UNiagaraComponent* Spawned = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Effect, Location, Rotation,
			FVector(1.f), /*bAutoDestroy*/ true);
		if (Spawned)
		{
			// The one line the whole design turns on: the system is shared, the colour is the element's.
			Spawned->SetVariableLinearColor(ColorParameter, ElementColor);
		}
	}

	// An Orb is a radius, and a radius nobody can see is a number in a data asset. The ring is drawn flat on
	// the ground at the caster's feet and holds for less than a second, so it reads as a measurement of what
	// just happened rather than as scenery.
	if (Shape == EShape::Orb && Cosmetics->ShapeRadiusEffect)
	{
		FVector Ground = Location;
		if (const AActor* Owner = GetOwner())
		{
			Ground = Owner->GetActorLocation();
			Ground.Z -= Owner->GetSimpleCollisionHalfHeight();
		}

		UNiagaraComponent* Ring = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World,
			Cosmetics->ShapeRadiusEffect, Ground, FRotator::ZeroRotator, FVector(1.f), /*bAutoDestroy*/ true);
		if (Ring)
		{
			Ring->SetVariableFloat(Cosmetics->ShapeRadiusParameter, URecipeSettings::Get().OrbRadius);
			Ring->SetVariableLinearColor(Cosmetics->ShapeRadiusColorParameter, ElementColor);
		}
	}
}
