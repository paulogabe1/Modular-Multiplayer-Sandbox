#include "Effects/StatusEffectComponent.h"

#include "Data/RecipeDefinitions.h"
#include "Effects/RecipeEffectRunner.h"
#include "Match/HealthComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Net/UnrealNetwork.h"

UStatusEffectComponent::UStatusEffectComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	SetIsReplicatedByDefault(true);
}

void UStatusEffectComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UStatusEffectComponent, Statuses);
	DOREPLIFETIME(UStatusEffectComponent, AbsorbPools);
	DOREPLIFETIME(UStatusEffectComponent, StatModifiers);
	DOREPLIFETIME(UStatusEffectComponent, VisibilityAlpha);
}

void UStatusEffectComponent::ApplyStatus(const UStatusTemplate& Template, AActor* Source)
{
	if (Template.TemplateName.IsNone())
	{
		UE_LOG(LogRecipe, Warning, TEXT("ApplyStatus got a template with no name; ignored."));
		return;
	}

	FActiveStatus* Existing = Statuses.FindByPredicate(
		[&Template](const FActiveStatus& Candidate) { return Candidate.Template == Template.TemplateName; });

	if (Existing)
	{
		// Reapplying refreshes the duration and does not re-fire OnApply: a refreshed Burn re-dealing its
		// apply-time effects would read as a second hit in the log.
		Existing->Remaining = Template.Duration;
		Existing->Source = Source;
		return;
	}

	FActiveStatus Added;
	Added.Template = Template.TemplateName;
	Added.Remaining = Template.Duration;
	Added.TickInterval = Template.TickInterval;
	Added.TimeToNextTick = Template.TickInterval;
	Added.Children = Template.Children;
	Added.Source = Source;
	Statuses.Add(Added);

	FEffectContext Context;
	Context.Instigator = Source;
	Context.Target = GetOwner();
	Context.TargetState = this;
	Context.TargetHealth = GetOwner() ? GetOwner()->FindComponentByClass<UHealthComponent>() : nullptr;
	Context.bAllowStatus = false;
	Context.bStatusChild = true;
	Context.ModifierSourceId = Template.TemplateName;

	for (const FStatusChildEffect& Child : Added.Children)
	{
		if (Child.Timing == EEffectTiming::OnApply)
		{
			URecipeEffectRunner::Apply(Context, Child.Effect, nullptr);
		}
	}
}

void UStatusEffectComponent::ApplyAbsorb(float Amount, float Seconds, FLinearColor Color,
	EElement Element)
{
	if (Amount <= 0.f)
	{
		return;
	}

	FAbsorbPool& Pool = AbsorbPools.AddDefaulted_GetRef();
	Pool.Remaining = Amount;
	Pool.RemainingSeconds = Seconds;
	Pool.bTimed = Seconds > 0.f;
	Pool.Color = Color;
	Pool.Element = Element;
}

float UStatusEffectComponent::ConsumeAbsorb(float Incoming)
{
	float Remaining = Incoming;

	for (int32 Index = 0; Index < AbsorbPools.Num() && Remaining > 0.f; )
	{
		FAbsorbPool& Pool = AbsorbPools[Index];
		const float Soaked = FMath::Min(Pool.Remaining, Remaining);
		Pool.Remaining -= Soaked;
		Remaining -= Soaked;

		if (Pool.Remaining <= KINDA_SMALL_NUMBER)
		{
			AbsorbPools.RemoveAt(Index);
			continue;
		}

		++Index;
	}

	return Remaining;
}

FLinearColor UStatusEffectComponent::GetShieldColor() const
{
	if (AbsorbPools.Num() == 0)
	{
		return FLinearColor(0.f, 0.f, 0.f, 0.f);
	}

	// Newest first: a shield cast a second ago is the one the player just made, so it is the one the shell
	// should be showing even while an older one is still draining.
	return AbsorbPools.Last().Color;
}

EElement UStatusEffectComponent::GetShieldElement() const
{
	if (AbsorbPools.Num() == 0)
	{
		return EElement::None;
	}

	// Newest first, for the same reason the colour is: the shield cast a second ago is the one the player
	// just made, so it is the one whose element the aura should be wearing.
	return AbsorbPools.Last().Element;
}

float UStatusEffectComponent::GetAbsorbRemaining() const
{
	float Total = 0.f;
	for (const FAbsorbPool& Pool : AbsorbPools)
	{
		Total += Pool.Remaining;
	}

	return Total;
}

void UStatusEffectComponent::AddStatModifier(FName SourceId, float Multiplier, float Seconds)
{
	FStatModifier* Existing = StatModifiers.FindByPredicate(
		[SourceId](const FStatModifier& Candidate) { return Candidate.SourceId == SourceId; });

	if (Existing)
	{
		Existing->Multiplier = Multiplier;
		Existing->RemainingSeconds = Seconds;
		Existing->bTimed = Seconds > 0.f;
		return;
	}

	FStatModifier& Added = StatModifiers.AddDefaulted_GetRef();
	Added.SourceId = SourceId;
	Added.Multiplier = Multiplier;
	Added.RemainingSeconds = Seconds;
	Added.bTimed = Seconds > 0.f;
}

