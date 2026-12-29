// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/SwordCombatComponent.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Combat/AnimNotifyState_BladeTrace.h"
#include "Combat/AnimNotifyState_ComboWindow.h"
#include "Combat/ComboRootMotionMove.h"
#include "Combat/CombatDataAsset.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Components/WishCraftCombatFeedbackComponent.h"
#include "Core/Components/WishCraftLocomotionComponent.h"
#include "Core/WishCraftGameState.h"
#include "Core/WishCraftPlayerController.h"
#include "DefaultMovementSet/CharacterMoverComponent.h"
#include "DefaultMovementSet/InstantMovementEffects/BasicInstantMovementEffects.h"
#include "DrawDebugHelpers.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Match/HealthComponent.h"
#include "MoveLibrary/PlayMoverMontageCallbackProxy.h"
#include "MoverComponent.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "SharedCameraManager.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY(LogCombat);

namespace
{
	/** Sub-step count with the same rule as the collision sweep: at most 4 degrees of rotation and 8 cm of travel per step. */
	int32 GetBladeSweepSubStepCount(const FTransform& From, const FTransform& To)
	{
		const double AngleDegrees = FMath::RadiansToDegrees(From.GetRotation().AngularDistance(To.GetRotation()));
		const double TravelDistance = FVector::Dist(From.GetLocation(), To.GetLocation());
		return FMath::Clamp(FMath::CeilToInt(FMath::Max(AngleDegrees / 4.0, TravelDistance / 8.0)), 1, 48);
	}

	/**
	 * The montage instance presenting the current swing, including the montage's own final auto blend-out. Once a
	 * montage is inside BlendOutSeconds of its end the engine removes it from the active set (Montage_IsPlaying and
	 * GetActiveInstanceForMontage stop seeing it) while its position still advances to the authored clip end; without
	 * this the last BlendOutSeconds of every swing reported no position and no time remaining. The newest playing
	 * instance wins, so a restarted swing is never shadowed by the previous play still blending out.
	 */
	const FAnimMontageInstance* FindPlayingAttackMontageInstance(const UAnimInstance& AnimInstance, const UAnimMontage* Montage)
	{
		if (Montage)
		{
			// An active instance is the swing even when paused (a paused montage is not "playing" but is still active).
			if (const FAnimMontageInstance* Active = AnimInstance.GetActiveInstanceForMontage(Montage))
			{
				return Active;
			}
			for (int32 Index = AnimInstance.MontageInstances.Num() - 1; Index >= 0; --Index)
			{
				const FAnimMontageInstance* Instance = AnimInstance.MontageInstances[Index];
				if (Instance && Instance->IsPlaying() && Instance->Montage.Get() == Montage)
				{
					return Instance;
				}
			}
			return nullptr;
		}
		// Simulated proxies with a root-motion attack montage are presented by CharacterMover rather than by
		// PlayPresentationClip, so ActiveMontage is null there; the montage instance is still the swing.
		if (const FAnimMontageInstance* Active = AnimInstance.GetActiveMontageInstance())
		{
			return Active;
		}
		for (int32 Index = AnimInstance.MontageInstances.Num() - 1; Index >= 0; --Index)
		{
			const FAnimMontageInstance* Instance = AnimInstance.MontageInstances[Index];
			if (Instance && Instance->IsPlaying())
			{
				return Instance;
			}
		}
		return nullptr;
	}

	#if ENABLE_DRAW_DEBUG
		/**
		 * Draws the volume the blade box has swept through from the first sampled pose to the last: a solid translucent
		 * box for every sub-step the sweep tests, wireframe edges along the arc, and the current pose in yellow.
		 */
		void DrawBladeTraceSweepDebug(const UWorld* World, const TArray<FTransform>& Samples, const FVector& BoxExtent, float LifeTime)
		{
			if (!World || Samples.Num() == 0)
			{
				return;
			}
	
			const FColor FillColor(255, 130, 20, 48);
			const FColor EdgeColor(255, 140, 30);
			const FColor CurrentColor(255, 220, 60);
	
			DrawDebugSolidBox(World, Samples[0].GetLocation(), BoxExtent, Samples[0].GetRotation(), FillColor, false, LifeTime, 0);
			DrawDebugBox(World, Samples[0].GetLocation(), BoxExtent, Samples[0].GetRotation(), EdgeColor, false, LifeTime, 0, 1.5f);
	
			for (int32 SampleIndex = 1; SampleIndex < Samples.Num(); ++SampleIndex)
			{
				const FTransform& From = Samples[SampleIndex - 1];
				const FTransform& To = Samples[SampleIndex];
				const int32 Steps = GetBladeSweepSubStepCount(From, To);
				const int32 DrawStride = FMath::Max(1, Steps / 3);
				for (int32 Step = 1; Step <= Steps; ++Step)
				{
					const double Alpha = static_cast<double>(Step) / static_cast<double>(Steps);
					const FVector Center = FMath::Lerp(From.GetLocation(), To.GetLocation(), Alpha);
					const FQuat Rotation = FQuat::Slerp(From.GetRotation(), To.GetRotation(), Alpha);
					DrawDebugSolidBox(World, Center, BoxExtent, Rotation, FillColor, false, LifeTime, 0);
					if (Step == Steps)
					{
						DrawDebugBox(World, Center, BoxExtent, Rotation, CurrentColor, false, LifeTime, 0, 2.f);
					}
					else if ((Step % DrawStride) == 0)
					{
						DrawDebugBox(World, Center, BoxExtent, Rotation, EdgeColor, false, LifeTime, 0, 1.5f);
					}
				}
			}
		}
	#endif
	
	float GetClipPlayRate(const FWishCraftAnimationPlayback& Playback, const UCombatDataAsset* CombatData)
	{
		const float ClipRate = FMath::IsNearlyZero(Playback.PlayRate) ? 1.f : FMath::Abs(Playback.PlayRate);
		const float GlobalScale = CombatData ? FMath::Max(0.05f, CombatData->GlobalAnimRateScale) : 1.f;
		return ClipRate * GlobalScale;
	}

	float FindComboWindowStart(const UAnimMontage& Montage)
	{
		float FirstWindow = Montage.GetPlayLength();
		for (const FAnimNotifyEvent& Notify : Montage.Notifies)
		{
			if (Cast<UAnimNotifyState_ComboWindow>(Notify.NotifyStateClass.Get()))
			{
				FirstWindow = FMath::Min(FirstWindow, FMath::Max(0.f, Notify.GetTriggerTime()));
			}
		}
		return FirstWindow < Montage.GetPlayLength() ? FirstWindow : -1.f;
	}

	void QueueComboRootMotion(UMoverComponent& Mover, UAnimMontage& Montage, FAnimMontageInstance& Instance,
		const FComboWindowSlowdown& Slowdown, float WindowStart, float PlayRate, float BlendOut)
	{
		Mover.CancelFeaturesWithTag(Mover_AnimRootMotion_Montage);
		Instance.PushDisableRootMotion();

		TSharedPtr<FComboRootMotionMove> Move = MakeShared<FComboRootMotionMove>();
		Move->Slowdown = Slowdown;
		Move->WindowStart = WindowStart;
		Move->BasePlayRate = PlayRate;
		Move->LocalMontageInstanceId = Instance.GetInstanceID();
		Move->MontageState.Montage = &Montage;
		Move->MontageState.PlayRate = PlayRate;
		Move->MontageState.StartingMontagePosition = Instance.GetPosition();
		Move->MontageState.CurrentPosition = Instance.GetPosition();
		Move->MontageState.BlendOutTimeSeconds = BlendOut;
		Move->MontageState.bEnableAutoBlendOut = Montage.CompositeSections.IsEmpty() || Montage.CompositeSections.Last().NextSectionName.IsNone();

		const double PositionRate = PlayRate * Montage.RateScale;
		const double StartSeconds = Slowdown.ToGameSeconds((Instance.GetPosition() - WindowStart) / PositionRate);
		const double EndSeconds = Slowdown.ToGameSeconds((Montage.GetPlayLength() - WindowStart) / PositionRate);
		Move->DurationMs = (EndSeconds - StartSeconds) * 1000.0;
		Mover.QueueLayeredMove(FQueueLayeredMoveParams(Move));
	}

	float GetPresentationBlendOut(const UCombatDataAsset* CombatData, FName Token)
	{
		if (CombatData)
		{
			if (const FCombatAttackDefinition* Attack = CombatData->FindAttack(Token))
			{
				return FMath::Max(0.f, Attack->Animation.BlendOut);
			}
			if (Token == FName(TEXT("Dodge")))
			{
				return FMath::Max(0.f, CombatData->DodgeAnimation.BlendOut);
			}
			if (Token == FName(TEXT("Stunned")))
			{
				return FMath::Max(0.f, CombatData->StunAnimation.BlendOut);
			}
		}
		return FWishCraftAnimationPlayback().BlendOut;
	}

	bool UsesSharedCameraAim(const AActor* Owner)
	{
		const APawn* Pawn = Cast<APawn>(Owner);
		const AWishCraftPlayerController* PlayerController = Pawn ? Cast<AWishCraftPlayerController>(Pawn->GetController()) : nullptr;
		const UWorld* World = Owner ? Owner->GetWorld() : nullptr;
		const AWishCraftGameState* GameState = World ? Cast<AWishCraftGameState>(World->GetGameState()) : nullptr;
		return PlayerController && PlayerController->bPrefersSharedCamera && GameState && GameState->IsSharedCameraAvailable();
	}

	/** Only characters are ever turned; rotating a movement base would carry every character standing on it around. */
	bool IsCharacterTarget(const AActor* Actor)
	{
		return Actor && (Actor->IsA<APawn>() || UWishCraftLocomotionComponent::Find(Actor) != nullptr);
	}

	/** Snaps Actor to face TargetLocation in yaw, through its locomotion component so the movement system holds the turn. */
	void FaceActorToward(AActor* Actor, const FVector& TargetLocation)
	{
		if (!IsCharacterTarget(Actor))
		{
			return;
		}

		if (UWishCraftLocomotionComponent* Locomotion = UWishCraftLocomotionComponent::Find(Actor))
		{
			Locomotion->FaceToward(TargetLocation);
			return;
		}

		FVector ToTarget = TargetLocation - Actor->GetActorLocation();
		ToTarget.Z = 0.0;
		if (ToTarget.IsNearlyZero())
		{
			return;
		}

		Actor->SetActorRotation(FRotator(0.f, ToTarget.Rotation().Yaw, 0.f));
	}

	void FaceOpponentForSharedCamera(AActor* Owner, const APawn* Opponent)
	{
		if (!Owner || !Opponent || !UsesSharedCameraAim(Owner))
		{
			return;
		}

		FaceActorToward(Owner, Opponent->GetActorLocation());
	}
}

USwordCombatComponent::USwordCombatComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;

	// Component RPCs route through the owning actor's connection, so the component has to replicate.
	SetIsReplicatedByDefault(true);
}

void USwordCombatComponent::BeginPlay()
{
	Super::BeginPlay();

	AttachSwordToSocket();
	AttachGunToSocket();
	if (USkeletalMeshComponent* Mesh = FindPresentationMesh())
	{
		Mesh->AddTickPrerequisiteComponent(this);
	}

	if (const AActor* Owner = GetOwner())
	{
		if (Owner->HasAuthority())
		{
			EnsureCooldownStorage();
		}
	}

	if (!CombatData)
	{
		UE_LOG(LogCombat, Warning, TEXT("%s has a sword combat component with no CombatData; sword input will do nothing."),
			*GetNameSafe(GetOwner()));
	}
}

void USwordCombatComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (SharedCamera.IsValid())
	{
		SharedCamera->SetMeleeAttacking(false);
	}
	Super::EndPlay(EndPlayReason);
}

