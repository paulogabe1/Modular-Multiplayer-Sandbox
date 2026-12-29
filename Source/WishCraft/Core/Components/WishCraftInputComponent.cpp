// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/Components/WishCraftInputComponent.h"

#include "Abilities/AbilityLoadoutManager.h"
#include "Abilities/RecipeAbilityComponent.h"
#include "Core/Components/WishCraftCameraComponent.h"
#include "Core/Components/WishCraftLocomotionComponent.h"
#include "Core/WishCraft.h"
#include "Core/WishCraftPlayerController.h"
#include "Combat/SwordCombatComponent.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/Pawn.h"
#include "InputActionValue.h"
#include "InputCoreTypes.h"

UWishCraftInputComponent::UWishCraftInputComponent()
{
	// Ticks so a Blueprint pawn's input component, which is created on possession rather than in a C++ override,
	// is found and bound without the pawn having to call anything.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
}

void UWishCraftInputComponent::BeginPlay()
{
	Super::BeginPlay();

	TryBindPawnInput();
}

void UWishCraftInputComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	TryBindPawnInput();
}

void UWishCraftInputComponent::TryBindPawnInput()
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	UInputComponent* PawnInput = Pawn ? Pawn->InputComponent : nullptr;
	if (PawnInput && PawnInput != BoundInput.Get())
	{
		BindInput(PawnInput);
	}
}

void UWishCraftInputComponent::BindInput(UInputComponent* PlayerInputComponent)
{
	AActor* Owner = GetOwner();
	if (!Owner || !PlayerInputComponent)
	{
		return;
	}

	BoundInput = PlayerInputComponent;

	// Raw key on purpose: no InputAction or mapping context needed, so the recipe path leaves the token
	// input assets alone.
	if (Owner->FindComponentByClass<URecipeAbilityComponent>())
	{
		PlayerInputComponent->BindKey(EKeys::R, IE_Pressed, this, &UWishCraftInputComponent::OnRecipeAbility);
	}

	// Sword combat: raw keys on purpose, matching the recipe key above, so no input assets are needed.
	// LMB attack, RMB guard (parry on the press, block while held), Q dodge, F gun.
	if (Owner->FindComponentByClass<USwordCombatComponent>())
	{
		PlayerInputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &UWishCraftInputComponent::OnCombatAttack);
		PlayerInputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &UWishCraftInputComponent::OnCombatGuardStarted);
		PlayerInputComponent->BindKey(EKeys::RightMouseButton, IE_Released, this, &UWishCraftInputComponent::OnCombatGuardCompleted);
		PlayerInputComponent->BindKey(EKeys::Q, IE_Pressed, this, &UWishCraftInputComponent::OnCombatDodge);
		PlayerInputComponent->BindKey(EKeys::F, IE_Pressed, this, &UWishCraftInputComponent::OnCombatGunFire);
	}

	if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		if (JumpAction)
		{
			EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Started, this, &UWishCraftInputComponent::OnJumpStarted);
			EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Completed, this, &UWishCraftInputComponent::OnJumpCompleted);
		}

		if (MoveAction)
		{
			EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &UWishCraftInputComponent::OnMove);
		}

		if (MouseLookAction)
		{
			EnhancedInputComponent->BindAction(MouseLookAction, ETriggerEvent::Triggered, this, &UWishCraftInputComponent::OnLook);
		}

		if (LookAction)
		{
			EnhancedInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &UWishCraftInputComponent::OnLook);
		}

		// Guarded: these assets are assigned on the character Blueprint.
		if (AbilityOffenseAction)
		{
			EnhancedInputComponent->BindAction(AbilityOffenseAction, ETriggerEvent::Started, this, &UWishCraftInputComponent::OnAbilityOffense);
		}

		if (AbilityDefenseAction)
		{
			EnhancedInputComponent->BindAction(AbilityDefenseAction, ETriggerEvent::Started, this, &UWishCraftInputComponent::OnAbilityDefense);
		}

		if (AbilityMobilityAction)
		{
			EnhancedInputComponent->BindAction(AbilityMobilityAction, ETriggerEvent::Started, this, &UWishCraftInputComponent::OnAbilityMobility);
		}

		if (RulePanelAction)
		{
			EnhancedInputComponent->BindAction(RulePanelAction, ETriggerEvent::Started, this, &UWishCraftInputComponent::OnRulePanel);
		}

		if (ToggleCameraAction)
		{
			EnhancedInputComponent->BindAction(ToggleCameraAction, ETriggerEvent::Started, this, &UWishCraftInputComponent::OnToggleCamera);
		}
	}
	else
	{
		UE_LOG(LogWishCraft, Error, TEXT("'%s' Failed to find an Enhanced Input component! This template is built to use the Enhanced Input system. If you intend to use the legacy system, then you will need to update this C++ file."), *GetNameSafe(Owner));
	}
}

