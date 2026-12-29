#include "Camera/WishCraftCinematicCameraSubsystem.h"

#include "Abilities/RecipeTypes.h"
#include "Camera/CinematicCameraModifier.h"
#include "Camera/CinematicFramingSolver.h"
#include "Camera/CinematicShotLibrary.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Combat/CombatTypes.h"
#include "Combat/SwordCombatComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/Components/WishCraftCastAnimationComponent.h"
#include "Core/WishCraft.h"
#include "Core/WishCraftGameState.h"
#include "Delivery/RecipeProjectile.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "MovieScene.h"
#include "MovieSceneSequenceID.h"
#include "MovieSceneSequencePlayer.h"
#include "Sections/MovieSceneCameraCutSection.h"
#include "SharedCameraManager.h"
#include "Stats/Stats.h"
#include "Tracks/MovieSceneCameraCutTrack.h"

namespace
{
	bool MatchesCastFilter(ECinematicCastFilter Filter, EDelivery Delivery)
	{
		switch (Filter)
		{
		case ECinematicCastFilter::Any:			return true;
		case ECinematicCastFilter::Projectile:	return Delivery == EDelivery::Projectile;
		case ECinematicCastFilter::Self:		return Delivery == EDelivery::Self;
		case ECinematicCastFilter::Melee:		return Delivery == EDelivery::Melee;
		case ECinematicCastFilter::Placed:		return Delivery == EDelivery::Placed;
		default:								return false;
		}
	}

	/** Direction the attacker's visible body faces, including animation spin relative to the actor root and mesh. */
	FVector GetAttackerFacing(const APawn* Attacker)
	{
		if (Attacker)
		{
			if (const USkeletalMeshComponent* Mesh = Attacker->FindComponentByClass<USkeletalMeshComponent>())
			{
				// The left and right hip joints give the animated body's heading. Attack clips such as MegaCombo8 spin
				// the body far away from the actor root and mesh component, so mesh forward is not the visible front.
				FVector LeftToRight = Mesh->GetSocketLocation(TEXT("thigh_r")) - Mesh->GetSocketLocation(TEXT("thigh_l"));
				LeftToRight.Z = 0.f;
				if (LeftToRight.Normalize())
				{
					// UE is left-handed with +X forward and +Y right: the right vector turned -90 degrees is facing.
					FVector Facing(LeftToRight.Y, -LeftToRight.X, 0.f);
					if (Facing.Normalize())
					{
						return Facing;
					}
				}
				FVector Facing = Mesh->GetForwardVector();
				Facing.Z = 0.f;
				if (Facing.Normalize())
				{
					return Facing;
				}
			}
			FVector Facing = Attacker->GetActorForwardVector();
			Facing.Z = 0.f;
			if (Facing.Normalize())
			{
				return Facing;
			}
		}
		return FVector::ForwardVector;
	}

	/** True while the attack montage is inside the shot's authored melee trigger window. */
	bool IsMeleeShotWindowOpen(const FCinematicShotDefinition& Shot, float MontagePosition)
	{
		const bool bHasStart = Shot.TriggerStartSeconds > 0.f;
		const bool bHasEnd = Shot.TriggerEndSeconds > Shot.TriggerStartSeconds;
		if (!bHasStart && !bHasEnd)
		{
			return true;
		}
		if (MontagePosition < 0.f)
		{
			return false;
		}
		if (bHasStart && MontagePosition < Shot.TriggerStartSeconds)
		{
			return false;
		}
		if (bHasEnd && MontagePosition > Shot.TriggerEndSeconds)
		{
			return false;
		}
		return true;
	}

	float GetSequenceDurationSeconds(const ULevelSequence* Sequence)
	{
		const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
		if (!MovieScene)
		{
			return 0.f;
		}
		const TRange<FFrameNumber> PlaybackRange = MovieScene->GetPlaybackRange();
		if (!PlaybackRange.HasLowerBound() || !PlaybackRange.HasUpperBound())
		{
			return 0.f;
		}
		const FFrameRate TickResolution = MovieScene->GetTickResolution();
		if (TickResolution.Numerator <= 0 || TickResolution.Denominator <= 0)
		{
			return 0.f;
		}
		const double DurationTicks = static_cast<double>(PlaybackRange.GetUpperBoundValue().Value - PlaybackRange.GetLowerBoundValue().Value);
		return static_cast<float>(DurationTicks * TickResolution.Denominator / TickResolution.Numerator);
	}

	/**
	 * Estimated game seconds until the shot's clip ends, which the blend-out start position is measured against.
	 * A sequence shot is authored in its own level sequence, so its clip ends at the end of that sequence (the last
	 * camera-cut beat runs to the playback range's end: 3.1 s for LS_MegaCombo8_Cam), while the attack montage behind
	 * it keeps playing past the sequence into its own auto blend-out tail. A shot without a sequence follows the
	 * montage's visible clip end.
	 */
	float GetShotClipTimeRemaining(const USwordCombatComponent& Combat, const FWishCraftCinematicView& View)
	{
		if (!View.Shot.Sequence.IsNull() && View.SequenceDurationSeconds > 0.f)
		{
			return Combat.GetAttackTimeRemainingAt(View.SequenceDurationSeconds);
		}
		return Combat.GetAttackTimeRemaining();
	}

	/** A camera-cut beat: one camera cut section of a sequence shot, in tick-resolution frames and in seconds. */
	struct FSequenceBeatRange
	{
		UMovieSceneCameraCutSection* Section = nullptr;
		FFrameNumber StartFrame = MIN_int32;
		FFrameNumber EndFrame = MAX_int32;
		float StartSeconds = 0.f;
		float EndSeconds = 0.f;
	};

	float FrameToSeconds(FFrameNumber Frame, const FFrameRate& TickResolution)
	{
		if (TickResolution.Numerator <= 0 || TickResolution.Denominator <= 0)
		{
			return 0.f;
		}
		return static_cast<float>(static_cast<double>(Frame.Value) * TickResolution.Denominator / TickResolution.Numerator);
	}

