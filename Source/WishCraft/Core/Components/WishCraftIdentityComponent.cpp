// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/Components/WishCraftIdentityComponent.h"

#include "Abilities/RecipeTypes.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/WishCraftGameState.h"
#include "Effects/StatusEffectComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"

UWishCraftIdentityComponent::UWishCraftIdentityComponent()
{
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;

	// Two hues nothing else in the match uses: the elements run fire-orange through ice-cyan and the damage number
	// runs gold into red, so violet and lime name a player without being read as either.
	PlayerTintColors.Add(FLinearColor(0.62f, 0.20f, 1.f, 1.f));
	PlayerTintColors.Add(FLinearColor(0.45f, 1.f, 0.20f, 1.f));
}

FLinearColor UWishCraftIdentityComponent::GetPlayerTint() const
{
	if (PlayerTintColors.IsEmpty())
	{
		return FLinearColor::White;
	}

	const AActor* Owner = GetOwner();
	const APawn* Pawn = Cast<APawn>(Owner);
	const UWorld* World = GetWorld();
	const AWishCraftGameState* GameState = World ? World->GetGameState<AWishCraftGameState>() : nullptr;
	const int32 Index = GameState && Pawn ? GameState->IndexOfPlayer(Pawn->GetPlayerState()) : INDEX_NONE;

	return PlayerTintColors[(Index == INDEX_NONE ? 0 : Index) % PlayerTintColors.Num()];
}

void UWishCraftIdentityComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UWishCraftIdentityComponent, bInvisible);
}

void UWishCraftIdentityComponent::SetInvisible(bool bNewInvisible)
{
	// Server-authoritative; every client mirrors it through OnRep_Invisible.
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || bInvisible == bNewInvisible)
	{
		return;
	}

	bInvisible = bNewInvisible;
	ApplyInvisibleVisual();
}

void UWishCraftIdentityComponent::OnRep_Invisible()
{
	ApplyInvisibleVisual();
}

void UWishCraftIdentityComponent::ApplyInvisibleVisual()
{
	const AActor* Owner = GetOwner();
	if (USkeletalMeshComponent* CharacterMesh = Owner ? Owner->FindComponentByClass<USkeletalMeshComponent>() : nullptr)
	{
		CharacterMesh->SetVisibility(!bInvisible, true);
		UE_LOG(LogSandbox, Log, TEXT("Invisibility %s for %s"), bInvisible ? TEXT("on") : TEXT("off"), *GetNameSafe(Owner));
	}
}

void UWishCraftIdentityComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// The tint waits for the roster to say which player this is, then stops costing anything.
	ApplyPlayerIdentity();

	// Visibility is applied here rather than in the effect runner: each machine hides its own pawn from
	// the replicated alpha, so nothing is sent. The restore arrives the same way, when alpha goes back to 1.
	// SetActorHiddenInGame is a no-op when unchanged, so polling costs nothing between casts.
	if (AActor* Owner = GetOwner())
	{
		if (const UStatusEffectComponent* StatusEffects = Owner->FindComponentByClass<UStatusEffectComponent>())
		{
			Owner->SetActorHiddenInGame(FMath::IsNearlyZero(StatusEffects->GetVisibilityAlpha()));
		}
	}
}

void UWishCraftIdentityComponent::ApplyPlayerIdentity()
{
	if (bIdentityApplied)
	{
		return;
	}

	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	const APawn* Pawn = Cast<APawn>(Owner);
	const APlayerState* MyPlayerState = Pawn ? Pawn->GetPlayerState() : nullptr;
	const AWishCraftGameState* GameState = World ? World->GetGameState<AWishCraftGameState>() : nullptr;

	// No PlayerState yet, or no roster to read: a client's remote pawn is unpossessed for its first frames. The next
	// Tick asks again, so nothing has to be resent or hooked up.
	if (!Owner || !MyPlayerState || !GameState)
	{
		return;
	}

	// Roster position, not this machine's PlayerArray order: GetOrderedPlayers sorts by the server-assigned PlayerId,
	// so every screen numbers the players the same way and two bodies cannot trade colours between clients.
	const int32 Index = GameState->IndexOfPlayer(MyPlayerState);
	if (Index == INDEX_NONE)
	{
		return;
	}

	const FLinearColor Tint = GetPlayerTint();

	// A dynamic instance per slot, never the shared asset: the tint belongs to this pawn, so two pawns on one machine
	// paint only themselves. A material without the parameter ignores the write.
	if (USkeletalMeshComponent* AvatarMesh = Owner->FindComponentByClass<USkeletalMeshComponent>())
	{
		for (int32 Slot = 0; Slot < AvatarMesh->GetNumMaterials(); ++Slot)
		{
			if (UMaterialInstanceDynamic* Painted = AvatarMesh->CreateDynamicMaterialInstance(Slot))
			{
				Painted->SetVectorParameterValue(PlayerTintParameter, Tint);
			}
		}
	}

	bIdentityApplied = true;
}
