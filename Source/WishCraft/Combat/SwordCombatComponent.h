// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Combat/ComboWindowSlowdown.h"
#include "Combat/CombatResolver.h"
#include "Combat/CombatTypes.h"
#include "Components/ActorComponent.h"
#include "Engine/NetSerialization.h"
#include "Engine/TimerHandle.h"
#include "SwordCombatComponent.generated.h"

class UCombatDataAsset;
class ASharedCameraManager;
class UAnimSequenceBase;
class UAnimMontage;
class USkeletalMeshComponent;
class UStaticMeshComponent;
class UPlayMoverMontageCallbackProxy;
class APawn;
class UNiagaraSystem;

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
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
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
	FName SwordAttachSocket = FName("None");

	/** Name of the StaticMeshComponent on the owner that holds the gun mesh. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gun")
	FName GunMeshComponentName = FName("Gun");

	/** Skeletal mesh socket (or bone) the gun mesh is attached to at BeginPlay. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gun")
	FName GunAttachSocket = FName("None");

	/** Muzzle position in the gun mesh's local space. The gun mesh's barrel runs along its local +X. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gun")
	FVector GunMuzzleLocalOffset = FVector::Zero();

	/** Attack row in CombatData a gun trigger press starts. Its ComboNext chain is followed by further presses, like FirstAttack for the sword. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gun")
	FName GunAttackAction = FName("GunShot");

	/** How far the shot's trace reaches, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gun", meta = (ClampMin = "100.0"))
	float GunTraceRange = 4000.f;

	/** Muzzle flash, spawned on the gun at the muzzle. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gun|VFX")
	TObjectPtr<UNiagaraSystem> GunMuzzleFlashEffect;

	/** Tracer beam, spawned from the muzzle along the shot to where it lands. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gun|VFX")
	TObjectPtr<UNiagaraSystem> GunTracerEffect;

	/** Impact burst, spawned where the shot lands. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gun|VFX")
	TObjectPtr<UNiagaraSystem> GunImpactEffect;

	/** Draws the shot trace line and hit point (development builds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gun|Debug")
	bool bDrawDebugGunTrace = false;

	/** Attack press. Starts the first swing from neutral; queues the next combo step while swinging. */
	UFUNCTION(BlueprintCallable, Category = "Combat")
	void RequestAttack();

	/** Guard press (true) or release (false). A fresh press parries for the opening window, then blocks while held. */
	UFUNCTION(BlueprintCallable, Category = "Combat")
	void SetGuardHeld(bool bHeld);

	/** Dodge in Direction (world space, horizontal). Zero dodges away from the opponent. */
	UFUNCTION(BlueprintCallable, Category = "Combat")
	void RequestDodge(const FVector& Direction);

	/** Gun trigger press. Starts the gun attack montage from neutral (or out of a held guard) and queues the next gun attack while one plays; the montage's Gun Fire notify fires the shot on the server. */
	UFUNCTION(BlueprintCallable, Category = "Gun")
	void RequestGunFire();

	/** World-space muzzle position and barrel direction of the gun mesh. False when the gun mesh is missing. */
	UFUNCTION(BlueprintPure, Category = "Gun")
	bool GetGunMuzzleWorld(FVector& OutMuzzleLocation, FVector& OutBarrelDirection) const;

	UFUNCTION(BlueprintPure, Category = "Combat")
	ECombatPhase GetPhase() const { return Phase; }

	UFUNCTION(BlueprintPure, Category = "Combat")
	FName GetCurrentAction() const { return CurrentAction; }

	/**
	 * Switches the attack a neutral attack press starts, so a fighter can run an alternate combo chain
	 * (for example the backup four-hit combo) instead of the data asset's default first attack.
	 * Must name an attack in CombatData. Replicated so client prediction follows the server.
	 */
	UFUNCTION(BlueprintCallable, Category = "Combat")
	bool SetActiveCombo(FName FirstAction);

	/** The attack a neutral attack press currently starts. */
	UFUNCTION(BlueprintPure, Category = "Combat")
	FName GetActiveCombo() const;

	/** Horizontal (XY) distance from the owning character's center to the midpoint of the sword mesh. */
	UFUNCTION(BlueprintPure, Category = "Combat")
	float GetSwordMidpointDistance2D() const;

	/**
	 * World-space pose of the gun end of the sword: location at the rear of the hilt, +X pointing down the
	 * blade toward the tip (the direction the gun points when the fighter aims it). False when the sword mesh
	 * is missing.
	 */
	bool GetGunPose(FTransform& OutGunPose) const;

	/** Presentation: current playback position (seconds) in the attack montage the swing is playing, or -1 while none plays. */
	UFUNCTION(BlueprintPure, Category = "Combat")
	float GetAttackMontagePosition() const;

	/**
	 * Presentation: the montage-time position where the attack clip's visible end falls. A montage with the engine's
	 * own auto blend-out starts fading back to the character's normal animation BlendOutTime before its authored end
	 * (FAnimMontageInstance::Advance), so the fully weighted clip ends there, not at the end of that fade tail.
	 */
	static float ComputeAttackClipEndSeconds(float PlayLength, bool bEnableAutoBlendOut, float BlendOutTriggerTime, float BlendOutTime, float BlendTimeMultiplier);

	/**
	 * Presentation: estimated game seconds until the attack montage playing reaches the end of its clip (see
	 * ComputeAttackClipEndSeconds), or -1 while no attack montage plays or it is not advancing. The clip may be slowed
	 * (Combo Window) or globally scaled, so this is real time, not montage seconds.
	 */
	UFUNCTION(BlueprintPure, Category = "Combat")
	float GetAttackTimeRemaining() const;

	/**
	 * Presentation: estimated game seconds until the attack montage playing reaches the given montage-time position
	 * (e.g. the end of a cinematic sequence clip the shot scrubs alongside the montage), or -1 while no attack
	 * montage plays or it is not advancing. Real time, not montage seconds.
	 */
	UFUNCTION(BlueprintPure, Category = "Combat")
	float GetAttackTimeRemainingAt(float MontagePosition) const;

	/** Extra thickness in cm added to the sword mesh bounds when the blade box is swept. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "0.0"))
	float BladeTracePadding = 2.f;

	/**
	 * How many times per second the blade pose is sampled while a Blade Trace is open. The trace runs on a fixed
	 * repeating timer at this rate instead of on the montage's notify tick, so its cadence does not depend on the frame rate.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "1.0", ClampMax = "240.0"))
	float BladeTraceFrequency = 60.f;

	/** Seconds between two blade samples: 1 / BladeTraceFrequency. */
	UFUNCTION(BlueprintPure, Category = "Hit")
	float GetBladeTraceIntervalSeconds() const;

	/** Draws the swept blade boxes, motion arc and impact points while a Blade Trace is active (development builds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit|Debug")
	bool bDrawDebugBladeTrace = true;

	// ---- Anim notify entry points (driven by the Blade Trace, Gun Fire and Combo Window states on the attack montage) ----

	void HandleBladeTraceBegin(const UAnimSequenceBase* SourceAnimation);
	void HandleBladeTraceEnd(const UAnimSequenceBase* SourceAnimation);
	void HandleComboWindowBegin(const UAnimSequenceBase* SourceAnimation);
	void HandleComboWindowEnd(const UAnimSequenceBase* SourceAnimation);
	void HandleGunFireBegin(const UAnimSequenceBase* SourceAnimation);
	void HandleGunFireEnd(const UAnimSequenceBase* SourceAnimation);

	/** How long the combat idle stance lingers after the last combat phase ends, while standing still. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation", meta = (ClampMin = "0.0"))
	float CombatStanceLingerSeconds = 6.f;

	/** True while a combat action plays, or briefly after it ends while the pawn stands still. */
	UFUNCTION(BlueprintPure, Category = "Combat")
	bool IsCombatStanceActive(float Speed2D) const;

	/** Animation helper: reads the combat stance state of whatever sword combat component the actor owns. */
	UFUNCTION(BlueprintPure, Category = "Combat", meta = (DefaultToSelf = "Actor"))
	static bool IsActorInCombatStance(const AActor* Actor, float Speed2D);

	/** True while this fighter is in any combat phase (attack, parry, block, dodge, stunned) or has a predicted action awaiting the server. */
	UFUNCTION(BlueprintPure, Category = "Combat")
	bool IsInCombatAction() const;

	/** True when either of the two fighters is in a combat action; drives the shared camera's close-combat mode. */
	static bool IsSharedCameraMeleeActive(const USwordCombatComponent* First, const USwordCombatComponent* Second);

	/** Server only: how the defender answers an incoming swing that lands at HitServerTime. */
	ECombatHitResult ResolveIncomingHit(double HitServerTime, float LatencyPadSeconds) const;

	/** Server only: snapshot of this fighter's defence at the moment a blade lands. */
	FCombatDefenderSnapshot MakeDefenderSnapshot(float LatencyPadSeconds) const;