	/**
	 * A beat cut arriving closer than this to the scheduled blend-out start would flash its camera on screen and be
	 * abandoned by the blend a moment later, so the cut is skipped and the previous beat held until the blend begins.
	 * A sequence shot's clip ends with its sequence (3.1 s for LS_MegaCombo8_Cam), leaving its last camera cut
	 * (SideEnd_1 at 2.6 s) half a second of beat at position 1: with the allowance at 0.2 s the final authored beat
	 * still plays from every blend-out start position that leaves it at least 0.2 s before the blend.
	 */
	constexpr float MinBeatAirtimeBeforeBlendOut = 0.2f;
}

void UWishCraftCinematicCameraSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
}

void UWishCraftCinematicCameraSubsystem::Deinitialize()
{
	for (FWishCraftCinematicView& View : Views)
	{
		StopSequenceShot(View);
		if (UCinematicCameraModifier* Modifier = View.Modifier.Get())
		{
			Modifier->ClearShot();
		}
	}
	Views.Reset();
	LoadedShotLibrary = nullptr;
	SharedCameraActor = nullptr;
	LoadedShots.Reset();

	Super::Deinitialize();
}

bool UWishCraftCinematicCameraSubsystem::IsTickable() const
{
	const UWorld* World = GetWorld();
	return !IsTemplate() && World != nullptr && World->IsGameWorld();
}

TStatId UWishCraftCinematicCameraSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UWishCraftCinematicCameraSubsystem, STATGROUP_Tickables);
}

void UWishCraftCinematicCameraSubsystem::ReloadShots()
{
	RefreshShotLibrary(true);
}

void UWishCraftCinematicCameraSubsystem::RefreshShotLibrary(bool bForce)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (bForce)
	{
		SharedCameraActor = nullptr;
		LoadedShotLibrary = nullptr;
		LoadedShots.Reset();
	}

	if (!SharedCameraActor.IsValid())
	{
		SharedCameraActor = Cast<ASharedCameraManager>(
			UGameplayStatics::GetActorOfClass(World, ASharedCameraManager::StaticClass()));
	}

	ASharedCameraManager* SharedCamera = SharedCameraActor.Get();
	UCinematicShotLibrary* Library = SharedCamera
		? Cast<UCinematicShotLibrary>(SharedCamera->GetCinematicShots())
		: nullptr;

	if (Library == LoadedShotLibrary.Get())
	{
		return;
	}

	LoadedShotLibrary = Library;
	LoadedShots.Reset();

	if (!Library)
	{
		if (SharedCamera)
		{
			UE_LOG(LogWishCraft, Warning,
				TEXT("Cinematic camera: %s has no CinematicShots data asset assigned."),
				*GetNameSafe(SharedCamera));
		}
		return;
	}

	LoadedShots.Reserve(Library->Shots.Num());
	for (const FCinematicShotDefinition& Shot : Library->Shots)
	{
		if (Shot.ShotId.IsNone())
		{
			UE_LOG(LogWishCraft, Warning, TEXT("Cinematic shot in %s has no ShotId and is ignored."), *Library->GetPathName());
			continue;
		}
		LoadedShots.Add(Shot);
	}

	UE_LOG(LogWishCraft, Log, TEXT("Cinematic camera loaded %d shot(s) from %s."), LoadedShots.Num(), *Library->GetPathName());
}

void UWishCraftCinematicCameraSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	RefreshShotLibrary();
	EnsureViews();
	if (Views.Num() == 0)
	{
		return;
	}

	const double Now = World->GetTimeSeconds();
	for (FWishCraftCinematicView& View : Views)
	{
		TickView(View, DeltaTime, Now);
	}
}

void UWishCraftCinematicCameraSubsystem::EnsureViews()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	Views.RemoveAll([](const FWishCraftCinematicView& View)
	{
		return !View.CameraManager.IsValid();
	});

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PlayerController = It->Get();
		if (!PlayerController || !PlayerController->IsLocalController())
		{
			continue;
		}

		APlayerCameraManager* CameraManager = PlayerController->PlayerCameraManager;
		if (!CameraManager)
		{
			continue;
		}

		const bool bKnown = Views.ContainsByPredicate([CameraManager](const FWishCraftCinematicView& View)
		{
			return View.CameraManager.Get() == CameraManager;
		});
		if (!bKnown)
		{
			FWishCraftCinematicView View;
			View.CameraManager = CameraManager;
			Views.Add(MoveTemp(View));
		}
	}
}

bool UWishCraftCinematicCameraSubsystem::TryStartTriggeredShot(FWishCraftCinematicView& View, double Now)
{
	UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState)
	{
		return false;
	}

	for (APlayerState* PlayerState : GameState->PlayerArray)
	{
		APawn* Pawn = PlayerState ? PlayerState->GetPawn() : nullptr;
		if (!Pawn)
		{
			continue;
		}

		if (const USwordCombatComponent* Combat = Pawn->FindComponentByClass<USwordCombatComponent>())
		{
			const ECombatPhase Phase = Combat->GetPhase();
			const bool bAttacking = Phase == ECombatPhase::AttackWindup || Phase == ECombatPhase::AttackActive || Phase == ECombatPhase::AttackRecovery;
			const FName Action = Combat->GetCurrentAction();

			// Each shot asset plays at most once per continuous run of its trigger action. A Heavy Cleave chained
			// straight into another Heavy Cleave keeps the fired list, so the shot that outlasted MaxHoldSeconds
			// cannot immediately fire again on the same still-running attack. Always evaluated, even when idle, so
			// the list clears as soon as the pawn leaves the action. Different shots sharing TriggerActionId each
			// fire once in their own montage-time window.
			RefreshMeleeShotRun(View, Pawn, bAttacking, Action);
			if (bAttacking)
			{
				const float MontagePosition = Combat->GetAttackMontagePosition();
				const FCinematicShotDefinition* Best = nullptr;
				for (const FCinematicShotDefinition& Shot : LoadedShots)
				{
					if (!Shot.bEnabled || Shot.Trigger != ECinematicShotTrigger::MeleeSpecial || Shot.TriggerActionId != Action)
					{
						continue;
					}
					if (!IsMeleeShotWindowOpen(Shot, MontagePosition))
					{
						continue;
					}
					if (!CanStartMeleeShot(View, Pawn, bAttacking, Action, Shot.ShotId))
					{
						continue;
					}
					if (const double* Ready = View.ShotReadyWorldTime.Find(Shot.ShotId); Ready && Now < *Ready)
					{
						continue;
					}
					if (Best && Shot.PriorityOrder <= Best->PriorityOrder)
					{
						continue;
					}
					Best = &Shot;
				}
				if (Best && StartShot(View, *Best, Pawn, FindOpponent(Pawn), Now, false))
				{
					return true;
				}
			}
		}

		if (const UWishCraftCastAnimationComponent* CastComponent = Pawn->FindComponentByClass<UWishCraftCastAnimationComponent>())
		{
			if (!CastComponent->IsCastInProgress())
			{
				continue;
			}

			const EDelivery Delivery = CastComponent->GetActiveCastDelivery();
			const FCinematicShotDefinition* Best = nullptr;
			for (const FCinematicShotDefinition& Shot : LoadedShots)
			{
				if (!Shot.bEnabled || Shot.Trigger != ECinematicShotTrigger::AbilityCast)
				{
					continue;
				}
				if (!MatchesCastFilter(Shot.CastFilter, Delivery))
				{
					continue;
				}
				if (const double* Ready = View.ShotReadyWorldTime.Find(Shot.ShotId); Ready && Now < *Ready)
				{
					continue;
				}
				if (Best && Shot.PriorityOrder <= Best->PriorityOrder)
				{
					continue;
				}
				Best = &Shot;
			}

			if (Best && StartShot(View, *Best, Pawn, FindOpponent(Pawn), Now, false))
			{
				return true;
			}
		}
	}

	return false;
}

