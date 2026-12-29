#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Camera/CinematicCameraTypes.h"
#include "WishCraftCinematicCameraSubsystem.generated.h"

class APawn;
class APlayerCameraManager;
class APlayerController;
class ARecipeProjectile;
class ASharedCameraManager;
class ALevelSequenceActor;
class UCinematicCameraModifier;
class UCinematicShotLibrary;
class ULevelSequencePlayer;
class UWishCraftCastAnimationComponent;

/** Everything one local player's cinematic camera is doing right now. */
struct FWishCraftCinematicView
{
	TWeakObjectPtr<APlayerCameraManager> CameraManager;
	TWeakObjectPtr<UCinematicCameraModifier> Modifier;

	bool bShotActive = false;
	bool bBlendingOut = false;
	bool bManual = false;
	bool bFollowCast = false;
	FCinematicShotDefinition Shot;
	double ShotStartWorldTime = 0.0;
	double BlendOutStartWorldTime = 0.0;

	TWeakObjectPtr<APawn> Attacker;
	TWeakObjectPtr<APawn> Target;
	TWeakObjectPtr<ARecipeProjectile> Projectile;

	/** World time each shot becomes usable again on this view. */
	TMap<FName, double> ShotReadyWorldTime;

	/**
	 * The sword action a melee shot is latched to. It stays latched while that action keeps running (including a
	 * chain straight back into the same action) and clears once the pawn leaves it, so each shot asset plays at
	 * most once per attack run even when the run outlasts MaxHoldSeconds.
	 */
	TWeakObjectPtr<APawn> LatchedMeleePawn;
	FName LatchedMeleeAction;

	/** Shot ids that have already fired during the current continuous run of LatchedMeleeAction. */
	TSet<FName> FiredMeleeShotIds;

	FVector SmoothedLocation = FVector::ZeroVector;
	FRotator SmoothedRotation = FRotator::ZeroRotator;
	float SmoothedFOV = 60.f;
	/** The point the current shot is framing; the camera modifier orbits around it while blending. */
	FVector FocusPoint = FVector::ZeroVector;
	bool bHasSmoothedPOV = false;

	/** Sequence player and actor owned by this view while a sequence-authored shot is running. */
	TWeakObjectPtr<ALevelSequenceActor> SequenceActor;
	TWeakObjectPtr<ULevelSequencePlayer> SequencePlayer;
	float SequenceDurationSeconds = 0.f;
	/** Last sequence time (seconds) driven by the attack montage; held while the attack is between montages. */
	float SequenceTimeSeconds = 0.f;
	/** Where the attacker stood, and the way it faced, when the sequence shot started. Beat cameras are authored in this frame. */
	FVector SequenceAnchorLocation = FVector::ZeroVector;
	float SequenceAnchorYaw = 0.f;
	bool bHasSequenceAnchor = false;
	/** Camera-cut beat on screen right now (index into the sequence's camera cut sections), -1 when none. */
	int32 SequenceBeatIndex = INDEX_NONE;
	/** Beat the shot was showing when its blend-out began: no later cut may replace it while blending out. */
	int32 BlendOutBeatIndex = INDEX_NONE;
};

/**
 * Runs the cinematic framing camera on every local player's camera manager.
 *
 * Shots come from the CinematicShots data asset linked on the shared camera Blueprint. The subsystem watches the
 * replicated combat and cast state every frame, picks the highest-priority shot whose trigger is live, frames
 * attacker, opponent and any projectile in flight, and hands the pose to UCinematicCameraModifier, which blends
 * the view from whatever camera currently owns it (shared framing camera or follow camera) and back again.
 */
