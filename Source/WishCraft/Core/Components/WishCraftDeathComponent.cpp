// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/Components/WishCraftDeathComponent.h"

#include "Abilities/RecipeTypes.h"
#include "Animation/AnimSequence.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/Components/WishCraftCombatFeedbackComponent.h"
#include "Core/Components/WishCraftLocomotionComponent.h"
#include "Core/WishCraftGameMode.h"
#include "DefaultMovementSet/LayeredMoves/AnimRootMotionLayeredMove.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Match/HealthComponent.h"
#include "MoverComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "PhysicsControlComponent.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "UObject/UnrealType.h"

UWishCraftDeathComponent::UWishCraftDeathComponent()
{
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = false;
}

void UWishCraftDeathComponent::BeginPlay()
{
	Super::BeginPlay();

	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	// OnDeath fires on the server only (ApplyDamage is server-only).
	if (UHealthComponent* HealthComponent = Owner->FindComponentByClass<UHealthComponent>())
	{
		HealthComponent->OnDeath.AddDynamic(this, &UWishCraftDeathComponent::HandleDeath);
	}
}

void UWishCraftDeathComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DeathRagdollTimer);
	}
}

void UWishCraftDeathComponent::HandleDeath(AActor* Killer)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		return;
	}

	// The corpse stays possessed and driven until the respawn timer replaces it, so stop it walking away.
	if (UWishCraftLocomotionComponent* Locomotion = UWishCraftLocomotionComponent::Find(Owner))
	{
		Locomotion->StopMovement(true);
	}
	if (UMoverComponent* Mover = Owner->FindComponentByClass<UMoverComponent>())
	{
		// A reaction montage still carrying the body would keep applying its root motion to the capsule after death.
		Mover->CancelFeaturesWithTag(Mover_AnimRootMotion_Montage);
	}

	// Chosen here so every machine plays the same fall.
	const int32 DeathAnimIndex = DeathAnimations.Num() > 0
		? FMath::RandRange(0, DeathAnimations.Num() - 1)
		: INDEX_NONE;

	MulticastDeathFeedback(DeathAnimIndex);

	if (APawn* DeadPawn = Cast<APawn>(Owner))
	{
		if (AWishCraftGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AWishCraftGameMode>() : nullptr)
		{
			GameMode->HandlePlayerDeath(DeadPawn, Killer);
		}
	}
}

void UWishCraftDeathComponent::MulticastDeathFeedback_Implementation(int32 DeathAnimIndex)
{
	AActor* Owner = GetOwner();
	USkeletalMeshComponent* AvatarMesh = Owner ? Owner->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
	if (!Owner)
	{
		return;
	}

	// Stop the body on every machine, not only the server: the corpse stays possessed until respawn,
	// so a client would otherwise keep simulating the last movement while the death clip plays.
	if (UWishCraftLocomotionComponent* Locomotion = UWishCraftLocomotionComponent::Find(Owner))
	{
		Locomotion->StopMovement(true);
	}
	if (UMoverComponent* Mover = Owner->FindComponentByClass<UMoverComponent>())
	{
		Mover->CancelFeaturesWithTag(Mover_AnimRootMotion_Montage);
	}

	// The corpse keeps the pose; a pending flinch restore must not pull the AnimBP back over it.
	if (UWishCraftCombatFeedbackComponent* Feedback = Owner->FindComponentByClass<UWishCraftCombatFeedbackComponent>())
	{
		Feedback->SetDeathPoseActive(true);
	}

	if (AvatarMesh)
	{
		if (DeathAnimations.IsValidIndex(DeathAnimIndex) && DeathAnimations[DeathAnimIndex])
		{
			UAnimSequence* DeathAnim = DeathAnimations[DeathAnimIndex];

			// Single node rather than a montage: the AnimBP has no death state, and this takes the pose over.
			AvatarMesh->PlayAnimation(DeathAnim, /*bLooping*/ false);

			// Respawn outlasts the clip, so let physics take the body before the last frame lands.
			const float RagdollDelay = FMath::Max(0.f, DeathAnim->GetPlayLength() - DeathRagdollLeadTime);
			if (UWorld* World = GetWorld())
			{
				World->GetTimerManager().SetTimer(DeathRagdollTimer, this,
					&UWishCraftDeathComponent::EnterDeathRagdoll, RagdollDelay, false);
			}
		}

		if (DeathEffect)
		{
			// Spawned loose in the world, not attached: the ash rises where the player fell and does not ride
			// the ragdoll. KeepWorldPosition reads the offset as a world position, so zero means world origin.
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), DeathEffect, AvatarMesh->GetComponentLocation(),
				FRotator::ZeroRotator, FVector(1.f), /*bAutoDestroy*/ true);
		}
	}

	if (DeathSound)
	{
		UGameplayStatics::PlaySoundAtLocation(Owner, DeathSound, Owner->GetActorLocation());
	}

	UE_LOG(LogSandbox, Log, TEXT("Death feedback for %s (%s)"), *GetNameSafe(Owner),
		Owner->HasAuthority() ? TEXT("server") : TEXT("client"));
}

