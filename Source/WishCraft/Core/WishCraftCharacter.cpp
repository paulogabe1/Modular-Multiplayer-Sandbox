// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/WishCraftCharacter.h"

#include "Abilities/AbilityLoadoutManager.h"
#include "Abilities/RecipeAbilityComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Core/Components/WishCraftCMCAdapterComponent.h"
#include "Core/Components/WishCraftCameraComponent.h"
#include "Core/Components/WishCraftCastAnimationComponent.h"
#include "Core/Components/WishCraftCombatFeedbackComponent.h"
#include "Core/Components/WishCraftDamageNumberComponent.h"
#include "Core/Components/WishCraftDeathComponent.h"
#include "Core/Components/WishCraftIdentityComponent.h"
#include "Core/Components/WishCraftInputComponent.h"
#include "Core/Components/WishCraftLocomotionComponent.h"
#include "Core/Components/WishCraftStatusVfxComponent.h"
#include "Core/WishCraftPlayerController.h"
#include "Effects/StatusEffectComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputActionValue.h"
#include "Match/HealthComponent.h"

// The module's log category; this is its only definition.
DEFINE_LOG_CATEGORY(LogSandbox);

AWishCraftCharacter::AWishCraftCharacter()
{
	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.0f);

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	GetCharacterMovement()->bOrientRotationToMovement = true;
	GetCharacterMovement()->RotationRate = FRotator(0.0f, 500.0f, 0.0f);

	GetCharacterMovement()->JumpZVelocity = 500.f;
	GetCharacterMovement()->AirControl = 0.35f;
	GetCharacterMovement()->MaxWalkSpeed = 500.f;
	GetCharacterMovement()->MinAnalogWalkSpeed = 20.f;
	GetCharacterMovement()->BrakingDecelerationWalking = 2000.f;
	GetCharacterMovement()->BrakingDecelerationFalling = 1500.0f;

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 400.0f;
	CameraBoom->bUsePawnControlRotation = true;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	// On the character so projectiles and the match flow share one source of truth.
	HealthComponent = CreateDefaultSubobject<UHealthComponent>(TEXT("HealthComponent"));

	// Additive: the token components belong to the loadout manager and are untouched by these.
	StatusEffects = CreateDefaultSubobject<UStatusEffectComponent>(TEXT("StatusEffects"));
	RecipeAbility = CreateDefaultSubobject<URecipeAbilityComponent>(TEXT("RecipeAbility"));

	// The shared suite. Swap the pawn class and these come along unchanged; only Locomotion differs.
	CameraMode = CreateDefaultSubobject<UWishCraftCameraComponent>(TEXT("CameraMode"));
	Identity = CreateDefaultSubobject<UWishCraftIdentityComponent>(TEXT("Identity"));
	Input = CreateDefaultSubobject<UWishCraftInputComponent>(TEXT("Input"));
	Locomotion = CreateDefaultSubobject<UWishCraftCMCAdapterComponent>(TEXT("Locomotion"));
	CombatFeedback = CreateDefaultSubobject<UWishCraftCombatFeedbackComponent>(TEXT("CombatFeedback"));
	DamageNumbers = CreateDefaultSubobject<UWishCraftDamageNumberComponent>(TEXT("DamageNumbers"));
	DeathComponent = CreateDefaultSubobject<UWishCraftDeathComponent>(TEXT("DeathComponent"));
	CastAnimations = CreateDefaultSubobject<UWishCraftCastAnimationComponent>(TEXT("CastAnimations"));
	StatusVfx = CreateDefaultSubobject<UWishCraftStatusVfxComponent>(TEXT("StatusVfx"));

	// Two hues nothing else in the match uses: the elements run fire-orange through ice-cyan and the damage number
	// runs gold into red, so violet and lime name a player without being read as either.
	PlayerTintColors.Add(FLinearColor(0.62f, 0.20f, 1.f, 1.f));
	PlayerTintColors.Add(FLinearColor(0.45f, 1.f, 0.20f, 1.f));
}