bool UWishCraftCinematicCameraSubsystem::StartShot(FWishCraftCinematicView& View, const FCinematicShotDefinition& Shot,
	APawn* InAttacker, APawn* InTarget, double Now, bool bManual)
{
	if (!InAttacker)
	{
		return false;
	}

	if (View.bShotActive && !View.bBlendingOut && !bManual && View.Shot.PriorityOrder >= Shot.PriorityOrder)
	{
		return false;
	}

	const bool bSequenceShot = !Shot.Sequence.IsNull();
	if (bSequenceShot)
	{
		if (!StartSequenceShot(View, Shot, InAttacker, InTarget))
		{
			return false;
		}
	}
	else
	{
		StopSequenceShot(View);
	}

	// Entering the gun POV is a cut, not a glide: the previous beat sits in front of the attacker, and a smoothed
	// move from there to just behind the gun passes straight through the character. Snap on the first frame so
	// the gun beat starts clean.
	const bool bCutIntoGunPOV = Shot.FramingMode == ECinematicFramingMode::GunPOV
		&& View.bShotActive && View.Shot.FramingMode != ECinematicFramingMode::GunPOV;
	const bool bContinueFromExistingPOV = View.bShotActive && View.bHasSmoothedPOV && !bCutIntoGunPOV;

	View.bShotActive = true;
	View.bBlendingOut = false;
	View.bManual = bManual;
	View.bFollowCast = !bManual && Shot.Trigger == ECinematicShotTrigger::AbilityCast;
	View.Shot = Shot;
	View.ShotStartWorldTime = Now;
	View.BlendOutStartWorldTime = 0.0;
	View.Attacker = InAttacker;
	View.Target = InTarget;
	View.Projectile = View.bFollowCast ? FindProjectileFor(InAttacker) : nullptr;
	View.bHasSmoothedPOV = bContinueFromExistingPOV;
	View.ShotReadyWorldTime.Add(Shot.ShotId, Now + FMath::Max(0.f, Shot.CooldownSeconds));
	if (!bManual && Shot.Trigger == ECinematicShotTrigger::MeleeSpecial)
	{
		LatchMeleeShot(View, InAttacker, Shot.TriggerActionId, Shot.ShotId);
	}

	if (UCinematicCameraModifier* Modifier = View.Modifier.Get())
	{
		Modifier->EnableModifier();
	}

	UE_LOG(LogWishCraft, Log, TEXT("Cinematic shot '%s' started on %s."), *Shot.ShotId.ToString(), *GetNameSafe(InAttacker));
	return true;
}

bool UWishCraftCinematicCameraSubsystem::StartSequenceShot(FWishCraftCinematicView& View, const FCinematicShotDefinition& Shot,
	APawn* InAttacker, APawn* InTarget)
{
	ULevelSequence* Sequence = Shot.Sequence.LoadSynchronous();
	if (!Sequence)
	{
		UE_LOG(LogWishCraft, Warning, TEXT("Cinematic shot '%s': could not load sequence '%s'."),
			*Shot.ShotId.ToString(), *Shot.Sequence.ToSoftObjectPath().ToString());
		return false;
	}

	const float DurationSeconds = GetSequenceDurationSeconds(Sequence);
	if (DurationSeconds <= 0.f)
	{
		UE_LOG(LogWishCraft, Warning, TEXT("Cinematic shot '%s': sequence '%s' has no playback range."),
			*Shot.ShotId.ToString(), *Sequence->GetPathName());
		return false;
	}

	// Camera cuts stay off: the shared camera manager keeps ownership of the view target, and this subsystem reads
	// the active beat camera's pose out of the sequence and feeds it through the cinematic camera modifier. The
	// beats are keyed in anchor space (see SequenceAnchorLocation), so no beat camera follows the animated body.
	FMovieSceneSequencePlaybackSettings PlaybackSettings;
	PlaybackSettings.bAutoPlay = false;
	PlaybackSettings.bDisableCameraCuts = true;
	PlaybackSettings.PlayRate = 1.f;

	ALevelSequenceActor* NewActor = nullptr;
	ULevelSequencePlayer* NewPlayer = ULevelSequencePlayer::CreateLevelSequencePlayer(GetWorld(), Sequence, PlaybackSettings, NewActor);
	if (!NewPlayer || !NewActor)
	{
		UE_LOG(LogWishCraft, Warning, TEXT("Cinematic shot '%s': could not create a sequence player for '%s'."),
			*Shot.ShotId.ToString(), *Sequence->GetPathName());
		return false;
	}

	TArray<AActor*> AttackerActors;
	AttackerActors.Add(InAttacker);
	NewActor->SetBindingByTag(FName(TEXT("Attacker")), AttackerActors, false);
	if (InTarget)
	{
		TArray<AActor*> TargetActors;
		TargetActors.Add(InTarget);
		NewActor->SetBindingByTag(FName(TEXT("Target")), TargetActors, false);
	}

	StopSequenceShot(View);
	View.SequenceActor = NewActor;
	View.SequencePlayer = NewPlayer;
	View.SequenceDurationSeconds = DurationSeconds;
	View.SequenceTimeSeconds = 0.f;
	// Freeze the camera rig to where the attack starts. MegaCombo8 jumps, spins and then lunges several metres on
	// root motion, and its sockets sway with every beat, so a beat camera parented to the body shakes with it. All
	// four beats are instead keyed relative to this anchor (+X the attacker's facing at shot start, +Y its right,
	// +Z up from the capsule centre) and stay put while the action plays out inside their frame.
	View.SequenceAnchorLocation = InAttacker->GetActorLocation();
	View.SequenceAnchorYaw = InAttacker->GetActorRotation().Yaw;
	View.bHasSequenceAnchor = true;
	return true;
}