void USwordCombatComponent::AttachSwordToSocket()
{
	AActor* Owner = GetOwner();
	if (!Owner || SwordMeshComponentName.IsNone() || SwordAttachSocket.IsNone())
	{
		return;
	}

	USkeletalMeshComponent* AvatarMesh = Owner->FindComponentByClass<USkeletalMeshComponent>();
	USceneComponent* SwordMesh = nullptr;
	TArray<USceneComponent*> SceneComponents;
	Owner->GetComponents(SceneComponents);
	for (USceneComponent* Component : SceneComponents)
	{
		if (Component && Component->GetFName() == SwordMeshComponentName)
		{
			SwordMesh = Component;
			break;
		}
	}

	if (!AvatarMesh || !SwordMesh || SwordMesh == AvatarMesh)
	{
		return;
	}

	SwordMeshComponent = Cast<UStaticMeshComponent>(SwordMesh);

	// The sword template is parented to the avatar mesh in the Blueprint; pin it to the hand socket
	// while keeping its relative transform, so the Blueprint's offset is read relative to the socket.
	SwordMesh->AttachToComponent(AvatarMesh,
		FAttachmentTransformRules(EAttachmentRule::KeepRelative, EAttachmentRule::KeepRelative, EAttachmentRule::KeepRelative, false),
		SwordAttachSocket);
}

void USwordCombatComponent::AttachGunToSocket()
{
	AActor* Owner = GetOwner();
	if (!Owner || GunMeshComponentName.IsNone() || GunAttachSocket.IsNone())
	{
		return;
	}

	USkeletalMeshComponent* AvatarMesh = Owner->FindComponentByClass<USkeletalMeshComponent>();
	USceneComponent* GunMesh = nullptr;
	TArray<USceneComponent*> SceneComponents;
	Owner->GetComponents(SceneComponents);
	for (USceneComponent* Component : SceneComponents)
	{
		if (Component && Component->GetFName() == GunMeshComponentName)
		{
			GunMesh = Component;
			break;
		}
	}

	if (!AvatarMesh || !GunMesh || GunMesh == AvatarMesh)
	{
		return;
	}

	GunMeshComponent = Cast<UStaticMeshComponent>(GunMesh);

	// The gun template carries the hand offset as its relative transform; pin it to the hand socket and keep
	// that transform, so the Blueprint's offset is read relative to the socket.
	GunMesh->AttachToComponent(AvatarMesh,
		FAttachmentTransformRules(EAttachmentRule::KeepRelative, EAttachmentRule::KeepRelative, EAttachmentRule::KeepRelative, false),
		GunAttachSocket);
}

void USwordCombatComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(USwordCombatComponent, Phase);
	DOREPLIFETIME(USwordCombatComponent, CurrentAction);
	DOREPLIFETIME(USwordCombatComponent, PhaseStartServerTime);
	DOREPLIFETIME(USwordCombatComponent, ActionStartServerTime);
	DOREPLIFETIME(USwordCombatComponent, CurrentDirection);
	DOREPLIFETIME(USwordCombatComponent, ParryEndServerTime);
	DOREPLIFETIME(USwordCombatComponent, ActionReadyServerTime);
	DOREPLIFETIME(USwordCombatComponent, ParryReadyServerTime);
	DOREPLIFETIME(USwordCombatComponent, DodgeReadyServerTime);
	DOREPLIFETIME(USwordCombatComponent, bGuardHeld);
	DOREPLIFETIME(USwordCombatComponent, ActiveComboFirstAction);
}

void USwordCombatComponent::OnRep_CombatState()
{
	// Server state has arrived for whatever the client predicted; the phase now decides locking.
	bPredictedLock = false;
	if (Phase == ECombatPhase::AttackWindup)
	{
		FaceOpponentForSharedCamera(GetOwner(), GetOpponent());
	}
	RefreshPresentation();
}

bool USwordCombatComponent::IsCombatStanceActive(float Speed2D) const
{
	if (Phase != ECombatPhase::Idle || bPredictedLock)
	{
		return true;
	}
	if (Speed2D >= 10.f || CombatStanceLingerSeconds <= 0.f || PhaseStartServerTime <= 0.0)
	{
		return false;
	}
	// ResetToIdle stamps PhaseStartServerTime with the server time the last action ended; replicated to clients.
	return (GetServerTimeSeconds() - PhaseStartServerTime) < CombatStanceLingerSeconds;
}

bool USwordCombatComponent::IsActorInCombatStance(const AActor* Actor, float Speed2D)
{
	const USwordCombatComponent* Combat = Actor ? Actor->FindComponentByClass<USwordCombatComponent>() : nullptr;
	return Combat && Combat->IsCombatStanceActive(Speed2D);
}

bool USwordCombatComponent::IsInCombatAction() const
{
	return Phase != ECombatPhase::Idle || bPredictedLock;
}

bool USwordCombatComponent::IsSharedCameraMeleeActive(const USwordCombatComponent* First, const USwordCombatComponent* Second)
{
	return (First && First->IsInCombatAction()) || (Second && Second->IsInCombatAction());
}

double USwordCombatComponent::GetServerTimeSeconds() const
{
	if (const UWorld* World = GetWorld())
	{
		if (const AGameStateBase* GameState = World->GetGameState())
		{
			return GameState->GetServerWorldTimeSeconds();
		}
		return World->GetTimeSeconds();
	}
	return 0.0;
}

bool USwordCombatComponent::CanFight() const
{
	const AActor* Owner = GetOwner();
	const UHealthComponent* Health = Owner ? Owner->FindComponentByClass<UHealthComponent>() : nullptr;
	return !Health || !Health->IsDead();
}

const APawn* USwordCombatComponent::GetOpponent() const
{
	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	const UWorld* World = GetWorld();
	const AWishCraftGameState* GameState = World ? Cast<AWishCraftGameState>(World->GetGameState()) : nullptr;
	if (!OwnerPawn || !GameState)
	{
		return nullptr;
	}
	return GameState->GetOpponentPawn(OwnerPawn);
}

void USwordCombatComponent::EnsureCooldownStorage()
{
	if (CombatData && ActionReadyServerTime.Num() != CombatData->Attacks.Num())
	{
		ActionReadyServerTime.SetNumZeroed(CombatData->Attacks.Num());
	}
}

bool USwordCombatComponent::SetActiveCombo(FName FirstAction)
{
	if (!CombatData || !CombatData->FindAttack(FirstAction))
	{
		return false;
	}

	ActiveComboFirstAction = FirstAction;
	if (const AActor* Owner = GetOwner())
	{
		if (!Owner->HasAuthority())
		{
			ServerSetActiveCombo(FirstAction);
		}
	}

	UE_LOG(LogCombat, Log, TEXT("%s switches to the attack chain starting at %s."),
		*GetNameSafe(GetOwner()), *FirstAction.ToString());
	return true;
}

FName USwordCombatComponent::GetActiveCombo() const
{
	return GetFirstAttackAction();
}

float USwordCombatComponent::GetSwordMidpointDistance2D() const
{
	const AActor* Owner = GetOwner();
	FTransform BladeTransform;
	FVector BoxExtent;
	if (!Owner || !GetBladeBoxWorld(BladeTransform, BoxExtent))
	{
		return 0.f;
	}

	// The blade transform sits on the sword mesh bounds center, the same midpoint the blade sweep is built around.
	const FVector OwnerCenter = Owner->GetRootComponent() ? Owner->GetRootComponent()->GetComponentLocation() : Owner->GetActorLocation();
	return FVector::Dist2D(OwnerCenter, BladeTransform.GetLocation());
}

void USwordCombatComponent::ServerSetActiveCombo_Implementation(FName FirstAction)
{
	if (CombatData && CombatData->FindAttack(FirstAction))
	{
		ActiveComboFirstAction = FirstAction;
	}
}

FName USwordCombatComponent::GetFirstAttackAction() const
{
	if (CombatData && CombatData->FindAttack(ActiveComboFirstAction))
	{
		return ActiveComboFirstAction;
	}
	return CombatData ? CombatData->FirstAttack : NAME_None;
}

// ---------------------------------------------------------------------------------------------
// Local entry points (input). On the authority these run the phase machine directly; on a
// client they send the request and present the action immediately.
// ---------------------------------------------------------------------------------------------

void USwordCombatComponent::RequestAttack()
{
	if (!CombatData)
	{
		return;
	}

	if (const AActor* Owner = GetOwner())
	{
		if (Owner->HasAuthority())
		{
			HandleAttackRequest();
			return;
		}
	}

	ServerRequestAttack();
	PredictAttackOnClient(GetFirstAttackAction());
}

void USwordCombatComponent::SetGuardHeld(bool bHeld)
{
	if (!CombatData)
	{
		return;
	}

	if (const AActor* Owner = GetOwner())
	{
		if (Owner->HasAuthority())
		{
			const double Now = GetServerTimeSeconds();
			if (bHeld)
			{
				HandleGuardPress(Now);
			}
			else
			{
				HandleGuardRelease(Now);
			}
			return;
		}
	}

	ServerSetGuardHeld(bHeld);
}

void USwordCombatComponent::RequestDodge(const FVector& Direction)
{
	if (!CombatData)
	{
		return;
	}

	if (const AActor* Owner = GetOwner())
	{
		if (Owner->HasAuthority())
		{
			HandleDodgeRequest(Direction, GetServerTimeSeconds());
			return;
		}
	}

	const FVector DodgeDirection = NormalizeDodgeDirection(Direction);
	ServerRequestDodge(FVector_NetQuantizeNormal(DodgeDirection));

	// Local prediction: start the roll and its clip at once, and lock steering while it runs.
	if ((Phase == ECombatPhase::Idle || Phase == ECombatPhase::Block) && CanFight())
	{
		if (!ShouldUseRootMotionMontage(CombatData->DodgeAnimation))
		{
			if (UWishCraftLocomotionComponent* Locomotion = UWishCraftLocomotionComponent::Find(GetOwner()))
			{
				Locomotion->Launch(DodgeDirection * CombatData->DodgeSpeed);
			}
		}
		PlayPresentationClip(FName(TEXT("Dodge")), -1.0, &CombatData->DodgeAnimation);
		bPredictedLock = true;
		UpdateMovementLock();
	}
}

void USwordCombatComponent::RequestGunFire()
{
	if (!CombatData)
	{
		return;
	}

	if (const AActor* Owner = GetOwner())
	{
		if (Owner->HasAuthority())
		{
			HandleGunFireRequest();
			return;
		}
	}

	// The shot is decided by the server; every machine gets the flash, tracer and impact from the multicast.
	ServerRequestGunFire();
	PredictAttackOnClient(GunAttackAction);
}

void USwordCombatComponent::ServerRequestAttack_Implementation()
{
	HandleAttackRequest();
}

void USwordCombatComponent::ServerSetGuardHeld_Implementation(bool bHeld)
{
	const double Now = GetServerTimeSeconds();
	if (bHeld)
	{
		HandleGuardPress(Now);
	}
	else
	{
		HandleGuardRelease(Now);
	}
}

void USwordCombatComponent::ServerRequestDodge_Implementation(FVector_NetQuantizeNormal Direction)
{
	HandleDodgeRequest(FVector(Direction), GetServerTimeSeconds());
}

void USwordCombatComponent::ServerRequestGunFire_Implementation()
{
	HandleGunFireRequest();
}

void USwordCombatComponent::PredictAttackOnClient(FName FirstAction)
{
	if (!CombatData || !CanFight())
	{
		return;
	}

	// The combo window is driven by the montage's anim notifies on the server, so only a press from
	// neutral is predicted here; a press during a swing waits for the replicated state to start the clip.
	if (Phase != ECombatPhase::Idle && Phase != ECombatPhase::Block)
	{
		return;
	}

	const FName Token = FirstAction;

	const FCombatAttackDefinition* Attack = CombatData->FindAttack(Token);
	if (!Attack || !Attack->Animation.Animation)
	{
		return;
	}

	if (PresentedAction == Token && PresentedActionStart < 0.0)
	{
		return; // A prediction for this swing is already playing.
	}

	FaceOpponentForSharedCamera(GetOwner(), GetOpponent());
	PlayPresentationClip(Token, -1.0, &Attack->Animation);
	bPredictedLock = true;
	UpdateMovementLock();
}

// ---------------------------------------------------------------------------------------------
// Server phase machine
// ---------------------------------------------------------------------------------------------

void USwordCombatComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// Presentation state: the shared camera's close-combat mode follows the local fighter, not the server-only machine below.
	UpdateSharedCameraMeleeState();

	UpdateAttackPlayRate(DeltaTime);

	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || !CombatData)
	{
		return;
	}

	const double Now = GetServerTimeSeconds();

	if (!CanFight())
	{
		if (Phase != ECombatPhase::Idle)
		{
			ResetToIdle(Now);
		}
		return;
	}

	EnsureCooldownStorage();

	switch (Phase)
	{
	case ECombatPhase::AttackWindup:
	case ECombatPhase::AttackActive:
	case ECombatPhase::AttackRecovery:
		// Impact fallback first: resolve every impact the montage playhead has crossed before this window can chain on.
		UpdateImpactConfirmations(Now);
		if (!IsAttackPhase())
		{
			break;
		}
		// Attack phases are driven by the montage's anim notifies (Blade Trace / Combo Window) and its end event.
		// Only an attack with a ComboNext chains when the window opens; a chain's end plays out and restarts after its montage.
		if (bComboWindowOpen && !bBladeTraceActive && bHasBufferedAttack && !GetComboNextAction(CurrentAction).IsNone())
		{
			const FName NextAction = BufferedAction;
			ClearBuffer();
			TryStartAttack(NextAction, Now);
		}
		break;
	case ECombatPhase::Parry:
		if (Now >= ParryEndServerTime)
		{
			if (bGuardHeld)
			{
				Phase = ECombatPhase::Block;
				PhaseStartServerTime = Now;
				RefreshPresentation();
			}
			else
			{
				ResetToIdle(Now);
			}
		}
		break;
	case ECombatPhase::Block:
		if (!bGuardHeld)
		{
			ResetToIdle(Now);
		}
		break;
	case ECombatPhase::Dodge:
		if (Now - ActionStartServerTime >= CombatData->DodgeDurationSeconds)
		{
			ResetToIdle(Now);
		}
		break;
	case ECombatPhase::Stunned:
		if (Now - ActionStartServerTime >= CombatData->ParryStaggerSeconds)
		{
			ResetToIdle(Now);
		}
		break;
	case ECombatPhase::Idle:
	default:
		if (bHasBufferedAttack)
		{
			if (!IsBufferValid(Now))
			{
				ClearBuffer();
			}
			else
			{
				const FName NextAction = BufferedAction;
				ClearBuffer();
				TryStartAttack(NextAction, Now);
			}
		}
		break;
	}

}

void USwordCombatComponent::HandleAttackRequest()
{
	HandleAttackChainRequest(GetFirstAttackAction(), GetServerTimeSeconds());
}

void USwordCombatComponent::HandleGunFireRequest()
{
	HandleAttackChainRequest(GunAttackAction, GetServerTimeSeconds());
}

void USwordCombatComponent::HandleAttackChainRequest(FName FirstAction, double Now)
{
	if (!CombatData || !CanFight())
	{
		return;
	}

	switch (Phase)
	{
	case ECombatPhase::Idle:
		TryStartAttack(FirstAction, Now);
		break;
	case ECombatPhase::Block:
		// Pressing attack out of a held block starts the first attack and lets go of guard.
		bGuardHeld = false;
		TryStartAttack(FirstAction, Now);
		break;
	case ECombatPhase::AttackWindup:
	case ECombatPhase::AttackActive:
	case ECombatPhase::AttackRecovery:
	{
		const FName NextAction = GetComboNextAction(CurrentAction);
		if (NextAction.IsNone())
		{
			// End of the chain: never cut this attack short; a press queues the chain's first action for after it plays out.
			BufferAttack(FirstAction, Now);
			break;
		}
		if (bComboWindowOpen && !bBladeTraceActive)
		{
			ClearBuffer();
			if (TryStartAttack(NextAction, Now))
			{
				break;
			}
		}
		// Before the window opens the press queues the next chain step. After it closes, the press restarts the chain once the montage ends.
		BufferAttack(bComboWindowClosed ? FirstAction : NextAction, Now);
		break;
	}
	case ECombatPhase::Parry:
	case ECombatPhase::Dodge:
	case ECombatPhase::Stunned:
	default:
		BufferAttack(FirstAction, Now);
		break;
	}
}

void USwordCombatComponent::FireGunShot(double Now)
{
	AActor* Owner = GetOwner();
	if (!Owner || !CombatData)
	{
		return;
	}

	// The shot uses the row of the gun attack that is playing: its damage, knockback and hit reaction.
	const FCombatAttackDefinition* Attack = CombatData->FindAttack(CurrentAction);
	if (!Attack)
	{
		UE_LOG(LogCombat, Warning, TEXT("%s: gun attack action '%s' is not in CombatData."), *GetNameSafe(Owner), *CurrentAction.ToString());
		return;
	}

	FVector MuzzleLocation = FVector::ZeroVector;
	FVector GunBarrelDirection = FVector::ForwardVector;
	if (!GetGunMuzzleWorld(MuzzleLocation, GunBarrelDirection))
	{
		return;
	}

	FaceOpponentForSharedCamera(Owner, GetOpponent());

	// The shot follows the fighter's aim (toward the opponent, or straight ahead) rather than the hand's
	// animated barrel angle, so a shot from the off-hand converges on the target instead of following whatever
	// pose the arm is in. The trace starts at the actual muzzle, so the flash and tracer leave the gun.
	const FVector BarrelDirection = ResolveGunAimDirection(MuzzleLocation);

	// Hitscan along the barrel on the Pawn channel, the same channel the sword sweeps: it stops on characters
	// and on level geometry, and ignores the shooter's own body and weapons.
	const FVector TraceEnd = MuzzleLocation + BarrelDirection * FMath::Max(100.f, GunTraceRange);
	FCollisionQueryParams QueryParams(FName(TEXT("GunFireTrace")), false, Owner);
	FHitResult Hit;
	const bool bHit = Owner->GetWorld()->LineTraceSingleByChannel(Hit, MuzzleLocation, TraceEnd, ECC_Pawn, QueryParams);
	const FVector ShotEnd = bHit ? FVector(Hit.ImpactPoint) : TraceEnd;
	const FVector HitNormal = bHit ? FVector(Hit.ImpactNormal) : -BarrelDirection;

	AActor* HitActor = bHit ? Hit.GetActor() : nullptr;
	if (HitActor && (HitActor->FindComponentByClass<UHealthComponent>() || HitActor->IsA<APawn>()))
	{
		// Knockback drives the target back across the floor along the shooter's aim rather than the barrel's
		// pitch, so a shot angled up or down still reads as a hit from the front.
		FVector HitDirection = BarrelDirection;
		HitDirection.Z = 0.0;
		if (!HitDirection.Normalize())
		{
			HitDirection = Owner->GetActorForwardVector().GetSafeNormal2D();
		}
		ApplyHitToTarget(HitActor, *Attack, HitDirection, Now);
	}

	MulticastGunShot(MuzzleLocation, BarrelDirection, ShotEnd, bHit, Hit.ImpactPoint, HitNormal);

#if ENABLE_DRAW_DEBUG
	if (bDrawDebugGunTrace)
	{
		DrawDebugLine(Owner->GetWorld(), MuzzleLocation, ShotEnd, bHit ? FColor::Red : FColor::Yellow, false, 1.5f, 0, 1.5f);
		if (bHit)
		{
			DrawDebugSphere(Owner->GetWorld(), ShotEnd, 8.f, 12, FColor::Red, false, 1.5f);
		}
	}
#endif

	UE_LOG(LogCombat, Log, TEXT("%s: gun shot '%s' from (%.1f, %.1f, %.1f) toward (%.2f, %.2f, %.2f) %s at (%.1f, %.1f, %.1f)."),
		*GetNameSafe(Owner), *CurrentAction.ToString(),
		MuzzleLocation.X, MuzzleLocation.Y, MuzzleLocation.Z,
		BarrelDirection.X, BarrelDirection.Y, BarrelDirection.Z,
		HitActor ? *FString::Printf(TEXT("hit %s"), *GetNameSafe(HitActor)) : TEXT("missed"),
		ShotEnd.X, ShotEnd.Y, ShotEnd.Z);
}

void USwordCombatComponent::MulticastGunShot_Implementation(FVector_NetQuantize MuzzleLocation, FVector_NetQuantizeNormal BarrelDirection, FVector_NetQuantize TraceEnd, bool bHit, FVector_NetQuantize HitLocation, FVector_NetQuantizeNormal HitNormal)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const FVector Muzzle(MuzzleLocation);

	if (GunMuzzleFlashEffect)
	{
		if (UStaticMeshComponent* GunMesh = FindGunMeshComponent())
		{
			UNiagaraFunctionLibrary::SpawnSystemAttached(GunMuzzleFlashEffect, GunMesh, NAME_None, GunMuzzleLocalOffset,
				FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, /*bAutoDestroy*/ true);
		}
	}

	if (GunTracerEffect)
	{
		// The tracer is a local-space system whose beam is authored along local -Z (100 cm, base pivot at the
		// spawn point). Aim local -Z down the shot and scale Z to the distance so it runs from the muzzle to
		// where the shot landed.
		const FVector ToEnd = FVector(TraceEnd) - Muzzle;
		const float TraceLength = ToEnd.Size();
		if (TraceLength > KINDA_SMALL_NUMBER)
		{
			const FRotator TracerRotation = FRotationMatrix::MakeFromZ(-ToEnd / TraceLength).Rotator();
			const FVector TracerScale(1.f, 1.f, TraceLength / 100.f);
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, GunTracerEffect, Muzzle, TracerRotation, TracerScale, /*bAutoDestroy*/ true);
		}
	}

	if (bHit && GunImpactEffect)
	{
		const FVector Normal = FVector(HitNormal).GetSafeNormal();
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, GunImpactEffect, FVector(HitLocation), Normal.Rotation(), FVector(1.f), /*bAutoDestroy*/ true);
	}
}

void USwordCombatComponent::HandleGuardPress(double Now)
{
	if (!CombatData || !CanFight())
	{
		return;
	}

	// Guard only starts from neutral: a swing, dodge or stagger has to finish first.
	if (Phase != ECombatPhase::Idle)
	{
		return;
	}

	bGuardHeld = true;

	if (Now >= ParryReadyServerTime)
	{
		Phase = ECombatPhase::Parry;
		PhaseStartServerTime = Now;
		ParryEndServerTime = Now + CombatData->ParryWindowSeconds;
		ParryReadyServerTime = Now + CombatData->ParryCooldownSeconds;
		UE_LOG(LogCombat, Log, TEXT("%s starts a parry (%.2fs window)."), *GetNameSafe(GetOwner()), CombatData->ParryWindowSeconds);
	}
	else
	{
		// Parry on cooldown: the press raises a plain block straight away.
		Phase = ECombatPhase::Block;
		PhaseStartServerTime = Now;
		UE_LOG(LogCombat, Log, TEXT("%s raises a block (parry on cooldown)."), *GetNameSafe(GetOwner()));
	}

	RefreshPresentation();
}

void USwordCombatComponent::HandleGuardRelease(double Now)
{
	bGuardHeld = false;
	if (Phase == ECombatPhase::Block)
	{
		ResetToIdle(Now);
	}
}

void USwordCombatComponent::HandleDodgeRequest(const FVector& Direction, double Now)
{
	if (!CombatData || !CanFight())
	{
		return;
	}

	if (Phase != ECombatPhase::Idle && Phase != ECombatPhase::Block)
	{
		return;
	}

	if (Now < DodgeReadyServerTime)
	{
		return;
	}

	const FVector DodgeDirection = NormalizeDodgeDirection(Direction);

	bGuardHeld = false;
	ClearBuffer();
	ResetAttackNotifyState();
	ConfirmedDefender.Reset();
	Phase = ECombatPhase::Dodge;
	CurrentAction = FName(TEXT("Dodge"));
	ActionStartServerTime = Now;
	PhaseStartServerTime = Now;
	CurrentDirection = FVector_NetQuantizeNormal(DodgeDirection);
	DodgeReadyServerTime = Now + FMath::Max(0.f, CombatData->DodgeCooldownSeconds);

	if (!ShouldUseRootMotionMontage(CombatData->DodgeAnimation))
	{
		if (UWishCraftLocomotionComponent* Locomotion = UWishCraftLocomotionComponent::Find(GetOwner()))
		{
			Locomotion->Launch(DodgeDirection * CombatData->DodgeSpeed);
		}
	}

	RefreshPresentation();
	UE_LOG(LogCombat, Log, TEXT("%s dodges toward (%.2f, %.2f)."), *GetNameSafe(GetOwner()), DodgeDirection.X, DodgeDirection.Y);
}