#if WITH_DEV_AUTOMATION_TESTS
	// Automation hooks: drive the server phase machine without a playing montage.
	void TestSetActiveMontage(UAnimMontage* Montage);
	FName TestGetBufferedAction() const { return bHasBufferedAttack ? BufferedAction : NAME_None; }
	void TestMontageBlendingOut(UAnimMontage* Montage) { HandleMontageBlendingOut(Montage, false); }
	void TestMontageEnded(UAnimMontage* Montage) { HandleMontageEnded(Montage, false); }
	void TestResolveImpactConfirmation(int32 ImpactIndex, double Now) { TryResolveImpactConfirmation(ImpactIndex, Now); }
	bool TestApplyBladeHit(AActor* Target, double Now);
	bool TestHasConfirmedDefender() const { return GetConfirmedDefender() != nullptr; }
	AActor* TestGetConfirmedDefender() const { return GetConfirmedDefender(); }
	void TestSetPhase(ECombatPhase InPhase) { Phase = InPhase; }
	void TestSetPredictedLock(bool bLock) { bPredictedLock = bLock; }
#endif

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

	/** Runtime override for the combo's first action; None uses CombatData->FirstAttack. */
	UPROPERTY(Replicated)
	FName ActiveComboFirstAction;

	// ---- Server-only state ----

	bool bHasBufferedAttack = false;
	FName BufferedAction;
	double BufferedAtServerTime = 0.0;

	/** True while the Blade Trace notify state on the current attack montage is open. */
	bool bBladeTraceActive = false;
	/** True while the Combo Window notify state on the current attack montage is open. */
	bool bComboWindowOpen = false;
	/** True once the current attack montage's Combo Window has closed; an attack press now queues the combo's first attack for after the swing. */
	bool bComboWindowClosed = false;
	/**
	 * True when a still-valid press replayed the same attack from its own blend-out: restarting the montage replaced
	 * the finished play, whose Ended event was already queued and arrives right after the replay has started.
	 */
	bool bIgnoreNextMontageEnded = false;
	/** Previous sample's blade box transform, so each trace sample sweeps from there to the current pose. */
	bool bHasPreviousBladeTransform = false;
	FTransform PreviousBladeTransform = FTransform::Identity;
	/** Fires SampleBladeTrace at BladeTraceFrequency while a Blade Trace is open. */
	FTimerHandle BladeTraceTimerHandle;
	/** Blade poses sampled during the current Blade Trace, for drawing the accumulated swept volume in debug builds. */
	TArray<FTransform> BladeTraceDebugSamples;
	/** Targets already cut by the current swing; one hit per target per swing. */
	TSet<TWeakObjectPtr<AActor>> BladeTraceHitTargets;
	/** Blade Trace window index BladeTraceHitTargets belongs to; a fallback that runs before the window's notify opens starts a fresh set for its own window. */
	int32 BladeTraceHitTargetsIndex = INDEX_NONE;
	/** Zero-based index of the Blade Trace currently open in the attack montage; indexes HitReactionOverrides. */
	int32 ActiveBladeTraceIndex = 0;
	/** Defender cleanly hit by the combo's opening hit; later impacts check only this target in the fallback. Cleared when the combo ends, is interrupted, or the defender becomes invalid. */
	TWeakObjectPtr<AActor> ConfirmedDefender;
	/** Montage end time (seconds) of each Blade Trace window in the current attack, when that impact's fallback confirmation is due. */
	TArray<float> AttackImpactEndTimes;
	/** Index of the next Blade Trace window whose impact confirmation has not been processed yet. */
	int32 NextImpactConfirmIndex = 0;
	/** Cached owner component holding the sword mesh, looked up by SwordMeshComponentName. */
	TWeakObjectPtr<UStaticMeshComponent> SwordMeshComponent;
	/** Cached owner component holding the gun mesh, looked up by GunMeshComponentName. */
	TWeakObjectPtr<UStaticMeshComponent> GunMeshComponent;
	/** The shared camera actor, looked up lazily by the local player's fighter. */
	TWeakObjectPtr<ASharedCameraManager> SharedCamera;
	/** Local player's fighter only: pushes the pair's combat state to the shared camera's close-combat flag. */
	void UpdateSharedCameraMeleeState();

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

	/** Runtime copy so presentation and the queued root-motion move use the same tuning for this swing. */
	FComboWindowSlowdown ActiveSlowdown;
	float ActiveComboWindowStart = -1.f;
	float ActiveBasePlayRate = 1.f;

	/** True between a local prediction and the server state arriving for it. */
	bool bPredictedLock = false;
	bool bMovementLocked = false;

	UFUNCTION()
	void OnRep_CombatState();

	/** The attack montage reached its authored end: a still-valid buffered press may start its queued attack. */
	UFUNCTION()
	void HandleMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted);

	UFUNCTION()
	void HandleMontageEnded(UAnimMontage* Montage, bool bInterrupted);

	UFUNCTION(Server, Reliable)
	void ServerRequestAttack();

	UFUNCTION(Server, Reliable)
	void ServerSetGuardHeld(bool bHeld);

	UFUNCTION(Server, Reliable)
	void ServerRequestDodge(FVector_NetQuantizeNormal Direction);

	UFUNCTION(Server, Reliable)
	void ServerSetActiveCombo(FName FirstAction);

	UFUNCTION(Server, Reliable)
	void ServerRequestGunFire();

	/** Cosmetic gun shot for every machine: muzzle flash, tracer and impact. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastGunShot(FVector_NetQuantize MuzzleLocation, FVector_NetQuantizeNormal BarrelDirection, FVector_NetQuantize TraceEnd, bool bHit, FVector_NetQuantize HitLocation, FVector_NetQuantizeNormal HitNormal);

	double GetServerTimeSeconds() const;
	bool CanFight() const;
	const APawn* GetOpponent() const;
	void EnsureCooldownStorage();
	void AttachSwordToSocket();
	void AttachGunToSocket();

	// Server phase machine.
	void HandleAttackRequest();
	void HandleGunFireRequest();
	void HandleAttackChainRequest(FName FirstAction, double Now);
	void FireGunShot(double Now);
	void HandleGuardPress(double Now);
	void HandleGuardRelease(double Now);
	void HandleDodgeRequest(const FVector& Direction, double Now);
	bool TryStartAttack(FName ActionId, double Now);
	void ResetToIdle(double Now);
	void EnterStunned(double Now);
	void ClearBuffer();
	bool IsBufferValid(double Now) const;
	void BufferAttack(FName ActionId, double Now);
	FName GetFirstAttackAction() const;
	FName GetComboNextAction(FName ActionId) const;
	FVector ResolveAttackDirection() const;
	FVector ResolveGunAimDirection(const FVector& MuzzleLocation) const;
	FVector ResolveDodgeDirection() const;
	FVector NormalizeDodgeDirection(const FVector& Direction) const;
	float GetLatencyPadFor(const AActor* Target) const;
	bool IsAttackPhase() const;
	bool IsCurrentAttackSource(const UAnimSequenceBase* SourceAnimation) const;
	void ResetAttackNotifyState();

	// Blade trace sampling: a fixed-rate timer running while the Blade Trace notify state is open.
	void StartBladeTraceTimer();
	void StopBladeTraceTimer();
	void SampleBladeTrace();

	// Server hit resolution.
	UStaticMeshComponent* FindSwordMeshComponent() const;
	UStaticMeshComponent* FindGunMeshComponent() const;
	/** World transform of the sword mesh, taken from its attachment socket on the animated parent when possible. */
	bool GetSwordMeshWorld(FTransform& OutSwordWorld) const;
	bool GetBladeBoxWorld(FTransform& OutBladeTransform, FVector& OutBoxExtent) const;
	void SweepBladeMotion(const FTransform& From, const FTransform& To, const FVector& BoxExtent, const FCombatAttackDefinition& Attack, double Now);
	/** Resolves a blade contact on Target against the attack's damage and defence rules. Returns true when the hit landed clean. */
	bool ApplyBladeHit(AActor* Target, const FCombatAttackDefinition& Attack, double Now);
	/** Resolves the hit on Target against the attack's damage and defence rules. Returns true when the hit landed clean (not blocked, parried or dodged). */
	bool ApplyHitToTarget(AActor* Target, const FCombatAttackDefinition& Attack, const FVector& Direction, double Now);

	// Fallback hit confirmation: at each authored impact, an eligible defender gets the hit attempt even if the blade sweep missed.
	/** Processes the fallback confirmation for Blade Trace window ImpactIndex once; later calls for that window do nothing. */
	void TryResolveImpactConfirmation(int32 ImpactIndex, double Now);
	/** Processes every impact whose Blade Trace window end the montage playhead has reached, so a frame that spans a whole window still counts. */
	void UpdateImpactConfirmations(double Now);
	/** Processes every impact of the current attack not processed yet (montage end backstop for a skipped window). */
	void ResolveRemainingImpactConfirmations(double Now);
	/** Opener check: a live opponent within reach, vertical tolerance and the forward cone, with a clear path from the attacker. */
	AActor* FindOpenerDefender(const FCombatImpactConfirmation& Confirmation) const;
	/** True when Defender is a live Pawn within reach and vertical tolerance (and the forward cone when bRequireForwardCone), with a clear path from the attacker. */
	bool IsImpactTargetEligible(const AActor* Defender, const FCombatImpactConfirmation& Confirmation, bool bRequireForwardCone) const;
	/** True when nothing but Defender blocks the Pawn-channel line between the attacker's and defender's centers. */
	bool HasClearPathToDefender(const AActor* Defender) const;
	/** Records Target as the combo's confirmed defender when no live defender is confirmed yet. */
	void ConfirmDefender(AActor* Target);
	/** The confirmed defender when it is still a live pawn; null otherwise. */
	AActor* GetConfirmedDefender() const;

	// Presentation (all machines).
	void RefreshPresentation();
	USkeletalMeshComponent* FindPresentationMesh() const;
	void PlayPresentationClip(FName Token, double StartServerTime, const FWishCraftAnimationPlayback* Playback);
	void StopPresentationClip();
	void UpdateAttackPlayRate(float DeltaTime);
	bool ShouldUseRootMotionMontage(const FWishCraftAnimationPlayback& Playback) const;
	void UpdateMovementLock();
	void PredictAttackOnClient(FName FirstAction);
};