void UWishCraftCinematicCameraSubsystem::StopSequenceShot(FWishCraftCinematicView& View)
{
	if (ALevelSequenceActor* Actor = View.SequenceActor.Get())
	{
		if (!Actor->IsActorBeingDestroyed())
		{
			Actor->Destroy();
		}
	}
	View.SequenceActor = nullptr;
	View.SequencePlayer = nullptr;
	View.SequenceDurationSeconds = 0.f;
	View.SequenceTimeSeconds = 0.f;
	View.bHasSequenceAnchor = false;
	View.SequenceBeatIndex = INDEX_NONE;
	View.BlendOutBeatIndex = INDEX_NONE;
}

void UWishCraftCinematicCameraSubsystem::RefreshMeleeShotRun(FWishCraftCinematicView& View, APawn* Pawn, bool bAttacking, FName Action)
{
	if (View.LatchedMeleePawn.Get() == Pawn && (!bAttacking || View.LatchedMeleeAction != Action))
	{
		// The pawn has left the latched action (idled out or chained into a different move), so re-arm every shot.
		View.LatchedMeleePawn = nullptr;
		View.LatchedMeleeAction = NAME_None;
		View.FiredMeleeShotIds.Reset();
	}
}

bool UWishCraftCinematicCameraSubsystem::CanStartMeleeShot(FWishCraftCinematicView& View, APawn* Pawn, bool bAttacking, FName Action, FName ShotId)
{
	RefreshMeleeShotRun(View, Pawn, bAttacking, Action);
	if (!Pawn || !bAttacking || Action.IsNone() || ShotId.IsNone())
	{
		return false;
	}
	if (View.LatchedMeleePawn.Get() == Pawn && View.LatchedMeleeAction == Action)
	{
		return !View.FiredMeleeShotIds.Contains(ShotId);
	}
	return true;
}

void UWishCraftCinematicCameraSubsystem::LatchMeleeShot(FWishCraftCinematicView& View, APawn* Pawn, FName Action, FName ShotId)
{
	if (!Pawn)
	{
		return;
	}
	if (View.LatchedMeleePawn.Get() != Pawn || View.LatchedMeleeAction != Action)
	{
		View.FiredMeleeShotIds.Reset();
		View.LatchedMeleePawn = Pawn;
		View.LatchedMeleeAction = Action;
	}
	View.FiredMeleeShotIds.Add(ShotId);
}

float UWishCraftCinematicCameraSubsystem::ResolveMeleeSequenceTime(bool bBlendingOut, bool bAttackActionRunning, float HeldSequenceTime,
	float MontagePosition, float SequenceStartSeconds)
{
	if (!bAttackActionRunning || MontagePosition < 0.f)
	{
		return HeldSequenceTime;
	}
	const float FollowedTime = MontagePosition - SequenceStartSeconds;
	// While blending out, follow the same attack run forward but never rewind it: a blend-out that started before the
	// clip ended keeps playing the clip to its end, while a new attack that restarts the action during the blend
	// cannot pull the held pose back to its opening frames.
	return bBlendingOut ? FMath::Max(HeldSequenceTime, FollowedTime) : FollowedTime;
}

bool UWishCraftCinematicCameraSubsystem::IsBlendOutDue(bool bActionContinues, float SecondsToClipEnd, float BlendOutSeconds, float BlendOutStartPosition)
{
	if (!bActionContinues)
	{
		return true;
	}
	if (SecondsToClipEnd < 0.f)
	{
		return false;
	}
	const float LeadSeconds = FMath::Max(0.f, BlendOutSeconds) * (1.f - FMath::Clamp(BlendOutStartPosition, 0.f, 1.f));
	return SecondsToClipEnd <= LeadSeconds;
}

int32 UWishCraftCinematicCameraSubsystem::ResolveSequenceBeat(bool bBlendingOut, int32 LockedBeat, int32 BeatIndex, float BeatAirtimeSeconds,
	float TimeUntilBlendDueSeconds, float MinBeatAirtimeSeconds)
{
	if (BeatIndex < 0)
	{
		return BeatIndex;
	}
	if (bBlendingOut)
	{
		// No cut during a blend-out: whatever beat the blend started from is played out and held.
		return LockedBeat >= 0 ? FMath::Min(BeatIndex, LockedBeat) : BeatIndex;
	}
	if (BeatIndex > 0 && TimeUntilBlendDueSeconds >= 0.f
		&& BeatAirtimeSeconds + TimeUntilBlendDueSeconds < MinBeatAirtimeSeconds)
	{
		// The cut into this beat would land just before the blend-out begins: skip it and hold the previous beat, so
		// the blend never starts on the back of a flash cut.
		return BeatIndex - 1;
	}
	return BeatIndex;
}

void UWishCraftCinematicCameraSubsystem::BeginBlendOut(FWishCraftCinematicView& View, double Now)
{
	View.bBlendingOut = true;
	View.BlendOutStartWorldTime = Now;
	// Lock the beat the shot is showing now: the blend-out plays this beat out and holds it, never cutting to another.
	View.BlendOutBeatIndex = View.SequenceBeatIndex;
}