bool USwordCombatComponent::TryStartAttack(FName ActionId, double Now)
{
	if (!CombatData)
	{
		return false;
	}

	const FCombatAttackDefinition* Attack = CombatData->FindAttack(ActionId);
	const int32 AttackIndex = CombatData->FindAttackIndex(ActionId);
	if (!Attack)
	{
		UE_LOG(LogCombat, Warning, TEXT("%s: unknown attack action '%s'."), *GetNameSafe(GetOwner()), *ActionId.ToString());
		return false;
	}

	EnsureCooldownStorage();
	if (ActionReadyServerTime.IsValidIndex(AttackIndex) && Now < ActionReadyServerTime[AttackIndex])
	{
		return false;
	}

	// A chain link continues the combo's confirmed defender; any other attack starts a new combo.
	const bool bContinuesCombo = IsAttackPhase() && GetComboNextAction(CurrentAction) == ActionId;
	ResetAttackNotifyState();
	if (!bContinuesCombo)
	{
		ConfirmedDefender.Reset();
	}
	// Each Blade Trace window is an impact: its fallback confirmation is due when the montage reaches the window end.
	if (const UAnimMontage* AttackMontage = Cast<UAnimMontage>(Attack->Animation.Animation))
	{
		if (Attack->ImpactConfirmations.Num() > 0)
		{
			for (const FAnimNotifyEvent& Notify : AttackMontage->Notifies)
			{
				if (Notify.NotifyStateClass && Notify.NotifyStateClass->IsA(UAnimNotifyState_BladeTrace::StaticClass()))
				{
					AttackImpactEndTimes.Add(Notify.GetEndTriggerTime());
				}
			}
			AttackImpactEndTimes.Sort();
		}
	}
	bGuardHeld = false;
	Phase = ECombatPhase::AttackWindup;
	CurrentAction = ActionId;
	ActionStartServerTime = Now;
	PhaseStartServerTime = Now;
	CurrentDirection = FVector_NetQuantizeNormal(ResolveAttackDirection());
	FaceOpponentForSharedCamera(GetOwner(), GetOpponent());
	if (ActionReadyServerTime.IsValidIndex(AttackIndex))
	{
		ActionReadyServerTime[AttackIndex] = Now + FMath::Max(0.f, Attack->CooldownSeconds);
	}

	RefreshPresentation();
	UE_LOG(LogCombat, Log, TEXT("%s starts %s toward (%.2f, %.2f)."),
		*GetNameSafe(GetOwner()), *ActionId.ToString(), CurrentDirection.X, CurrentDirection.Y);
	return true;
}

void USwordCombatComponent::ResetToIdle(double Now)
{
	ResetAttackNotifyState();
	ConfirmedDefender.Reset();
	Phase = ECombatPhase::Idle;
	PhaseStartServerTime = Now;
	CurrentAction = NAME_None;
	bGuardHeld = false;
	RefreshPresentation();
}

void USwordCombatComponent::EnterStunned(double Now)
{
	ResetAttackNotifyState();
	ConfirmedDefender.Reset();
	Phase = ECombatPhase::Stunned;
	CurrentAction = FName(TEXT("Stunned"));
	ActionStartServerTime = Now;
	PhaseStartServerTime = Now;
	bGuardHeld = false;
	ClearBuffer();
	RefreshPresentation();
}

void USwordCombatComponent::ClearBuffer()
{
	bHasBufferedAttack = false;
	BufferedAction = NAME_None;
	BufferedAtServerTime = 0.0;
}

bool USwordCombatComponent::IsBufferValid(double Now) const
{
	return bHasBufferedAttack && CombatData && (Now - BufferedAtServerTime) <= CombatData->InputBufferSeconds;
}

void USwordCombatComponent::BufferAttack(FName ActionId, double Now)
{
	if (!CombatData)
	{
		return;
	}

	bHasBufferedAttack = true;
	BufferedAction = ActionId.IsNone() ? GetFirstAttackAction() : ActionId;
	BufferedAtServerTime = Now;
}

FName USwordCombatComponent::GetComboNextAction(FName ActionId) const
{
	if (CombatData)
	{
		if (const FCombatAttackDefinition* Attack = CombatData->FindAttack(ActionId))
		{
			if (!Attack->ComboNext.IsNone() && CombatData->FindAttack(Attack->ComboNext))
			{
				return Attack->ComboNext;
			}
		}
	}
	return NAME_None;
}

FVector USwordCombatComponent::ResolveAttackDirection() const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return FVector::ForwardVector;
	}

	if (const APawn* Opponent = GetOpponent())
	{
		FVector ToOpponent = Opponent->GetActorLocation() - Owner->GetActorLocation();
		ToOpponent.Z = 0.0;
		if (!ToOpponent.IsNearlyZero())
		{
			return ToOpponent.GetSafeNormal();
		}
	}

	return Owner->GetActorForwardVector().GetSafeNormal2D();
}

FVector USwordCombatComponent::ResolveGunAimDirection(const FVector& MuzzleLocation) const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return FVector::ForwardVector;
	}

	if (const APawn* Opponent = GetOpponent())
	{
		// Aim at the opponent's upper body: the gun sits in the off-hand, so a shot parallel to the body's
		// facing would pass beside a target straight ahead.
		const FVector AimPoint = Opponent->GetActorLocation() + FVector(0.f, 0.f, 20.f);
		const FVector ToAim = AimPoint - MuzzleLocation;
		if (!ToAim.IsNearlyZero())
		{
			return ToAim.GetSafeNormal();
		}
	}

	const FVector Forward = Owner->GetActorForwardVector().GetSafeNormal2D();
	return Forward.IsNearlyZero() ? Owner->GetActorForwardVector().GetSafeNormal() : Forward;
}

FVector USwordCombatComponent::ResolveDodgeDirection() const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return FVector::BackwardVector;
	}

	if (const APawn* Opponent = GetOpponent())
	{
		FVector Away = Owner->GetActorLocation() - Opponent->GetActorLocation();
		Away.Z = 0.0;
		if (!Away.IsNearlyZero())
		{
			return Away.GetSafeNormal();
		}
	}

	return -Owner->GetActorForwardVector().GetSafeNormal2D();
}

FVector USwordCombatComponent::NormalizeDodgeDirection(const FVector& Direction) const
{
	const FVector Planar(Direction.X, Direction.Y, 0.0);
	if (!Planar.IsNearlyZero())
	{
		return Planar.GetSafeNormal();
	}
	return ResolveDodgeDirection();
}

float USwordCombatComponent::GetLatencyPadFor(const AActor* Target) const
{
	const float MaxPad = CombatData ? CombatData->MaxLatencyPadSeconds : 0.f;
	if (MaxPad <= 0.f || !Target)
	{
		return 0.f;
	}

	const APawn* Pawn = Cast<APawn>(Target);
	const APlayerState* PlayerState = Pawn ? Pawn->GetPlayerState() : nullptr;
	if (!PlayerState)
	{
		return 0.f;
	}

	// Half the round trip is roughly how late the defender's press reaches the server.
	const float HalfRoundTrip = PlayerState->GetPingInMilliseconds() * 0.0005f;
	return FMath::Clamp(HalfRoundTrip, 0.f, MaxPad);
}

// ---------------------------------------------------------------------------------------------
// Incoming hit resolution (server only)
// ---------------------------------------------------------------------------------------------

FCombatDefenderSnapshot USwordCombatComponent::MakeDefenderSnapshot(float LatencyPadSeconds) const
{
	FCombatDefenderSnapshot Snapshot;
	Snapshot.Phase = Phase;
	Snapshot.bGuardHeld = bGuardHeld;
	Snapshot.PhaseStartServerTime = PhaseStartServerTime;
	Snapshot.ParryEndServerTime = ParryEndServerTime;
	Snapshot.DodgeInvulnerableStartSeconds = CombatData ? CombatData->DodgeInvulnerableStartSeconds : 0.05f;
	Snapshot.DodgeInvulnerableEndSeconds = CombatData ? CombatData->DodgeInvulnerableEndSeconds : 0.36f;
	Snapshot.LatencyPadSeconds = FMath::Max(0.f, LatencyPadSeconds);
	return Snapshot;
}

ECombatHitResult USwordCombatComponent::ResolveIncomingHit(double HitServerTime, float LatencyPadSeconds) const
{
	return FCombatResolver::ResolveIncomingHit(MakeDefenderSnapshot(LatencyPadSeconds), HitServerTime);
}

bool USwordCombatComponent::IsAttackPhase() const
{
	return Phase == ECombatPhase::AttackWindup || Phase == ECombatPhase::AttackActive || Phase == ECombatPhase::AttackRecovery;
}

#if WITH_DEV_AUTOMATION_TESTS
void USwordCombatComponent::TestSetActiveMontage(UAnimMontage* Montage)
{
	ActiveMontage = Montage;
}

bool USwordCombatComponent::TestApplyBladeHit(AActor* Target, double Now)
{
	const FCombatAttackDefinition* Attack = CombatData ? CombatData->FindAttack(CurrentAction) : nullptr;
	if (!Attack || !Target)
	{
		return false;
	}
	BladeTraceHitTargets.Add(Target);
	return ApplyBladeHit(Target, *Attack, Now);
}
#endif

bool USwordCombatComponent::IsCurrentAttackSource(const UAnimSequenceBase* SourceAnimation) const
{
	// A stopped montage still sends NotifyEnd for its open states; only the live attack montage may drive the phase.
	return ActiveMontage != nullptr && SourceAnimation == ActiveMontage;
}

void USwordCombatComponent::ResetAttackNotifyState()
{
	StopBladeTraceTimer();
	bBladeTraceActive = false;
	bComboWindowOpen = false;
	bComboWindowClosed = false;
	bIgnoreNextMontageEnded = false;
	bHasPreviousBladeTransform = false;
	BladeTraceHitTargets.Reset();
	BladeTraceHitTargetsIndex = INDEX_NONE;
	ActiveBladeTraceIndex = 0;
	AttackImpactEndTimes.Reset();
	NextImpactConfirmIndex = 0;
}

UStaticMeshComponent* USwordCombatComponent::FindSwordMeshComponent() const
{
	if (UStaticMeshComponent* Cached = SwordMeshComponent.Get())
	{
		return Cached;
	}

	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return nullptr;
	}

	TArray<UStaticMeshComponent*> MeshComponents;
	Owner->GetComponents(MeshComponents);
	UStaticMeshComponent* Found = nullptr;
	for (UStaticMeshComponent* Component : MeshComponents)
	{
		if (Component && Component->GetFName() == SwordMeshComponentName)
		{
			Found = Component;
			break;
		}
	}

	const_cast<USwordCombatComponent*>(this)->SwordMeshComponent = Found;
	return Found;
}

UStaticMeshComponent* USwordCombatComponent::FindGunMeshComponent() const
{
	if (UStaticMeshComponent* Cached = GunMeshComponent.Get())
	{
		return Cached;
	}

	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return nullptr;
	}

	TArray<UStaticMeshComponent*> MeshComponents;
	Owner->GetComponents(MeshComponents);
	UStaticMeshComponent* Found = nullptr;
	for (UStaticMeshComponent* Component : MeshComponents)
	{
		if (Component && Component->GetFName() == GunMeshComponentName)
		{
			Found = Component;
			break;
		}
	}

	const_cast<USwordCombatComponent*>(this)->GunMeshComponent = Found;
	return Found;
}

