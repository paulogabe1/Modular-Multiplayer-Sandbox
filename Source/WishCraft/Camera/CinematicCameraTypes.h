#pragma once

#include "CoreMinimal.h"
#include "CinematicCameraTypes.generated.h"

class ULevelSequence;

/** What starts a cinematic shot. */
UENUM(BlueprintType)
enum class ECinematicShotTrigger : uint8
{
	/** Only plays when asked for explicitly (console preview). */
	Manual			UMETA(DisplayName = "Manual Only"),
	/** Plays while a fighter is in the named sword attack. */
	MeleeSpecial	UMETA(DisplayName = "Sword Attack"),
	/** Plays when a fighter starts a recipe cast matching the delivery filter. */
	AbilityCast		UMETA(DisplayName = "Ability Cast")
};

/** Which recipe deliveries an AbilityCast shot reacts to. */
UENUM(BlueprintType)
enum class ECinematicCastFilter : uint8
{
	Any			UMETA(DisplayName = "Any Delivery"),
	Projectile	UMETA(DisplayName = "Projectile"),
	Self		UMETA(DisplayName = "Self"),
	Melee		UMETA(DisplayName = "Melee"),
	Placed		UMETA(DisplayName = "Placed")
};

/** Where the camera's focus point sits among the shot's targets. */
UENUM(BlueprintType)
enum class ECinematicFramingMode : uint8
{
	/** Between both fighters, so both stay in frame. */
	Midpoint		UMETA(DisplayName = "Midpoint (both fighters)"),
	/** Pulled toward the attacker, leaving the opponent in the background. */
	Attacker		UMETA(DisplayName = "Attacker"),
	/** Follows the projectile while keeping caster and target in frame. */
	ProjectileSide	UMETA(DisplayName = "Projectile"),
	/** Pulled toward the opponent, looking across the attacker at them (the mirror of Attacker). */
	Opponent		UMETA(DisplayName = "Opponent"),
	/** Directly in front of the attacker on the fight line, looking straight back at them. */
	AttackerHeadOn	UMETA(DisplayName = "Attacker (head on)"),
	/**
	 * Just behind the attacker's gun, looking over it at the opponent. Distance is the standoff behind the gun along
	 * its aim line, SideAngleDegrees swings the camera to the right of that line (over the shoulder) and a negative
	 * PitchDegrees lifts it above the gun.
	 */
	GunPOV			UMETA(DisplayName = "Gun POV (behind the gun)")
};

/**
 * One authored cinematic shot: what triggers it, how it frames its targets, and how it blends in and out.
 * Every distance is in centimetres and every time in seconds, so the same numbers line up with the rest of
 * the combat data assets.
 */
USTRUCT(BlueprintType)
struct FCinematicShotDefinition
{
	GENERATED_BODY()