void UWishCraftCinematicCameraSubsystem::EndShot(FWishCraftCinematicView& View)
{
	if (View.bShotActive)
	{
		UE_LOG(LogWishCraft, Log, TEXT("Cinematic shot '%s' ended."), *View.Shot.ShotId.ToString());
	}

	if (UCinematicCameraModifier* Modifier = View.Modifier.Get())
	{
		Modifier->ClearShot();
	}

	DeactivateShot(View);
}

void UWishCraftCinematicCameraSubsystem::DeactivateShot(FWishCraftCinematicView& View)
{
	StopSequenceShot(View);

	View.bShotActive = false;
	View.bBlendingOut = false;
	View.bManual = false;
	View.bFollowCast = false;
	View.Attacker = nullptr;
	View.Target = nullptr;
	View.Projectile = nullptr;
	View.bHasSmoothedPOV = false;
}

bool UWishCraftCinematicCameraSubsystem::IsSharedCameraView(const FWishCraftCinematicView& View) const
{
	const APlayerCameraManager* CameraManager = View.CameraManager.Get();
	const ASharedCameraManager* SharedCamera = SharedCameraActor.Get();
	return CameraManager && SharedCamera
		&& CameraManager->GetViewTarget() == SharedCamera
		&& SharedCamera->HasActivePair();
}

bool UWishCraftCinematicCameraSubsystem::HandOffSequenceShotToSharedCamera(FWishCraftCinematicView& View, double Now)
{
	ASharedCameraManager* SharedCamera = SharedCameraActor.Get();
	if (!SharedCamera || !View.bHasSmoothedPOV)
{
		return false;
	}

	// Refresh the pose the handoff starts from. A blend-out that started before the attack clip ended is still
	// following the clip here; one that started after the attack ended holds the last pose it showed.
	if (APawn* Attacker = View.Attacker.Get())
	{
		UpdateSequenceShotPOV(View, Attacker);
	}

	// The shared camera's regular calculation starts from where the shot stopped: seed its rig with the shot's
	// last pose and lens, so its own ticks carry the framing on from there. The modifier's blend-out alpha then
	// walks the view from the shot transform to whatever the shared camera computes each tick; with a zero
	// BlendOutSeconds the modifier is cleared at once and the shared camera's own eased handoff is the whole view.
	SharedCamera->ContinueFromCameraPose(View.SmoothedLocation, View.SmoothedRotation, View.SmoothedFOV);

	UE_LOG(LogWishCraft, Log, TEXT("Cinematic shot '%s' handed off to the shared camera."), *View.Shot.ShotId.ToString());

	BeginBlendOut(View, Now);
	return true;
}

void UWishCraftCinematicCameraSubsystem::TickView(FWishCraftCinematicView& View, float DeltaTime, double Now)
{
	APlayerCameraManager* CameraManager = View.CameraManager.Get();
	if (!CameraManager)
	{
		return;
	}

	UCinematicCameraModifier* Modifier = View.Modifier.Get();
	if (!Modifier || Modifier->GetOuter() != CameraManager)
	{
		Modifier = Cast<UCinematicCameraModifier>(CameraManager->FindCameraModifierByClass(UCinematicCameraModifier::StaticClass()));
		if (!Modifier)
		{
			Modifier = Cast<UCinematicCameraModifier>(CameraManager->AddNewCameraModifier(UCinematicCameraModifier::StaticClass()));
		}
		if (Modifier)
		{
			Modifier->ClearShot();
		}
		View.Modifier = Modifier;
		if (!Modifier)
		{
			return;
		}
	}

	// Checked every frame, including while a shot is on screen: a shot whose trigger window opens while another
	// is running takes over when it outranks the active shot (StartShot refuses equal or lower priority), which
	// lets one attack cut between several authored beats. Manual previews are never interrupted by triggers.
	if (!View.bManual)
	{
		TryStartTriggeredShot(View, Now);
		if (!View.bShotActive)
		{
			return;
		}
	}

	APawn* Attacker = View.Attacker.Get();
	if (!Attacker)
	{
		EndShot(View);
		return;
	}

	if (!View.Target.IsValid())
	{
		View.Target = FindOpponent(Attacker);
	}
	if (View.bFollowCast && !View.Projectile.IsValid())
	{
		View.Projectile = FindProjectileFor(Attacker);
	}

	bool bActionContinues = true;
	float SecondsToClipEnd = -1.f;
	if (!View.bManual)
	{
		if (View.Shot.Trigger == ECinematicShotTrigger::MeleeSpecial)
		{
			if (const USwordCombatComponent* Combat = Attacker->FindComponentByClass<USwordCombatComponent>())
			{
				const ECombatPhase Phase = Combat->GetPhase();
				const bool bAttacking = Phase == ECombatPhase::AttackWindup || Phase == ECombatPhase::AttackActive || Phase == ECombatPhase::AttackRecovery;
				bActionContinues = bAttacking && Combat->GetCurrentAction() == View.Shot.TriggerActionId;
				if (bActionContinues)
				{
					SecondsToClipEnd = GetShotClipTimeRemaining(*Combat, View);
				}
				if (!bActionContinues && View.LatchedMeleePawn.Get() == Attacker && View.LatchedMeleeAction == View.Shot.TriggerActionId)
				{
					// The attack run has ended, so a later Heavy Cleave may trigger a fresh shot.
					View.LatchedMeleePawn = nullptr;
					View.LatchedMeleeAction = NAME_None;
				}
			}
			else
			{
				bActionContinues = false;
			}
		}
		else if (View.Shot.Trigger == ECinematicShotTrigger::AbilityCast)
		{
			const UWishCraftCastAnimationComponent* CastComponent = Attacker->FindComponentByClass<UWishCraftCastAnimationComponent>();
			const bool bCasting = CastComponent && CastComponent->IsCastInProgress();
			// The cast clip holds the shot; after it ends the shot only stays while the projectile is still
			// inside the framed action. A projectile that has flown past the framing range does not keep the
			// camera parked on the caster for the rest of MaxHoldSeconds.
			bActionContinues = bCasting || IsFollowedProjectileInFrame(View, Attacker);
		}
	}

	const float Elapsed = static_cast<float>(Now - View.ShotStartWorldTime);
	if (Elapsed >= View.Shot.MaxHoldSeconds)
	{
		bActionContinues = false;
	}

	// A melee shot's blend-out can be scheduled before its attack clip ends (BlendOutStartPosition), so the blend back
	// runs over the last part of the clip instead of only after it. An interrupted or chained attack still ends the
	// shot at once.
	if (IsBlendOutDue(bActionContinues, SecondsToClipEnd, View.Shot.BlendOutSeconds, View.Shot.BlendOutStartPosition)
		&& Elapsed >= View.Shot.MinHoldSeconds && !View.bBlendingOut)
	{
		// A sequence shot on the shared framing camera blends back into the shared camera's own calculation: at the
		// start of the blend its rig is seeded with the shot's last pose, then its normal ticks move the framing on
		// while the modifier's alpha walks the view from the shot transform to where the shared camera is each frame.
		bool bWaitingForBlendIn = false;
		if (!View.Shot.Sequence.IsNull() && IsSharedCameraView(View))
		{
			// Let the shot finish blending in first, so the handoff starts from the pose the screen actually shows.
			if (Modifier->GetBlendAlpha() >= 0.999f)
			{
				HandOffSequenceShotToSharedCamera(View, Now);
			}
			else
			{
				bWaitingForBlendIn = true;
			}
		}
		if (!bWaitingForBlendIn && !View.bBlendingOut)
		{
			BeginBlendOut(View, Now);
		}
	}

	if (View.bBlendingOut && static_cast<float>(Now - View.BlendOutStartWorldTime) >= View.Shot.BlendOutSeconds)
	{
		EndShot(View);
		return;
	}

	UpdateShotPOV(View, DeltaTime);
	if (!View.bHasSmoothedPOV)
	{
		return;
	}

	if (View.bBlendingOut)
	{
		Modifier->SetShotTarget(View.SmoothedLocation, View.SmoothedRotation, View.SmoothedFOV, View.FocusPoint, 0.f, View.Shot.BlendOutSeconds);
	}
	else
	{
		Modifier->SetShotTarget(View.SmoothedLocation, View.SmoothedRotation, View.SmoothedFOV, View.FocusPoint, 1.f, View.Shot.BlendInSeconds);
	}
}

