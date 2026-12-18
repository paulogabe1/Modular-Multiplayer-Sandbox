// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/Components/WishCraftCombatFeedbackComponent.h"

#include "Abilities/RecipeTypes.h"
#include "Animation/AnimInstance.h"
#include "Camera/CameraShakeBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/Components/WishCraftDamageNumberComponent.h"
#include "Core/RecipeSettings.h"
#include "Data/RecipeCosmeticsDataAsset.h"
#include "Data/RecipeDefinitions.h"
#include "Data/RulesetDataAsset.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Match/HealthComponent.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

UWishCraftCombatFeedbackComponent::UWishCraftCombatFeedbackComponent()
{
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
}

void UWishCraftCombatFeedbackComponent::BeginPlay()
{
	Super::BeginPlay();

	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	// OnHealthChanged fires on the server from ApplyDamage and on every client from OnRep_Health,
	// which is what makes damage feedback visible to the player who took it.
	if (UHealthComponent* HealthComponent = Owner->FindComponentByClass<UHealthComponent>())
	{
		// Seeded on every machine. Left at the sentinel a client would swallow its first replicated hit as
		// if it were a baseline, losing that hit's own sound, flash and shake; the flinch would still show,
		// because that one arrives as a multicast.
		LastKnownHealth = HealthComponent->GetHealth();
		HealthComponent->OnHealthChanged.AddDynamic(this, &UWishCraftCombatFeedbackComponent::HandleHealthChanged);
	}

	PlaySpawnFeedback();
}

void UWishCraftCombatFeedbackComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HitFlashTimer);
	}
}

void UWishCraftCombatFeedbackComponent::SetDeathPoseActive(bool bActive)
{
	bDeathPoseActive = bActive;
	if (bActive)
	{
		HitReactionRemaining = 0.f;
	}
}

void UWishCraftCombatFeedbackComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (HitReactionRemaining > 0.f)
	{
		HitReactionRemaining -= DeltaTime;
	}
}

void UWishCraftCombatFeedbackComponent::PlaySpawnFeedback()
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	if (USkeletalMeshComponent* AvatarMesh = Owner->FindComponentByClass<USkeletalMeshComponent>())
	{
		if (SpawnEffect)
		{
			UNiagaraFunctionLibrary::SpawnSystemAttached(SpawnEffect, AvatarMesh, NAME_None, FVector::ZeroVector,
				FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, /*bAutoDestroy*/ true);
		}
	}

	if (SpawnSound)
	{
		UGameplayStatics::PlaySoundAtLocation(Owner, SpawnSound, Owner->GetActorLocation());
	}
}

void UWishCraftCombatFeedbackComponent::HandleHealthChanged(float NewHealth, float MaxHealth)
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	// A hit is a decrease. OnHealthChanged also fires for a respawn refill and for the first
	// replicated value, and neither of those should spawn an impact effect.
	const bool bTookDamage = LastKnownHealth >= 0.f && NewHealth < LastKnownHealth;
	const float DamageAmount = LastKnownHealth >= 0.f ? LastKnownHealth - NewHealth : 0.f;
	LastKnownHealth = NewHealth;

	if (!bTookDamage)
	{
		return;
	}

	// The number goes out before the tick gate below: a status tick deliberately takes no flash, sound or shake,
	// but the damage it did is still something the player has to be able to read.
	if (UWishCraftDamageNumberComponent* DamageNumbers = Owner->FindComponentByClass<UWishCraftDamageNumberComponent>())
	{
		DamageNumbers->ShowDamage(DamageAmount);
	}

	const UHealthComponent* HealthComponent = Owner->FindComponentByClass<UHealthComponent>();

	// A status tick damages through this same path and marks itself as a tick, so a burning player takes no
	// flash, no sound and no shake: a Burn ticking every 0.1s would otherwise fire hit feedback fifty times over
	// its five seconds, and the camera would shake for the whole duration.
	if (HealthComponent && !HealthComponent->WasLastDamageHit())
	{
		return;
	}

	// The server owns the hit and picks the clip; every machine plays what the multicast hands it.
	if (Owner->HasAuthority() && NewHealth > 0.f && HitReactionAnimations.Num() > 0)
	{
		MulticastHitReaction(FMath::RandRange(0, HitReactionAnimations.Num() - 1));
	}

	BeginHitFlash();

	if (USkeletalMeshComponent* AvatarMesh = Owner->FindComponentByClass<USkeletalMeshComponent>())
	{
		if (HitEffect)
		{
			UNiagaraFunctionLibrary::SpawnSystemAttached(HitEffect, AvatarMesh, NAME_None, FVector::ZeroVector,
				FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, /*bAutoDestroy*/ true);
		}
	}

	if (HitSound)
	{
		UGameplayStatics::PlaySoundAtLocation(Owner, HitSound, Owner->GetActorLocation());
	}

	if (UWorld* World = GetWorld())
	{
		if (ImpactShakeClass)
		{
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			{
				APlayerController* PlayerController = It->Get();
				if (PlayerController && PlayerController->IsLocalController())
				{
					PlayerController->ClientStartCameraShake(ImpactShakeClass.Get(), HitShakeScale);
				}
			}
		}
	}

	UE_LOG(LogSandbox, Log, TEXT("Damage feedback for %s (%.0f/%.0f, %s)"),
		*GetNameSafe(Owner), NewHealth, MaxHealth, Owner->HasAuthority() ? TEXT("server") : TEXT("client"));
}

