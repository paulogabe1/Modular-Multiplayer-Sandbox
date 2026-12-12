// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Logging/LogMacros.h"
#include "Abilities/RecipeTypes.h"
#include "WishCraftCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UInputAction;
class UHealthComponent;
class UAbilityLoadoutManager;
class UStatusEffectComponent;
class URecipeAbilityComponent;
class UNiagaraComponent;
struct FInputActionValue;
class FLifetimeProperty;
class AWishCraftGameState;
class UAudioComponent;
class USoundBase;
class UNiagaraSystem;
class UMaterialInterface;
class UCameraShakeBase;
class UAnimSequence;
class UAnimSequenceBase;
class UFont;
class UTextureRenderTarget2D;
class UWorldLabelWidget;

DECLARE_LOG_CATEGORY_EXTERN(LogTemplateCharacter, Log, All);

/**
 * One animation plus the settings it plays with. Every entry carries its own blend in and out, play
 * rate and loop count, so a clip can be re-timed from the Blueprint without touching code.
 */
USTRUCT(BlueprintType)
struct FWishCraftAnimationPlayback
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Animation")
	TObjectPtr<UAnimSequenceBase> Animation;

	/** Seconds to blend from the pose underneath into this clip. */
	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ClampMin = "0.0"))
	float BlendIn = 0.1f;

	/** Seconds to blend back out to the pose underneath once the clip ends. */
	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ClampMin = "0.0"))
	float BlendOut = 0.15f;

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ClampMin = "0.0"))
	float PlayRate = 1.f;

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ClampMin = "1"))
	int32 LoopCount = 1;
};

/** Player-controllable third person character: recipe ability, statuses, health, camera, input. */
UCLASS(abstract)
class AWishCraftCharacter : public ACharacter
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	USpringArmComponent* CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	UCameraComponent* FollowCamera;

	/** Health, used by fireball damage and by the match flow */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	UHealthComponent* HealthComponent;

	/** Statuses, shields, stat modifiers and visibility left behind by recipe effects */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	UStatusEffectComponent* StatusEffects;

	/** The equipped recipe and its server-authoritative activation. Runs beside the token components. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	URecipeAbilityComponent* RecipeAbility;
	
protected:

	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* JumpAction;

	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* MoveAction;

	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* LookAction;

	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* MouseLookAction;

	UPROPERTY(EditAnywhere, Category="Input|Abilities")
	UInputAction* AbilityOffenseAction;

	UPROPERTY(EditAnywhere, Category="Input|Abilities")
	UInputAction* AbilityDefenseAction;

	UPROPERTY(EditAnywhere, Category="Input|Abilities")
	UInputAction* AbilityMobilityAction;

	/** Toggles the host rule panel */
	UPROPERTY(EditAnywhere, Category="Input|Abilities")
	UInputAction* RulePanelAction;

	/** Swaps the viewed camera between the shared two-player camera and this character's follow camera */
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* ToggleCameraAction;

public:

	AWishCraftCharacter();	

	/** Health accessor, used by damage and match flow */
	UFUNCTION(BlueprintPure, Category="Health")
	UHealthComponent* GetHealthComponent() const { return HealthComponent; }

	/** Loadout manager on the owning controller, if any */
	UFUNCTION(BlueprintPure, Category="Loadout")
	UAbilityLoadoutManager* GetLoadoutManager() const;

	/**
	 * Swaps the view between the ASharedCameraManager in the level and this character's own follow camera.
	 * A per-machine preference, so it stays local and never replicates. Defaults to the shared camera; also
	 * an Exec, so a capture pass can switch views from the console.
	 */
	UFUNCTION(BlueprintCallable, Exec, Category="Camera")
	void ToggleSharedCamera();

	/**
	 * Re-points this machine's view after something outside the pawn changed which camera is allowed (the roster).
	 * Retries until the shared camera actor has replicated in, the same way possession does.
	 */
	void RefreshCamera();

	/** True while the shared framing camera owns the view on THIS machine: the preference, and exactly two players. */
	UPROPERTY(BlueprintReadOnly, Category="Camera")
	bool bUsingSharedCamera = true;

	/** Server only: replicates so every machine hides the same avatar. */
	UFUNCTION(BlueprintCallable, Category="Ability")
	void SetInvisible(bool bNewInvisible);

	/** True while the invisibility ability is running, on the server and on every client. */
	UFUNCTION(BlueprintPure, Category="Ability")
	bool IsInvisible() const { return bInvisible; }

	/**
	 * Plays this machine's copy of a cast clip through the AnimBP's upper-body slot, and holds the body on
	 * FacingYaw for as long as the clip runs, so the animation and the shot never point different ways.
	 */
	void PlayCastAnimation(EDelivery Delivery, float FacingYaw, EElement Element = EElement::None);

	/** Viewer-side hook. The ability components are derived from a loadout that only replicates to its
	 *  owner, so a machine that does not own this character has no ability component to notify. */
	UFUNCTION(BlueprintImplementableEvent, Category="Ability", meta = (DisplayName = "On Ability Effect"))
	void BP_OnAbilityEffect(FName Token, bool bStarting);

	/**
	 * Bound to the health component's OnHealthChanged, which fires on the server from ApplyDamage and on
	 * every client from OnRep_Health, so the reaction needs no extra replication.
	 */
	UFUNCTION()
	void HandleHealthChanged(float NewHealth, float MaxHealth);

	/**
	 * Played by the caster on every machine, because the projectile is destroyed in the frame it lands and an RPC
	 * sent from it would be thrown away with its channel. Delivery, element and form travel as identities, so each
	 * machine resolves the same cosmetic row and the same element colours.
	 */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayDeliveryImpact(FVector ImpactLocation, FRotator ImpactRotation, EDelivery Delivery,
		EElement Element, FName Form, float ShakeScale);