void UWishCraftCinematicCameraSubsystem::UpdateShotPOV(FWishCraftCinematicView& View, float DeltaTime)
{
	UWorld* World = GetWorld();
	APawn* Attacker = View.Attacker.Get();
	if (!World || !Attacker)
	{
		return;
	}

	APawn* Opponent = View.Target.Get();
	ARecipeProjectile* Projectile = View.Projectile.Get();

	if (!View.Shot.Sequence.IsNull())
	{
		UpdateSequenceShotPOV(View, Attacker);
		return;
	}

	FCinematicFramingTargets Targets;
	Targets.AttackerLocation = Attacker->GetActorLocation();
	Targets.AttackerForward = Attacker->GetActorForwardVector();
	Targets.AttackerFacing = GetAttackerFacing(Attacker);
	if (Opponent)
	{
		Targets.bHasOpponent = true;
		Targets.OpponentLocation = Opponent->GetActorLocation();
	}
	if (Projectile)
	{
		Targets.bHasProjectile = true;
		Targets.ProjectileLocation = Projectile->GetActorLocation();
	}
	if (const USwordCombatComponent* Combat = Attacker->FindComponentByClass<USwordCombatComponent>())
	{
		FTransform GunPose;
		if (Combat->GetGunPose(GunPose))
		{
			Targets.bHasGun = true;
			Targets.GunLocation = GunPose.GetLocation();
			Targets.GunDirection = GunPose.GetRotation().GetForwardVector();
		}
	}

	const float Elapsed = FMath::Max(0.f, static_cast<float>(World->GetTimeSeconds() - View.ShotStartWorldTime));
	FCinematicFramingResult Result = FCinematicFramingSolver::ComputePOV(View.Shot, Targets, Elapsed);
	View.FocusPoint = Result.FocusPoint;

	// Keep the camera out of level geometry: if a wall sits between the focus and the shot position, pull
	// the camera in to just inside it.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(WishCraftCinematicCamera), false, Attacker);
	if (Opponent)
	{
		Params.AddIgnoredActor(Opponent);
	}
	if (Projectile)
	{
		Params.AddIgnoredActor(Projectile);
	}
	FHitResult Hit;
	if (World->LineTraceSingleByChannel(Hit, Result.FocusPoint, Result.Location, ECC_Camera, Params))
	{
		const FVector TowardFocus = (Result.FocusPoint - Result.Location).GetSafeNormal();
		const FVector Pulled = Hit.ImpactPoint + TowardFocus * 25.f;
		if (FVector::DistSquared(Result.FocusPoint, Pulled) < FVector::DistSquared(Result.FocusPoint, Result.Location))
		{
			Result.Location = Pulled;
			Result.Rotation = (Result.FocusPoint - Result.Location).Rotation();
		}
	}

	if (!View.bHasSmoothedPOV)
	{
		View.SmoothedLocation = Result.Location;
		View.SmoothedRotation = Result.Rotation;
		View.SmoothedFOV = Result.FOV;
		View.bHasSmoothedPOV = true;
	}
	else
	{
		const float Speed = FMath::Max(0.f, View.Shot.FollowSpeed);
		View.SmoothedLocation = FMath::VInterpTo(View.SmoothedLocation, Result.Location, DeltaTime, Speed);
		View.SmoothedRotation = FMath::RInterpTo(View.SmoothedRotation, Result.Rotation, DeltaTime, Speed);
		View.SmoothedFOV = FMath::FInterpTo(View.SmoothedFOV, Result.FOV, DeltaTime, Speed);
	}
}