void UWishCraftCombatFeedbackComponent::MulticastHitReaction_Implementation(int32 AnimIndex)
{
	AActor* Owner = GetOwner();
	USkeletalMeshComponent* AvatarMesh = Owner ? Owner->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
	if (!AvatarMesh || !HitReactionAnimations.IsValidIndex(AnimIndex) || !HitReactionAnimations[AnimIndex].Animation)
	{
		return;
	}

	// One flinch at a time: restarting on every hit of a burst reads as a stutter, not a stagger.
	if (HitReactionRemaining > 0.f || bDeathPoseActive)
	{
		return;
	}

	UAnimInstance* AnimInstance = AvatarMesh->GetAnimInstance();
	if (!AnimInstance)
	{
		return;
	}

	const FWishCraftAnimationPlayback& Reaction = HitReactionAnimations[AnimIndex];
	UAnimSequenceBase* ReactionClip = Reaction.Animation;

	// Through the slot, not PlayAnimation: the slot blends the flinch over locomotion and hands the pose
	// back when it ends, so the mesh never leaves AnimBP mode and cannot be left in a bind pose.
	AnimInstance->PlaySlotAnimationAsDynamicMontage(ReactionClip, HitReactionSlot, Reaction.BlendIn,
		Reaction.BlendOut, Reaction.PlayRate, Reaction.LoopCount);

	// The gate has to last as long as the flinch actually takes at the rate and loop count it plays at.
	const float ReactionRate = FMath::IsNearlyZero(Reaction.PlayRate) ? 1.f : FMath::Abs(Reaction.PlayRate);
	const int32 ReactionLoops = FMath::Max(1, Reaction.LoopCount);
	HitReactionRemaining = FMath::Max(0.05f,
		ReactionClip->GetPlayLength() * static_cast<float>(ReactionLoops) / ReactionRate);

	UE_LOG(LogSandbox, Log, TEXT("Hit reaction %s on %s (%.2fs)"), *GetNameSafe(ReactionClip),
		*GetNameSafe(Owner), HitReactionRemaining);
}

void UWishCraftCombatFeedbackComponent::BeginHitFlash()
{
	AActor* Owner = GetOwner();
	USkeletalMeshComponent* AvatarMesh = Owner ? Owner->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
	if (!AvatarMesh || !HitFlashMaterial)
	{
		return;
	}

	// Overlay pass: the body keeps its own material underneath, so there is nothing to cache and restore and a
	// second hit inside the first simply restarts the timer.
	AvatarMesh->SetOverlayMaterial(HitFlashMaterial);
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(HitFlashTimer, this, &UWishCraftCombatFeedbackComponent::EndHitFlash,
			FMath::Max(0.f, HitFlashSeconds), false);
	}
}

void UWishCraftCombatFeedbackComponent::EndHitFlash()
{
	if (AActor* Owner = GetOwner())
	{
		if (USkeletalMeshComponent* AvatarMesh = Owner->FindComponentByClass<USkeletalMeshComponent>())
		{
			AvatarMesh->SetOverlayMaterial(nullptr);
		}
	}
}

void UWishCraftCombatFeedbackComponent::MulticastPlayDeliveryImpact_Implementation(FVector ImpactLocation,
	FRotator ImpactRotation, EDelivery Delivery, EElement Element, FName Form, float ShakeScale)
{
	const URecipeCosmeticsDataAsset* Cosmetics = URecipeSettings::GetCosmetics();
	UWorld* World = GetWorld();
	if (!Cosmetics || !World)
	{
		return;
	}

	const FDeliveryCosmetics* Row = Cosmetics->FindBody(Delivery, Form);
	if (!Row)
	{
		UE_LOG(LogSandbox, Warning, TEXT("No cosmetic row for delivery %s; nothing plays where it landed."),
			*RecipeText::Delivery(Delivery));
		return;
	}

	FResolvedDeliveryCosmetics Resolved;
	Row->Resolve(Resolved);

	// The element travels as an identity, not a colour: every machine reads the same ruleset row, so the flat
	// colours and the gradients that follow come from one place.
	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();
	const UElementDefinition* Definition = Rules ? Rules->FindElement(Element) : nullptr;

	if (Resolved.ImpactEffect)
	{
		if (UNiagaraComponent* Impact = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World,
			Resolved.ImpactEffect, ImpactLocation, ImpactRotation, FVector(1.f), /*bAutoDestroy*/ true))
		{
			URecipeCosmeticsDataAsset::ApplyElementLook(Impact, Definition, Cosmetics->FallbackColor);
		}
	}

	// The element's own landing wins over the delivery's: fire and water arrive the same way and still land
	// differently. The delivery row stays the fallback for an element with nothing authored.
	USoundBase* LandingSound = Definition && Definition->ImpactSound ? Definition->ImpactSound.Get() : Resolved.ImpactSound.Get();
	if (LandingSound)
	{
		UGameplayStatics::PlaySoundAtLocation(GetOwner(), LandingSound, ImpactLocation);
	}

	if (Resolved.ImpactShake && ShakeScale > 0.f)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* PlayerController = It->Get();
			if (PlayerController && PlayerController->IsLocalController())
			{
				PlayerController->ClientStartCameraShake(Resolved.ImpactShake.Get(), ShakeScale);
			}
		}
	}
}
