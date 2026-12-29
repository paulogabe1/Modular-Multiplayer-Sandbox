// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/Components/WishCraftCombatFeedbackComponent.h"

#include "Abilities/RecipeTypes.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Camera/CameraShakeBase.h"
#include "Combat/ReactionRootMotionMove.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/Components/WishCraftDamageNumberComponent.h"
#include "Core/Components/WishCraftLocomotionComponent.h"
#include "Core/RecipeSettings.h"
#include "Data/RecipeCosmeticsDataAsset.h"
#include "Data/RecipeDefinitions.h"
#include "Data/RulesetDataAsset.h"
#include "DefaultMovementSet/LayeredMoves/AnimRootMotionLayeredMove.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Match/HealthComponent.h"
#include "Materials/MaterialInterface.h"
#include "MoveLibrary/PlayMoverMontageCallbackProxy.h"
#include "MoverComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "PhysicsControlComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "UObject/UnrealType.h"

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
		ReactionPoseCache.Reset();
		bHasPendingHitReaction = false;
		PendingNamedHitReaction = NAME_None;
		PendingReactionRateScale = 1.f;
		PendingAttackerLocation = FVector::ZeroVector;
		bReactionLockActive = false;
		bRagdollPending = false;
	}
}

void UWishCraftCombatFeedbackComponent::SetPendingHitReaction(EHitReactionType ReactionType, EHitReactionDirection Direction,
	FName NamedReaction, float ReactionRateScale, FVector AttackerLocation)
{
	PendingHitReaction = ReactionType;
	PendingHitReactionDirection = Direction;
	PendingNamedHitReaction = NamedReaction;
	PendingReactionRateScale = ReactionRateScale;
	PendingAttackerLocation = AttackerLocation;
	bHasPendingHitReaction = true;
}

bool UWishCraftCombatFeedbackComponent::IsHitReactionActive() const
{
	return HitReactionRemaining > 0.f;
}

void UWishCraftCombatFeedbackComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (HitReactionRemaining > 0.f)
	{
		HitReactionRemaining -= DeltaTime;
		if (HitReactionRemaining <= 0.f)
		{
			bReactionLockActive = false;
			if (bRagdollPending)
			{
				bRagdollPending = false;
				EnterReactionRagdoll();
			}
		}
	}

	if (HitReactionRemaining > 0.f)
	{
		if (AActor* Owner = GetOwner())
		{
			if (USkeletalMeshComponent* AvatarMesh = Owner->FindComponentByClass<USkeletalMeshComponent>())
			{
				SampleReactionPose(*AvatarMesh);
			}
		}
	}
}

void UWishCraftCombatFeedbackComponent::HandleRagdollNotify(USkeletalMeshComponent& AvatarMesh, const UAnimMontage& Montage)
{
	const UAnimInstance* AnimInstance = AvatarMesh.GetAnimInstance();
	const FAnimMontageInstance* MontageInstance = AnimInstance ? AnimInstance->GetActiveInstanceForMontage(&Montage) : nullptr;
	if (!MontageInstance || !HasBegunPlay())
	{
		return;
	}

	const float Position = MontageInstance->GetPosition();
	const float PlayRate = MontageInstance->GetPlayRate() * Montage.RateScale;
	const float Remaining = PlayRate >= 0.f ? Montage.GetPlayLength() - Position : Position;
	const float BlendSeconds = FMath::Abs(PlayRate) > UE_SMALL_NUMBER ? FMath::Max(0.f, Remaining) / FMath::Abs(PlayRate) : 0.f;
	EnterReactionRagdoll(BlendSeconds);
}

void UWishCraftCombatFeedbackComponent::SampleReactionPose(USkeletalMeshComponent& AvatarMesh)
{
	const UPhysicsAsset* PhysicsAsset = AvatarMesh.GetPhysicsAsset();
	if (!PhysicsAsset)
	{
		return;
	}

	for (const USkeletalBodySetup* BodySetup : PhysicsAsset->SkeletalBodySetups)
	{
		const int32 BoneIndex = BodySetup ? AvatarMesh.GetBoneIndex(BodySetup->BoneName) : INDEX_NONE;
		if (BoneIndex != INDEX_NONE)
		{
			ReactionPoseCache.Add(BodySetup->BoneName, AvatarMesh.GetBoneTransform(BoneIndex));
		}
	}
}

