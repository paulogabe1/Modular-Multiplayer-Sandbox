// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/SwordCombatComponent.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Combat/CombatDataAsset.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/Components/WishCraftLocomotionComponent.h"
#include "Core/WishCraftGameState.h"
#include "Core/WishCraftPlayerController.h"
#include "DefaultMovementSet/InstantMovementEffects/BasicInstantMovementEffects.h"
#include "Engine/EngineTypes.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Match/HealthComponent.h"
#include "MoveLibrary/PlayMoverMontageCallbackProxy.h"
#include "MoverComponent.h"
#include "Net/UnrealNetwork.h"

DEFINE_LOG_CATEGORY(LogCombat);

namespace
{
	float GetClipPlayRate(const FWishCraftAnimationPlayback& Playback)
	{
		return FMath::IsNearlyZero(Playback.PlayRate) ? 1.f : FMath::Abs(Playback.PlayRate);
	}

	bool UsesSharedCameraAim(const AActor* Owner)
	{
		const APawn* Pawn = Cast<APawn>(Owner);
		const AWishCraftPlayerController* PlayerController = Pawn ? Cast<AWishCraftPlayerController>(Pawn->GetController()) : nullptr;
		const UWorld* World = Owner ? Owner->GetWorld() : nullptr;
		const AWishCraftGameState* GameState = World ? Cast<AWishCraftGameState>(World->GetGameState()) : nullptr;
		return PlayerController && PlayerController->bPrefersSharedCamera && GameState && GameState->IsSharedCameraAvailable();
	}