void UWishCraftCinematicCameraSubsystem::UpdateSequenceShotPOV(FWishCraftCinematicView& View, APawn* Attacker)
{
	UWorld* World = GetWorld();
	ULevelSequencePlayer* Player = View.SequencePlayer.Get();
	if (!World || !Player || !Attacker)
	{
		return;
	}

	float SequenceTime = View.SequenceTimeSeconds;
	// Seconds until the scheduled blend-out starts, measured against the clip end (so position 1 counts down to the
	// clip end itself), negative when the clip end is unknown or the shot is a manual preview.
	float TimeUntilBlendDue = -1.f;
	if (!View.bManual && View.Shot.Trigger == ECinematicShotTrigger::MeleeSpecial)
	{
		// Follow the attack montage, not wall time, so the authored beats stay locked to the animation even when the
		// global animation speed changes. Between montages, and once the attack has ended, the last animated time is
		// held. While blending out it only follows the montage forward (see ResolveMeleeSequenceTime): a blend-out
		// scheduled before the clip ends keeps playing the clip to its end, while a new attack during the blend cannot
		// restart the sequence at its opening frames.
		bool bAttackActionRunning = false;
		float MontagePosition = -1.f;
		float SecondsToClipEnd = -1.f;
		if (const USwordCombatComponent* Combat = Attacker->FindComponentByClass<USwordCombatComponent>())
		{
			const ECombatPhase Phase = Combat->GetPhase();
			const bool bAttacking = Phase == ECombatPhase::AttackWindup || Phase == ECombatPhase::AttackActive || Phase == ECombatPhase::AttackRecovery;
			bAttackActionRunning = bAttacking && Combat->GetCurrentAction() == View.Shot.TriggerActionId;
			if (bAttackActionRunning)
			{
				MontagePosition = Combat->GetAttackMontagePosition();
				SecondsToClipEnd = GetShotClipTimeRemaining(*Combat, View);
			}
		}
		SequenceTime = ResolveMeleeSequenceTime(View.bBlendingOut, bAttackActionRunning, View.SequenceTimeSeconds, MontagePosition,
			View.Shot.SequenceStartSeconds);
		if (bAttackActionRunning && SecondsToClipEnd >= 0.f)
		{
			const float LeadSeconds = FMath::Max(0.f, View.Shot.BlendOutSeconds) * (1.f - FMath::Clamp(View.Shot.BlendOutStartPosition, 0.f, 1.f));
			TimeUntilBlendDue = FMath::Max(0.f, SecondsToClipEnd - LeadSeconds);
		}
	}
	else
	{
		SequenceTime = static_cast<float>(World->GetTimeSeconds() - View.ShotStartWorldTime);
	}

	SequenceTime = FMath::Clamp(SequenceTime, 0.f, View.SequenceDurationSeconds);

	const UMovieSceneSequence* RootSequence = Player->GetSequence();
	const UMovieScene* MovieScene = RootSequence ? RootSequence->GetMovieScene() : nullptr;
	UMovieSceneTrack* CameraCutTrack = MovieScene ? MovieScene->GetCameraCutTrack() : nullptr;
	if (!CameraCutTrack)
	{
		View.SequenceTimeSeconds = SequenceTime;
		Player->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(SequenceTime, EUpdatePositionMethod::Scrub));
		return;
	}

	// Camera-cut sections are authored in the sequence's tick resolution while the shot's sequence time is in
	// seconds, so gather the beats (sorted by start) and match against the sequence time directly. The last section
	// may be open-ended, in which case it lasts until the end of the sequence.
	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	TArray<FSequenceBeatRange> Beats;
	for (UMovieSceneSection* Section : CameraCutTrack->GetAllSections())
	{
		UMovieSceneCameraCutSection* Cut = Cast<UMovieSceneCameraCutSection>(Section);
		const TRange<FFrameNumber> Range = Cut ? Cut->GetRange() : TRange<FFrameNumber>();
		if (!Cut || !Range.HasLowerBound())
		{
			continue;
		}
		FSequenceBeatRange& Beat = Beats.AddDefaulted_GetRef();
		Beat.Section = Cut;
		Beat.StartFrame = Range.GetLowerBoundValue();
		Beat.StartSeconds = FrameToSeconds(Beat.StartFrame, TickResolution);
		if (Range.HasUpperBound())
		{
			Beat.EndFrame = Range.GetUpperBoundValue();
			Beat.EndSeconds = FrameToSeconds(Beat.EndFrame, TickResolution);
		}
		else
		{
			Beat.EndSeconds = View.SequenceDurationSeconds;
		}
	}
	Beats.Sort([](const FSequenceBeatRange& A, const FSequenceBeatRange& B)
	{
		return A.StartFrame < B.StartFrame;
	});
	if (Beats.Num() == 0)
	{
		View.SequenceTimeSeconds = SequenceTime;
		Player->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(SequenceTime, EUpdatePositionMethod::Scrub));
		return;
	}

	// The beat the sequence time falls in: the latest beat that has started (which also covers the exact end of
	// playback, where the final open-ended cut no longer contains the frame, so the last beat camera is held).
	int32 TimeBeat = 0;
	for (int32 Index = 0; Index < Beats.Num(); ++Index)
	{
		if (Beats[Index].StartSeconds <= SequenceTime + UE_KINDA_SMALL_NUMBER)
		{
			TimeBeat = Index;
		}
	}
	const float BeatAirtime = FMath::Max(0.f, SequenceTime - Beats[TimeBeat].StartSeconds);
	const int32 ShowBeat = FMath::Clamp(
		ResolveSequenceBeat(View.bBlendingOut, View.BlendOutBeatIndex, TimeBeat, BeatAirtime, TimeUntilBlendDue, MinBeatAirtimeBeforeBlendOut),
		0, Beats.Num() - 1);

	// A skipped cut, or a blend-out that may not cross a cut, holds the beat last shown: the beat plays out to its
	// final frame and stays there while the blend carries the view to the shared camera.
	if (ShowBeat < TimeBeat || View.bBlendingOut)
	{
		SequenceTime = FMath::Min(SequenceTime, Beats[ShowBeat].EndSeconds);
		SequenceTime = FMath::Clamp(SequenceTime, 0.f, View.SequenceDurationSeconds);
	}
	View.SequenceTimeSeconds = SequenceTime;
	View.SequenceBeatIndex = ShowBeat;
	Player->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(SequenceTime, EUpdatePositionMethod::Scrub));

	UCameraComponent* Camera = Beats[ShowBeat].Section->GetFirstCamera(*Player, MovieSceneSequenceID::Root);
	if (!Camera)
	{
		return;
	}
	if (!View.bHasSequenceAnchor)
	{
		return;
	}

	// Each beat camera's keyed transform is an offset in the shot's anchor frame, not a world position and not a
	// child of the attacker: the camera stays still (or drifts only on its own keys) while the character jumps,
	// spins and lunges through the shot. Ignore any attach parent so the animated capsule and sockets cannot pull
	// the view around; compose manually so the pose is correct on the same frame the player scrubbed.
	FTransform CameraLocal = Camera->GetComponentTransform();
	if (const AActor* CameraOwner = Camera->GetOwner())
	{
		if (const USceneComponent* RootComponent = CameraOwner->GetRootComponent())
		{
			CameraLocal = Camera->GetRelativeTransform() * RootComponent->GetRelativeTransform();
		}
	}
	const FTransform AnchorWorld(FRotator(0.f, View.SequenceAnchorYaw, 0.f), View.SequenceAnchorLocation);
	const FTransform CameraWorld = CameraLocal * AnchorWorld;

	View.SmoothedLocation = CameraWorld.GetLocation();
	View.SmoothedRotation = CameraWorld.Rotator();
	View.SmoothedFOV = Camera->FieldOfView;
	View.FocusPoint = Attacker->GetActorLocation() + FVector(0.f, 0.f, 20.f);
	View.bHasSmoothedPOV = true;
}

