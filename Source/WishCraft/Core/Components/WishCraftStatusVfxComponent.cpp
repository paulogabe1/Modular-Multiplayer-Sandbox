// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/Components/WishCraftStatusVfxComponent.h"

#include "Components/CapsuleComponent.h"
#include "Core/RecipeSettings.h"
#include "Data/RecipeCosmeticsDataAsset.h"
#include "Data/RecipeDefinitions.h"
#include "Data/RulesetDataAsset.h"
#include "Effects/StatusEffectComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "Sound/SoundBase.h"

UWishCraftStatusVfxComponent::UWishCraftStatusVfxComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
}

FVector UWishCraftStatusVfxComponent::ShieldFeetOffset() const
{
	const AActor* Owner = GetOwner();
	const UCapsuleComponent* Capsule = Owner ? Owner->FindComponentByClass<UCapsuleComponent>() : nullptr;
	return FVector(0.f, 0.f, Capsule ? -Capsule->GetScaledCapsuleHalfHeight() : -96.f);
}

void UWishCraftStatusVfxComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	UpdateShieldAura();
	UpdateStatusVfx();
}

void UWishCraftStatusVfxComponent::UpdateShieldAura()
{
	AActor* Owner = GetOwner();
	const UStatusEffectComponent* StatusEffects = Owner ? Owner->FindComponentByClass<UStatusEffectComponent>() : nullptr;
	if (!Owner || !StatusEffects)
	{
		return;
	}

	// The shell an Absorb wears is the Absorb's own data now, not a delivery cosmetic: what a shield looks like
	// belongs with the effect that makes one, so it is authored on the effect's row.
	// The pools are replicated state with no change notification, so the aura asks them rather than the
	// pools telling the aura: that is what keeps UStatusEffectComponent free of cosmetic dependencies.
	const bool bShielded = StatusEffects->GetAbsorbRemaining() > 0.f;

	// A shield going up is an edge, not a state, and it is read off the same poll. It sits above the aura
	// below because the sound belongs to the shield, not to the shell the shield happens to be wearing.
	const bool bShieldRaised = bShielded && !bShieldWasUp;
	bShieldWasUp = bShielded;

	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();
	if (bShieldRaised && Rules)
	{
		if (const UElementDefinition* RaisedWith = Rules->FindElement(StatusEffects->GetShieldElement()))
		{
			if (RaisedWith->ShieldSound)
			{
				UGameplayStatics::PlaySoundAtLocation(Owner, RaisedWith->ShieldSound,
					Owner->GetActorLocation() + ShieldFeetOffset());
			}
		}
	}

	const UEffectDefinition* AbsorbDefinition = Rules ? Rules->FindEffect(EEffectType::Absorb) : nullptr;
	const URecipeCosmeticsDataAsset* Cosmetics = URecipeSettings::GetCosmetics();

	UNiagaraSystem* AuraSystem = AbsorbDefinition ? AbsorbDefinition->Effect : nullptr;
	if (!Cosmetics || !AuraSystem)
	{
		return;
	}

	if (bShielded && !ShieldAura)
	{
		// Never auto-destroyed: one component is worn for the whole match and switched on and off, since a
		// shield can be recast a second after the last one drained. The shell stands on the character's
		// lowest point, which is the ground the pawn stands on.
		ShieldAura = UNiagaraFunctionLibrary::SpawnSystemAttached(AuraSystem, Owner->GetRootComponent(), NAME_None,
			ShieldFeetOffset(), FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset,
			/*bAutoDestroy*/ false);

		if (ShieldAura)
		{
			// The tint is written below, on the first Tick that reads the pool's colour, so a recast with a
			// different element updates a shell that is already worn.
			LastShieldTint = FLinearColor(0.f, 0.f, 0.f, 0.f);
		}
	}

	if (!ShieldAura)
	{
		return;
	}

	// Spawned once and then worn for the match, but the lowest point moves when the character crouches or
	// is scaled, so the feet anchor is kept in step here. Written only when it differs.
	const FVector DesiredOffset = ShieldFeetOffset();
	if (!ShieldAura->GetRelativeLocation().Equals(DesiredOffset, 0.1f))
	{
		ShieldAura->SetRelativeLocation(DesiredOffset);
	}

	// The shield's element supplies both the colours and the parameter name they are written to, resolved
	// once so the flat tint and the gradients cannot disagree about which parameter they paint.
	const EElement ShieldElement = StatusEffects->GetShieldElement();
	const UElementDefinition* Element = Rules ? Rules->FindElement(ShieldElement) : nullptr;

	// A shield can be recast with another element while an older one still drains, so the colour is read
	// from the newest pool rather than baked in at spawn. A pool with no element carries zero alpha and keeps
	// the cosmetics asset's fallback colour.
	if (bShielded)
	{
		const FLinearColor Tint = StatusEffects->GetShieldColor();
		const FLinearColor Applied = Tint.A > 0.f ? Tint : Cosmetics->FallbackColor;
		const FElementColorParameter* Signature = Element ? Element->FindSignatureColor() : nullptr;
		const FName Parameter = Signature
			? UElementDefinition::QualifyParameterName(Signature->Parameter)
			: UElementDefinition::DefaultColorParameter();

		if (!Parameter.IsNone() && !Applied.Equals(LastShieldTint))
		{
			ShieldAura->SetVariableLinearColor(Parameter, Applied);
			LastShieldTint = Applied;
		}
	}

	// Written onto the component, not the shared system, so two players holding different elements disagree
	// here and nowhere else. Niagara reads a data interface only when it builds an instance, so this runs on
	// a recast rather than every Tick.
	if (ShieldElement != LastShieldElement)
	{
		LastShieldElement = ShieldElement;

		// One call paints the whole element look - flat colours, materials and every gradient - so every
		// emitter of the shell follows the element rather than the colours it was authored with.
		URecipeCosmeticsDataAsset::ApplyElementLook(ShieldAura, Element, Cosmetics->FallbackColor);
	}

	if (bShielded)
	{
		ShieldAura->Activate();
	}
	else if (!bShielded && ShieldAura->IsActive())
	{
		ShieldAura->Deactivate();
	}
}