	void FaceOpponentForSharedCamera(AActor* Owner, const APawn* Opponent)
	{
		if (!Owner || !Opponent || !UsesSharedCameraAim(Owner))
		{
			return;
		}

		FVector ToOpponent = Opponent->GetActorLocation() - Owner->GetActorLocation();
		ToOpponent.Z = 0.0;
		if (ToOpponent.IsNearlyZero())
		{
			return;
		}

		const FRotator Facing(0.f, ToOpponent.Rotation().Yaw, 0.f);
		Owner->SetActorRotation(Facing);

		// Mover owns the simulated transform, so tell it about the turn as well or its next simulation
		// would write the old facing back over the actor.
		if (UMoverComponent* Mover = Owner->FindComponentByClass<UMoverComponent>())
		{
			TSharedPtr<FTeleportEffect> FaceEffect = MakeShared<FTeleportEffect>();
			FaceEffect->TargetLocation = Owner->GetActorLocation();
			FaceEffect->bUseActorRotation = false;
			FaceEffect->TargetRotation = Facing;
			Mover->QueueInstantMovementEffect(FQueueInstantMovementEffectParams(FaceEffect));
		}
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

	// The sword template is parented to the avatar mesh in the Blueprint; pin it to the hand socket
	// while keeping its relative transform, so the Blueprint's offset is read relative to the socket.
	SwordMesh->AttachToComponent(AvatarMesh,
		FAttachmentTransformRules(EAttachmentRule::KeepRelative, EAttachmentRule::KeepRelative, EAttachmentRule::KeepRelative, false),
		SwordAttachSocket);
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
	PredictAttackOnClient();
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

void USwordCombatComponent::PredictAttackOnClient()
{
	if (!CombatData || !CanFight())
	{
		return;
	}

	// Follow the same chain rule the server uses so the predicted clip matches the swing that will run.
	FName Token = CombatData->FirstAttack;
	if (Phase == ECombatPhase::AttackWindup || Phase == ECombatPhase::AttackActive || Phase == ECombatPhase::AttackRecovery)
	{
		Token = GetComboNextAction(CurrentAction);
	}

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
	{
		const FCombatAttackDefinition* Attack = CombatData->FindAttack(CurrentAction);
		if (!Attack)
		{
			ResetToIdle(Now);
			break;
		}
		if (Now - PhaseStartServerTime >= Attack->WindupSeconds)
		{
			Phase = ECombatPhase::AttackActive;
			PhaseStartServerTime = Now;
			PerformAttackSweep(*Attack, Now);
		}
		break;
	}
	case ECombatPhase::AttackActive:
	{
		const FCombatAttackDefinition* Attack = CombatData->FindAttack(CurrentAction);
		if (!Attack)
		{
			ResetToIdle(Now);
			break;
		}
		if (Now - PhaseStartServerTime >= Attack->ActiveSeconds)
		{
			Phase = ECombatPhase::AttackRecovery;
			PhaseStartServerTime = Now;
			RefreshPresentation();
		}
		break;
	}
	case ECombatPhase::AttackRecovery:
	{
		const FCombatAttackDefinition* Attack = CombatData->FindAttack(CurrentAction);
		if (!Attack)
		{
			ResetToIdle(Now);
			break;
		}
		const double RecoveryElapsed = Now - PhaseStartServerTime;

		// A queued attack chains as soon as the cancel window opens; an early press is kept, not dropped.
		if (bHasBufferedAttack && RecoveryElapsed >= Attack->CancelOpenIntoRecoverySeconds)
		{
			const FName NextAction = BufferedAction;
			ClearBuffer();
			if (TryStartAttack(NextAction, Now))
			{
				break;
			}
		}

		if (Phase == ECombatPhase::AttackRecovery && RecoveryElapsed >= Attack->RecoverySeconds)
		{
			ResetToIdle(Now);
		}
		break;
	}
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
	if (!CombatData || !CanFight())
	{
		return;
	}

	const double Now = GetServerTimeSeconds();

	switch (Phase)
	{
	case ECombatPhase::Idle:
		TryStartAttack(CombatData->FirstAttack, Now);
		break;
	case ECombatPhase::Block:
		// Pressing attack out of a held block starts the first swing and lets go of guard.
		bGuardHeld = false;
		TryStartAttack(CombatData->FirstAttack, Now);
		break;
	case ECombatPhase::AttackWindup:
	case ECombatPhase::AttackActive:
		BufferAttack(GetComboNextAction(CurrentAction), Now);
		break;
	case ECombatPhase::AttackRecovery:
	{
		const FCombatAttackDefinition* Attack = CombatData->FindAttack(CurrentAction);
		const FName NextAction = GetComboNextAction(CurrentAction);
		if (Attack && Now - PhaseStartServerTime >= Attack->CancelOpenIntoRecoverySeconds && TryStartAttack(NextAction, Now))
		{
			break;
		}
		BufferAttack(NextAction, Now);
		break;
	}
	case ECombatPhase::Parry:
	case ECombatPhase::Dodge:
	case ECombatPhase::Stunned:
	default:
		BufferAttack(CombatData->FirstAttack, Now);
		break;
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
	UE_LOG(LogCombat, Log, TEXT("%s starts %s (%.2fs windup, %.2fs active, %.2fs recovery) toward (%.2f, %.2f)."),
		*GetNameSafe(GetOwner()), *ActionId.ToString(), Attack->WindupSeconds, Attack->ActiveSeconds,
		Attack->RecoverySeconds, CurrentDirection.X, CurrentDirection.Y);
	return true;
}

void USwordCombatComponent::ResetToIdle(double Now)
{
	Phase = ECombatPhase::Idle;
	PhaseStartServerTime = Now;
	CurrentAction = NAME_None;
	bGuardHeld = false;
	RefreshPresentation();
}

void USwordCombatComponent::EnterStunned(double Now)
{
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
	BufferedAction = ActionId.IsNone() ? CombatData->FirstAttack : ActionId;
	BufferedAtServerTime = Now;
}

FName USwordCombatComponent::GetComboNextAction(FName ActionId) const
{
	if (CombatData)
	{
		if (const FCombatAttackDefinition* Attack = CombatData->FindAttack(ActionId))
		{
			if (!Attack->ComboNext.IsNone())
			{
				return Attack->ComboNext;
			}
		}
		return CombatData->FirstAttack;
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

void USwordCombatComponent::PerformAttackSweep(const FCombatAttackDefinition& Attack, double Now)
{
	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !World)
	{
		return;
	}

	const FVector Origin = Owner->GetActorLocation();
	FVector Direction(CurrentDirection);
	Direction.Z = 0.0;
	if (Direction.IsNearlyZero())
	{
		Direction = Owner->GetActorForwardVector();
		Direction.Z = 0.0;
	}
	Direction = Direction.GetSafeNormal();

	const float Reach = FMath::Max(1.f, Attack.Reach);
	const float HitRadius = FMath::Max(0.f, Attack.HitRadius);
	const float SweepRadius = Reach * 0.5f + HitRadius;
	const FVector SweepCenter = Origin + Direction * (Reach * 0.5f);

	FCollisionQueryParams Params(FName(TEXT("SwordAttackSweep")), false, Owner);
	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByChannel(Overlaps, SweepCenter, FQuat::Identity, ECC_Pawn,
		FCollisionShape::MakeSphere(SweepRadius), Params);

	const float CosHalfArc = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(Attack.ArcHalfAngleDegrees, 0.f, 180.f)));
	TSet<const AActor*> Seen;

	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Target = Overlap.GetActor();
		if (!Target || Target == Owner || Seen.Contains(Target))
		{
			continue;
		}
		Seen.Add(Target);

		const FVector ToTarget = Target->GetActorLocation() - Origin;
		const FVector ToTargetPlanar(ToTarget.X, ToTarget.Y, 0.0);
		const float Distance = ToTargetPlanar.Size();

		if (Distance > Reach + HitRadius + Target->GetSimpleCollisionRadius())
		{
			continue;
		}

		// Do not cut a target standing far above or below the blade.
		if (FMath::Abs(ToTarget.Z) > 200.f)
		{
			continue;
		}

		if (Attack.ArcHalfAngleDegrees < 179.f && Distance > HitRadius && !ToTargetPlanar.IsNearlyZero())
		{
			const float Dot = FVector::DotProduct(Direction, ToTargetPlanar.GetSafeNormal());
			if (Dot < CosHalfArc)
			{
				continue;
			}
		}

		ApplyHitToTarget(Target, Attack, Direction, Now);
	}
}

void USwordCombatComponent::ApplyHitToTarget(AActor* Target, const FCombatAttackDefinition& Attack, const FVector& Direction, double Now)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Target || !CombatData)
	{
		return;
	}

	UHealthComponent* TargetHealth = Target->FindComponentByClass<UHealthComponent>();
	if (TargetHealth && TargetHealth->IsDead())
	{
		return;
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
		return;

	case ECombatHitResult::Parried:
		UE_LOG(LogCombat, Log, TEXT("%s: %s parried the attack; attacker is staggered."),
			*GetNameSafe(Owner), *GetNameSafe(Target));
		EnterStunned(Now);
		return;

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
		return;
	}

	case ECombatHitResult::Hit:
	default:
		if (TargetHealth)
		{
			TargetHealth->ApplyDamage(Attack.Damage, Owner, true);
		}
		if (TargetLocomotion)
		{
			TargetLocomotion->Launch(Direction * Attack.KnockbackImpulse);
		}
		UE_LOG(LogCombat, Log, TEXT("%s: %s took %.1f damage from %s."),
			*GetNameSafe(Owner), *GetNameSafe(Target), Attack.Damage, *Attack.ActionId.ToString());
		return;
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