void UWishCraftCombatFeedbackComponent::ApplyReactionVelocityToRagdoll(USkeletalMeshComponent& AvatarMesh,
	const TMap<FName, FTransform>& CurrentPoses, float DeltaSeconds, const FVector& RootVelocity) const
{
	// The bodies are handed from the animation to pure simulation from the pose they are frozen in. Comparing the
	// pose at the notify with the pose sampled on the previous frame gives each body the velocity it was already
	// travelling at: its own rotation and movement plus the capsule's root-motion velocity, which the Mover has
	// already applied to both poses (hence added back separately). Without it the bodies would twist and stall
	// at the notify and only the capsule's velocity would survive.
	const bool bHasAnimationStep = DeltaSeconds > UE_KINDA_SMALL_NUMBER && DeltaSeconds < 0.25f && CurrentPoses.Num() > 0;
	int32 SimulatedBodies = 0;
	int32 BodiesWithVelocity = 0;

	for (const TPair<FName, FTransform>& Current : CurrentPoses)
	{
		FBodyInstance* Body = AvatarMesh.GetBodyInstance(Current.Key);
		if (!Body || !Body->bSimulatePhysics || Body->WeldParent != nullptr)
		{
			continue;
		}
		++SimulatedBodies;

		const FTransform* Previous = bHasAnimationStep ? ReactionPoseCache.Find(Current.Key) : nullptr;
		const FVector LinearVelocity = Previous
			? (Current.Value.GetLocation() - Previous->GetLocation()) / DeltaSeconds + RootVelocity
			: RootVelocity;
		FVector AngularVelocity = FVector::ZeroVector;
		if (Previous)
		{
			FQuat RotationDelta = Current.Value.GetRotation() * Previous->GetRotation().Inverse();
			RotationDelta.Normalize();
			RotationDelta.EnforceShortestArcWith(FQuat::Identity);
			AngularVelocity = RotationDelta.ToRotationVector() / DeltaSeconds;
		}

		if (AngularVelocity.ContainsNaN() || LinearVelocity.ContainsNaN())
		{
			Body->SetLinearVelocity(RootVelocity, false);
			Body->SetAngularVelocityInRadians(FVector::ZeroVector, false);
			continue;
		}

		Body->SetLinearVelocity(LinearVelocity, false);
		Body->SetAngularVelocityInRadians(AngularVelocity, false);
		if (Previous)
		{
			++BodiesWithVelocity;
		}
	}

	if (SimulatedBodies == 0)
	{
		// No body could be driven individually (no physics asset or no simulated bodies): fall back to the speed
		// the capsule itself was moving at.
		AvatarMesh.SetAllPhysicsLinearVelocity(RootVelocity);
		AvatarMesh.SetAllPhysicsAngularVelocityInRadians(FVector::ZeroVector);
	}
	else if (BodiesWithVelocity == 0)
	{
		UE_LOG(LogSandbox, Log, TEXT("Ragdoll on %s had no previous pose to measure against; carried %.0f cm/s."),
			*GetNameSafe(GetOwner()), RootVelocity.Size());
	}
}

