// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Combat/CombatResolver.h"
#include "Combat/CombatTypes.h"
#include "Components/ActorComponent.h"
#include "Engine/NetSerialization.h"
#include "SwordCombatComponent.generated.h"

class UCombatDataAsset;
class UAnimSequenceBase;
class UAnimMontage;
class UPlayMoverMontageCallbackProxy;
class APawn;

/**
 * Server-authoritative sword, parry, block and dodge state for one pawn.
 *
 * Phases and timings run on the server clock and replicate to every machine, which replays the same
 * clips through the full-body anim slot from that state. The owning client predicts its own swing or
 * dodge so the animation starts on the button press rather than a round trip later; the server still
 * decides every hit.
 *
 * Controls (bound in UWishCraftInputComponent): LMB attack, RMB hold guard (opening window parries,
 * held guard blocks), Q dodge.
 */
UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class USwordCombatComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USwordCombatComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Tuning: combo chain, timings, dodge and guard windows. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat")
	TObjectPtr<UCombatDataAsset> CombatData;

	/** Name of the StaticMeshComponent on the owner that holds the sword mesh. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation")
	FName SwordMeshComponentName = FName("Sword");

	/** Skeletal mesh socket (or bone) the sword mesh is attached to at BeginPlay. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Presentation")
	FName SwordAttachSocket = FName("hand_r");

	/** Attack press. Starts the first swing from neutral; queues the next combo step while swinging. */
	UFUNCTION(BlueprintCallable, Category = "Combat")
	void RequestAttack();

	/** Guard press (true) or release (false). A fresh press parries for the opening window, then blocks while held. */
	UFUNCTION(BlueprintCallable, Category = "Combat")
	void SetGuardHeld(bool bHeld);

	/** Dodge in Direction (world space, horizontal). Zero dodges away from the opponent. */
	UFUNCTION(BlueprintCallable, Category = "Combat")
	void RequestDodge(const FVector& Direction);

	UFUNCTION(BlueprintPure, Category = "Combat")
	ECombatPhase GetPhase() const { return Phase; }

	UFUNCTION(BlueprintPure, Category = "Combat")
	FName GetCurrentAction() const { return CurrentAction; }

	/** Server only: how the defender answers an incoming swing that lands at HitServerTime. */
	ECombatHitResult ResolveIncomingHit(double HitServerTime, float LatencyPadSeconds) const;

	/** Server only: snapshot of this fighter's defence at the moment a blade lands. */
	FCombatDefenderSnapshot MakeDefenderSnapshot(float LatencyPadSeconds) const;

protected:
	// ---- Replicated state (server writes, every machine reads for presentation) ----

	UPROPERTY(ReplicatedUsing = OnRep_CombatState, BlueprintReadOnly, Category = "Combat")
	ECombatPhase Phase = ECombatPhase::Idle;

	UPROPERTY(ReplicatedUsing = OnRep_CombatState, BlueprintReadOnly, Category = "Combat")
	FName CurrentAction;

	/** Server time the current phase (windup, active, recovery, parry...) began. */
	UPROPERTY(ReplicatedUsing = OnRep_CombatState)
	double PhaseStartServerTime = 0.0;

	/** Server time the whole action began. Shared by every phase of one swing, so the clip is not restarted. */
	UPROPERTY(ReplicatedUsing = OnRep_CombatState)
	double ActionStartServerTime = 0.0;

	UPROPERTY(ReplicatedUsing = OnRep_CombatState)
	FVector_NetQuantizeNormal CurrentDirection = FVector::ForwardVector;

	UPROPERTY(ReplicatedUsing = OnRep_CombatState)
	double ParryEndServerTime = 0.0;

	/** Parallel to CombatData->Attacks: server time each attack is next usable. */
	UPROPERTY(Replicated)
	TArray<double> ActionReadyServerTime;

	UPROPERTY(Replicated)
	double ParryReadyServerTime = 0.0;

	UPROPERTY(Replicated)
	double DodgeReadyServerTime = 0.0;

	/** Server state, replicated so every machine knows whether guard is held (and snapshots match on clients). */
	UPROPERTY(Replicated)
	bool bGuardHeld = false;

	// ---- Server-only state ----

	bool bHasBufferedAttack = false;
	FName BufferedAction;
	double BufferedAtServerTime = 0.0;

	// ---- Presentation state (every machine) ----

	/** Token of the clip currently presented: an attack ActionId, "Dodge" or "Stunned". None when none plays. */
	FName PresentedAction;
	/** Server start time the presented clip is aligned to. Below zero while a local prediction owns the clip. */
	double PresentedActionStart = 0.0;
	bool bClipPlaying = false;

	/** Montage currently playing for the presented clip; null while a plain sequence plays through the slot. */
	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> ActiveMontage;

	/** Keeps the Mover montage proxy alive so it can unbind its delegates when the montage ends. */
	UPROPERTY(Transient)
	TObjectPtr<UPlayMoverMontageCallbackProxy> ActiveMontageProxy;

	/** True between a local prediction and the server state arriving for it. */
	bool bPredictedLock = false;
	bool bMovementLocked = false;

	UFUNCTION()
	void OnRep_CombatState();

	UFUNCTION(Server, Reliable)
	void ServerRequestAttack();

	UFUNCTION(Server, Reliable)
	void ServerSetGuardHeld(bool bHeld);

	UFUNCTION(Server, Reliable)
	void ServerRequestDodge(FVector_NetQuantizeNormal Direction);

	double GetServerTimeSeconds() const;
	bool CanFight() const;
	const APawn* GetOpponent() const;
	void EnsureCooldownStorage();
	void AttachSwordToSocket();

	// Server phase machine.
	void HandleAttackRequest();
	void HandleGuardPress(double Now);
	void HandleGuardRelease(double Now);
	void HandleDodgeRequest(const FVector& Direction, double Now);
	bool TryStartAttack(FName ActionId, double Now);
	void ResetToIdle(double Now);
	void EnterStunned(double Now);
	void ClearBuffer();
	bool IsBufferValid(double Now) const;
	void BufferAttack(FName ActionId, double Now);
	FName GetComboNextAction(FName ActionId) const;
	FVector ResolveAttackDirection() const;
	FVector ResolveDodgeDirection() const;
	FVector NormalizeDodgeDirection(const FVector& Direction) const;
	float GetLatencyPadFor(const AActor* Target) const;

	// Server hit resolution.
	void PerformAttackSweep(const FCombatAttackDefinition& Attack, double Now);
	void ApplyHitToTarget(AActor* Target, const FCombatAttackDefinition& Attack, const FVector& Direction, double Now);

	// Presentation (all machines).
	void RefreshPresentation();
	void PlayPresentationClip(FName Token, double StartServerTime, const FWishCraftAnimationPlayback* Playback);
	void StopPresentationClip();
	bool ShouldUseRootMotionMontage(const FWishCraftAnimationPlayback& Playback) const;
	void UpdateMovementLock();
	void PredictAttackOnClient();
};