UCLASS()
class UWishCraftCinematicCameraSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	virtual bool IsTickable() const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Re-reads the shot array from the shared camera's CinematicShots data asset. */
	void ReloadShots();

	/** The shots loaded from the shared camera's CinematicShots data asset. */
	const TArray<FCinematicShotDefinition>& GetLoadedShots() const { return LoadedShots; }

	/** Plays a specific shot on the requesting (or first local) player's camera, ignoring trigger and cooldown. */
	bool PreviewShot(FName ShotId, APlayerController* RequestingController = nullptr);

	/** Ends any shot running on a local view right now. */
	void StopAllShots();

	/** True while any local view is running a cinematic shot. */
	UFUNCTION(BlueprintPure, Category = "Cinematic")
	bool IsAnyShotActive() const;

	/** Id of the shot the first active local view is running, None when idle. */
	UFUNCTION(BlueprintPure, Category = "Cinematic")
	FName GetActiveShotId() const;

	/**
	 * Clears the melee shot latch once Pawn has left the attack action it was latched to (idled out or chained
	 * into a different action), re-arming every shot for the next run. Call every tick, even while idle.
	 */
	static void RefreshMeleeShotRun(FWishCraftCinematicView& View, APawn* Pawn, bool bAttacking, FName Action);

	/**
	 * True while Pawn is attacking with Action and ShotId has not yet fired in this continuous run of that action.
	 * Different shot assets sharing a TriggerActionId may each fire once in the same attack.
	 */
	static bool CanStartMeleeShot(FWishCraftCinematicView& View, APawn* Pawn, bool bAttacking, FName Action, FName ShotId);

	/** Records ShotId as fired in the current melee action run so it cannot start again until the run ends. */
	static void LatchMeleeShot(FWishCraftCinematicView& View, APawn* Pawn, FName Action, FName ShotId);

	/**
	 * Sequence time for a melee shot. While the shot is live and its own attack action is still running it follows
	 * the attack montage position; when another action has taken over or the montage is between clips, it holds the
	 * last animated time. While blending out it only follows the montage forward, never back: a blend-out that starts
	 * before the clip ends keeps playing the clip to its end, while a new attack that restarts the action during the
	 * blend cannot rewind the held pose to its opening frames.
	 */
	static float ResolveMeleeSequenceTime(bool bBlendingOut, bool bAttackActionRunning, float HeldSequenceTime,
		float MontagePosition, float SequenceStartSeconds);

	/**
	 * True once a melee shot's blend-out should begin: the attack has finished (bActionContinues false), or its clip
	 * is within BlendOutSeconds * (1 - BlendOutStartPosition) of the authored end. SecondsToClipEnd < 0 means the clip
	 * end is not known, so only the end of the action starts the blend.
	 */
	static bool IsBlendOutDue(bool bActionContinues, float SecondsToClipEnd, float BlendOutSeconds, float BlendOutStartPosition);

	/**
	 * Camera-cut beat a sequence shot should show. BeatIndex is the beat containing the current sequence time and
	 * BeatAirtimeSeconds how long that beat has been on screen. While blending out the shot stays on the beat it
	 * started blending from (LockedBeat, -1 when unknown), so a blend-out that starts before a beat cut plays that
	 * beat out and holds it instead of jumping to the next one mid-blend. While not yet blending out, a cut that
	 * would give its beat less than MinBeatAirtimeSeconds of screen time before a scheduled blend-out
	 * (TimeUntilBlendDueSeconds >= 0) is skipped and the previous beat is held, so the blend never starts on the
	 * back of a flash cut. A negative TimeUntilBlendDueSeconds means no blend-out is scheduled before the clip end.
	 */
	static int32 ResolveSequenceBeat(bool bBlendingOut, int32 LockedBeat, int32 BeatIndex, float BeatAirtimeSeconds,
		float TimeUntilBlendDueSeconds, float MinBeatAirtimeSeconds);

private:
	UPROPERTY(Transient)
	TObjectPtr<UCinematicShotLibrary> LoadedShotLibrary;

	TWeakObjectPtr<ASharedCameraManager> SharedCameraActor;
	TArray<FCinematicShotDefinition> LoadedShots;
	TArray<FWishCraftCinematicView> Views;

	void RefreshShotLibrary(bool bForce = false);
	void EnsureViews();

	void TickView(FWishCraftCinematicView& View, float DeltaTime, double Now);
	bool TryStartTriggeredShot(FWishCraftCinematicView& View, double Now);
	bool StartShot(FWishCraftCinematicView& View, const FCinematicShotDefinition& Shot, APawn* InAttacker,
		APawn* InTarget, double Now, bool bManual);
	void BeginBlendOut(FWishCraftCinematicView& View, double Now);
	void UpdateShotPOV(FWishCraftCinematicView& View, float DeltaTime);
	bool StartSequenceShot(FWishCraftCinematicView& View, const FCinematicShotDefinition& Shot, APawn* InAttacker, APawn* InTarget);
	void UpdateSequenceShotPOV(FWishCraftCinematicView& View, APawn* Attacker);
	void StopSequenceShot(FWishCraftCinematicView& View);
	void EndShot(FWishCraftCinematicView& View);
	void DeactivateShot(FWishCraftCinematicView& View);

	/** True while this view looks through the shared framing camera and its two-player pair is live. */
	bool IsSharedCameraView(const FWishCraftCinematicView& View) const;

	/**
	 * Seeds the shared framing camera from a sequence shot's last pose at the start of the blend out, so its regular
	 * calculation carries on from where the shot stopped; the modifier's alpha then blends the shot transform to
	 * wherever the shared camera is on each tick. Leaves the shot active in its blend out.
	 */
	bool HandOffSequenceShotToSharedCamera(FWishCraftCinematicView& View, double Now);

	APawn* FindOpponent(APawn* Pawn) const;
	ARecipeProjectile* FindProjectileFor(APawn* Caster) const;

	/** True while the shot's followed projectile is still close enough to the action to be in frame. */
	bool IsFollowedProjectileInFrame(const FWishCraftCinematicView& View, const APawn* Attacker) const;
};
