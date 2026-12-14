#include "Abilities/RecipeAbilityComponent.h"

#include "Abilities/AbilityRecipeDataAsset.h"
#include "Delivery/DeliveryBehavior.h"
#include "Data/RecipeDefinitions.h"
#include "Data/RecipeCosmeticsDataAsset.h"
#include "Data/RulesetDataAsset.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameStateBase.h"
#include "Match/HealthComponent.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Core/RecipeSettings.h"
#include "Core/WishCraftCharacter.h"
#include "UI/WorldLabelWidget.h"

URecipeAbilityComponent::URecipeAbilityComponent()
{
	PrimaryComponentTick.bCanEverTick = false;

	// Component RPCs route through the owning actor's connection, so the component has to replicate.
	SetIsReplicatedByDefault(true);
}

void URecipeAbilityComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// Goes to every machine that has this pawn: the cooldown readout is the local player's own pip, and the
	// timestamp is the only thing that tells it a cast happened.
	DOREPLIFETIME(URecipeAbilityComponent, SlotReadyServerTime);
}

void URecipeAbilityComponent::BeginPlay()
{
	Super::BeginPlay();

	// Last-resort seed: the loadout manager publishes the real match ruleset over this as soon as the pawn is
	// possessed, so this branch only survives when nothing published one.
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

	// A corpse holds no loadout. It stays in the world until it respawns, so without this it can still cast;
	// checked here rather than on input because the death flag is server state.
	if (const UHealthComponent* Health = Owner->FindComponentByClass<UHealthComponent>())
	{
		if (Health->IsDead())
		{
			return false;
		}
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

	// Validated at the moment of use, not only where the recipe was authored: a loadout parsed from a sentence
	// passes the same gate as one authored by hand.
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

	// The body faces its movement direction while a shot flies along the controller's view, so the aim travels with
	// the cast: every machine holds the body on the shot for as long as the clip runs. Resolved by the same rule the
	// projectile and its muzzle effect were aimed by, so all three agree. Only the yaw, since a character stays upright.
	const float CastFacingYaw = Recipe.Delivery == EDelivery::Projectile
		? UProjectileDelivery::ResolveAimRotation(Owner, Owner->GetActorLocation()).Yaw
		: Owner->GetActorRotation().Yaw;

	// The body's half of the cast, and before any effect, so the arm is already moving when the projectile
	// leaves it. Animated independently of the cosmetics asset: a delivery with no cast system still moves.
	MulticastPlayCastAnimation(Recipe.Delivery, CastFacingYaw, Recipe.Element);

	// Cosmetic only, and after Execute on purpose: the outcome is already decided, so the effect can be wrong
	// without a rule being wrong. One system per delivery, recoloured from element data, is what keeps
	// 4 deliveries x 3 elements from becoming 12 authored systems.
	if (const URecipeCosmeticsDataAsset* Cosmetics = URecipeSettings::GetCosmetics())
	{
		if (Cosmetics->FindEffect(Recipe.Delivery))
		{
			// A projectile leaves the hand; everything else happens on the body. Its effect is aimed by the same
			// rule the shot is, so under the framing camera a muzzle flash turned away from the target no longer
			// contradicts the projectile the player watches fly.
			const bool bProjectile = Recipe.Delivery == EDelivery::Projectile;
			const FVector Origin = Owner->GetActorLocation();
			const FRotator EffectRotation = bProjectile
				? UProjectileDelivery::ResolveAimRotation(Owner, Origin)
				: Owner->GetActorRotation();
			const FVector Offset = bProjectile
				? EffectRotation.Vector() * 60.f + FVector(0.f, 0.f, 40.f)
				: FVector(0.f, 0.f, 90.f);

			// The label's text is resolved here, on the side that holds the whole recipe: a machine handed only a
			// delivery, a shape and an element cannot tell two abilities of the same shape apart. A recipe no
			// phrase names is named after what it is.
			FString AbilityName = Recipe.DisplayName;
			if (AbilityName.IsEmpty() && !Rules->FindPhrase(Recipe, AbilityName))
			{
				AbilityName = FString::Printf(TEXT("%s %s"),
					*RecipeText::Element(Recipe.Element), *RecipeText::Delivery(Recipe.Delivery));
			}

			// The element travels as an identity, not a colour: every machine resolves the same ruleset row, so the
			// flat colours and the gradients that follow come from one place.
			MulticastPlayCastEffect(Recipe.Delivery, Recipe.Shape, Recipe.Element,
				Origin + Offset, EffectRotation, AbilityName);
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
	EElement Element, FVector Location, FRotator Rotation, const FString& AbilityName)
{
	const URecipeCosmeticsDataAsset* Cosmetics = URecipeSettings::GetCosmetics();
	UWorld* World = GetWorld();
	if (!Cosmetics || !World)
	{
		return;
	}

	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();
	const UElementDefinition* Definition = Rules ? Rules->FindElement(Element) : nullptr;

	if (UNiagaraSystem* Effect = Cosmetics->FindEffect(Delivery))
	{
		UNiagaraComponent* Spawned = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Effect, Location, Rotation,
			FVector(1.f), /*bAutoDestroy*/ true);
		if (Spawned)
		{
			// The system is shared, the look is the element's: one call paints the whole palette, so a shared system
			// follows the element rather than its authored defaults.
			URecipeCosmeticsDataAsset::ApplyElementLook(Spawned, Definition, Cosmetics->FallbackColor);
		}
	}

	// An Orb is a radius, and a radius nobody can see is a number in a data asset. The ring is drawn flat on the
	// ground at the caster's feet for under a second, so it reads as a measurement rather than as scenery.
	//
	// The ring asset belongs to the Absorb effect, not to a delivery: the one ring is what shows both an Orb's reach
	// and a shield's area, so it is authored once, next to the effect that has a radius.
	const UEffectDefinition* AbsorbDefinition = Rules ? Rules->FindEffect(EEffectType::Absorb) : nullptr;
	if (Shape == EShape::Orb && AbsorbDefinition && AbsorbDefinition->RadiusEffect)
	{
		FVector Ground = Location;
		if (const AActor* Owner = GetOwner())
		{
			Ground = Owner->GetActorLocation();
			Ground.Z -= Owner->GetSimpleCollisionHalfHeight();
		}

		UNiagaraComponent* Ring = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World,
			AbsorbDefinition->RadiusEffect, Ground, FRotator::ZeroRotator, FVector(1.f), /*bAutoDestroy*/ true);
		if (Ring)
		{
			// The size and the parameter it is written to are both delivery settings: how far an Orb reaches is
			// balance, and every radius system reads its size from the one name.
			const URecipeSettings& Settings = URecipeSettings::Get();
			const FName RadiusParameter = UElementDefinition::QualifyParameterName(Settings.RadiusParameter);
			if (!RadiusParameter.IsNone())
			{
				Ring->SetVariableFloat(RadiusParameter, Settings.OrbRadius);
			}

			// The ring wears the same element palette as the shield, so it goes through the same call rather than
			// one tint of its own that half its emitters never read.
			URecipeCosmeticsDataAsset::ApplyElementLook(Ring, Definition, Cosmetics->FallbackColor);
		}
	}

	// The ability's name, in the element's own colour, on whatever the cosmetics asset anchors it to. Resolved
	// from the same element row the effect was painted from, so the two cannot disagree about which element was
	// cast. A caster anchor with no owner falls back to the effect rather than dropping the label.
	if (Cosmetics->bShowAbilityText && !AbilityName.IsEmpty())
	{
		// One name per player at a time. With three abilities all in flight the labels land within a second of
		// each other, and a stack of overlapping words names nothing. Cleared per machine, because each machine
		// spawned its own label off this same multicast.
		if (ActiveAbilityText.IsValid())
		{
			ActiveAbilityText->RemoveFromParent();
			ActiveAbilityText = nullptr;
		}

		const AActor* Caster = GetOwner();
		const FVector Anchor = Cosmetics->AbilityTextAnchor == EAbilityTextAnchor::Caster && Caster
			? Caster->GetActorLocation() + Cosmetics->AbilityTextOffset
			: Location + Cosmetics->AbilityTextOffset;

		const FElementColorParameter* Signature = Definition ? Definition->FindSignatureColor() : nullptr;
		const FLinearColor Tint = Signature ? Signature->Color : Cosmetics->FallbackColor;

		// A label has no motion of its own now, so a fixed lifetime is what retires the name. Long enough to read,
		// short enough that it is gone before the next cast could want the space. The last LabelFadeSeconds of that
		// is spent dimming, so the name goes out instead of blinking off.
		constexpr float LabelSeconds = 2.f;
		constexpr float LabelFadeSeconds = 0.2f;
		ActiveAbilityText = UWorldLabelWidget::Spawn(World, URecipeSettings::GetWorldLabelClass(), Anchor,
			FText::FromString(AbilityName.ToUpper()), Tint, LabelSeconds, LabelFadeSeconds);
	}
}

void URecipeAbilityComponent::MulticastPlayCastAnimation_Implementation(EDelivery Delivery, float FacingYaw,
	EElement Element)
{
	// The character owns the mesh, the clips, the slot name and the sounds; the component only knows what was cast.
	if (AWishCraftCharacter* Character = Cast<AWishCraftCharacter>(GetOwner()))
	{
		Character->PlayCastAnimation(Delivery, FacingYaw, Element);
	}
}