void AWishCraftCharacter::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	// The values the Blueprint was authored against live on the pawn for now; hand each to the component that
	// owns that behaviour. The block disappears once the Blueprint defaults point at the components directly.
	if (Identity)
	{
		Identity->PlayerTintParameter = PlayerTintParameter;
		Identity->PlayerTintColors = PlayerTintColors;
	}

	if (Input)
	{
		Input->JumpAction = JumpAction;
		Input->MoveAction = MoveAction;
		Input->LookAction = LookAction;
		Input->MouseLookAction = MouseLookAction;
		Input->AbilityOffenseAction = AbilityOffenseAction;
		Input->AbilityDefenseAction = AbilityDefenseAction;
		Input->AbilityMobilityAction = AbilityMobilityAction;
		Input->RulePanelAction = RulePanelAction;
		Input->ToggleCameraAction = ToggleCameraAction;
	}

	if (CombatFeedback)
	{
		CombatFeedback->HitEffect = HitEffect;
		CombatFeedback->HitSound = HitSound;
		CombatFeedback->SpawnEffect = SpawnEffect;
		CombatFeedback->SpawnSound = SpawnSound;
		CombatFeedback->ImpactShakeClass = ImpactShakeClass;
		CombatFeedback->HitShakeScale = HitShakeScale;
		CombatFeedback->HitReactionAnimations = HitReactionAnimations;
		CombatFeedback->HitReactionSlot = HitReactionSlot;
		CombatFeedback->HitFlashMaterial = HitFlashMaterial;
		CombatFeedback->HitFlashSeconds = HitFlashSeconds;
	}

	if (DeathComponent)
	{
		DeathComponent->DeathEffect = DeathEffect;
		DeathComponent->DeathSound = DeathSound;
		DeathComponent->DeathAnimations = DeathAnimations;
		DeathComponent->DeathRagdollLeadTime = DeathRagdollLeadTime;
	}

	if (CastAnimations)
	{
		CastAnimations->ProjectileCastAnimation = ProjectileCastAnimation;
		CastAnimations->SelfCastAnimation = SelfCastAnimation;
		CastAnimations->CastSlot = CastSlot;
	}

	if (DamageNumbers)
	{
		DamageNumbers->DamageNumberColor = DamageNumberColor;
		DamageNumbers->DamageNumberHeavyColor = DamageNumberHeavyColor;
		DamageNumbers->DamageNumberHeavyAmount = DamageNumberHeavyAmount;
		DamageNumbers->DamageNumberHeightOffset = DamageNumberHeightOffset;
		DamageNumbers->DamageNumberLabelClass = DamageNumberLabelClass;
		DamageNumbers->DamageNumberAppearScale = DamageNumberAppearScale;
		DamageNumbers->DamageNumberAppearSeconds = DamageNumberAppearSeconds;
		DamageNumbers->DamageNumberSettleDelay = DamageNumberSettleDelay;
		DamageNumbers->DamageNumberSettleSeconds = DamageNumberSettleSeconds;
		DamageNumbers->DamageNumberSettleScale = DamageNumberSettleScale;
		DamageNumbers->DamageNumberSettleTilt = DamageNumberSettleTilt;
		DamageNumbers->DamageNumberLifetime = DamageNumberLifetime;
		DamageNumbers->DamageNumberFadeSeconds = DamageNumberFadeSeconds;
	}
}

void AWishCraftCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	if (Input)
	{
		Input->BindInput(PlayerInputComponent);
	}
}

void AWishCraftCharacter::NotifyControllerChanged()
{
	Super::NotifyControllerChanged();

	// The one hook that fires after possession on both machines: PossessedBy on the server (after
	// BeginPlay, when no controller exists yet) and OnRep_Controller on a client. Also fires on
	// unpossess, which the camera component tolerates.
	if (CameraMode)
	{
		CameraMode->HandleControllerChanged();
	}
}

void AWishCraftCharacter::ToggleSharedCamera()
{
	if (CameraMode)
	{
		CameraMode->ToggleSharedCamera();
	}
}

void AWishCraftCharacter::RefreshCamera()
{
	if (CameraMode)
	{
		CameraMode->RefreshCamera();
	}
}

void AWishCraftCharacter::SetInvisible(bool bNewInvisible)
{
	if (Identity)
	{
		Identity->SetInvisible(bNewInvisible);
	}
}

bool AWishCraftCharacter::IsInvisible() const
{
	return Identity && Identity->IsInvisible();
}

void AWishCraftCharacter::PlayCastAnimation(EDelivery Delivery, EElement Element)
{
	if (CastAnimations)
	{
		CastAnimations->PlayCastAnimation(Delivery, Element);
	}
}

FLinearColor AWishCraftCharacter::GetPlayerTint() const
{
	return Identity ? Identity->GetPlayerTint() : FLinearColor::White;
}

UAbilityLoadoutManager* AWishCraftCharacter::GetLoadoutManager() const
{
	if (const AWishCraftPlayerController* OwningController = Cast<AWishCraftPlayerController>(GetController()))
	{
		return OwningController->GetLoadoutManager();
	}

	return nullptr;
}

void AWishCraftCharacter::CastRecipeAbility()
{
	// Same path as the key, so a capture pass proves the real chain rather than a test-only shortcut.
	if (Input)
	{
		Input->ActivateSlot(0);
	}
}

void AWishCraftCharacter::DoMove(float Right, float Forward)
{
	if (Locomotion)
	{
		Locomotion->Move(Right, Forward);
	}
}

void AWishCraftCharacter::DoLook(float Yaw, float Pitch)
{
	if (Locomotion)
	{
		Locomotion->Look(Yaw, Pitch);
	}
}

void AWishCraftCharacter::DoJumpStart()
{
	if (Locomotion)
	{
		Locomotion->JumpStart();
	}
}

void AWishCraftCharacter::DoJumpEnd()
{
	if (Locomotion)
	{
		Locomotion->JumpEnd();
	}
}
