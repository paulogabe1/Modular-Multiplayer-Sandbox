// Copyright Epic Games, Inc. All Rights Reserved.

#include "Match/HealthComponent.h"

// LogSandbox is declared in RecipeTypes.h, not in Core/WishCraft.h.
#include "Abilities/RecipeTypes.h"
#include "Net/UnrealNetwork.h"

UHealthComponent::UHealthComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UHealthComponent::BeginPlay()
{
	Super::BeginPlay();
	Health = MaxHealth;
	OnHealthChanged.Broadcast(Health, MaxHealth);
}

void UHealthComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UHealthComponent, Health);
	DOREPLIFETIME(UHealthComponent, bLastDamageWasHit);
}

void UHealthComponent::OnRep_Health()
{
	OnHealthChanged.Broadcast(Health, MaxHealth);
}

void UHealthComponent::ApplyDamage(float Amount, AActor* DamageInstigator, bool bIsHit)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || bDead || Amount <= 0.f)
	{
		return;
	}

	Health = FMath::Max(0.f, Health - Amount);
	bLastDamageWasHit = bIsHit;
	// Left at bIsHit rather than reset: replication runs after this broadcast, so resetting here would ship "hit"
	// for damage that was a tick and the client would play feedback for it.
	OnHealthChanged.Broadcast(Health, MaxHealth);

	UE_LOG(LogSandbox, Log, TEXT("%s took %.0f damage (%.0f/%.0f left)"),
		*GetNameSafe(GetOwner()), Amount, Health, MaxHealth);

	if (Health <= 0.f)
	{
		bDead = true;
		OnDeath.Broadcast(DamageInstigator);
	}
}

void UHealthComponent::ResetHealth()
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	bDead = false;
	Health = MaxHealth;
	OnHealthChanged.Broadcast(Health, MaxHealth);
}