void UWishCraftCombatFeedbackComponent::EnterReactionRagdoll(TOptional<float> MontageTailSeconds)
{
	AActor* Owner = GetOwner();
	if (!Owner || bDeathPoseActive)
	{
		return;
	}

	UMoverComponent* Mover = Owner->FindComponentByClass<UMoverComponent>();
	if (Mover && Mover->GetNextMovementModeName() == FName(TEXT("Ragdoll")))
	{
		return;
	}

	// The inherited GASP event sets up physics, movement mode, and get-up handling.
	UFunction* TriggerRagdoll = Owner->FindFunction(FName(TEXT("TriggerRagdoll")));
	if (!TriggerRagdoll)
	{
		UE_LOG(LogSandbox, Warning, TEXT("Hit reaction requested ragdoll, but %s has no TriggerRagdoll event."),
			*GetNameSafe(Owner));
		return;
	}

	bRagdollPending = false;
	bReactionLockActive = false;
	HitReactionRemaining = 0.f;
	const bool bFromMontage = MontageTailSeconds.IsSet();
	const float BlendSeconds = MontageTailSeconds.Get(0.f);
	TArray<uint8> Parms;
	Parms.SetNumZeroed(TriggerRagdoll->ParmsSize);

	for (TFieldIterator<FProperty> It(TriggerRagdoll); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		FProperty* Property = *It;
		if (FBoolProperty* BoolProperty = CastField<FBoolProperty>(Property))
		{
			if (Property->GetName() == TEXT("StopActiveMontages"))
			{
				BoolProperty->SetPropertyValue_InContainer(Parms.GetData(), true);
			}
		}
		else if (FStructProperty* StructProperty = CastField<FStructProperty>(Property);
			StructProperty && StructProperty->Struct == FMontageBlendSettings::StaticStruct())
		{
			const FStructProperty* SourceProperty = FindFProperty<FStructProperty>(Owner->GetClass(), TEXT("DefaultRagdollMontageBlendOut"));
			FMontageBlendSettings BlendSettings;
			if (SourceProperty && SourceProperty->Struct == StructProperty->Struct)
			{
				BlendSettings = *SourceProperty->ContainerPtrToValuePtr<FMontageBlendSettings>(Owner);
			}
			if (bFromMontage)
			{
				BlendSettings = FMontageBlendSettings(BlendSeconds);
				BlendSettings.BlendMode = EMontageBlendMode::Standard;
			}
			StructProperty->CopyCompleteValue(StructProperty->ContainerPtrToValuePtr<void>(Parms.GetData()), &BlendSettings);
		}
	}

	USkeletalMeshComponent* AvatarMesh = Owner->FindComponentByClass<USkeletalMeshComponent>();

	// Capture the velocity the body is moving at before the ragdoll takes over. On a root-motion montage this is
	// the Mover root-motion move's velocity, which is the direction the clip is carrying the character. The ragdoll
	// inherits it once TriggerRagdoll turns physics on, so the body keeps travelling along the root motion's path
	// and lets physics and friction settle it, instead of stopping dead where the notify fired.
	const FVector InheritedVelocity = Mover ? Mover->GetVelocity() : Owner->GetVelocity();

	// Sample where the animation currently holds every physics body. Together with the pose sampled on the previous
	// frame this becomes each body's own velocity, so the ragdoll starts from the exact pose with the momentum the
	// animation already had instead of blending out of it.
	TMap<FName, FTransform> CurrentPoses;
	if (AvatarMesh)
	{
		if (const UPhysicsAsset* PhysicsAsset = AvatarMesh->GetPhysicsAsset())
		{
			for (const USkeletalBodySetup* BodySetup : PhysicsAsset->SkeletalBodySetups)
			{
				const int32 BoneIndex = BodySetup ? AvatarMesh->GetBoneIndex(BodySetup->BoneName) : INDEX_NONE;
				if (BoneIndex != INDEX_NONE)
				{
					CurrentPoses.Add(BodySetup->BoneName, AvatarMesh->GetBoneTransform(BoneIndex));
				}
			}
		}
	}

	if (AvatarMesh && !AvatarMesh->GetComponentSpaceTransforms().IsEmpty())
	{
		AvatarMesh->UpdateKinematicBonesToAnim(AvatarMesh->GetComponentSpaceTransforms(),
			ETeleportType::TeleportPhysics, false, EAllowKinematicDeferral::DisallowDeferral);
	}

	if (bFromMontage && Mover)
	{
		Mover->CancelFeaturesWithTag(Mover_AnimRootMotion_Montage);
	}
	Owner->ProcessEvent(TriggerRagdoll, Parms.GetData());

	if (bFromMontage)
	{
		// The GASP Ragdoll profile turns on an active ragdoll: ParentSpace angular controls that torque every body
		// toward the AnimBP's ragdoll poses (lying on the floor). A reaction ragdoll has just been thrown mid-move,
		// so those springs twist it out of the pose it was in rather than letting it keep flying and fall. Keep the
		// controls off so the body is passive; the get-up flow re-applies a physics profile when the mode exits.
		if (UPhysicsControlComponent* PhysicsControl = Owner->FindComponentByClass<UPhysicsControlComponent>())
		{
			PhysicsControl->SetControlsInSetEnabled(FName(TEXT("ParentSpace")), false);
		}
	}

	if (AvatarMesh)
	{
		ApplyReactionVelocityToRagdoll(*AvatarMesh, CurrentPoses, GetWorld()->GetDeltaSeconds(), InheritedVelocity);
	}

	if (bFromMontage)
	{
		UE_LOG(LogSandbox, Log, TEXT("Montage notify started ragdoll on %s with the animation's momentum (%.0f cm/s)."),
			*GetNameSafe(Owner), InheritedVelocity.Size());
	}
	else
	{
		UE_LOG(LogSandbox, Log, TEXT("Hit reaction ended; entering ragdoll on %s."), *GetNameSafe(Owner));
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

	// The server owns the hit and picks the reaction; every machine plays what the multicast hands it.
	// An attack that just landed leaves its strength and side as a pending directional reaction; without one
	// (a status, a fall, any damage that is not a swing) the generic pool supplies a random flinch.
	const EHitReactionType RequestedType = bHasPendingHitReaction ? PendingHitReaction : EHitReactionType::Generic;
	const EHitReactionDirection RequestedDirection = bHasPendingHitReaction ? PendingHitReactionDirection : EHitReactionDirection::Front;
	const FName RequestedNamedReaction = bHasPendingHitReaction ? PendingNamedHitReaction : NAME_None;
	const float RequestedRateScale = bHasPendingHitReaction ? PendingReactionRateScale : 1.f;
	const FVector RequestedAttackerLocation = bHasPendingHitReaction ? PendingAttackerLocation : FVector::ZeroVector;
	bHasPendingHitReaction = false;
	PendingNamedHitReaction = NAME_None;
	PendingReactionRateScale = 1.f;
	PendingAttackerLocation = FVector::ZeroVector;

	if (Owner->HasAuthority() && NewHealth > 0.f)
	{
		const int32 PoolIndex = HitReactionAnimations.Num() > 0 ? FMath::RandRange(0, HitReactionAnimations.Num() - 1) : INDEX_NONE;
		// None without a name is the override list leaving this hit without a reaction: no multicast at all.
		// A name is resolved on its own, even when the attack's HitReaction is None (the usual override setup).
		const bool bWantsReaction = RequestedNamedReaction != NAME_None
			|| (RequestedType != EHitReactionType::None
				&& (RequestedType != EHitReactionType::Generic || PoolIndex != INDEX_NONE));
		if (bWantsReaction)
		{
			MulticastHitReaction(RequestedType, RequestedDirection, PoolIndex, RequestedNamedReaction, RequestedRateScale,
				RequestedAttackerLocation);
		}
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

const FWishCraftAnimationPlayback* FHitReactionClipSet::Find(EHitReactionDirection Direction) const
{
	switch (Direction)
	{
	case EHitReactionDirection::Front: return &Front;
	case EHitReactionDirection::Back: return &Back;
	case EHitReactionDirection::Left: return &Left;
	case EHitReactionDirection::Right: return &Right;
	default: return nullptr;
	}
}

const FWishCraftAnimationPlayback* UWishCraftCombatFeedbackComponent::FindDirectionalHitReaction(
	EHitReactionType ReactionType, EHitReactionDirection Direction) const
{
	switch (ReactionType)
	{
	case EHitReactionType::Body: return BodyHitReactions.Find(Direction);
	case EHitReactionType::Head: return HeadHitReactions.Find(Direction);
	case EHitReactionType::Heavy: return HeavyHitReactions.Find(Direction);
	default: return nullptr;
	}
}

namespace
{
	/**
	 * Plays a reaction montage on the Mover's visual mesh and queues the root-motion move that carries the capsule
	 * along it. The engine's montage proxy queues FLayeredMove_AnimRootMotion, which reports Mover.AnimRootMotion; in
	 * the falling mode that tag makes Mover drop the vertical root motion and keep gravity's own vertical velocity,
	 * so a reaction that leaves the floor stops following its authored rise and fall and flies off ballistically.
	 * FReactionRootMotionMove keeps the vertical component while airborne.
	 */
	void PlayReactionMontage(UMoverComponent& Mover, USkeletalMeshComponent& FallbackMesh, UAnimMontage& Montage, float PlayRate, float BlendOut)
	{
		USkeletalMeshComponent* Mesh = Cast<USkeletalMeshComponent>(Mover.GetPrimaryVisualComponent());
		if (!Mesh)
		{
			Mesh = &FallbackMesh;
		}
		UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
		if (!AnimInstance)
		{
			return;
		}

		AnimInstance->Montage_Play(&Montage, PlayRate, EMontagePlayReturnType::MontageLength, 0.f, true);
		if (!Montage.HasRootMotion() || FMath::IsNearlyZero(Montage.RateScale) || PlayRate == 0.f)
		{
			return;
		}

		FAnimMontageInstance* MontageInstance = AnimInstance->GetActiveInstanceForMontage(&Montage);
		if (!MontageInstance)
		{
			return;
		}

		// Only one root-motion montage move may be active: cancel the previous one and stop the mesh applying its own.
		Mover.CancelFeaturesWithTag(Mover_AnimRootMotion_Montage, /*bExactMatch*/ false);
		MontageInstance->PushDisableRootMotion();

		const float StartPosition = MontageInstance->GetPosition();
		TSharedPtr<FReactionRootMotionMove> Move = MakeShared<FReactionRootMotionMove>();
		Move->MontageState.Montage = &Montage;
		Move->MontageState.PlayRate = PlayRate;
		Move->MontageState.StartingMontagePosition = StartPosition;
		Move->MontageState.CurrentPosition = StartPosition;
		Move->MontageState.BlendOutTimeSeconds = BlendOut;
		Move->MontageState.bEnableAutoBlendOut = Montage.CompositeSections.IsEmpty() || Montage.CompositeSections.Last().NextSectionName.IsNone();
		const float RemainingSeconds = PlayRate > 0.f ? Montage.GetPlayLength() - StartPosition : StartPosition;
		Move->DurationMs = (RemainingSeconds / FMath::Abs(PlayRate)) / Montage.RateScale * 1000.f;
		Move->MixMode = EMoveMixMode::OverrideAll;
		Mover.QueueLayeredMove(FQueueLayeredMoveParams(Move));
	}

	/**
	 * Turns a hit character to face a world point, the attacker that just landed the blow. A zero point means there
	 * is no attacker to face. The pawn's locomotion component owns the turn so Mover holds the new facing.
	 */
	void FaceTowardHitSource(AActor& Character, const FVector& AttackerLocation)
	{
		if (AttackerLocation.IsNearlyZero())
		{
			return;
		}

		if (UWishCraftLocomotionComponent* Locomotion = UWishCraftLocomotionComponent::Find(&Character))
		{
			Locomotion->FaceToward(AttackerLocation);
			return;
		}

		FVector ToAttacker = AttackerLocation - Character.GetActorLocation();
		ToAttacker.Z = 0.0;
		if (ToAttacker.IsNearlyZero())
		{
			return;
		}

		Character.SetActorRotation(FRotator(0.f, ToAttacker.Rotation().Yaw, 0.f));
	}
}

void UWishCraftCombatFeedbackComponent::MulticastHitReaction_Implementation(EHitReactionType ReactionType,
	EHitReactionDirection Direction, int32 AnimIndex, FName NamedReaction, float ReactionRateScale, FVector AttackerLocation)
{
	AActor* Owner = GetOwner();
	if (!Owner || bDeathPoseActive)
	{
		return;
	}

	// A body that is already ragdolling (or queued for it) is governed by physics and its get-up flow:
	// a hit reaction must not steer it back toward the attacker or play a flinch over the ragdoll pose.
	if (UMoverComponent* Mover = Owner->FindComponentByClass<UMoverComponent>())
	{
		if (Mover->GetNextMovementModeName() == FName(TEXT("Ragdoll")))
		{
			return;
		}
	}

	// Every landed hit turns the victim toward its attacker, before the clip (and any root motion it carries) starts.
	// Done before the reaction lock so each hit of a multi-hit attack re-aims the victim at the attacker.
	FaceTowardHitSource(*Owner, AttackerLocation);

	USkeletalMeshComponent* AvatarMesh = Owner->FindComponentByClass<USkeletalMeshComponent>();
	if (!AvatarMesh)
	{
		return;
	}

	// A launch or an exclusive named reaction owns the body for its whole clip: nothing else may pull the pose
	// or the root motion away while it plays. This is also what stops a later hit of the same multi-hit attack
	// from restarting a clip that already covers the whole attack.
	if (bReactionLockActive)
	{
		return;
	}

	// A named reaction wins when the attack asked for one and the victim has that entry; otherwise the directional
	// clip wins when the victim has one for that strength and side, the launch uses its own clip, and an empty slot
	// falls back to the generic pool so a character without the clip still flinches.
	const FNamedHitReaction* Named = NamedReaction.IsNone() ? nullptr : NamedHitReactions.Find(NamedReaction);
	if (!NamedReaction.IsNone() && !Named)
	{
		UE_LOG(LogSandbox, Warning, TEXT("Hit reaction '%s' is not defined on %s; falling back to reaction type %d."),
			*NamedReaction.ToString(), *GetNameSafe(Owner), static_cast<int32>(ReactionType));
	}
	const bool bNamed = Named && Named->Playback.Animation;
	// None means the override list left this hit without a reaction; only a named entry can answer it.
	if (!bNamed && ReactionType == EHitReactionType::None)
	{
		return;
	}
	const FWishCraftAnimationPlayback* Reaction = bNamed
		? &Named->Playback
		: (ReactionType == EHitReactionType::Launch ? &LaunchHitReaction : FindDirectionalHitReaction(ReactionType, Direction));
	if (!bNamed && (!Reaction || !Reaction->Animation))
	{
		Reaction = HitReactionAnimations.IsValidIndex(AnimIndex) ? &HitReactionAnimations[AnimIndex] : nullptr;
	}
	if (!Reaction || !Reaction->Animation)
	{
		return;
	}

	// A directional or named combo reaction may interrupt the flinch already playing, so every landed combo hit reads.
	// Generic reactions stay one at a time: restarting on every tick of a burst reads as a stutter, not a stagger.
	const bool bDirectional = bNamed || ReactionType != EHitReactionType::Generic;
	if (!bDirectional && HitReactionRemaining > 0.f)
	{
		return;
	}

	const bool bExclusive = bNamed ? Named->bExclusive : ReactionType == EHitReactionType::Launch;

	UAnimInstance* AnimInstance = AvatarMesh->GetAnimInstance();
	if (!AnimInstance)
	{
		return;
	}

	UAnimSequenceBase* ReactionClip = Reaction->Animation;
	float ReactionRate = FMath::IsNearlyZero(Reaction->PlayRate) ? 1.f : FMath::Abs(Reaction->PlayRate);
	if (bExclusive)
	{
		// An exclusive clip covers the attack, so it plays at the attacker's animation speed. Non-exclusive
		// flinches keep their own PlayRate and are independent of the swing that caused them.
		ReactionRate *= ReactionRateScale > 0.f ? ReactionRateScale : 1.f;
	}
	const float ReactionBlendIn = FMath::Max(0.f, Reaction->BlendIn);
	const float ReactionBlendOut = FMath::Max(0.f, Reaction->BlendOut);
	const int32 ReactionLoops = FMath::Max(1, Reaction->LoopCount);

	if (UAnimMontage* ReactionMontage = Cast<UAnimMontage>(ReactionClip))
	{
		// A root-motion reaction (the launch) plays as a montage the Mover carries the capsule along, so the body
		// leaves the floor and lands with the clip instead of the mesh flying off a grounded capsule.
		if (UMoverComponent* Mover = Owner->FindComponentByClass<UMoverComponent>())
		{
			if (Mover->IsBackendAsync())
			{
				// The proxy picks the sim-driven move variant the async backend needs.
				HitReactionMontageProxy = UPlayMoverMontageCallbackProxy::CreateProxyObjectForPlayMoverMontage(Mover,
					ReactionMontage, ReactionRate, 0.f, NAME_None, true, ReactionBlendOut);
			}
			else
			{
				PlayReactionMontage(*Mover, *AvatarMesh, *ReactionMontage, ReactionRate, ReactionBlendOut);
			}
		}
		else
		{
			AnimInstance->Montage_Play(ReactionMontage, ReactionRate, EMontagePlayReturnType::MontageLength, 0.f, true);
		}
	}
	else
	{
		// Through the slot, not PlayAnimation: the slot blends the flinch over locomotion and hands the pose
		// back when it ends, so the mesh never leaves AnimBP mode and cannot be left in a bind pose.
		AnimInstance->PlaySlotAnimationAsDynamicMontage(ReactionClip, HitReactionSlot, ReactionBlendIn,
			ReactionBlendOut, ReactionRate, ReactionLoops);
	}

	// The gate has to last as long as the flinch actually takes at the rate and loop count it plays at.
	HitReactionRemaining = FMath::Max(0.05f,
		ReactionClip->GetPlayLength() * static_cast<float>(ReactionLoops) / ReactionRate);
	bReactionLockActive = bExclusive;
	// A named exclusive reaction can hand the body over to the ragdoll once its clip has played out.
	bRagdollPending = bExclusive && bNamed && Named->bRagdollAfter;

	UE_LOG(LogSandbox, Log, TEXT("Hit reaction %s on %s (%.2fs, type %d dir %d, named %s)"), *GetNameSafe(ReactionClip),
		*GetNameSafe(Owner), HitReactionRemaining, static_cast<int32>(ReactionType), static_cast<int32>(Direction),
		bNamed ? *NamedReaction.ToString() : TEXT("none"));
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