bool USwordCombatComponent::GetSwordMeshWorld(FTransform& OutSwordWorld) const
{
	UStaticMeshComponent* SwordMesh = FindSwordMeshComponent();
	if (!SwordMesh || !SwordMesh->GetStaticMesh())
	{
		return false;
	}

	// The child mesh's cached component transform can lag behind the pose the notify runs on, so take the
	// sword's transform from its attachment socket on the animated parent when it has one.
	FTransform SwordWorld = SwordMesh->GetComponentTransform();
	if (const USceneComponent* Parent = SwordMesh->GetAttachParent())
	{
		const FName SocketName = SwordMesh->GetAttachSocketName();
		if (!SocketName.IsNone())
		{
			SwordWorld = SwordMesh->GetRelativeTransform() * Parent->GetSocketTransform(SocketName, RTS_World);
		}
	}

	OutSwordWorld = SwordWorld;
	return true;
}

bool USwordCombatComponent::GetGunMuzzleWorld(FVector& OutMuzzleLocation, FVector& OutBarrelDirection) const
{
	UStaticMeshComponent* GunMesh = FindGunMeshComponent();
	if (!GunMesh || !GunMesh->GetStaticMesh())
	{
		return false;
	}

	// Like the sword, take the gun's pose from its hand socket on the animated parent rather than the cached
	// component transform, which can trail the pose the hand is drawn at.
	FTransform GunWorld = GunMesh->GetComponentTransform();
	if (const USceneComponent* Parent = GunMesh->GetAttachParent())
	{
		const FName SocketName = GunMesh->GetAttachSocketName();
		if (!SocketName.IsNone())
		{
			GunWorld = GunMesh->GetRelativeTransform() * Parent->GetSocketTransform(SocketName, RTS_World);
		}
	}

	OutMuzzleLocation = GunWorld.TransformPosition(GunMuzzleLocalOffset);
	OutBarrelDirection = GunWorld.TransformVectorNoScale(FVector::ForwardVector).GetSafeNormal();
	return !OutBarrelDirection.IsNearlyZero();
}

bool USwordCombatComponent::GetGunPose(FTransform& OutGunPose) const
{
	UStaticMeshComponent* SwordMesh = FindSwordMeshComponent();
	UStaticMesh* SwordAsset = SwordMesh ? SwordMesh->GetStaticMesh() : nullptr;
	FTransform SwordWorld;
	if (!SwordAsset || !GetSwordMeshWorld(SwordWorld))
	{
		return false;
	}

	// The gun-sword mesh is authored long along local Z with the blade running toward -Z and the hilt (the gun
	// end) at the +Z end of its bounds. The gun pose sits at that rear end, +X aimed down the blade.
	const FBoxSphereBounds MeshBounds = SwordAsset->GetBounds();
	const FVector RearLocal(0.f, 0.f, MeshBounds.Origin.Z + MeshBounds.BoxExtent.Z);
	const FVector RearWorld = SwordWorld.TransformPosition(RearLocal);
	const FVector AimWorld = SwordWorld.TransformVectorNoScale(FVector(0.f, 0.f, -1.f)).GetSafeNormal();
	if (AimWorld.IsNearlyZero())
	{
		return false;
	}

	OutGunPose = FTransform(FRotationMatrix::MakeFromX(AimWorld).ToQuat(), RearWorld, FVector::OneVector);
	return true;
}

bool USwordCombatComponent::GetBladeBoxWorld(FTransform& OutBladeTransform, FVector& OutBoxExtent) const
{
	UStaticMeshComponent* SwordMesh = FindSwordMeshComponent();
	UStaticMesh* SwordAsset = SwordMesh ? SwordMesh->GetStaticMesh() : nullptr;
	FTransform SwordWorld;
	if (!SwordAsset || !GetSwordMeshWorld(SwordWorld))
	{
		return false;
	}

	const FBoxSphereBounds MeshBounds = SwordAsset->GetBounds();
	OutBoxExtent = MeshBounds.BoxExtent * SwordWorld.GetScale3D().GetAbs() + FVector(FMath::Max(0.f, BladeTracePadding));
	OutBladeTransform = FTransform(SwordWorld.GetRotation(), SwordWorld.TransformPosition(MeshBounds.Origin), FVector::OneVector);
	return true;
}
 
void USwordCombatComponent::SweepBladeMotion(const FTransform& From, const FTransform& To, const FVector& BoxExtent, const FCombatAttackDefinition& Attack, double Now)
{
	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !World)
	{
		return;
	}

	const FVector FromLocation = From.GetLocation();
	const FVector ToLocation = To.GetLocation();
	const FQuat FromRotation = From.GetRotation();
	const FQuat ToRotation = To.GetRotation();
	// Sub-step the sweep so a fast swing follows the arc instead of cutting a chord across it.
	const int32 Steps = GetBladeSweepSubStepCount(From, To);

	FCollisionQueryParams Params(FName(TEXT("SwordBladeTrace")), false, Owner);
	const FCollisionObjectQueryParams TargetObjects(ECC_Pawn);
	const FCollisionShape BladeBox = FCollisionShape::MakeBox(BoxExtent);

	#if ENABLE_DRAW_DEBUG
		if (bDrawDebugBladeTrace)
		{
			// Draws the accumulated sweep from the notify's begin pose to this pose, not only this tick's step.
			DrawBladeTraceSweepDebug(World, BladeTraceDebugSamples, BoxExtent, 0.08f);
		}
	#endif

	TArray<FHitResult> Hits;
	for (int32 Step = 0; Step <= Steps; ++Step)
	{
		if (!bBladeTraceActive || Phase != ECombatPhase::AttackActive)
		{
			return;
		}

		const double Alpha0 = static_cast<double>(Step) / static_cast<double>(Steps);
		const double Alpha1 = static_cast<double>(FMath::Min(Step + 1, Steps)) / static_cast<double>(Steps);
		const FVector StartCenter = FMath::Lerp(FromLocation, ToLocation, Alpha0);
		const FVector EndCenter = FMath::Lerp(FromLocation, ToLocation, Alpha1);
		const FQuat StepRotation = FQuat::Slerp(FromRotation, ToRotation, Alpha0);

		Hits.Reset();
		World->SweepMultiByObjectType(Hits, StartCenter, EndCenter, StepRotation, TargetObjects, BladeBox, Params);

		for (const FHitResult& Hit : Hits)
		{
			AActor* Target = Hit.GetActor();
			if (!Target || Target == Owner || BladeTraceHitTargets.Contains(Target))
			{
				continue;
			}
			BladeTraceHitTargets.Add(Target);
#if ENABLE_DRAW_DEBUG
			if (bDrawDebugBladeTrace)
			{
				DrawDebugSphere(World, Hit.ImpactPoint, 10.f, 12, FColor::Red, false, 0.35f, 0, 2.f);
				DrawDebugLine(World, Hit.ImpactPoint, Hit.ImpactPoint + Hit.ImpactNormal * 45.f, FColor::Red, false, 0.35f, 0, 3.f);
			}
#endif
			ApplyBladeHit(Target, Attack, Now);
			if (!bBladeTraceActive || Phase != ECombatPhase::AttackActive)
			{
				return;
			}
		}
	}
}

bool USwordCombatComponent::ApplyBladeHit(AActor* Target, const FCombatAttackDefinition& Attack, double Now)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Target)
	{
		return false;
	}

	FVector Direction = Target->GetActorLocation() - Owner->GetActorLocation();
	Direction.Z = 0.0;
	if (Direction.IsNearlyZero())
	{
		Direction = FVector(CurrentDirection);
		Direction.Z = 0.0;
	}
	if (Direction.IsNearlyZero())
	{
		Direction = Owner->GetActorForwardVector().GetSafeNormal2D();
	}
	if (Direction.IsNearlyZero())
	{
		Direction = FVector::ForwardVector;
	}

	const bool bCleanHit = ApplyHitToTarget(Target, Attack, Direction.GetSafeNormal(), Now);
	if (bCleanHit)
	{
		ConfirmDefender(Target);
	}
	return bCleanHit;
}

AActor* USwordCombatComponent::GetConfirmedDefender() const
{
	AActor* Defender = ConfirmedDefender.Get();
	if (!Defender || !Defender->IsA<APawn>())
	{
		return nullptr;
	}
	const UHealthComponent* Health = Defender->FindComponentByClass<UHealthComponent>();
	return (Health && Health->IsDead()) ? nullptr : Defender;
}

void USwordCombatComponent::ConfirmDefender(AActor* Target)
{
	if (!Target || !Target->IsA<APawn>())
	{
		return;
	}
	AActor* Existing = GetConfirmedDefender();
	if (Existing && Existing != Target)
	{
		return;
	}
	const UHealthComponent* Health = Target->FindComponentByClass<UHealthComponent>();
	if (Health && Health->IsDead())
	{
		return;
	}
	ConfirmedDefender = Target;
}

bool USwordCombatComponent::HasClearPathToDefender(const AActor* Defender) const
{
	const AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !Defender || !World)
	{
		return false;
	}

	FCollisionQueryParams Params(FName(TEXT("ImpactConfirmationClearance")), false, Owner);
	FHitResult Hit;
	const FVector Start = Owner->GetActorLocation();
	const FVector End = Defender->GetActorLocation();
	const bool bBlocked = World->LineTraceSingleByChannel(Hit, Start, End, ECC_Pawn, Params);
	return !bBlocked || Hit.GetActor() == Defender;
}

bool USwordCombatComponent::IsImpactTargetEligible(const AActor* Defender, const FCombatImpactConfirmation& Confirmation, bool bRequireForwardCone) const
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Defender || Defender == Owner || !Defender->IsA<APawn>())
	{
		return false;
	}

	if (const UHealthComponent* Health = Defender->FindComponentByClass<UHealthComponent>())
	{
		if (Health->IsDead())
		{
			return false;
		}
	}

	FVector ToDefender = Defender->GetActorLocation() - Owner->GetActorLocation();
	if (FMath::Abs(ToDefender.Z) > FMath::Max(0.f, Confirmation.VerticalTolerance))
	{
		return false;
	}

	ToDefender.Z = 0.0;
	const double HorizontalDistance = ToDefender.Size();
	if (HorizontalDistance > FMath::Max(0.f, Confirmation.Reach))
	{
		return false;
	}

	if (bRequireForwardCone && HorizontalDistance > KINDA_SMALL_NUMBER)
	{
		FVector AttackDirection = FVector(CurrentDirection);
		AttackDirection.Z = 0.0;
		if (!AttackDirection.Normalize())
		{
			AttackDirection = Owner->GetActorForwardVector().GetSafeNormal2D();
		}
		if (!AttackDirection.IsNearlyZero())
		{
			const double MinDot = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(Confirmation.HalfAngleDegrees, 0.f, 180.f)));
			if (FVector::DotProduct(ToDefender / HorizontalDistance, AttackDirection) < MinDot - 1.e-4)
			{
				return false;
			}
		}
	}

	return HasClearPathToDefender(Defender);
}

AActor* USwordCombatComponent::FindOpenerDefender(const FCombatImpactConfirmation& Confirmation) const
{
	const AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !World)
	{
		return nullptr;
	}

	// The registered opponent is the preferred defender; outside a registered match any live pawn in reach can open the combo.
	if (APawn* Opponent = const_cast<APawn*>(GetOpponent()))
	{
		if (IsImpactTargetEligible(Opponent, Confirmation, true) && !BladeTraceHitTargets.Contains(Opponent))
		{
			return Opponent;
		}
	}

	const float Reach = FMath::Max(0.f, Confirmation.Reach);
	if (Reach <= KINDA_SMALL_NUMBER)
	{
		return nullptr;
	}

	TArray<FOverlapResult> Overlaps;
	const FCollisionObjectQueryParams TargetObjects(ECC_Pawn);
	const FCollisionQueryParams Params(FName(TEXT("ImpactConfirmationSearch")), false, Owner);
	World->OverlapMultiByObjectType(Overlaps, Owner->GetActorLocation(), FQuat::Identity, TargetObjects,
		FCollisionShape::MakeSphere(Reach), Params);

	AActor* Best = nullptr;
	double BestDistanceSq = TNumericLimits<double>::Max();
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Candidate = Overlap.GetActor();
		if (!Candidate || Candidate == Best || !IsImpactTargetEligible(Candidate, Confirmation, true)
			|| BladeTraceHitTargets.Contains(Candidate))
		{
			continue;
		}
		const double DistanceSq = FVector::DistSquared2D(Owner->GetActorLocation(), Candidate->GetActorLocation());
		if (DistanceSq < BestDistanceSq)
		{
			BestDistanceSq = DistanceSq;
			Best = Candidate;
		}
	}
	return Best;
}