APawn* UWishCraftCinematicCameraSubsystem::FindOpponent(APawn* Pawn) const
{
	const UWorld* World = GetWorld();
	const AWishCraftGameState* GameState = World ? World->GetGameState<AWishCraftGameState>() : nullptr;
	return (Pawn && GameState) ? GameState->GetOpponentPawn(Pawn) : nullptr;
}

ARecipeProjectile* UWishCraftCinematicCameraSubsystem::FindProjectileFor(APawn* Caster) const
{
	UWorld* World = GetWorld();
	if (!World || !Caster)
	{
		return nullptr;
	}

	ARecipeProjectile* Best = nullptr;
	float BestDistanceSquared = FMath::Square(2500.f);
	for (TActorIterator<ARecipeProjectile> It(World); It; ++It)
	{
		ARecipeProjectile* Projectile = *It;
		if (!Projectile || (Projectile->GetInstigator() != Caster && Projectile->GetOwner() != Caster))
		{
			continue;
		}
		const float DistanceSquared = FVector::DistSquared(Projectile->GetActorLocation(), Caster->GetActorLocation());
		if (DistanceSquared < BestDistanceSquared)
		{
			BestDistanceSquared = DistanceSquared;
			Best = Projectile;
		}
	}
	return Best;
}

bool UWishCraftCinematicCameraSubsystem::IsFollowedProjectileInFrame(const FWishCraftCinematicView& View, const APawn* Attacker) const
{
	const ARecipeProjectile* Projectile = View.Projectile.Get();
	if (!Projectile || !Attacker)
	{
		return false;
	}

	FCinematicFramingTargets Targets;
	Targets.AttackerLocation = Attacker->GetActorLocation();
	Targets.AttackerForward = Attacker->GetActorForwardVector();
	Targets.AttackerFacing = GetAttackerFacing(Attacker);
	Targets.bHasProjectile = true;
	Targets.ProjectileLocation = Projectile->GetActorLocation();
	if (const APawn* Opponent = View.Target.Get())
	{
		Targets.bHasOpponent = true;
		Targets.OpponentLocation = Opponent->GetActorLocation();
	}
	return FCinematicFramingSolver::IsProjectileInFrame(View.Shot, Targets);
}

bool UWishCraftCinematicCameraSubsystem::PreviewShot(FName ShotId, APlayerController* RequestingController)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	EnsureViews();
	RefreshShotLibrary();

	const FCinematicShotDefinition* Found = nullptr;
	for (const FCinematicShotDefinition& Shot : LoadedShots)
	{
		if (Shot.ShotId == ShotId || Shot.ShotId.ToString().Equals(ShotId.ToString(), ESearchCase::IgnoreCase))
		{
			Found = &Shot;
			break;
		}
	}
	if (!Found)
	{
		UE_LOG(LogWishCraft, Warning, TEXT("CinematicShot: no shot named '%s' in the shared camera's CinematicShots data asset."), *ShotId.ToString());
		return false;
	}

	APawn* Attacker = RequestingController ? RequestingController->GetPawn() : nullptr;
	APlayerCameraManager* RequestedCameraManager = RequestingController ? RequestingController->PlayerCameraManager : nullptr;
	if (!Attacker)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* PlayerController = It->Get();
			if (PlayerController && PlayerController->IsLocalController())
			{
				Attacker = PlayerController->GetPawn();
				RequestedCameraManager = PlayerController->PlayerCameraManager;
				if (Attacker)
				{
					break;
				}
			}
		}
	}
	if (!Attacker)
	{
		UE_LOG(LogWishCraft, Warning, TEXT("CinematicShot '%s': no local pawn to frame."), *ShotId.ToString());
		return false;
	}

	const double Now = World->GetTimeSeconds();
	bool bStarted = false;
	for (FWishCraftCinematicView& View : Views)
	{
		if (RequestedCameraManager && View.CameraManager.Get() != RequestedCameraManager)
		{
			continue;
		}
		bStarted |= StartShot(View, *Found, Attacker, FindOpponent(Attacker), Now, true);
	}
	return bStarted;
}

void UWishCraftCinematicCameraSubsystem::StopAllShots()
{
	for (FWishCraftCinematicView& View : Views)
	{
		EndShot(View);
	}
}

bool UWishCraftCinematicCameraSubsystem::IsAnyShotActive() const
{
	for (const FWishCraftCinematicView& View : Views)
	{
		if (View.bShotActive)
		{
			return true;
		}
	}
	return false;
}

FName UWishCraftCinematicCameraSubsystem::GetActiveShotId() const
{
	for (const FWishCraftCinematicView& View : Views)
	{
		if (View.bShotActive)
		{
			return View.Shot.ShotId;
		}
	}
	return NAME_None;
}
