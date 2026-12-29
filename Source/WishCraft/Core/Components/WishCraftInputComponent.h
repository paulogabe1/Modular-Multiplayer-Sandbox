// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "WishCraftInputComponent.generated.h"

class UInputAction;
class UInputComponent;
class UAbilityLoadoutManager;
class USwordCombatComponent;
struct FInputActionValue;

/**
 * The pawn's input routing: binds the Enhanced Input actions and forwards them to the locomotion,
 * camera and ability components. The pawn only calls BindInput from SetupPlayerInputComponent.
 */
UCLASS(ClassGroup = (Input), meta = (BlueprintSpawnableComponent))
class UWishCraftInputComponent : public UActorComponent
{
	GENERATED_BODY()
	friend class AWishCraftCharacter;

public:
	UWishCraftInputComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/**
	 * Binds every action on PlayerInputComponent. The CMC pawn calls this from SetupPlayerInputComponent; on a
	 * Blueprint pawn, which has no C++ hook for that, the component finds the pawn's input component itself.
	 */
	void BindInput(UInputComponent* PlayerInputComponent);

	/** Routes a slot press to the owning player's loadout manager, which sends it to the server. */
	UFUNCTION(BlueprintCallable, Category = "Ability")
	void ActivateSlot(int32 Slot);

protected:
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UInputAction> JumpAction;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UInputAction> MouseLookAction;

	UPROPERTY(EditAnywhere, Category = "Input|Abilities")
	TObjectPtr<UInputAction> AbilityOffenseAction;

	UPROPERTY(EditAnywhere, Category = "Input|Abilities")
	TObjectPtr<UInputAction> AbilityDefenseAction;

	UPROPERTY(EditAnywhere, Category = "Input|Abilities")
	TObjectPtr<UInputAction> AbilityMobilityAction;

	/** Toggles the host rule panel */
	UPROPERTY(EditAnywhere, Category = "Input|Abilities")
	TObjectPtr<UInputAction> RulePanelAction;

	/** Swaps the viewed camera between the shared two-player camera and this character's follow camera */
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<UInputAction> ToggleCameraAction;

	void OnMove(const FInputActionValue& Value);
	void OnLook(const FInputActionValue& Value);

	void OnJumpStarted();
	void OnJumpCompleted();

	void OnAbilityOffense();
	void OnAbilityDefense();
	void OnAbilityMobility();
	void OnRulePanel();
	void OnRecipeAbility();
	void OnToggleCamera();

	void OnCombatAttack();
	void OnCombatGuardStarted();
	void OnCombatGuardCompleted();
	void OnCombatDodge();
	void OnCombatGunFire();

	UAbilityLoadoutManager* GetLoadoutManager() const;
	USwordCombatComponent* GetSwordCombat() const;

	/** Binds the pawn's current input component once it exists (it is created when a player controller possesses). */
	void TryBindPawnInput();

	/** The input component BindInput last bound to, so a new possession's component is bound again. */
	TWeakObjectPtr<UInputComponent> BoundInput;
};