void UWishCraftDeathComponent::EnterDeathRagdoll()
{
	AActor* Owner = GetOwner();
	USkeletalMeshComponent* AvatarMesh = Owner ? Owner->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
	if (!Owner || !AvatarMesh)
	{
		return;
	}

	// Once the capsule stops colliding, a still-ticking Mover would keep integrating velocity and
	// gravity on the pawn root, taking the attached camera through the floor while the mesh rests on it.
	// Stop movement here as well and freeze the Mover for the life of the corpse; respawn replaces the pawn.
	if (UWishCraftLocomotionComponent* Locomotion = UWishCraftLocomotionComponent::Find(Owner))
	{
		Locomotion->StopMovement(true);
	}
	if (UMoverComponent* Mover = Owner->FindComponentByClass<UMoverComponent>())
	{
		// Leave the Mover and its NetworkPrediction backend running so replication stays intact, but
		// cancel gravity: with the capsule no longer colliding, the root would otherwise free-fall
		// forever after the ragdoll starts, dragging the camera through the floor with it.
		Mover->CancelFeaturesWithTag(Mover_AnimRootMotion_Montage);
		Mover->SetGravityOverride(true, FVector::ZeroVector);
	}

	// The GASP Kinematic profile (BP_CombatAdvancedCharacter overrides the default with it so hit reactions keep
	// the body kinematic) applies Kinematic body modifiers that call SetInstanceSimulatePhysics(false) every tick.
	// Left active, they immediately undo the simulation enabled below and freeze the corpse in its last pose.
	// Invoke the Ragdoll profile the same way TriggerRagdoll does, then turn the active-ragdoll springs off so the
	// corpse falls limp instead of being torqued toward a ragdoll animation pose.
	if (UFunction* SetPhysicsProfile = Owner->FindFunction(FName(TEXT("SetPhysicsProfile"))))
	{
		TArray<uint8> Parms;
		Parms.SetNumZeroed(SetPhysicsProfile->ParmsSize);
		for (TFieldIterator<FProperty> It(SetPhysicsProfile); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			if (FNameProperty* NameProperty = CastField<FNameProperty>(*It);
				NameProperty && NameProperty->GetName() == TEXT("PhysicsProfile"))
			{
				NameProperty->SetPropertyValue_InContainer(Parms.GetData(), FName(TEXT("Ragdoll")));
			}
		}
		Owner->ProcessEvent(SetPhysicsProfile, Parms.GetData());
	}
	if (UPhysicsControlComponent* PhysicsControl = Owner->FindComponentByClass<UPhysicsControlComponent>())
	{
		PhysicsControl->SetControlsInSetEnabled(FName(TEXT("ParentSpace")), false);
	}

	// Stop blocking with the shape the body was standing in, or it hangs on its own capsule.
	if (UCapsuleComponent* Capsule = Owner->FindComponentByClass<UCapsuleComponent>())
	{
		Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	// Physics is not replicated, so every machine settles its own copy of the corpse.
	AvatarMesh->SetCollisionProfileName(TEXT("Ragdoll"));
	AvatarMesh->SetAllBodiesSimulatePhysics(true);
	AvatarMesh->SetSimulatePhysics(true);
	AvatarMesh->WakeAllRigidBodies();
	AvatarMesh->bBlendPhysics = true;

	UE_LOG(LogSandbox, Log, TEXT("%s went limp"), *GetNameSafe(Owner));
}