protected:

	/** Plays the spawn-in effect on every machine that can see this character. */
	void PlaySpawnFeedback();

	/**
	 * Replicates the death dissolve and the fall, so the other player sees them too, not only the server.
	 * The animation index travels as a parameter so both machines play the same one.
	 */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastDeathFeedback(int32 DeathAnimIndex);

	/** One-shot impact reaction, played on every machine that can see this character. */
	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<UNiagaraSystem> HitEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<USoundBase> HitSound;

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<UNiagaraSystem> DeathEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<USoundBase> DeathSound;

	/**
	 * One is picked at random when this character dies and played on every machine. Single-node playback,
	 * so it lands whether or not the AnimBP carries a slot for it.
	 */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	TArray<TObjectPtr<UAnimSequence>> DeathAnimations;

	/**
	 * How long before the end of the death clip the body goes limp. The respawn timer outlasts the
	 * animation, so without this the corpse holds its last frame until the pawn is replaced.
	 */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DeathRagdollLeadTime = 0.25f;

	/** Hands the corpse to physics on every machine that played the clip. */
	void EnterDeathRagdoll();

	FTimerHandle DeathRagdollTimer;

	/**
	 * One is picked per hit by the server and played on every machine, so both screens flinch alike.
	 * Played through the AnimBP's slot rather than single-node, so locomotion carries on underneath.
	 */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	TArray<FWishCraftAnimationPlayback> HitReactionAnimations;

	/** Plays a hit reaction on every machine. The server owns the hit and picks the clip. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastHitReaction(int32 AnimIndex);

	/** Counts down on Tick; a flinch may only start again once it reaches zero. */
	void UpdateHitReaction(float DeltaSeconds);

	/** AnimBP slot the flinch plays through. ABP_Unarmed carries DefaultSlot between its states and the pose. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	FName HitReactionSlot = TEXT("DefaultSlot");

	/**
	 * The body's half of a cast, one clip per delivery that throws something and one for the recipes that land
	 * on the caster. Cosmetic only: the outcome is already decided on the server before this plays.
	 */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	FWishCraftAnimationPlayback ProjectileCastAnimation;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	FWishCraftAnimationPlayback SelfCastAnimation;

	/**
	 * AnimBP slot the cast plays through. ABP_Unarmed layers 'UpperBody' over spine_01, so a cast moves the
	 * torso and both arms and leaves the legs to locomotion.
	 */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	FName CastSlot = TEXT("UpperBody");

	/** Turns the body onto Yaw and keeps it there for Duration, with movement-facing taken off the yaw. */
	void BeginCastFacing(float Yaw, float Duration);

	/** Counts the hold down on Tick and hands the yaw back to movement-facing when the clip ends. */
	void UpdateCastFacing(float DeltaSeconds);

	/** Seconds left holding the body on the cast's aim. Zero or less means movement-facing owns the yaw again. */
	float CastFacingRemaining = 0.f;

	/** Yaw held for the rest of the cast. Only meaningful while CastFacingRemaining is above zero. */
	float CastFacingYaw = 0.f;

	/** Seconds left on the flinch. Zero or less means another one may start. */
	float HitReactionRemaining = 0.f;

	/** Set once the death clip owns the pose, so a flinch cannot pull the AnimBP back over a corpse. */
	bool bDeathPoseActive = false;

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<UNiagaraSystem> SpawnEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<USoundBase> SpawnSound;

	/** Shake the local players feel when this character is hit. Empty shakes nobody. */
	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TSubclassOf<UCameraShakeBase> ImpactShakeClass;

	/** How hard that shake is felt. Zero shakes nobody. */
	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	float HitShakeScale = 0.6f;

	/**
	 * The amount a hit took, drawn where it landed. Played on every machine, worked out per machine from the health
	 * delta the health change already reports: no extra RPC, and a status tick reports its damage too.
	 */
	void ShowDamageNumber(float Amount);

	UPROPERTY(EditAnywhere, Category = "Feedback")
	FLinearColor DamageNumberColor = FLinearColor(1.f, 0.82f, 0.3f, 1.f);

	/** Colour the amount reaches once it is at or above DamageNumberHeavyAmount, so a big hit reads redder. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	FLinearColor DamageNumberHeavyColor = FLinearColor(0.85f, 0.05f, 0.02f, 1.f);

	/** The amount that fully reaches DamageNumberHeavyColor. Anything smaller leans on DamageNumberColor. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberHeavyAmount = 40.f;

	/** How far above the capsule's top the amount sits. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberHeightOffset = 30.f;

	/**
	 * Widget the amount is drawn with. Its SetPose is driven every Tick, which is what turns a spawned label into
	 * one that pops in, tilts and fades. Drawn by Slate at the screen's own resolution rather than painted into a
	 * texture, which is what keeps the number sharp; the font and its size live in the widget blueprint. Empty
	 * falls back to Project Settings > Game > WishCraft Recipes > World Label Class.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TSubclassOf<UWorldLabelWidget> DamageNumberLabelClass;

	/** Scale a fresh number appears at, growing to 1 over DamageNumberAppearSeconds. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberAppearScale = 0.65f;

	/** How long that grow takes. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberAppearSeconds = 0.12f;

	/** Seconds without a new amount before the number settles: a slight grow and a tilt. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberSettleDelay = 0.5f;

	/** How long the settle takes from there. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberSettleSeconds = 0.25f;

	/** What the settle grows the number to, as a multiple of full size. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberSettleScale = 1.15f;

	/** Degrees the settle tilts the number by. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberSettleTilt = 15.f;

	/** Seconds without a new amount before the number starts to fade. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberLifetime = 2.f;

	/** How long the fade takes. The number is gone when it ends. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberFadeSeconds = 0.2f;

	/** The label the amount is shown on, held from the first amount until the fade ends. */
	UPROPERTY(Transient)
	TObjectPtr<UWorldLabelWidget> DamageNumberLabel;

	/** Everything the live number has added up to. */
	float DamageNumberTotal = 0.f;

	/** Seconds since the last amount was added. Drives the settle and the fade. */
	float DamageNumberSinceHit = 0.f;

	/** Seconds the live number has been up, for the scale it appears with. */
	float DamageNumberAge = 0.f;

	/** Where the live number was born, pinned at the first amount so it does not follow the pawn. */
	FVector DamageNumberOrigin = FVector::ZeroVector;

	/** Pops a fresh number in, settles it once the amounts stop, and retires it when the fade ends. */
	void UpdateDamageNumber(float DeltaSeconds);

	/**
	 * Body and name colours, picked by roster position so every screen agrees on which body is which player. Wrapped
	 * by modulo, so a third player reuses the first colour. Empty leaves the body untinted and the name white.
	 */
	UPROPERTY(EditAnywhere, Category = "Readability")
	TArray<FLinearColor> PlayerTintColors;

	/** Vector parameter the body's materials recolour themselves with. The mannequin's own is "Paint Tint". */
	UPROPERTY(EditDefaultsOnly, Category = "Readability")
	FName PlayerTintParameter = TEXT("Paint Tint");

	/** How far above the capsule's top the name hangs. Above the damage number, so the two never sit on each other. */
	UPROPERTY(EditAnywhere, Category = "Readability")
	float NameplateHeightOffset = 75.f;

	/**
	 * Name size as a multiple of the size the label widget authors. The name and the damage number share one widget,
	 * so this is what makes the name the quieter of the two.
	 */
	UPROPERTY(EditAnywhere, Category = "Readability")
	float NameplateScale = 0.6f;

	/**
	 * Tints this player's body and puts their name above them. Retried every Tick until the roster knows which player
	 * this is: a client's remote pawn has no PlayerState on its first frames, and the roster order is what stops the
	 * two bodies swapping colours between screens.
	 */
	void ApplyPlayerIdentity();

	/** Keeps the name over the pawn. A label stays where it was spawned unless it is moved. */
	void UpdateNameplate();

	UPROPERTY(Transient)
	TObjectPtr<UWorldLabelWidget> NameplateLabel;

	/** Set once the tint and the name are up, so the per-frame retry stops looking. */
	bool bIdentityApplied = false;

	/**
	 * Brief flash over the whole body when a hit lands. The overlay pass is used rather than swapping the body's
	 * material, so nothing has to be cached and put back and an interrupted flash cannot leave the wrong one on.
	 */
	void BeginHitFlash();
	void EndHitFlash();

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<UMaterialInterface> HitFlashMaterial;

	/** How long the flash stays on. Short enough to read as an impact, not as a state. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	float HitFlashSeconds = 0.12f;

	FTimerHandle HitFlashTimer;

	/**
	 * The absorb aura, created on demand and retired when the last pool drains. Held here rather than spawned
	 * per cast because a shield outlives the cast.
	 */
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> ShieldAura;

	/** Tint currently pushed to ShieldAura, so an unchanged colour is not written every Tick. */
	FLinearColor LastShieldTint = FLinearColor(0.f, 0.f, 0.f, 0.f);

	/** Element ShieldAura was last painted with, so a recast repaints and an idle Tick does not. */
	EElement LastShieldElement = EElement::None;

	/** Whether the last shield poll saw a live pool, so raising one plays its sound exactly once. */
	bool bShieldWasUp = false;

	/**
	 * One worn component per running status, by template name. Held by name rather than spawned once per tick,
	 * because a looping system restarted every Tick reads as an effect that never stops.
	 */
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UNiagaraComponent>> StatusVfx;

	/** The same, for the ground ring a status draws when it covers a radius. */
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UNiagaraComponent>> StatusRadiusVfx;

	/**
	 * Last health value this machine saw. A hit is a decrease; OnRep_Health also fires for a respawn
	 * refill and for the first replicated value, and neither should spawn an impact effect.
	 */
	float LastKnownHealth = -1.f;

	/** Keeps the shield aura in step with the absorb pools. Absorb is replicated state, not an event. */
	void UpdateShieldAura();

	/**
	 * Wears one effect per running status. Polled from replicated status state for the same reason the shield is:
	 * a status can end by running out of time, and nothing broadcasts that as an event every machine sees.
	 */
	void UpdateStatusVfx();

	/**
	 * The pawn's lowest point: the root is the capsule and a capsule's origin is the middle of the body, so the
	 * ground the pawn stands on is exactly one collision half height below it.
	 */
	FVector ShieldFeetOffset() const;

	/**
	 * Runs the shield-aura check. The pools are replicated but fire no notification when they drain, and a
	 * shield that ends by being used up is exactly the case nothing broadcasts, so it is polled.
	 */
	virtual void Tick(float DeltaSeconds) override;

	/** Binds the death broadcast on the server */
	virtual void BeginPlay() override;

	/**
	 * Retires a label this pawn still owns. A label is added to the viewport with the player controller as its outer,
	 * so it does not go away with the pawn: a number still up when the corpse is destroyed would hold its last pose
	 * for good, because the timeline that fades and removes it is this pawn's own tick.
	 */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/**
	 * Possession lands after BeginPlay on the server and through a replicated property on a client, so this is
	 * the first moment either machine can point its controller at the right view target. Also fires on
	 * unpossess, when there is no controller - the handler tolerates that.
	 */
	virtual void NotifyControllerChanged() override;

	/** Points this machine's controller at the camera this player prefers. Local controllers only. */
	void ApplyPreferredCamera();

	/** Retries until the shared camera actor exists here: it is a separate actor and replicates apart. */
	FTimerHandle CameraApplyTimer;

	/** Replicates the invisibility flag */
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Applies the current invisibility state to the avatar mesh */
	void ApplyInvisibleVisual();

	UFUNCTION()
	void OnRep_Invisible();

	/** Replicated so every client hides the correct avatar, not only the one it owns */
	UPROPERTY(ReplicatedUsing = OnRep_Invisible, BlueprintReadOnly, Category="Ability")
	bool bInvisible = false;

	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

protected:

	void Move(const FInputActionValue& Value);

	void Look(const FInputActionValue& Value);

	/** Ability slot handlers */
	void OnAbilityOffense();
	void OnAbilityDefense();
	void OnAbilityMobility();
	void OnRulePanel();
	void OnRecipeAbility();

	/** Console hook for the recipe ability, so a capture pass can cast without a key press. */
	UFUNCTION(Exec)
	void CastRecipeAbility();

	/**
	 * Asks the server to cast the recipe in Slot. Slots are positional, so the first ability key casts slot 0;
	 * the Offense/Defense/Mobility names on the input actions are legacy, kept so the assets need no rename.
	 */
	void ActivateSlot(int32 Slot);

	/** Server-side death notification */
	UFUNCTION()
	void HandleDeath(AActor* Killer);

public:

	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoMove(float Right, float Forward);

	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoLook(float Yaw, float Pitch);

	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoJumpStart();

	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoJumpEnd();

public:

	FORCEINLINE class USpringArmComponent* GetCameraBoom() const { return CameraBoom; }

	FORCEINLINE class UCameraComponent* GetFollowCamera() const { return FollowCamera; }
};