void USwordCombatComponent::TryResolveImpactConfirmation(int32 ImpactIndex, double Now)
{
	if (ImpactIndex < NextImpactConfirmIndex)
	{
		return;
	}
	NextImpactConfirmIndex = ImpactIndex + 1;

	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || !CombatData || !IsAttackPhase())
	{
		return;
	}

	const FCombatAttackDefinition* Attack = CombatData->FindAttack(CurrentAction);
	if (!Attack || !Attack->ImpactConfirmations.IsValidIndex(ImpactIndex))
	{
		return;
	}

	const FCombatImpactConfirmation& Confirmation = Attack->ImpactConfirmations[ImpactIndex];
	const bool bFollowUp = GetConfirmedDefender() != nullptr;
	AActor* Defender = nullptr;
	if (bFollowUp)
	{
		// Follow-ups check only the confirmed defender: reach, vertical tolerance and a clear path, no forward cone.
		Defender = GetConfirmedDefender();
		if (!IsImpactTargetEligible(Defender, Confirmation, false))
		{
			UE_LOG(LogCombat, Verbose, TEXT("%s: %s impact %d follow-up on %s found them out of reach, tolerance or sight."),
				*GetNameSafe(Owner), *CurrentAction.ToString(), ImpactIndex, *GetNameSafe(Defender));
			return;
		}
	}
	else
	{
		Defender = FindOpenerDefender(Confirmation);
		if (!Defender)
		{
			UE_LOG(LogCombat, Verbose, TEXT("%s: %s impact %d opener found no live opponent within %.0f cm."),
				*GetNameSafe(Owner), *CurrentAction.ToString(), ImpactIndex, Confirmation.Reach);
			return;
		}
	}

	if (BladeTraceHitTargetsIndex != ImpactIndex)
	{
		// The sweep has not opened this window (a frame skipped it): give the fallback this window's own attempt.
		BladeTraceHitTargets.Reset();
		BladeTraceHitTargetsIndex = ImpactIndex;
	}
	if (BladeTraceHitTargets.Contains(Defender))
	{
		// The sweep already resolved this window against the defender (hit, block, parry or dodge all consume the attempt).
		return;
	}
	BladeTraceHitTargets.Add(Defender);

#if ENABLE_DRAW_DEBUG
	if (bDrawDebugBladeTrace)
	{
		if (UWorld* World = GetWorld())
		{
			DrawDebugLine(World, Owner->GetActorLocation(), Defender->GetActorLocation(), FColor::Green, false, 0.6f, 0, 3.f);
			DrawDebugSphere(World, Defender->GetActorLocation(), 16.f, 12, FColor::Green, false, 0.6f, 0, 2.f);
		}
	}
#endif

	const bool bCleanHit = ApplyBladeHit(Defender, *Attack, Now);
	UE_LOG(LogCombat, Log, TEXT("%s: %s impact %d fallback %s on %s -> %s."),
		*GetNameSafe(Owner), *CurrentAction.ToString(), ImpactIndex, bFollowUp ? TEXT("follow-up") : TEXT("opener"),
		*GetNameSafe(Defender), bCleanHit ? TEXT("hit") : TEXT("not clean (blocked, parried or dodged)"));
}

void USwordCombatComponent::UpdateImpactConfirmations(double Now)
{
	if (!IsAttackPhase() || NextImpactConfirmIndex >= AttackImpactEndTimes.Num())
	{
		return;
	}

	// The montage playhead decides when an impact is due, so a frame that spans a whole blade window still counts.
	const float MontagePosition = GetAttackMontagePosition();
	if (MontagePosition < 0.f)
	{
		return;
	}

	while (IsAttackPhase() && NextImpactConfirmIndex < AttackImpactEndTimes.Num()
		&& MontagePosition >= AttackImpactEndTimes[NextImpactConfirmIndex] - KINDA_SMALL_NUMBER)
	{
		const int32 ImpactIndex = NextImpactConfirmIndex;
		TryResolveImpactConfirmation(ImpactIndex, Now);
		if (NextImpactConfirmIndex <= ImpactIndex)
		{
			break;
		}
	}
}

void USwordCombatComponent::ResolveRemainingImpactConfirmations(double Now)
{
	while (IsAttackPhase() && NextImpactConfirmIndex < AttackImpactEndTimes.Num())
	{
		const int32 ImpactIndex = NextImpactConfirmIndex;
		TryResolveImpactConfirmation(ImpactIndex, Now);
		if (NextImpactConfirmIndex <= ImpactIndex)
		{
			break;
		}
	}
}

float USwordCombatComponent::GetBladeTraceIntervalSeconds() const
{
	return 1.f / FMath::Clamp(BladeTraceFrequency, 1.f, 240.f);
}

void USwordCombatComponent::StartBladeTraceTimer()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const float Interval = GetBladeTraceIntervalSeconds();
	FTimerManagerTimerParameters TimerParameters;
	TimerParameters.bLoop = true;
	TimerParameters.bMaxOncePerFrame = true;
	TimerParameters.FirstDelay = Interval;
	World->GetTimerManager().SetTimer(BladeTraceTimerHandle, this, &USwordCombatComponent::SampleBladeTrace, Interval, TimerParameters);
}

void USwordCombatComponent::StopBladeTraceTimer()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BladeTraceTimerHandle);
	}
	else
	{
		BladeTraceTimerHandle.Invalidate();
	}
}

void USwordCombatComponent::HandleBladeTraceBegin(const UAnimSequenceBase* SourceAnimation)
{
		AActor* Owner = GetOwner();
		if (!Owner)
		{
			return;
		}
	
	#if ENABLE_DRAW_DEBUG
		if (!Owner->HasAuthority())
		{
			bHasPreviousBladeTransform = false;
			if (bDrawDebugBladeTrace)
			{
				FTransform BladeTransform;
				FVector BoxExtent;
				if (GetBladeBoxWorld(BladeTransform, BoxExtent))
				{
					PreviousBladeTransform = BladeTransform;
					bHasPreviousBladeTransform = true;
					BladeTraceDebugSamples.Reset();
					BladeTraceDebugSamples.Add(BladeTransform);
					DrawBladeTraceSweepDebug(GetWorld(), BladeTraceDebugSamples, BoxExtent, 0.08f);
				}
				StartBladeTraceTimer();
			}
			return;
		}
	#endif
	
		if (!Owner->HasAuthority() || !IsAttackPhase() || !IsCurrentAttackSource(SourceAnimation))
	{
		return;
	}

	bBladeTraceActive = true;
	BladeTraceHitTargets.Reset();
	BladeTraceHitTargetsIndex = ActiveBladeTraceIndex;
	bHasPreviousBladeTransform = false;
#if ENABLE_DRAW_DEBUG
	BladeTraceDebugSamples.Reset();
#endif

	FTransform BladeTransform;
	FVector BoxExtent;
	if (GetBladeBoxWorld(BladeTransform, BoxExtent))
	{
		PreviousBladeTransform = BladeTransform;
		bHasPreviousBladeTransform = true;
#if ENABLE_DRAW_DEBUG
		BladeTraceDebugSamples.Add(BladeTransform);
		if (bDrawDebugBladeTrace)
		{
			DrawBladeTraceSweepDebug(GetWorld(), BladeTraceDebugSamples, BoxExtent, 0.08f);
		}
#endif
	}

	if (Phase != ECombatPhase::AttackActive)
	{
		Phase = ECombatPhase::AttackActive;
		PhaseStartServerTime = GetServerTimeSeconds();
		RefreshPresentation();
	}

	StartBladeTraceTimer();

	UE_LOG(LogCombat, Log, TEXT("%s: %s blade trace on."), *GetNameSafe(Owner), *CurrentAction.ToString());
}

void USwordCombatComponent::SampleBladeTrace()
{
		AActor* Owner = GetOwner();
		if (!Owner)
		{
			return;
		}
	
	#if ENABLE_DRAW_DEBUG
		if (!Owner->HasAuthority())
		{
			if (bDrawDebugBladeTrace)
			{
				FTransform BladeTransform;
				FVector BoxExtent;
				if (GetBladeBoxWorld(BladeTransform, BoxExtent))
				{
				if (!bHasPreviousBladeTransform)
					{
					BladeTraceDebugSamples.Reset();
					}
				BladeTraceDebugSamples.Add(BladeTransform);
				DrawBladeTraceSweepDebug(GetWorld(), BladeTraceDebugSamples, BoxExtent, 0.08f);
					PreviousBladeTransform = BladeTransform;
					bHasPreviousBladeTransform = true;
				}
			}
			return;
		}
	#endif
	
		if (!Owner->HasAuthority() || !bBladeTraceActive || Phase != ECombatPhase::AttackActive || !CombatData)
	{
		return;
	}

	const FCombatAttackDefinition* Attack = CombatData->FindAttack(CurrentAction);
	if (!Attack)
	{
		return;
	}

	FTransform BladeTransform;
	FVector BoxExtent;
	if (!GetBladeBoxWorld(BladeTransform, BoxExtent))
	{
		return;
	}

#if ENABLE_DRAW_DEBUG
	BladeTraceDebugSamples.Add(BladeTransform);
#endif
	const FTransform& SweepStart = bHasPreviousBladeTransform ? PreviousBladeTransform : BladeTransform;
	SweepBladeMotion(SweepStart, BladeTransform, BoxExtent, *Attack, GetServerTimeSeconds());

	if (bBladeTraceActive)
	{
		PreviousBladeTransform = BladeTransform;
		bHasPreviousBladeTransform = true;
	}
}

void USwordCombatComponent::HandleBladeTraceEnd(const UAnimSequenceBase* SourceAnimation)
{
		AActor* Owner = GetOwner();
		if (!Owner)
		{
			return;
		}
	
	#if ENABLE_DRAW_DEBUG
		if (!Owner->HasAuthority())
		{
			StopBladeTraceTimer();
			if (bDrawDebugBladeTrace && bHasPreviousBladeTransform)
			{
				FTransform BladeTransform;
				FVector BoxExtent;
				if (GetBladeBoxWorld(BladeTransform, BoxExtent))
				{
				BladeTraceDebugSamples.Add(BladeTransform);
				DrawBladeTraceSweepDebug(GetWorld(), BladeTraceDebugSamples, BoxExtent, 0.35f);
				}
			}
		BladeTraceDebugSamples.Reset();
			bHasPreviousBladeTransform = false;
			return;
		}
	#endif
	
		if (!Owner->HasAuthority() || !bBladeTraceActive || !IsCurrentAttackSource(SourceAnimation))
	{
		return;
	}

	StopBladeTraceTimer();

	// Close the gap from the last timer sample to the blade pose at the end of the window.
	SampleBladeTrace();
	if (!bBladeTraceActive)
	{
		return;
	}

	// Fallback hit confirmation for this impact, resolved before the window closes or the next attack can start.
	TryResolveImpactConfirmation(ActiveBladeTraceIndex, GetServerTimeSeconds());
	if (!bBladeTraceActive)
	{
		return;
	}

#if ENABLE_DRAW_DEBUG
	if (bDrawDebugBladeTrace && bHasPreviousBladeTransform)
	{
		FTransform BladeTransform;
		FVector BoxExtent;
		if (GetBladeBoxWorld(BladeTransform, BoxExtent))
		{
			DrawBladeTraceSweepDebug(GetWorld(), BladeTraceDebugSamples, BoxExtent, 0.35f);
		}
	}
	BladeTraceDebugSamples.Reset();
#endif
	bBladeTraceActive = false;
	bHasPreviousBladeTransform = false;
	++ActiveBladeTraceIndex;

	if (Phase == ECombatPhase::AttackActive)
	{
		Phase = ECombatPhase::AttackRecovery;
		PhaseStartServerTime = GetServerTimeSeconds();
		RefreshPresentation();
	}

	UE_LOG(LogCombat, Log, TEXT("%s: %s blade trace off."), *GetNameSafe(Owner), *CurrentAction.ToString());
}

