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
class UCameraShakeBase;

DECLARE_LOG_CATEGORY_EXTERN(LogTemplateCharacter, Log, All);

/**
 *  A simple player-controllable third person character
 *  Implements a controllable orbiting camera
 */
UCLASS(abstract)
class AWishCraftCharacter : public ACharacter
{
	GENERATED_BODY()

	/** Camera boom positioning the camera behind the character */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	USpringArmComponent* CameraBoom;

	/** Follow camera */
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

	/** Jump Input Action */
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* JumpAction;

	/** Move Input Action */
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* MoveAction;

	/** Look Input Action */
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* LookAction;

	/** Mouse Look Input Action */
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* MouseLookAction;

	/** Offense slot ability input */
	UPROPERTY(EditAnywhere, Category="Input|Abilities")
	UInputAction* AbilityOffenseAction;

	/** Defense slot ability input */
	UPROPERTY(EditAnywhere, Category="Input|Abilities")
	UInputAction* AbilityDefenseAction;

	/** Mobility slot ability input */
	UPROPERTY(EditAnywhere, Category="Input|Abilities")
	UInputAction* AbilityMobilityAction;

	/** Toggles the host rule panel */
	UPROPERTY(EditAnywhere, Category="Input|Abilities")
	UInputAction* RulePanelAction;

	/** Swaps the viewed camera between the shared two-player camera and this character's follow camera */
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* ToggleCameraAction;

public:

	/** Constructor */
	AWishCraftCharacter();	

	/** Health accessor, used by damage and match flow */
	UFUNCTION(BlueprintPure, Category="Health")
	UHealthComponent* GetHealthComponent() const { return HealthComponent; }

	/** Loadout manager on the owning controller, if any */
	UFUNCTION(BlueprintPure, Category="Loadout")
	UAbilityLoadoutManager* GetLoadoutManager() const;

	/**
	 * Swaps the viewed camera between the ASharedCameraManager placed in the level and this character's
	 * own follow camera. This is a per-machine preference: each player picks their own view, so it stays
	 * local and never replicates. Defaults to the shared camera. Also an Exec, so a capture pass can
	 * switch views from the console.
	 */
	UFUNCTION(BlueprintCallable, Exec, Category="Camera")
	void ToggleSharedCamera();

	/** True while the shared framing camera owns the view on THIS machine. Mirrors the local preference. */
	UPROPERTY(BlueprintReadOnly, Category="Camera")
	bool bUsingSharedCamera = true;

	/** Server only: replicates so every machine hides the same avatar. */
	UFUNCTION(BlueprintCallable, Category="Ability")
	void SetInvisible(bool bNewInvisible);

	/** True while the invisibility ability is running, on the server and on every client. */
	UFUNCTION(BlueprintPure, Category="Ability")
	bool IsInvisible() const { return bInvisible; }

	/** Viewer-side hook. The ability components are derived from a loadout that only replicates to its
	 *  owner, so a machine that does not own this character has no ability component to notify. */
	UFUNCTION(BlueprintImplementableEvent, Category="Ability", meta = (DisplayName = "On Ability Effect"))
	void BP_OnAbilityEffect(FName Token, bool bStarting);

	/**
	 * Damage feedback. Bound to the health component's OnHealthChanged, which fires on the server from
	 * ApplyDamage and on every client from OnRep_Health - so the reaction is local to each machine and
	 * needs no extra replication of its own.
	 */
	UFUNCTION()
	void HandleHealthChanged(float NewHealth, float MaxHealth);

protected:

	/** Plays the spawn-in effect on every machine that can see this character. */
	void PlaySpawnFeedback();

	/** Replicates the death dissolve so the other player sees it, not only the server. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastDeathFeedback();

	/** One-shot impact reaction, played on every machine that can see this character. */
	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<UNiagaraSystem> HitEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<USoundBase> HitSound;

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<UNiagaraSystem> DeathEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<USoundBase> DeathSound;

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
	 * The absorb aura, created on demand and retired when the last pool drains. Held here rather than
	 * spawned per cast because a shield outlives the cast and has to survive its own effect ending.
	 */
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> ShieldAura;

	/** Tint currently pushed to ShieldAura, so an unchanged colour is not written every Tick. */
	FLinearColor LastShieldTint = FLinearColor(0.f, 0.f, 0.f, 0.f);

	/**
	 * Element ShieldAura was last painted with, so a recast with another element repaints the whole look and a
	 * Tick that changes nothing does not. Local per machine: it caches what this view has already written.
	 */
	EElement LastShieldElement = EElement::None;

	/**
	 * Last health value this machine saw. A hit is a decrease; OnRep_Health also fires for a respawn
	 * refill and for the first replicated value, and neither should spawn an impact effect.
	 */
	float LastKnownHealth = -1.f;

	/** Keeps the shield aura in step with the absorb pools. Absorb is replicated state, not an event. */
	void UpdateShieldAura();

	/**
	 * The cosmetics row's shield offset, re-based onto this character's lowest point.
	 *
	 * The root is the capsule, whose origin is the middle of the body, so an offset taken straight from the
	 * row would hang the shell half a capsule too high. Dropping it by the collision half height puts zero
	 * exactly on the ground the pawn stands on, which is where a system authored with no offset of its own
	 * expects to be placed.
	 */
	FVector ShieldFeetOffset(const FVector& CosmeticsOffset) const;

	/**
	 * Runs the shield-aura check. The pools are replicated but fire no notification when they drain, and
	 * a shield that ends by being used up is exactly the case nothing broadcasts, so it is polled.
	 */
	virtual void Tick(float DeltaSeconds) override;

	/** Binds the death broadcast on the server */
	virtual void BeginPlay() override;

	/**
	 * Possession lands after a pawn's BeginPlay on the server, and through a replicated property on a
	 * client, so this is the first moment either machine can point its own controller at the right
	 * view target. Fires again on unpossess, when there is no controller - the handler tolerates that.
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

	/** Initialize input action bindings */
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

protected:

	/** Called for movement input */
	void Move(const FInputActionValue& Value);

	/** Called for looking input */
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
	 * Asks the server to cast the recipe in Slot. Slots are positional, so the first ability key casts
	 * slot 0. The Offense/Defense/Mobility names on the input actions are what those keys used to mean;
	 * they are kept only so the existing InputAction assets do not have to be renamed.
	 */
	void ActivateSlot(int32 Slot);

	/** Server-side death notification */
	UFUNCTION()
	void HandleDeath(AActor* Killer);

public:

	/** Handles move inputs from either controls or UI interfaces */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoMove(float Right, float Forward);

	/** Handles look inputs from either controls or UI interfaces */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoLook(float Yaw, float Pitch);

	/** Handles jump pressed inputs from either controls or UI interfaces */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoJumpStart();

	/** Handles jump pressed inputs from either controls or UI interfaces */
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoJumpEnd();

public:

	/** Returns CameraBoom subobject **/
	FORCEINLINE class USpringArmComponent* GetCameraBoom() const { return CameraBoom; }

	/** Returns FollowCamera subobject **/
	FORCEINLINE class UCameraComponent* GetFollowCamera() const { return FollowCamera; }
};