void UStatusEffectComponent::RemoveStatModifier(FName SourceId)
{
	StatModifiers.RemoveAll(
		[SourceId](const FStatModifier& Candidate) { return Candidate.SourceId == SourceId; });
}

float UStatusEffectComponent::GetSpeedMultiplier() const
{
	float Product = 1.f;
	for (const FStatModifier& Modifier : StatModifiers)
	{
		Product *= Modifier.Multiplier;
	}

	return Product;
}

void UStatusEffectComponent::SetVisibilityAlpha(float Alpha, float Seconds)
{
	VisibilityAlpha = FMath::Clamp(Alpha, 0.f, 1.f);
	VisibilityRemaining = Seconds;
	bVisibilityTimed = Seconds > 0.f;
}

bool UStatusEffectComponent::HasStatus(FName Template) const
{
	return Statuses.ContainsByPredicate(
		[Template](const FActiveStatus& Candidate) { return Candidate.Template == Template; });
}

float UStatusEffectComponent::GetStatusRemaining(FName Template) const
{
	const FActiveStatus* Found = Statuses.FindByPredicate(
		[Template](const FActiveStatus& Candidate) { return Candidate.Template == Template; });

	return Found ? Found->Remaining : 0.f;
}

void UStatusEffectComponent::GetActiveStatusNames(TArray<FName>& OutNames) const
{
	OutNames.Reset(Statuses.Num());

	for (const FActiveStatus& Status : Statuses)
	{
		OutNames.Add(Status.Template);
	}
}

void UStatusEffectComponent::AdvanceTime(float DeltaSeconds)
{
	if (DeltaSeconds <= 0.f)
	{
		return;
	}

	// Collected rather than applied inline: applying a child can kill the target or add another status,
	// and neither should disturb the loop that is still deciding who expired.
	TArray<FEffectSpec> DueEffects;
	TArray<AActor*> DueSources;
	TArray<FName> TickNotifications;
	TArray<FName> EndedStatuses;

	FEffectContext Context;
	Context.Target = GetOwner();
	Context.TargetState = this;
	Context.TargetHealth = GetOwner() ? GetOwner()->FindComponentByClass<UHealthComponent>() : nullptr;
	Context.bAllowStatus = false;
	Context.bStatusChild = true;

	for (int32 Index = 0; Index < Statuses.Num(); )
	{
		FActiveStatus& Status = Statuses[Index];
		Status.Remaining -= DeltaSeconds;

		if (Status.TickInterval > 0.f)
		{
			Status.TimeToNextTick -= DeltaSeconds;
			while (Status.TimeToNextTick <= 0.f && Status.Remaining > 0.f)
			{
				TickNotifications.Add(Status.Template);

				for (const FStatusChildEffect& Child : Status.Children)
				{
					if (Child.Timing == EEffectTiming::OnTick)
					{
						DueEffects.Add(Child.Effect);
						DueSources.Add(Status.Source);
					}
				}

				Status.TimeToNextTick += Status.TickInterval;
			}
		}

		if (Status.Remaining <= 0.f)
		{
			for (const FStatusChildEffect& Child : Status.Children)
			{
				if (Child.Timing == EEffectTiming::OnExpire)
				{
					DueEffects.Add(Child.Effect);
					DueSources.Add(Status.Source);
				}
			}

			EndedStatuses.Add(Status.Template);
			Statuses.RemoveAt(Index);
			continue;
		}

		++Index;
	}

	// A status's children carry its source id, so ending the status removes exactly what it added.
	for (const FName Ended : EndedStatuses)
	{
		RemoveStatModifier(Ended);
	}

	for (int32 Index = 0; Index < DueEffects.Num(); ++Index)
	{
		Context.Instigator = DueSources.IsValidIndex(Index) ? DueSources[Index] : nullptr;
		URecipeEffectRunner::Apply(Context, DueEffects[Index], nullptr);
	}

	for (const FName Ticked : TickNotifications)
	{
		OnStatusTicked.Broadcast(Ticked);
	}

	for (int32 Index = 0; Index < AbsorbPools.Num(); )
	{
		FAbsorbPool& Pool = AbsorbPools[Index];
		if (Pool.bTimed)
		{
			Pool.RemainingSeconds -= DeltaSeconds;
			if (Pool.RemainingSeconds <= 0.f)
			{
				AbsorbPools.RemoveAt(Index);
				continue;
			}
		}

		++Index;
	}

	for (int32 Index = 0; Index < StatModifiers.Num(); )
	{
		FStatModifier& Modifier = StatModifiers[Index];
		if (Modifier.bTimed)
		{
			Modifier.RemainingSeconds -= DeltaSeconds;
			if (Modifier.RemainingSeconds <= 0.f)
			{
				StatModifiers.RemoveAt(Index);
				continue;
			}
		}

		++Index;
	}

	if (bVisibilityTimed)
	{
		VisibilityRemaining -= DeltaSeconds;
		if (VisibilityRemaining <= 0.f)
		{
			bVisibilityTimed = false;
			VisibilityAlpha = 1.f;
		}
	}
}

void UStatusEffectComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// Timers are authoritative: a client showing a status reads its replicated remaining time, it does not
	// run its own clock and drift away from the server.
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	AdvanceTime(DeltaTime);
}