void USwordCombatComponent::HandleComboWindowBegin(const UAnimSequenceBase* SourceAnimation)
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || !IsAttackPhase() || !IsCurrentAttackSource(SourceAnimation))
	{
		return;
	}

	bComboWindowOpen = true;
	bComboWindowClosed = false;

	if (!bBladeTraceActive && bHasBufferedAttack && CombatData && !GetComboNextAction(CurrentAction).IsNone())
	{
		const FName NextAction = BufferedAction;
		const double Now = GetServerTimeSeconds();
		ClearBuffer();
		if (TryStartAttack(NextAction, Now))
		{
			return;
		}
		BufferAttack(NextAction, Now);
	}

	UE_LOG(LogCombat, Log, TEXT("%s: %s combo window open."), *GetNameSafe(Owner), *CurrentAction.ToString());
}

void USwordCombatComponent::HandleComboWindowEnd(const UAnimSequenceBase* SourceAnimation)
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || !IsCurrentAttackSource(SourceAnimation))
	{
		return;
	}

	bComboWindowOpen = false;
	bComboWindowClosed = true;
}

void USwordCombatComponent::HandleGunFireBegin(const UAnimSequenceBase* SourceAnimation)
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || !CombatData || !IsAttackPhase() || !IsCurrentAttackSource(SourceAnimation))
	{
		return;
	}

	// Like Blade Trace, the Gun Fire window marks the active span: the windup lock ends here and the shot fires now.
	const double Now = GetServerTimeSeconds();
	if (Phase == ECombatPhase::AttackWindup)
	{
		Phase = ECombatPhase::AttackActive;
		PhaseStartServerTime = Now;
		RefreshPresentation();
	}

	FireGunShot(Now);

	UE_LOG(LogCombat, Log, TEXT("%s: %s gun fire."), *GetNameSafe(Owner), *CurrentAction.ToString());
}

void USwordCombatComponent::HandleGunFireEnd(const UAnimSequenceBase* SourceAnimation)
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || !IsCurrentAttackSource(SourceAnimation))
	{
		return;
	}

	if (Phase == ECombatPhase::AttackActive && !bBladeTraceActive)
	{
		Phase = ECombatPhase::AttackRecovery;
		PhaseStartServerTime = GetServerTimeSeconds();
		RefreshPresentation();
	}

	UE_LOG(LogCombat, Log, TEXT("%s: %s gun fire off."), *GetNameSafe(Owner), *CurrentAction.ToString());
}

void USwordCombatComponent::HandleMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted)
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || bInterrupted || !Montage || Montage != ActiveMontage || !IsAttackPhase())
	{
		return;
	}

	// A natural blend-out starts when the attack clip reaches its authored end. Consume a still-valid
	// buffered press here, before the blend-out time can let the buffer expire.
	const double Now = GetServerTimeSeconds();
	// A live blend-out means the play the flag was waiting on never delivered its Ended event; do not carry it over.
	bIgnoreNextMontageEnded = false;
	// A frame that jumped past the last blade window reaches the authored clip end here: resolve its impact before a chained attack starts.
	ResolveRemainingImpactConfirmations(Now);
	if (!IsAttackPhase())
	{
		return;
	}
	if (bHasBufferedAttack && IsBufferValid(Now))
	{
		const FName NextAction = BufferedAction;
		const FName PreviousAction = CurrentAction;
		ClearBuffer();
		if (TryStartAttack(NextAction, Now))
		{
			// Restarting the same action replays the same montage asset, so the replaced play's Ended event is still
			// queued in this frame and lands right after the new swing has begun.
			bIgnoreNextMontageEnded = (NextAction == PreviousAction);
		}
	}
}

void USwordCombatComponent::HandleMontageEnded(UAnimMontage* Montage, bool bInterrupted)
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || bInterrupted || !Montage || Montage != ActiveMontage || !IsAttackPhase())
	{
		return;
	}

	const double Now = GetServerTimeSeconds();
	// Ignore the Ended event of the play that a buffered replay already replaced; it would otherwise cancel the new swing.
	if (bIgnoreNextMontageEnded)
	{
		bIgnoreNextMontageEnded = false;
		return;
	}
	// A frame that jumped past a blade window reaches the montage end here: resolve its impact before the next attack or idle.
	ResolveRemainingImpactConfirmations(Now);
	if (!IsAttackPhase())
	{
		return;
	}
	if (bHasBufferedAttack && IsBufferValid(Now))
	{
		const FName NextAction = BufferedAction;
		ClearBuffer();
		if (TryStartAttack(NextAction, Now))
		{
			return;
		}
	}

	const FName FinishedAction = CurrentAction;
	ClearBuffer();
	ResetToIdle(Now);
	UE_LOG(LogCombat, Log, TEXT("%s: %s finished; back to idle."), *GetNameSafe(Owner), *FinishedAction.ToString());
}

namespace
{
	/** Which side of Target the attacker is standing on, for picking the defender's directional hit reaction. */
	EHitReactionDirection ResolveHitDirection(const AActor* Target, const AActor* Attacker, const FVector& AttackDirection)
	{
		if (!Target)
		{
			return EHitReactionDirection::Front;
		}

		FVector ToAttacker = Attacker ? (Attacker->GetActorLocation() - Target->GetActorLocation()) : -AttackDirection;
		ToAttacker.Z = 0.f;
		if (!ToAttacker.Normalize())
		{
			ToAttacker = -FVector(AttackDirection.X, AttackDirection.Y, 0.f).GetSafeNormal();
			if (ToAttacker.IsNearlyZero())
			{
				return EHitReactionDirection::Front;
			}
		}

		const FVector TargetForward = FVector(Target->GetActorForwardVector().X, Target->GetActorForwardVector().Y, 0.f).GetSafeNormal();
		const FVector TargetRight = FVector(Target->GetActorRightVector().X, Target->GetActorRightVector().Y, 0.f).GetSafeNormal();
		const float ForwardDot = FVector::DotProduct(ToAttacker, TargetForward);
		const float RightDot = FVector::DotProduct(ToAttacker, TargetRight);

		if (FMath::Abs(ForwardDot) >= FMath::Abs(RightDot))
		{
			return ForwardDot >= 0.f ? EHitReactionDirection::Front : EHitReactionDirection::Back;
		}
		return RightDot >= 0.f ? EHitReactionDirection::Right : EHitReactionDirection::Left;
	}
}

bool USwordCombatComponent::ApplyHitToTarget(AActor* Target, const FCombatAttackDefinition& Attack, const FVector& Direction, double Now)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Target || !CombatData)
	{
		return false;
	}

	UHealthComponent* TargetHealth = Target->FindComponentByClass<UHealthComponent>();
	if (TargetHealth && TargetHealth->IsDead())
	{
		return false;
	}

	ECombatHitResult Result = ECombatHitResult::Hit;
	if (const USwordCombatComponent* TargetCombat = Target->FindComponentByClass<USwordCombatComponent>())
	{
		Result = TargetCombat->ResolveIncomingHit(Now, GetLatencyPadFor(Target));
	}

	UWishCraftLocomotionComponent* TargetLocomotion = UWishCraftLocomotionComponent::Find(Target);

	switch (Result)
	{
	case ECombatHitResult::Dodged:
		UE_LOG(LogCombat, Log, TEXT("%s: %s dodged the hit through the dodge's invulnerable window."),
			*GetNameSafe(Owner), *GetNameSafe(Target));
		return false;

	case ECombatHitResult::Parried:
		UE_LOG(LogCombat, Log, TEXT("%s: %s parried the attack; attacker is staggered."),
			*GetNameSafe(Owner), *GetNameSafe(Target));
		EnterStunned(Now);
		return false;

	case ECombatHitResult::Blocked:
	{
		const float BlockedDamage = Attack.Damage * CombatData->BlockDamageScale;
		if (TargetHealth)
		{
			TargetHealth->ApplyDamage(BlockedDamage, Owner, true);
		}
		if (TargetLocomotion)
		{
			TargetLocomotion->Launch(Direction * CombatData->BlockKnockbackImpulse);
		}
		UE_LOG(LogCombat, Log, TEXT("%s: %s blocked for %.1f damage."),
			*GetNameSafe(Owner), *GetNameSafe(Target), BlockedDamage);
		return false;
	}

	case ECombatHitResult::Hit:
	default:
	{
		// The side is read from the facing the victim had when the blow landed, before the hit turns it to the attacker.
		const EHitReactionDirection HitDirection = ResolveHitDirection(Target, Owner, Direction);
		if (TargetHealth)
		{
			// Queued on the victim's feedback before the damage lands, so its synchronous health-change feedback
			// plays this attack's directional reaction instead of a random flinch from the generic pool.
			if (UWishCraftCombatFeedbackComponent* Feedback = Target->FindComponentByClass<UWishCraftCombatFeedbackComponent>())
			{
				EHitReactionType ReactionType = Attack.HitReaction;
				FName NamedReaction = NAME_None;
				if (Attack.HitReactionOverrides.Num() > 0)
				{
					NamedReaction = Attack.HitReactionOverrides.IsValidIndex(ActiveBladeTraceIndex)
						? Attack.HitReactionOverrides[ActiveBladeTraceIndex]
						: NAME_None;
					if (NamedReaction.IsNone())
					{
						// The override list replaces HitReaction for the whole attack: a trace with no name plays nothing,
						// so one unified clip for the finisher needs only entry 0.
						ReactionType = EHitReactionType::None;
					}
				}
				// Exclusive reactions play at the attack's own animated speed, so a clip covering the whole finisher
				// stays in step with the swing when the attack is slowed or sped up.
				const float AttackAnimRateScale = GetClipPlayRate(Attack.Animation, CombatData);
				Feedback->SetPendingHitReaction(ReactionType, HitDirection, NamedReaction, AttackAnimRateScale,
					Owner->GetActorLocation());
			}
		}
		// A landed hit turns the victim to face its attacker, so the reaction and any root motion it carries play
		// relative to the blow. Applied before the damage so the reaction multicast starts from the new facing.
		FaceActorToward(Target, Owner->GetActorLocation());
		if (TargetHealth)
		{
			TargetHealth->ApplyDamage(Attack.Damage, Owner, true);
		}
		if (TargetLocomotion && Attack.KnockbackImpulse > 0.f)
		{
			TargetLocomotion->Launch(Direction * Attack.KnockbackImpulse);
		}
		UE_LOG(LogCombat, Log, TEXT("%s: %s took %.1f damage from %s."),
			*GetNameSafe(Owner), *GetNameSafe(Target), Attack.Damage, *Attack.ActionId.ToString());
		return true;
	}
	}
}

// ---------------------------------------------------------------------------------------------
// Presentation (every machine, from replicated state and local prediction)
// ---------------------------------------------------------------------------------------------

void USwordCombatComponent::UpdateMovementLock()
{
	const bool bPhaseLocks = Phase == ECombatPhase::AttackWindup || Phase == ECombatPhase::AttackActive
		|| Phase == ECombatPhase::Dodge || Phase == ECombatPhase::Stunned;
	const bool bLock = bPhaseLocks || bPredictedLock;

	if (bLock == bMovementLocked)
	{
		return;
	}

	bMovementLocked = bLock;
	if (UWishCraftLocomotionComponent* Locomotion = UWishCraftLocomotionComponent::Find(GetOwner()))
	{
		Locomotion->SetInputLocked(bLock);
	}
}

void USwordCombatComponent::UpdateSharedCameraMeleeState()
{
	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	const AController* Controller = OwnerPawn ? OwnerPawn->GetController() : nullptr;
	if (!Controller || !Controller->IsLocalController())
	{
		return;
	}

	// The flag lives on a camera that ticks locally on each machine, so each machine sets its own instance from
	// the replicated combat phases of the local fighter and that fighter's opponent.
	if (!SharedCamera.IsValid())
	{
		SharedCamera = Cast<ASharedCameraManager>(UGameplayStatics::GetActorOfClass(GetWorld(), ASharedCameraManager::StaticClass()));
		if (!SharedCamera.IsValid())
		{
			return;
		}
	}

	const APawn* Opponent = GetOpponent();
	const USwordCombatComponent* OpponentCombat = Opponent ? Opponent->FindComponentByClass<USwordCombatComponent>() : nullptr;
	SharedCamera->SetMeleeAttacking(IsSharedCameraMeleeActive(this, OpponentCombat));
}

