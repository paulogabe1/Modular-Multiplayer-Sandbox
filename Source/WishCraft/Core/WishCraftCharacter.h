// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Logging/LogMacros.h"
#include "Abilities/RecipeTypes.h"
#include "Core/WishCraftAnimationPlayback.h"
#include "WishCraftCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UInputAction;
class UHealthComponent;
class UAbilityLoadoutManager;
class UStatusEffectComponent;
class URecipeAbilityComponent;
class UMaterialInterface;
class UCameraShakeBase;
class UAnimSequence;
class UWorldLabelWidget;
class UNiagaraSystem;
class USoundBase;
class UWishCraftCameraComponent;
class UWishCraftIdentityComponent;
class UWishCraftInputComponent;
class UWishCraftLocomotionComponent;
class UWishCraftCombatFeedbackComponent;
class UWishCraftDamageNumberComponent;
class UWishCraftDeathComponent;
class UWishCraftCastAnimationComponent;
class UWishCraftStatusVfxComponent;

DECLARE_LOG_CATEGORY_EXTERN(LogTemplateCharacter, Log, All);

/**
 * Player-controllable third-person pawn: the thin shell around the shared component suite.
 *
 * The pawn owns the capsule, mesh, camera boom and its CharacterMovementComponent, and forwards input
 * and legacy Blueprint hooks to the components. Gameplay systems live in the components so the same
 * suite can sit on a Mover pawn without rewriting them.
 */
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

	/** Shared-camera / follow-camera view policy */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UWishCraftCameraComponent> CameraMode;

	/** Player colour, invisibility and visibility status hiding */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UWishCraftIdentityComponent> Identity;

	/** Enhanced Input binding and routing */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UWishCraftInputComponent> Input;

	/** The movement adapter: CharacterMovement today, Mover on the Mover pawn */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UWishCraftLocomotionComponent> Locomotion;

	/** Hit, spawn and delivery-impact feedback, flinch playback */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UWishCraftCombatFeedbackComponent> CombatFeedback;

	/** Floating damage total above the pawn */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UWishCraftDamageNumberComponent> DamageNumbers;

	/** Death clip, ragdoll and the server-side death notification */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UWishCraftDeathComponent> DeathComponent;

	/** Cast clips, cast sounds and the facing hold */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UWishCraftCastAnimationComponent> CastAnimations;

	/** Shield aura and worn status effects */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UWishCraftStatusVfxComponent> StatusVfx;

protected:

	/*
	 * Legacy configuration block.
	 *
	 * These mirror the properties the Blueprint's defaults were authored against. PostInitializeComponents copies
	 * them onto the components that now own the behaviour. Once the Blueprint defaults are migrated to the
	 * component templates this block goes away.
	 */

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

	/** One-shot impact reaction, played on every machine that can see this character. */
	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<UNiagaraSystem> HitEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<USoundBase> HitSound;

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<UNiagaraSystem> DeathEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<USoundBase> DeathSound;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	TArray<TObjectPtr<UAnimSequence>> DeathAnimations;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DeathRagdollLeadTime = 0.25f;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	TArray<FWishCraftAnimationPlayback> HitReactionAnimations;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	FName HitReactionSlot = TEXT("DefaultSlot");

	UPROPERTY(EditAnywhere, Category = "Feedback")
	FWishCraftAnimationPlayback ProjectileCastAnimation;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	FWishCraftAnimationPlayback SelfCastAnimation;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	FName CastSlot = TEXT("UpperBody");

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

	UPROPERTY(EditAnywhere, Category = "Feedback")
	FLinearColor DamageNumberColor = FLinearColor(1.f, 0.82f, 0.3f, 1.f);

	UPROPERTY(EditAnywhere, Category = "Feedback")
	FLinearColor DamageNumberHeavyColor = FLinearColor(0.85f, 0.05f, 0.02f, 1.f);

	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberHeavyAmount = 40.f;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberHeightOffset = 30.f;

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TSubclassOf<UWorldLabelWidget> DamageNumberLabelClass;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberAppearScale = 0.65f;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberAppearSeconds = 0.12f;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberSettleDelay = 0.5f;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberSettleSeconds = 0.25f;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberSettleScale = 1.15f;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberSettleTilt = 15.f;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberLifetime = 2.f;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	float DamageNumberFadeSeconds = 0.2f;

	/** Vector parameter the body's materials recolour themselves with. The mannequin's own is "Paint Tint". */
	UPROPERTY(EditDefaultsOnly, Category = "Readability")
	FName PlayerTintParameter = TEXT("Paint Tint");

	UPROPERTY(EditAnywhere, Category = "Readability")
	TArray<FLinearColor> PlayerTintColors;

	UPROPERTY(EditDefaultsOnly, Category = "Feedback")
	TObjectPtr<UMaterialInterface> HitFlashMaterial;

	UPROPERTY(EditAnywhere, Category = "Feedback")
	float HitFlashSeconds = 0.12f;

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
	 * A per-machine preference, so it stays local and never replicates. Also an Exec, so a capture pass can
	 * switch views from the console.
	 */
	UFUNCTION(BlueprintCallable, Exec, Category="Camera")
	void ToggleSharedCamera();

	/** Re-points this machine's view after something outside the pawn changed which camera is allowed (the roster). */
	void RefreshCamera();

	/** Kept in step by the camera component for existing Blueprint references. */
	UPROPERTY(BlueprintReadOnly, Category="Camera")
	bool bUsingSharedCamera = true;

	/** Server only: replicates so every machine hides the same avatar. */
	UFUNCTION(BlueprintCallable, Category="Ability")
	void SetInvisible(bool bNewInvisible);

	/** True while the invisibility ability is running, on the server and on every client. */
	UFUNCTION(BlueprintPure, Category="Ability")
	bool IsInvisible() const;

	/** Plays this machine's copy of a cast clip through the AnimBP's upper-body slot. */
	void PlayCastAnimation(EDelivery Delivery, EElement Element = EElement::None);

	/** Viewer-side hook. The ability components are derived from a loadout that only replicates to its
	 *  owner, so a machine that does not own this character has no ability component to notify. */
	UFUNCTION(BlueprintImplementableEvent, Category="Ability", meta = (DisplayName = "On Ability Effect"))
	void BP_OnAbilityEffect(FName Token, bool bStarting);

	/** This player's body colour, by roster position: what the body is painted with and the score card draws. */
	UFUNCTION(BlueprintPure, Category = "Readability")
	FLinearColor GetPlayerTint() const;

protected:

	virtual void PostInitializeComponents() override;
	virtual void NotifyControllerChanged() override;
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

	/** Console hook for the recipe ability, so a capture pass can cast without a key press. */
	UFUNCTION(Exec)
	void CastRecipeAbility();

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