void USwordCombatComponent::PlayPresentationClip(FName Token, double StartServerTime, const FWishCraftAnimationPlayback* Playback)
{
	PresentedAction = Token;
	PresentedActionStart = StartServerTime;
	ActiveMontage = nullptr;
	ActiveMontageProxy = nullptr;
	bClipPlaying = false;

	AActor* Owner = GetOwner();
	USkeletalMeshComponent* Mesh = Owner ? Owner->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
	UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (CombatData && AnimInstance && Playback && Playback->Animation)
	{
		if (UAnimMontage* Montage = Cast<UAnimMontage>(Playback->Animation))
		{
			const float PlayRate = GetClipPlayRate(*Playback);
			UMoverComponent* Mover = Owner ? Owner->FindComponentByClass<UMoverComponent>() : nullptr;
			if (Mover)
			{
				// Mover does not consume root motion from animation playback on its own: the proxy plays the
				// montage and queues the matching root-motion layered move so the authored travel moves the body.
				ActiveMontageProxy = UPlayMoverMontageCallbackProxy::CreateProxyObjectForPlayMoverMontage(
					Mover, Montage, PlayRate, 0.f, NAME_None, true, FMath::Max(0.f, Playback->BlendOut));
				bClipPlaying = ActiveMontageProxy != nullptr;
			}
			else
			{
				AnimInstance->Montage_Play(Montage, PlayRate, EMontagePlayReturnType::MontageLength, 0.f, true);
				bClipPlaying = true;
			}
			if (bClipPlaying)
			{
				ActiveMontage = Montage;
			}
		}
		else if (!CombatData->FullBodySlot.IsNone())
		{
			AnimInstance->PlaySlotAnimationAsDynamicMontage(Playback->Animation, CombatData->FullBodySlot,
				FMath::Max(0.f, Playback->BlendIn), FMath::Max(0.f, Playback->BlendOut),
				GetClipPlayRate(*Playback), FMath::Max(1, Playback->LoopCount));
			bClipPlaying = true;
		}
	}
}

void USwordCombatComponent::StopPresentationClip()
{
	if (bClipPlaying)
	{
		const AActor* Owner = GetOwner();
		USkeletalMeshComponent* Mesh = Owner ? Owner->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
		UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
		if (AnimInstance && ActiveMontage)
		{
			AnimInstance->Montage_Stop(0.15f, ActiveMontage);
		}
		else if (AnimInstance && CombatData && !CombatData->FullBodySlot.IsNone())
		{
			AnimInstance->StopSlotAnimation(0.15f, CombatData->FullBodySlot);
		}
	}

	bClipPlaying = false;
	ActiveMontage = nullptr;
	ActiveMontageProxy = nullptr;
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
		}
		return;
	}

	PlayPresentationClip(Token, ActionStartServerTime, Playback);
}