USkeletalMeshComponent* USwordCombatComponent::FindPresentationMesh() const
{
	const AActor* Owner = GetOwner();
	const UMoverComponent* Mover = Owner ? Owner->FindComponentByClass<UMoverComponent>() : nullptr;
	if (Mover)
	{
		if (USkeletalMeshComponent* Mesh = Cast<USkeletalMeshComponent>(Mover->GetPrimaryVisualComponent()))
		{
			return Mesh;
		}
	}
	return Owner ? Owner->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
}

float USwordCombatComponent::GetAttackMontagePosition() const
{
	const USkeletalMeshComponent* Mesh = FindPresentationMesh();
	const UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (!AnimInstance)
	{
		return -1.f;
	}
	const FAnimMontageInstance* Instance = FindPlayingAttackMontageInstance(*AnimInstance, ActiveMontage);
	return Instance ? Instance->GetPosition() : -1.f;
}

float USwordCombatComponent::ComputeAttackClipEndSeconds(float PlayLength, bool bEnableAutoBlendOut, float BlendOutTriggerTime, float BlendOutTime, float BlendTimeMultiplier)
{
	// Mirrors the trigger in FAnimMontageInstance::Advance: with auto blend-out on, the engine starts the montage's
	// own blend-out once the play time left drops to BlendOutTriggerTime (when authored) or the BlendOut time scaled
	// by the instance's DefaultBlendTimeMultiplier.
	const float TriggerSeconds = FMath::Max(BlendOutTriggerTime >= 0.f ? BlendOutTriggerTime : BlendOutTime * BlendTimeMultiplier, UE_KINDA_SMALL_NUMBER);
	const float AutoBlendOutSeconds = bEnableAutoBlendOut ? TriggerSeconds : 0.f;
	return FMath::Max(0.f, PlayLength - AutoBlendOutSeconds);
}

float USwordCombatComponent::GetAttackTimeRemaining() const
{
	if (!IsAttackPhase())
	{
		return -1.f;
	}

	const USkeletalMeshComponent* Mesh = FindPresentationMesh();
	const UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (!AnimInstance)
	{
		return -1.f;
	}

	const FAnimMontageInstance* Instance = FindPlayingAttackMontageInstance(*AnimInstance, ActiveMontage);
	const UAnimMontage* Montage = Instance ? Instance->Montage.Get() : nullptr;
	if (!Montage || Montage->GetPlayLength() <= 0.f)
	{
		return -1.f;
	}

	// A montage advances by PlayRate * RateScale montage seconds per game second; the Combo Window slowdown and
	// the global animation scale both show up in the instance's play rate.
	const float Rate = Instance->GetPlayRate() * Montage->RateScale;
	if (Rate <= UE_SMALL_NUMBER)
	{
		return -1.f;
	}
	// The clip ends where the montage begins its own auto blend-out: from there the engine is already fading the last
	// frames into the character's normal animation, so the camera blend-out positions (0..1) are measured against the
	// end of the fully weighted animation instead of sliding into the fade tail as they approach 1.
	const float ClipEnd = ComputeAttackClipEndSeconds(Montage->GetPlayLength(), Instance->bEnableAutoBlendOut, Montage->BlendOutTriggerTime, Montage->BlendOut.GetBlendTime(), Instance->DefaultBlendTimeMultiplier);
	return FMath::Max(0.f, ClipEnd - Instance->GetPosition()) / Rate;
}

float USwordCombatComponent::GetAttackTimeRemainingAt(float MontagePosition) const
{
	if (!IsAttackPhase())
	{
		return -1.f;
	}

	const USkeletalMeshComponent* Mesh = FindPresentationMesh();
	const UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (!AnimInstance)
	{
		return -1.f;
	}

	const FAnimMontageInstance* Instance = FindPlayingAttackMontageInstance(*AnimInstance, ActiveMontage);
	const UAnimMontage* Montage = Instance ? Instance->Montage.Get() : nullptr;
	if (!Montage || Montage->GetPlayLength() <= 0.f)
	{
		return -1.f;
	}

	const float Rate = Instance->GetPlayRate() * Montage->RateScale;
	if (Rate <= UE_SMALL_NUMBER)
	{
		return -1.f;
	}
	return FMath::Max(0.f, MontagePosition - Instance->GetPosition()) / Rate;
}

void USwordCombatComponent::UpdateAttackPlayRate(float DeltaTime)
{
	if (ActiveComboWindowStart < 0.f || !ActiveMontage || DeltaTime <= UE_SMALL_NUMBER)
	{
		return;
	}

	const USkeletalMeshComponent* Mesh = FindPresentationMesh();
	UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (!AnimInstance || !AnimInstance->Montage_IsPlaying(ActiveMontage))
	{
		return;
	}

	// Use the average rate over this frame, including any part that crosses the notify or a ramp boundary.
	// Unreal still advances the montage and fires its notifies and blends normally.
	const double PositionRate = ActiveBasePlayRate * ActiveMontage->RateScale;
	const double NormalizedPosition = (AnimInstance->Montage_GetPosition(ActiveMontage) - ActiveComboWindowStart) / PositionRate;
	const double Elapsed = ActiveSlowdown.ToGameSeconds(NormalizedPosition);
	const double Advance = ActiveSlowdown.ToNormalizedMontageSeconds(Elapsed + DeltaTime) - NormalizedPosition;
	AnimInstance->Montage_SetPlayRate(ActiveMontage, ActiveBasePlayRate * (Advance / DeltaTime));
}

void USwordCombatComponent::PlayPresentationClip(FName Token, double StartServerTime, const FWishCraftAnimationPlayback* Playback)
{
	PresentedAction = Token;
	PresentedActionStart = StartServerTime;
	ActiveMontage = nullptr;
	ActiveMontageProxy = nullptr;
	ActiveComboWindowStart = -1.f;
	bClipPlaying = false;

	AActor* Owner = GetOwner();
	USkeletalMeshComponent* Mesh = FindPresentationMesh();
	UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (CombatData && AnimInstance && Playback && Playback->Animation)
	{
		if (UAnimMontage* Montage = Cast<UAnimMontage>(Playback->Animation))
		{
			const float PlayRate = GetClipPlayRate(*Playback, CombatData);
			UMoverComponent* Mover = Owner ? Owner->FindComponentByClass<UMoverComponent>() : nullptr;
			const bool bMoverRootMotion = Mover && Montage->HasRootMotion();
			const bool bCanSlow = CombatData->FindAttack(Token) && CombatData->ComboWindowSlowdown.IsEnabled()
				&& Montage->RateScale > UE_SMALL_NUMBER
				&& (!bMoverRootMotion || (!Mover->IsBackendAsync() && Mover->GetPrimaryVisualComponent() == Mesh));
			const float WindowStart = bCanSlow ? FindComboWindowStart(*Montage) : -1.f;
			if (WindowStart >= 0.f)
			{
				// CharacterMover already presents the replicated position and rate on simulated proxies.
				if (bMoverRootMotion && Owner->GetLocalRole() == ROLE_SimulatedProxy && Cast<UCharacterMoverComponent>(Mover))
				{
					return;
				}

				AnimInstance->Montage_Play(Montage, PlayRate, EMontagePlayReturnType::MontageLength, 0.f, true);
				if (FAnimMontageInstance* Instance = AnimInstance->GetActiveInstanceForMontage(Montage))
				{
					bClipPlaying = true;
					ActiveSlowdown = CombatData->ComboWindowSlowdown;
					ActiveComboWindowStart = WindowStart;
					ActiveBasePlayRate = PlayRate;
					if (bMoverRootMotion)
					{
						QueueComboRootMotion(*Mover, *Montage, *Instance, ActiveSlowdown, WindowStart, PlayRate, FMath::Max(0.f, Playback->BlendOut));
					}
				}
			}
			else if (Mover)
			{
				// Mover does not consume root motion from animation playback on its own: the proxy plays the
				// montage and queues the matching root-motion layered move so the authored travel moves the body.
				ActiveMontageProxy = UPlayMoverMontageCallbackProxy::CreateProxyObjectForPlayMoverMontage(
					Mover, Montage, PlayRate, 0.f, NAME_None, true, FMath::Max(0.f, Playback->BlendOut));
				bClipPlaying = ActiveMontageProxy != nullptr;
			}
			else
			{
				bClipPlaying = AnimInstance->Montage_Play(Montage, PlayRate, EMontagePlayReturnType::MontageLength, 0.f, true) > 0.f;
			}
			if (bClipPlaying)
			{
				ActiveMontage = Montage;
				AnimInstance->OnMontageBlendingOut.AddUniqueDynamic(this, &USwordCombatComponent::HandleMontageBlendingOut);
				AnimInstance->OnMontageEnded.AddUniqueDynamic(this, &USwordCombatComponent::HandleMontageEnded);
			}
		}
		else if (!CombatData->FullBodySlot.IsNone())
		{
			AnimInstance->PlaySlotAnimationAsDynamicMontage(Playback->Animation, CombatData->FullBodySlot,
				FMath::Max(0.f, Playback->BlendIn), FMath::Max(0.f, Playback->BlendOut),
				GetClipPlayRate(*Playback, CombatData), FMath::Max(1, Playback->LoopCount));
			bClipPlaying = true;
		}
	}
}

void USwordCombatComponent::StopPresentationClip()
{
	if (bClipPlaying)
	{
		// Match the clip's own blend-out so the return to the locomotion pose is as smooth as the montage's.
		const float BlendOut = GetPresentationBlendOut(CombatData, PresentedAction);
		USkeletalMeshComponent* Mesh = FindPresentationMesh();
		UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
		if (AnimInstance && ActiveMontage)
		{
			AnimInstance->Montage_Stop(BlendOut, ActiveMontage);
		}
		else if (AnimInstance && CombatData && !CombatData->FullBodySlot.IsNone())
		{
			AnimInstance->StopSlotAnimation(BlendOut, CombatData->FullBodySlot);
		}
	}

	bClipPlaying = false;
	ActiveMontage = nullptr;
	ActiveMontageProxy = nullptr;
	ActiveComboWindowStart = -1.f;
	PresentedAction = NAME_None;
	PresentedActionStart = 0.0;
}

bool USwordCombatComponent::ShouldUseRootMotionMontage(const FWishCraftAnimationPlayback& Playback) const
{
	if (!Cast<UAnimMontage>(Playback.Animation))
	{
		return false;
	}
	const AActor* Owner = GetOwner();
	return Owner != nullptr && Owner->FindComponentByClass<UMoverComponent>() != nullptr;
}

void USwordCombatComponent::RefreshPresentation()
{
	UpdateMovementLock();

	if (!CombatData)
	{
		return;
	}

	FName Token = NAME_None;
	const FWishCraftAnimationPlayback* Playback = nullptr;

	switch (Phase)
	{
	case ECombatPhase::AttackWindup:
	case ECombatPhase::AttackActive:
	case ECombatPhase::AttackRecovery:
		Token = CurrentAction;
		if (const FCombatAttackDefinition* Attack = CombatData->FindAttack(CurrentAction))
		{
			Playback = &Attack->Animation;
		}
		break;
	case ECombatPhase::Dodge:
		Token = FName(TEXT("Dodge"));
		Playback = &CombatData->DodgeAnimation;
		break;
	case ECombatPhase::Stunned:
		Token = FName(TEXT("Stunned"));
		Playback = &CombatData->StunAnimation;
		break;
	default:
		break;
	}

	if (Token.IsNone())
	{
		StopPresentationClip();
		return;
	}

	if (PresentedAction == Token)
	{
		if (PresentedActionStart < 0.0)
		{
			// The local prediction is already playing this clip; adopt the server's start time.
			PresentedActionStart = ActionStartServerTime;
			return;
		}
		if (FMath::IsNearlyEqual(PresentedActionStart, ActionStartServerTime))
		{
			return;
		}
		// A new swing of the same action (the combo restarted on itself): replay the clip at its new start time.
	}

	PlayPresentationClip(Token, ActionStartServerTime, Playback);
}