	/** Stable name the console preview and the logs refer to this shot by. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot")
	FName ShotId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot")
	ECinematicShotTrigger Trigger = ECinematicShotTrigger::MeleeSpecial;

	/** Attack action this shot reacts to (MeleeSpecial). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot",
		meta = (EditCondition = "Trigger == ECinematicShotTrigger::MeleeSpecial", EditConditionHides))
	FName TriggerActionId = TEXT("HeavyCleave");

	/**
	 * Montage time (seconds) the attack must reach before this melee shot becomes eligible. 0 is the start of the
	 * attack. Several shots can share one TriggerActionId as long as they fire in different windows.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot",
		meta = (EditCondition = "Trigger == ECinematicShotTrigger::MeleeSpecial", EditConditionHides, ClampMin = "0.0"))
	float TriggerStartSeconds = 0.f;

	/**
	 * Montage time (seconds) after which this melee shot stops being eligible. 0, or a value not after
	 * TriggerStartSeconds, leaves the window open to the end of the attack.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot",
		meta = (EditCondition = "Trigger == ECinematicShotTrigger::MeleeSpecial", EditConditionHides, ClampMin = "0.0"))
	float TriggerEndSeconds = 0.f;

	/** Delivery this shot reacts to (AbilityCast). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot",
		meta = (EditCondition = "Trigger == ECinematicShotTrigger::AbilityCast", EditConditionHides))
	ECinematicCastFilter CastFilter = ECinematicCastFilter::Any;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot")
	ECinematicFramingMode FramingMode = ECinematicFramingMode::Midpoint;

	/**
	 * Degrees around the attacker->target line the camera sits at: 0 is beyond the target looking back at the
	 * attacker, 90 is a side profile of both fighters, 180 is behind the attacker.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Framing", meta = (ClampMin = "-180.0", ClampMax = "180.0"))
	float SideAngleDegrees = 80.f;

	/** Camera pitch in degrees: negative looks down on the action. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Framing", meta = (ClampMin = "-80.0", ClampMax = "40.0"))
	float PitchDegrees = -12.f;

	/** Base distance from the focus point. Targets further apart than the frame holds pull the camera back. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Framing", meta = (ClampMin = "50.0"))
	float Distance = 420.f;

	/** Horizontal field of view held during the shot. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Framing", meta = (ClampMin = "15.0", ClampMax = "110.0"))
	float FOV = 60.f;

	/** Height above the fighters' actor origins (capsule centres) to aim at. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Framing")
	float FocusHeight = 15.f;

	/** Extra margin on the distance needed to fit every target in frame. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Framing", meta = (ClampMin = "0.0", ClampMax = "1.5"))
	float TargetPadding = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Framing", meta = (ClampMin = "50.0"))
	float MinDistance = 180.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Framing", meta = (ClampMin = "50.0"))
	float MaxDistance = 1000.f;

	/** Distance multiplier reached at the end of the push in; 1 disables the push-in. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Framing", meta = (ClampMin = "0.4", ClampMax = "1.4"))
	float PushInEndScale = 0.86f;

	/** Degrees of FOV added at the peak of the shot, eased in and out. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Framing", meta = (ClampMin = "-20.0", ClampMax = "20.0"))
	float FOVPunch = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0"))
	float BlendInSeconds = 0.24f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0"))
	float BlendOutSeconds = 0.42f;

	/**
	 * Where the blend-out begins relative to the end of the triggering attack's clip, as a fraction of BlendOutSeconds.
	 * A cinematic sequence shot's clip is its level sequence, so it ends at the sequence's playback end (the last
	 * camera-cut beat runs there); a shot driven by the shared camera alone ends at the montage's visible clip end,
	 * where its own auto blend-out begins. 1 (default) starts the blend when the clip ends. 0.5 with BlendOutSeconds 2
	 * starts it 1 second before the clip ends; 0 starts it a full BlendOutSeconds before the clip ends. Does not affect
	 * BlendInSeconds. Only sword attack shots know their clip end; other triggers blend out when the action ends.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float BlendOutStartPosition = 1.f;

	/** The shot never ends before this long, even if the action it follows finishes sooner. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0"))
	float MinHoldSeconds = 0.35f;

	/** The shot always begins blending out by this long after it starts. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.1"))
	float MaxHoldSeconds = 2.0f;

	/** How quickly the framed camera follows moving targets. Higher is tighter. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0"))
	float FollowSpeed = 7.f;

	/** Higher values win when two shots trigger together or overlap. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot")
	int32 PriorityOrder = 10;

	/** Seconds after a shot starts during which the same shot will not trigger again. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot", meta = (ClampMin = "0.0"))
	float CooldownSeconds = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shot")
	bool bEnabled = true;

	/**
	 * Optional Level Sequence that authors this shot's camera pose and FOV. When set, the sequence replaces the
	 * procedural framing solver for the pose while the trigger, latch, cooldown and blend in/out still apply.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sequence")
	TSoftObjectPtr<ULevelSequence> Sequence;

	/** Seconds into the triggering attack or cast that maps to sequence time 0. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sequence", meta = (ClampMin = "0.0"))
	float SequenceStartSeconds = 0.f;
};