UAbilityLoadoutManager* UWishCraftInputComponent::GetLoadoutManager() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const AWishCraftPlayerController* OwningController = Pawn ? Cast<AWishCraftPlayerController>(Pawn->GetController()) : nullptr;
	return OwningController ? OwningController->GetLoadoutManager() : nullptr;
}

USwordCombatComponent* UWishCraftInputComponent::GetSwordCombat() const
{
	AActor* Owner = GetOwner();
	return Owner ? Owner->FindComponentByClass<USwordCombatComponent>() : nullptr;
}

void UWishCraftInputComponent::OnCombatAttack()
{
	if (USwordCombatComponent* Combat = GetSwordCombat())
	{
		Combat->RequestAttack();
	}
}

void UWishCraftInputComponent::OnCombatGuardStarted()
{
	if (USwordCombatComponent* Combat = GetSwordCombat())
	{
		Combat->SetGuardHeld(true);
	}
}

void UWishCraftInputComponent::OnCombatGuardCompleted()
{
	if (USwordCombatComponent* Combat = GetSwordCombat())
	{
		Combat->SetGuardHeld(false);
	}
}

void UWishCraftInputComponent::OnCombatDodge()
{
	if (USwordCombatComponent* Combat = GetSwordCombat())
	{
		// Zero direction: dodge away from the opponent, or backwards when there is none.
		Combat->RequestDodge(FVector::ZeroVector);
	}
}

void UWishCraftInputComponent::OnCombatGunFire()
{
	if (USwordCombatComponent* Combat = GetSwordCombat())
	{
		Combat->RequestGunFire();
	}
}

void UWishCraftInputComponent::ActivateSlot(int32 Slot)
{
	// Input arrives on the owning client; the loadout manager routes the request to the server.
	if (UAbilityLoadoutManager* Manager = GetLoadoutManager())
	{
		Manager->RequestActivateSlot(Slot);
	}
}

void UWishCraftInputComponent::OnMove(const FInputActionValue& Value)
{
	const FVector2D MovementVector = Value.Get<FVector2D>();
	if (UWishCraftLocomotionComponent* Locomotion = UWishCraftLocomotionComponent::Find(GetOwner()))
	{
		Locomotion->Move(MovementVector.X, MovementVector.Y);
	}
}

void UWishCraftInputComponent::OnLook(const FInputActionValue& Value)
{
	const FVector2D LookAxisVector = Value.Get<FVector2D>();
	if (UWishCraftLocomotionComponent* Locomotion = UWishCraftLocomotionComponent::Find(GetOwner()))
	{
		Locomotion->Look(LookAxisVector.X, LookAxisVector.Y);
	}
}

void UWishCraftInputComponent::OnJumpStarted()
{
	if (UWishCraftLocomotionComponent* Locomotion = UWishCraftLocomotionComponent::Find(GetOwner()))
	{
		Locomotion->JumpStart();
	}
}

void UWishCraftInputComponent::OnJumpCompleted()
{
	if (UWishCraftLocomotionComponent* Locomotion = UWishCraftLocomotionComponent::Find(GetOwner()))
	{
		Locomotion->JumpEnd();
	}
}

void UWishCraftInputComponent::OnAbilityOffense()
{
	ActivateSlot(0);
}

void UWishCraftInputComponent::OnAbilityDefense()
{
	ActivateSlot(1);
}

void UWishCraftInputComponent::OnAbilityMobility()
{
	ActivateSlot(2);
}

void UWishCraftInputComponent::OnRecipeAbility()
{
	// The R key casts the first slot, so a capture pass has a single-key hook for the whole chain.
	ActivateSlot(0);
}

void UWishCraftInputComponent::OnRulePanel()
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (AWishCraftPlayerController* OwningController = Pawn ? Cast<AWishCraftPlayerController>(Pawn->GetController()) : nullptr)
	{
		OwningController->ToggleRuleWidget();
	}
}

void UWishCraftInputComponent::OnToggleCamera()
{
	AActor* Owner = GetOwner();
	if (UWishCraftCameraComponent* Camera = Owner ? Owner->FindComponentByClass<UWishCraftCameraComponent>() : nullptr)
	{
		Camera->ToggleSharedCamera();
	}
}