/**
 * Deactivates and forgets every worn status effect whose status is no longer running.
 *
 * Deactivated rather than destroyed: the system stops emitting, plays out what it already has, and its own
 * bAutoDestroy collects the component once the last particle dies, so a burn tapers off instead of vanishing.
 */
static void RetireEndedStatusVfx(TMap<FName, TObjectPtr<UNiagaraComponent>>& Worn, const TArray<FName>& Active)
{
	TArray<FName> Ended;
	for (const TPair<FName, TObjectPtr<UNiagaraComponent>>& Pair : Worn)
	{
		if (!Active.Contains(Pair.Key))
		{
			Ended.Add(Pair.Key);
		}
	}

	for (const FName& Template : Ended)
	{
		if (TObjectPtr<UNiagaraComponent>* Found = Worn.Find(Template))
		{
			if (UNiagaraComponent* Component = Found->Get())
			{
				Component->Deactivate();
			}
		}

		Worn.Remove(Template);
	}
}

void UWishCraftStatusVfxComponent::UpdateStatusVfx()
{
	AActor* Owner = GetOwner();
	const UStatusEffectComponent* StatusEffects = Owner ? Owner->FindComponentByClass<UStatusEffectComponent>() : nullptr;
	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();
	if (!Owner || !StatusEffects || !Rules)
	{
		return;
	}

	// Statuses are replicated state, so this runs off the same list on the server and on every client.
	TArray<FName> Active;
	StatusEffects->GetActiveStatusNames(Active);

	// Retired before the wear pass, so a status that ended and was reapplied in the same Tick is not left bare.
	RetireEndedStatusVfx(StatusVfx, Active);
	RetireEndedStatusVfx(StatusRadiusVfx, Active);

	// One component per status, spawned once and then worn: the map is what stops a looping system being
	// restarted every Tick, which reads as a system that never stops rather than one that lasts the status.
	for (const FName& Template : Active)
	{
		if (StatusVfx.Contains(Template))
		{
			continue;
		}

		const UStatusTemplate* Status = Rules->FindStatus(Template);
		if (!Status || !Status->Effect)
		{
			continue;
		}

		if (UNiagaraComponent* Spawned = UNiagaraFunctionLibrary::SpawnSystemAttached(Status->Effect,
			Owner->GetRootComponent(), NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset, /*bAutoDestroy*/ true))
		{
			StatusVfx.Add(Template, Spawned);
		}
	}

	for (const FName& Template : Active)
	{
		if (StatusRadiusVfx.Contains(Template))
		{
			continue;
		}

		const UStatusTemplate* Status = Rules->FindStatus(Template);
		if (!Status || !Status->RadiusEffect)
		{
			continue;
		}

		// On the ground the pawn stands on, not around its middle: a radius is an area, not a body.
		if (UNiagaraComponent* Spawned = UNiagaraFunctionLibrary::SpawnSystemAttached(Status->RadiusEffect,
			Owner->GetRootComponent(), NAME_None, ShieldFeetOffset(), FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset, /*bAutoDestroy*/ true))
		{
			// The same universal name and size the Orb ring writes, so a status ring measures the same area an Orb
			// covers rather than carrying a number of its own.
			const URecipeSettings& Settings = URecipeSettings::Get();
			const FName RadiusParameter = UElementDefinition::QualifyParameterName(Settings.RadiusParameter);
			if (!RadiusParameter.IsNone())
			{
				Spawned->SetVariableFloat(RadiusParameter, Settings.OrbRadius);
			}

			StatusRadiusVfx.Add(Template, Spawned);
		}
	}
}
