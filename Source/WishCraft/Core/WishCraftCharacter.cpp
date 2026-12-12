// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/WishCraftCharacter.h"
#include "Engine/LocalPlayer.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/Controller.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputActionValue.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Match/HealthComponent.h"
#include "Abilities/AbilityLoadoutManager.h"
#include "Core/WishCraftPlayerController.h"
#include "Core/WishCraftGameMode.h"
#include "Core/WishCraft.h"
#include "Core/WishCraftGameState.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimInstance.h"
#include "Net/UnrealNetwork.h"
#include "Abilities/RecipeAbilityComponent.h"

// The module's log category; this is its only definition.
DEFINE_LOG_CATEGORY(LogSandbox);
#include "Effects/StatusEffectComponent.h"
#include "Data/RecipeCosmeticsDataAsset.h"
#include "Core/RecipeSettings.h"
#include "InputCoreTypes.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "Data/RecipeDefinitions.h"
#include "Data/RulesetDataAsset.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundBase.h"
#include "Camera/CameraShakeBase.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "SharedCameraManager.h"
#include "Animation/AnimSequence.h"
#include "UI/WorldLabelWidget.h"
#include "Core/RecipeSettings.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/PlayerState.h"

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

	// Two hues nothing else in the match uses: the elements run fire-orange through ice-cyan and the damage number
	// runs gold into red, so violet and lime name a player without being read as either.
	PlayerTintColors.Add(FLinearColor(0.62f, 0.20f, 1.f, 1.f));
	PlayerTintColors.Add(FLinearColor(0.45f, 1.f, 0.20f, 1.f));

	// Hit, death, spawn and impact feedback are all authored on the character Blueprint, this one included.
}

void AWishCraftCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AWishCraftCharacter, bInvisible);
}

void AWishCraftCharacter::SetInvisible(bool bNewInvisible)
{
	// Server-authoritative; every client mirrors it through OnRep_Invisible.
	if (!HasAuthority() || bInvisible == bNewInvisible)
	{
		return;
	}

	bInvisible = bNewInvisible;
	ApplyInvisibleVisual();
}

void AWishCraftCharacter::OnRep_Invisible()
{
	ApplyInvisibleVisual();
}

void AWishCraftCharacter::ApplyInvisibleVisual()
{
	if (USkeletalMeshComponent* CharacterMesh = GetMesh())
	{
		CharacterMesh->SetVisibility(!bInvisible, true);
		UE_LOG(LogSandbox, Log, TEXT("Invisibility %s for %s"), bInvisible ? TEXT("on") : TEXT("off"), *GetNameSafe(this));
	}
}

void AWishCraftCharacter::BeginPlay()
{
	Super::BeginPlay();

	// OnDeath fires on the server only (ApplyDamage is server-only). OnHealthChanged fires on the server
	// from ApplyDamage and on every client from OnRep_Health, which is what makes damage feedback
	// visible to the player who took it.
	if (HealthComponent)
	{
		// Seeded on every machine. Left at the sentinel a client would swallow its first replicated hit as
		// if it were a baseline, losing that hit's own sound, flash and shake; the flinch would still show,
		// because that one arrives as a multicast.
		LastKnownHealth = HealthComponent->GetHealth();

		HealthComponent->OnDeath.AddDynamic(this, &AWishCraftCharacter::HandleDeath);
		HealthComponent->OnHealthChanged.AddDynamic(this, &AWishCraftCharacter::HandleHealthChanged);
	}

	PlaySpawnFeedback();
}

void AWishCraftCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);

	// A label lives in the viewport, outered to the player controller rather than to this pawn, so nothing about the
	// pawn going away takes it with it. The timeline that fades the number and then removes it is this pawn's own
	// tick, so a number still up when the corpse is destroyed would hold its last pose on screen for good. The corpse
	// is replaced two seconds after death, which lands mid-fade, so this is the case that actually happens.
	if (DamageNumberLabel)
	{
		DamageNumberLabel->RemoveFromParent();
		DamageNumberLabel = nullptr;
	}

	// Same reason as the number, and the name would otherwise outlive the body it names.
	if (NameplateLabel)
	{
		NameplateLabel->RemoveFromParent();
		NameplateLabel = nullptr;
	}

	DamageNumberTotal = 0.f;
}

void AWishCraftCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	// Raw key on purpose: no InputAction or mapping context needed, so the recipe path leaves the token
	// input assets alone.
	if (PlayerInputComponent && RecipeAbility)
	{
		PlayerInputComponent->BindKey(EKeys::R, IE_Pressed, this, &AWishCraftCharacter::OnRecipeAbility);
	}

	if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent)) {
		
		EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Started, this, &ACharacter::Jump);
		EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Completed, this, &ACharacter::StopJumping);

		EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AWishCraftCharacter::Move);
		EnhancedInputComponent->BindAction(MouseLookAction, ETriggerEvent::Triggered, this, &AWishCraftCharacter::Look);

		EnhancedInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &AWishCraftCharacter::Look);

		// Guarded: these assets are assigned on the character Blueprint.
		if (AbilityOffenseAction)
		{
			EnhancedInputComponent->BindAction(AbilityOffenseAction, ETriggerEvent::Started, this, &AWishCraftCharacter::OnAbilityOffense);
		}

		if (AbilityDefenseAction)
		{
			EnhancedInputComponent->BindAction(AbilityDefenseAction, ETriggerEvent::Started, this, &AWishCraftCharacter::OnAbilityDefense);
		}

		if (AbilityMobilityAction)
		{
			EnhancedInputComponent->BindAction(AbilityMobilityAction, ETriggerEvent::Started, this, &AWishCraftCharacter::OnAbilityMobility);
		}

		if (RulePanelAction)
		{
			EnhancedInputComponent->BindAction(RulePanelAction, ETriggerEvent::Started, this, &AWishCraftCharacter::OnRulePanel);
		}

		if (ToggleCameraAction)
		{
			EnhancedInputComponent->BindAction(ToggleCameraAction, ETriggerEvent::Started, this, &AWishCraftCharacter::ToggleSharedCamera);
		}
	}
	else
	{
		UE_LOG(LogWishCraft, Error, TEXT("'%s' Failed to find an Enhanced Input component! This template is built to use the Enhanced Input system. If you intend to use the legacy system, then you will need to update this C++ file."), *GetNameSafe(this));
	}
}

/** Per-machine view choice, stored on this machine's PlayerController so it never affects the host. */
void AWishCraftCharacter::ToggleSharedCamera()
{
	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (!PlayerController || !PlayerController->IsLocalController())
	{
		return;
	}

	// Read the live view target, not the stored flag: the flag says what was asked for.
	ASharedCameraManager* SharedCamera = Cast<ASharedCameraManager>(
		UGameplayStatics::GetActorOfClass(this, ASharedCameraManager::StaticClass()));

	const bool bIsSharedNow = SharedCamera && PlayerController->GetViewTarget() == SharedCamera;
	const bool bWantsShared = !bIsSharedNow && SharedCamera != nullptr;

	// The controller outlives the pawn, so the choice belongs there.
	if (AWishCraftPlayerController* WishController = Cast<AWishCraftPlayerController>(PlayerController))
	{
		WishController->bPrefersSharedCamera = bWantsShared;

		// The server resolves aim from this choice, and a client's local edit never arrives by itself.
		WishController->ServerSetPrefersSharedCamera(bWantsShared);
	}

	bUsingSharedCamera = bWantsShared;
	ApplyPreferredCamera();
}

void AWishCraftCharacter::ApplyPreferredCamera()
{
	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (!PlayerController || !PlayerController->IsLocalController())
	{
		// Not this machine's screen, or between pawns: nothing to aim, so stop retrying.
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(CameraApplyTimer);
		}
		return;
	}

	bool bWantsShared = bUsingSharedCamera;
	if (const AWishCraftPlayerController* WishController = Cast<AWishCraftPlayerController>(PlayerController))
	{
		bWantsShared = WishController->bPrefersSharedCamera;
	}

	// The preference is kept, but the framing shot needs exactly two duelists: anything else falls back to the
	// follow camera until the roster changes again (AWishCraftGameState::RefreshLocalCameras re-runs this).
	const AWishCraftGameState* WishGameState = GetWorld() ? GetWorld()->GetGameState<AWishCraftGameState>() : nullptr;
	const bool bSharedAvailable = WishGameState && WishGameState->IsSharedCameraAvailable();
	bWantsShared = bWantsShared && bSharedAvailable;

	ASharedCameraManager* SharedCamera = Cast<ASharedCameraManager>(
		UGameplayStatics::GetActorOfClass(this, ASharedCameraManager::StaticClass()));

	// Otherwise the controller re-targets this pawn on possession and undoes the choice.
	PlayerController->bAutoManageActiveCameraTarget = false;

	if (bWantsShared && !SharedCamera)
	{
		// Separate level actor: on a client it can arrive after possession, so the timer keeps calling
		// back until it exists.
		return;
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CameraApplyTimer);
	}

	bUsingSharedCamera = bWantsShared;

	AActor* NewViewTarget = bWantsShared ? Cast<AActor>(SharedCamera) : Cast<AActor>(this);
	if (NewViewTarget)
	{
		PlayerController->SetViewTargetWithBlend(NewViewTarget, 0.35f, VTBlend_Cubic);
	}

	UE_LOG(LogWishCraft, Log, TEXT("Camera mode -> %s (local, %s)"),
		bWantsShared ? TEXT("shared") : TEXT("follow"), *GetNameSafe(PlayerController));
}

void AWishCraftCharacter::NotifyControllerChanged()
{
	Super::NotifyControllerChanged();

	// The one hook that fires after possession on both machines: PossessedBy on the server (after
	// BeginPlay, when no controller exists yet) and OnRep_Controller on a client. Also fires on
	// unpossess, which ApplyPreferredCamera tolerates.
	RefreshCamera();
}

void AWishCraftCharacter::RefreshCamera()
{
	ApplyPreferredCamera();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(CameraApplyTimer,
			FTimerDelegate::CreateUObject(this, &AWishCraftCharacter::ApplyPreferredCamera), 0.1f, true);
	}
}

UAbilityLoadoutManager* AWishCraftCharacter::GetLoadoutManager() const
{
	if (const AWishCraftPlayerController* OwningController = Cast<AWishCraftPlayerController>(GetController()))
	{
		return OwningController->GetLoadoutManager();
	}

	return nullptr;
}

void AWishCraftCharacter::OnAbilityOffense()
{
	ActivateSlot(0);
}

void AWishCraftCharacter::OnAbilityDefense()
{
	ActivateSlot(1);
}

void AWishCraftCharacter::OnAbilityMobility()
{
	ActivateSlot(2);
}

void AWishCraftCharacter::ActivateSlot(int32 Slot)
{
	// Input arrives on the owning client; the loadout manager routes the request to the server.
	if (UAbilityLoadoutManager* Manager = GetLoadoutManager())
	{
		Manager->RequestActivateSlot(Slot);
	}
}

void AWishCraftCharacter::OnRecipeAbility()
{
	// The R key casts the first slot, so a capture pass has a single-key hook for the whole chain.
	ActivateSlot(0);
}

void AWishCraftCharacter::CastRecipeAbility()
{
	// Same path as the key, so a capture pass proves the real chain rather than a test-only shortcut.
	OnRecipeAbility();
}

void AWishCraftCharacter::OnRulePanel()
{
	if (AWishCraftPlayerController* OwningController = Cast<AWishCraftPlayerController>(GetController()))
	{
		OwningController->ToggleRuleWidget();
	}
}

void AWishCraftCharacter::HandleDeath(AActor* Killer)
{
	if (!HasAuthority())
	{
		return;
	}

	// The corpse stays possessed and driven until the respawn timer replaces it, so stop it walking away.
	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		Movement->StopMovementImmediately();
		Movement->DisableMovement();
	}

	// Chosen here so every machine plays the same fall.
	const int32 DeathAnimIndex = DeathAnimations.Num() > 0
		? FMath::RandRange(0, DeathAnimations.Num() - 1)
		: INDEX_NONE;

	MulticastDeathFeedback(DeathAnimIndex);

	if (AWishCraftGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AWishCraftGameMode>() : nullptr)
	{
		GameMode->HandlePlayerDeath(this, Killer);
	}
}

void AWishCraftCharacter::Move(const FInputActionValue& Value)
{
	FVector2D MovementVector = Value.Get<FVector2D>();

	DoMove(MovementVector.X, MovementVector.Y);
}

void AWishCraftCharacter::Look(const FInputActionValue& Value)
{
	FVector2D LookAxisVector = Value.Get<FVector2D>();

	DoLook(LookAxisVector.X, LookAxisVector.Y);
}

/** The framing camera while it owns the view. It is a separate actor, so the rotation the player
 * looks through is the manager pawn's, not this character's. */
static ASharedCameraManager* GetActiveSharedCamera(const AController* Controller)
{
	const APlayerController* PlayerController = Cast<APlayerController>(Controller);
	return PlayerController ? Cast<ASharedCameraManager>(PlayerController->GetViewTarget()) : nullptr;
}

void AWishCraftCharacter::DoMove(float Right, float Forward)
{
	if (GetController() != nullptr)
	{
		FRotator Rotation = GetController()->GetControlRotation();

		// While the framing camera owns the view, steer by what the camera sees rather than by this
		// character's control rotation, which still belongs to the replaced follow camera.
		if (const APlayerController* PlayerController = Cast<APlayerController>(GetController()))
		{
			if (GetActiveSharedCamera(PlayerController) != nullptr)
			{
				FVector ViewLocation;
				FRotator ViewRotation;
				PlayerController->GetPlayerViewPoint(ViewLocation, ViewRotation);
				Rotation = ViewRotation;
			}
		}

		const FRotator YawRotation(0, Rotation.Yaw, 0);

		const FVector ForwardDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);

		const FVector RightDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

		AddMovementInput(ForwardDirection, Forward);
		AddMovementInput(RightDirection, Right);
	}
}

void AWishCraftCharacter::DoLook(float Yaw, float Pitch)
{
	if (GetController() != nullptr)
	{
		// The framing camera is aimed at the midpoint between two players, so it is not ours to
		// rotate: mouse look is ignored while it owns the view.
		if (GetActiveSharedCamera(GetController()) != nullptr)
		{
			return;
		}

		AddControllerYawInput(Yaw);
		AddControllerPitchInput(Pitch);
	}
}

void AWishCraftCharacter::DoJumpStart()
{
	Jump();
}

void AWishCraftCharacter::DoJumpEnd()
{
	StopJumping();
}

/** Only local controllers are shaken; a remote client plays its own copy from its own OnRep. The
 * shake class belongs to the pawn, which is why it is passed in rather than named here. */
static void PlayImpactCameraShake(UWorld* World, UClass* ShakeClass, float Scale)
{
	if (!World || !ShakeClass || Scale <= 0.f)
	{
		return;
	}

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (APlayerController* PlayerController = It->Get())
		{
			if (PlayerController->IsLocalController())
			{
				PlayerController->ClientStartCameraShake(ShakeClass, Scale);
			}
		}
	}
}

void AWishCraftCharacter::MulticastPlayDeliveryImpact_Implementation(FVector ImpactLocation,
	FRotator ImpactRotation, EDelivery Delivery, EElement Element, FName Form, float ShakeScale)
{
	const URecipeCosmeticsDataAsset* Cosmetics = URecipeSettings::GetCosmetics();
	UWorld* World = GetWorld();
	if (!Cosmetics || !World)
	{
		return;
	}

	const FDeliveryCosmetics* Row = Cosmetics->FindBody(Delivery, Form);
	if (!Row)
	{
		UE_LOG(LogSandbox, Warning, TEXT("No cosmetic row for delivery %s; nothing plays where it landed."),
			*RecipeText::Delivery(Delivery));
		return;
	}

	FResolvedDeliveryCosmetics Resolved;
	Row->Resolve(Resolved);

	// The element travels as an identity, not a colour: every machine reads the same ruleset row, so the flat
	// colours and the gradients that follow come from one place.
	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();
	const UElementDefinition* Definition = Rules ? Rules->FindElement(Element) : nullptr;

	if (Resolved.ImpactEffect)
	{
		if (UNiagaraComponent* Impact = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World,
			Resolved.ImpactEffect, ImpactLocation, ImpactRotation, FVector(1.f), /*bAutoDestroy*/ true))
		{
			URecipeCosmeticsDataAsset::ApplyElementLook(Impact, Definition, Cosmetics->FallbackColor);
		}
	}

	// The element's own landing wins over the delivery's: fire and water arrive the same way and still land
	// differently. The delivery row stays the fallback for an element with nothing authored.
	USoundBase* LandingSound = Definition && Definition->ImpactSound ? Definition->ImpactSound.Get() : Resolved.ImpactSound.Get();
	if (LandingSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, LandingSound, ImpactLocation);
	}

	PlayImpactCameraShake(World, Resolved.ImpactShake.Get(), ShakeScale);
}

void AWishCraftCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UpdateHitReaction(DeltaSeconds);
	UpdateCastFacing(DeltaSeconds);
	UpdateShieldAura();
	UpdateStatusVfx();
	UpdateDamageNumber(DeltaSeconds);

	// The tint and the name wait for the roster to say which player this is, then stop costing anything. The name is
	// moved every frame because a label keeps the point it was spawned at until something moves it.
	ApplyPlayerIdentity();
	UpdateNameplate();

	// Visibility is applied here rather than in the effect runner: each machine hides its own pawn from
	// the replicated alpha, so nothing is sent. The restore arrives the same way, when alpha goes back to 1.
	// SetActorHiddenInGame is a no-op when unchanged, so polling costs nothing between casts.
	if (StatusEffects)
	{
		SetActorHiddenInGame(FMath::IsNearlyZero(StatusEffects->GetVisibilityAlpha()));
	}
}

FVector AWishCraftCharacter::ShieldFeetOffset() const
{
	// The root is the capsule, whose origin is mid-body, so the lowest point is half a collision height
	// below it. Same call the blast ring uses to reach the floor.
	return FVector(0.f, 0.f, -GetSimpleCollisionHalfHeight());
}

void AWishCraftCharacter::UpdateShieldAura()
{
	// The shell an Absorb wears is the Absorb's own data now, not a delivery cosmetic: what a shield looks like
	// belongs with the effect that makes one, so it is authored on the effect's row.
	if (!StatusEffects)
	{
		return;
	}

	// The pools are replicated state with no change notification, so the aura asks them rather than the
	// pools telling the aura: that is what keeps UStatusEffectComponent free of cosmetic dependencies.
	const bool bShielded = StatusEffects->GetAbsorbRemaining() > 0.f;

	// A shield going up is an edge, not a state, and it is read off the same poll. It sits above the aura
	// below because the sound belongs to the shield, not to the shell the shield happens to be wearing.
	const bool bShieldRaised = bShielded && !bShieldWasUp;
	bShieldWasUp = bShielded;

	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();
	if (bShieldRaised && Rules)
	{
		if (const UElementDefinition* RaisedWith = Rules->FindElement(StatusEffects->GetShieldElement()))
		{
			if (RaisedWith->ShieldSound)
			{
				UGameplayStatics::PlaySoundAtLocation(this, RaisedWith->ShieldSound,
					GetActorLocation() + ShieldFeetOffset());
			}
		}
	}

	const UEffectDefinition* AbsorbDefinition = Rules ? Rules->FindEffect(EEffectType::Absorb) : nullptr;
	const URecipeCosmeticsDataAsset* Cosmetics = URecipeSettings::GetCosmetics();

	UNiagaraSystem* AuraSystem = AbsorbDefinition ? AbsorbDefinition->Effect : nullptr;
	if (!Cosmetics || !AuraSystem)
	{
		return;
	}

	if (bShielded && !ShieldAura)
	{
		// Never auto-destroyed: one component is worn for the whole match and switched on and off, since a
		// shield can be recast a second after the last one drained. The shell stands on the character's
		// lowest point, which is the ground the pawn stands on.
		ShieldAura = UNiagaraFunctionLibrary::SpawnSystemAttached(AuraSystem, GetRootComponent(), NAME_None,
			ShieldFeetOffset(), FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset,
			/*bAutoDestroy*/ false);

		if (ShieldAura)
		{
			// The tint is written below, on the first Tick that reads the pool's colour, so a recast with a
			// different element updates a shell that is already worn.
			LastShieldTint = FLinearColor(0.f, 0.f, 0.f, 0.f);
		}
	}

	if (!ShieldAura)
	{
		return;
	}

	// Spawned once and then worn for the match, but the lowest point moves when the character crouches or
	// is scaled, so the feet anchor is kept in step here. Written only when it differs.
	const FVector DesiredOffset = ShieldFeetOffset();
	if (!ShieldAura->GetRelativeLocation().Equals(DesiredOffset, 0.1f))
	{
		ShieldAura->SetRelativeLocation(DesiredOffset);
	}

	// The shield's element supplies both the colours and the parameter name they are written to, resolved
	// once so the flat tint and the gradients cannot disagree about which parameter they paint.
	const EElement ShieldElement = StatusEffects->GetShieldElement();
	const UElementDefinition* Element = Rules ? Rules->FindElement(ShieldElement) : nullptr;

	// A shield can be recast with another element while an older one still drains, so the colour is read
	// from the newest pool rather than baked in at spawn. A pool with no element carries zero alpha and keeps
	// the cosmetics asset's fallback colour.
	if (bShielded)
	{
		const FLinearColor Tint = StatusEffects->GetShieldColor();
		const FLinearColor Applied = Tint.A > 0.f ? Tint : Cosmetics->FallbackColor;
		const FElementColorParameter* Signature = Element ? Element->FindSignatureColor() : nullptr;
		const FName Parameter = Signature
			? UElementDefinition::QualifyParameterName(Signature->Parameter)
			: UElementDefinition::DefaultColorParameter();

		if (!Parameter.IsNone() && !Applied.Equals(LastShieldTint))
		{
			ShieldAura->SetVariableLinearColor(Parameter, Applied);
			LastShieldTint = Applied;
		}
	}

	// Written onto the component, not the shared system, so two players holding different elements disagree
	// here and nowhere else. Niagara reads a data interface only when it builds an instance, so this runs on
	// a recast rather than every Tick.
	if (ShieldElement != LastShieldElement)
	{
		LastShieldElement = ShieldElement;

		// One call paints the whole element look - flat colours, materials and every gradient - so every
		// emitter of the shell follows the element rather than the colours it was authored with.
		URecipeCosmeticsDataAsset::ApplyElementLook(ShieldAura, Element, Cosmetics->FallbackColor);
	}

	if (bShielded)
	{
		ShieldAura->Activate();
	}
	else if (!bShielded && ShieldAura->IsActive())
	{
		ShieldAura->Deactivate();
	}
}

/**
 * Deactivates and forgets every worn status effect whose status is no longer running.
 *
 * Deactivated rather than destroyed: the system stops emitting, plays out what it already has, and its own
 * bAutoDestroy collects the component once the last particle dies, so a burn tapers off instead of vanishing.
 */
static void RetireEndedStatusVfx(TMap<FName, TObjectPtr<UNiagaraComponent>>& Worn, const TArray<FName>& Active)
{
	TArray<FName> Ended;
	for (const TPair<FName, TObjectPtr<UNiagaraComponent>>& Pair : Worn)
	{
		if (!Active.Contains(Pair.Key))
		{
			Ended.Add(Pair.Key);
		}
	}

	for (const FName& Template : Ended)
	{
		if (TObjectPtr<UNiagaraComponent>* Found = Worn.Find(Template))
		{
			if (UNiagaraComponent* Component = Found->Get())
			{
				Component->Deactivate();
			}
		}

		Worn.Remove(Template);
	}
}

void AWishCraftCharacter::UpdateStatusVfx()
{
	const URulesetDataAsset* Rules = URecipeSettings::GetRuleset();
	if (!StatusEffects || !Rules)
	{
		return;
	}

	// Statuses are replicated state, so this runs off the same list on the server and on every client.
	TArray<FName> Active;
	StatusEffects->GetActiveStatusNames(Active);

	// Retired before the wear pass, so a status that ended and was reapplied in the same Tick is not left bare.
	RetireEndedStatusVfx(StatusVfx, Active);
	RetireEndedStatusVfx(StatusRadiusVfx, Active);

	// One component per status, spawned once and then worn: the map is what stops a looping system being
	// restarted every Tick, which reads as a system that never stops rather than one that lasts the status.
	for (const FName& Template : Active)
	{
		if (StatusVfx.Contains(Template))
		{
			continue;
		}

		const UStatusTemplate* Status = Rules->FindStatus(Template);
		if (!Status || !Status->Effect)
		{
			continue;
		}

		if (UNiagaraComponent* Spawned = UNiagaraFunctionLibrary::SpawnSystemAttached(Status->Effect,
			GetRootComponent(), NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset, /*bAutoDestroy*/ true))
		{
			StatusVfx.Add(Template, Spawned);
		}
	}

	for (const FName& Template : Active)
	{
		if (StatusRadiusVfx.Contains(Template))
		{
			continue;
		}

		const UStatusTemplate* Status = Rules->FindStatus(Template);
		if (!Status || !Status->RadiusEffect)
		{
			continue;
		}

		// On the ground the pawn stands on, not around its middle: a radius is an area, not a body.
		if (UNiagaraComponent* Spawned = UNiagaraFunctionLibrary::SpawnSystemAttached(Status->RadiusEffect,
			GetRootComponent(), NAME_None, ShieldFeetOffset(), FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset, /*bAutoDestroy*/ true))
		{
			// The same universal name and size the Orb ring writes, so a status ring measures the same area an Orb
			// covers rather than carrying a number of its own.
			const URecipeSettings& Settings = URecipeSettings::Get();
			const FName RadiusParameter = UElementDefinition::QualifyParameterName(Settings.RadiusParameter);
			if (!RadiusParameter.IsNone())
			{
				Spawned->SetVariableFloat(RadiusParameter, Settings.OrbRadius);
			}

			StatusRadiusVfx.Add(Template, Spawned);
		}
	}
}

void AWishCraftCharacter::HandleHealthChanged(float NewHealth, float MaxHealth)
{
	// A hit is a decrease. OnHealthChanged also fires for a respawn refill and for the first
	// replicated value, and neither of those should spawn an impact effect.
	const bool bTookDamage = LastKnownHealth >= 0.f && NewHealth < LastKnownHealth;
	const float DamageAmount = LastKnownHealth >= 0.f ? LastKnownHealth - NewHealth : 0.f;
	LastKnownHealth = NewHealth;

	if (!bTookDamage)
	{
		return;
	}

	// The number goes out before the tick gate below: a status tick deliberately takes no flash, sound or shake,
	// but the damage it did is still something the player has to be able to read.
	ShowDamageNumber(DamageAmount);

	// A status tick damages through this same path and marks itself as a tick, so a burning player takes no
	// flash, no sound and no shake: a Burn ticking every 0.1s would otherwise fire hit feedback fifty times over
	// its five seconds, and the camera would shake for the whole duration.
	if (HealthComponent && !HealthComponent->WasLastDamageHit())
	{
		return;
	}

	// The server owns the hit and picks the clip; every machine plays what the multicast hands it.
	if (HasAuthority() && NewHealth > 0.f && HitReactionAnimations.Num() > 0)
	{
		MulticastHitReaction(FMath::RandRange(0, HitReactionAnimations.Num() - 1));
	}

	BeginHitFlash();

	if (USkeletalMeshComponent* AvatarMesh = GetMesh())
	{
		if (HitEffect)
		{
			UNiagaraFunctionLibrary::SpawnSystemAttached(HitEffect, AvatarMesh, NAME_None, FVector::ZeroVector,
				FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, /*bAutoDestroy*/ true);
		}
	}

	if (HitSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, HitSound, GetActorLocation());
	}

	PlayImpactCameraShake(GetWorld(), ImpactShakeClass.Get(), HitShakeScale);

	UE_LOG(LogSandbox, Log, TEXT("Damage feedback for %s (%.0f/%.0f, %s)"),
		*GetNameSafe(this), NewHealth, MaxHealth, HasAuthority() ? TEXT("server") : TEXT("client"));
}

void AWishCraftCharacter::PlaySpawnFeedback()
{
	if (USkeletalMeshComponent* AvatarMesh = GetMesh())
	{
		if (SpawnEffect)
		{
			UNiagaraFunctionLibrary::SpawnSystemAttached(SpawnEffect, AvatarMesh, NAME_None, FVector::ZeroVector,
				FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, /*bAutoDestroy*/ true);
		}
	}

	if (SpawnSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, SpawnSound, GetActorLocation());
	}
}

void AWishCraftCharacter::MulticastDeathFeedback_Implementation(int32 DeathAnimIndex)
{
	// The corpse keeps the pose; a pending flinch restore must not pull the AnimBP back over it.
	bDeathPoseActive = true;
	HitReactionRemaining = 0.f;

	if (USkeletalMeshComponent* AvatarMesh = GetMesh())
	{
		if (DeathAnimations.IsValidIndex(DeathAnimIndex) && DeathAnimations[DeathAnimIndex])
		{
			UAnimSequence* DeathAnim = DeathAnimations[DeathAnimIndex];

			// Single node rather than a montage: the AnimBP has no death state, and this takes the pose over.
			AvatarMesh->PlayAnimation(DeathAnim, /*bLooping*/ false);

			// Respawn outlasts the clip, so let physics take the body before the last frame lands.
			const float RagdollDelay = FMath::Max(0.f, DeathAnim->GetPlayLength() - DeathRagdollLeadTime);
			GetWorldTimerManager().SetTimer(DeathRagdollTimer, this,
				&AWishCraftCharacter::EnterDeathRagdoll, RagdollDelay, false);
		}

		if (DeathEffect)
		{
			// Spawned loose in the world, not attached: the ash rises where the player fell and does not ride
			// the ragdoll. KeepWorldPosition reads the offset as a world position, so zero means world origin.
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), DeathEffect, AvatarMesh->GetComponentLocation(),
				FRotator::ZeroRotator, FVector(1.f), /*bAutoDestroy*/ true);
		}
	}

	if (DeathSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, DeathSound, GetActorLocation());
	}

	UE_LOG(LogSandbox, Log, TEXT("Death feedback for %s (%s)"), *GetNameSafe(this),
		HasAuthority() ? TEXT("server") : TEXT("client"));
}

void AWishCraftCharacter::MulticastHitReaction_Implementation(int32 AnimIndex)
{
	USkeletalMeshComponent* AvatarMesh = GetMesh();
	if (!AvatarMesh || !HitReactionAnimations.IsValidIndex(AnimIndex) || !HitReactionAnimations[AnimIndex].Animation)
	{
		return;
	}

	// One flinch at a time: restarting on every hit of a burst reads as a stutter, not a stagger.
	if (HitReactionRemaining > 0.f || bDeathPoseActive)
	{
		return;
	}

	UAnimInstance* AnimInstance = AvatarMesh->GetAnimInstance();
	if (!AnimInstance)
	{
		return;
	}

	const FWishCraftAnimationPlayback& Reaction = HitReactionAnimations[AnimIndex];
	UAnimSequenceBase* ReactionClip = Reaction.Animation;

	// Through the slot, not PlayAnimation: the slot blends the flinch over locomotion and hands the pose
	// back when it ends, so the mesh never leaves AnimBP mode and cannot be left in a bind pose.
	AnimInstance->PlaySlotAnimationAsDynamicMontage(ReactionClip, HitReactionSlot, Reaction.BlendIn,
		Reaction.BlendOut, Reaction.PlayRate, Reaction.LoopCount);

	// The gate has to last as long as the flinch actually takes at the rate and loop count it plays at.
	const float ReactionRate = FMath::IsNearlyZero(Reaction.PlayRate) ? 1.f : FMath::Abs(Reaction.PlayRate);
	const int32 ReactionLoops = FMath::Max(1, Reaction.LoopCount);
	HitReactionRemaining = FMath::Max(0.05f,
		ReactionClip->GetPlayLength() * static_cast<float>(ReactionLoops) / ReactionRate);

	UE_LOG(LogSandbox, Log, TEXT("Hit reaction %s on %s (%.2fs)"), *GetNameSafe(ReactionClip),
		*GetNameSafe(this), HitReactionRemaining);
}

void AWishCraftCharacter::PlayCastAnimation(EDelivery Delivery, float FacingYaw, EElement Element)
{
	// The cast's own noise, before the clip is resolved: an element with a sound is heard even for a delivery
	// that has no clip authored. Every machine plays it, because the element travels with the multicast.
	if (const URulesetDataAsset* CastRules = URecipeSettings::GetRuleset())
	{
		if (const UElementDefinition* CastElement = CastRules->FindElement(Element))
		{
			if (CastElement->CastSound)
			{
				UGameplayStatics::PlaySoundAtLocation(this, CastElement->CastSound, GetActorLocation());
			}
		}
	}

	// Self recipes land on the caster, so they get the clip made for that; everything that throws something
	// away from the body reads the same. A delivery with no clip authored simply does not animate.
	const FWishCraftAnimationPlayback& CastSettings = Delivery == EDelivery::Self ? SelfCastAnimation : ProjectileCastAnimation;
	UAnimSequenceBase* Clip = CastSettings.Animation;
	if (!Clip || CastSlot.IsNone())
	{
		return;
	}

	USkeletalMeshComponent* AvatarMesh = GetMesh();
	UAnimInstance* AnimInstance = AvatarMesh ? AvatarMesh->GetAnimInstance() : nullptr;
	if (!AnimInstance)
	{
		return;
	}

	// Through the upper-body slot: the AnimBP layers it over spine_01, so the legs keep whatever locomotion is
	// doing and a cast can start mid-stride. A second cast replaces the first rather than stacking on it.
	AnimInstance->PlaySlotAnimationAsDynamicMontage(Clip, CastSlot, CastSettings.BlendIn,
		CastSettings.BlendOut, CastSettings.PlayRate, CastSettings.LoopCount);

	// A shot leaves along the controller's view while the body faces its movement direction, so the body is held on
	// the aim for as long as the clip runs: otherwise the arm swings one way and the projectile leaves another.
	if (Delivery == EDelivery::Projectile)
	{
		const float CastRate = FMath::IsNearlyZero(CastSettings.PlayRate) ? 1.f : FMath::Abs(CastSettings.PlayRate);
		const int32 CastLoops = FMath::Max(1, CastSettings.LoopCount);
		BeginCastFacing(FacingYaw, Clip->GetPlayLength() * static_cast<float>(CastLoops) / CastRate);
	}

	UE_LOG(LogSandbox, Log, TEXT("Cast animation %s on %s (%.2fs)"), *GetNameSafe(Clip), *GetNameSafe(this),
		Clip->GetPlayLength());
}

void AWishCraftCharacter::UpdateHitReaction(float DeltaSeconds)
{
	if (HitReactionRemaining > 0.f)
	{
		HitReactionRemaining -= DeltaSeconds;
	}
}

void AWishCraftCharacter::BeginCastFacing(float Yaw, float Duration)
{
	// Orient-to-movement is what turns the body back toward the stick, so for the hold it is switched off rather
	// than fought every frame. Nothing else writes the yaw while it is off: bUseControllerRotationYaw is false.
	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		Movement->bOrientRotationToMovement = false;
	}

	CastFacingYaw = Yaw;
	CastFacingRemaining = FMath::Max(0.f, Duration);
	SetActorRotation(FRotator(0.f, CastFacingYaw, 0.f), ETeleportType::TeleportPhysics);

	UE_LOG(LogSandbox, Log, TEXT("Cast facing %s held at %.1f deg for %.2fs"), *GetNameSafe(this),
		CastFacingYaw, CastFacingRemaining);
}

void AWishCraftCharacter::UpdateCastFacing(float DeltaSeconds)
{
	if (CastFacingRemaining <= 0.f)
	{
		return;
	}

	CastFacingRemaining -= DeltaSeconds;
	if (CastFacingRemaining > 0.f)
	{
		return;
	}

	// The clip is over: movement-facing takes the yaw back from here.
	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		Movement->bOrientRotationToMovement = true;
	}
}

void AWishCraftCharacter::ShowDamageNumber(float Amount)
{
	UWorld* World = GetWorld();
	if (!World || Amount <= 0.f)
	{
		return;
	}

	// Above the head rather than at the origin, so the number does not sit inside the body. Read on every hit
	// rather than once at birth: a knockback between two hits would otherwise leave a growing total hanging in the
	// air the pawn has already left.
	DamageNumberOrigin = GetActorLocation() + FVector(0.f, 0.f,
		GetSimpleCollisionHalfHeight() + DamageNumberHeightOffset);

	// One number per hit series. Damage landing while a number is up adds to it, so a Burn's fifty ticks read as a
	// total that keeps climbing rather than fifty digits stacked into an unreadable pile. The total is carried even
	// before there is a label to write it on, because a status tick is worth a fraction of a point.
	DamageNumberTotal += Amount;
	DamageNumberSinceHit = 0.f;

	// A Burn tick is worth 0.3, so a fresh series waits until it is worth reading: a label spawned on the first tick
	// would pop up saying "0" and climb from there. The fraction is not lost, it sits in the total until it rounds up.
	if (!DamageNumberLabel && FMath::RoundToInt(DamageNumberTotal) < 1)
	{
		return;
	}

	// The total decides how hot the number reads: a graze stays the flat colour, a heavy hit goes red, and
	// everything between blends. One range, so two numbers on screen are comparable at a glance.
	const float Weight = FMath::Clamp(DamageNumberTotal / FMath::Max(1.f, DamageNumberHeavyAmount), 0.f, 1.f);
	const FLinearColor Tint = FMath::Lerp(DamageNumberColor, DamageNumberHeavyColor, Weight);
	const FString Text = FString::Printf(TEXT("%d"), FMath::RoundToInt(DamageNumberTotal));

	if (DamageNumberLabel)
	{
		// The same label, re-lettered and re-anchored: the string and the place change, the label does not, so an
		// amount landing mid-life neither blinks the number out and back in nor leaves it where the pawn used to be.
		DamageNumberLabel->SetLabel(FText::FromString(Text), Tint);
		DamageNumberLabel->SetAnchorLocation(DamageNumberOrigin);
		return;
	}

	// The Blueprint's own class first, the project setting second: a pawn with no override still shows a number.
	const TSubclassOf<UWorldLabelWidget> LabelClass = DamageNumberLabelClass.Get()
		? DamageNumberLabelClass
		: URecipeSettings::GetWorldLabelClass();

	DamageNumberAge = 0.f;
	DamageNumberLabel = UWorldLabelWidget::Spawn(World, LabelClass, DamageNumberOrigin, FText::FromString(Text), Tint);

	if (!DamageNumberLabel)
	{
		DamageNumberTotal = 0.f;
		UE_LOG(LogSandbox, Warning, TEXT("Damage number could not spawn: no world label class "
			"(Feedback > Damage Number Label Class, or Project Settings > Game > WishCraft Recipes > "
			"World Label Class)."));
		return;
	}

	// The pose the number appears at, written before the first frame so it does not flash up at full size.
	DamageNumberLabel->SetPose(DamageNumberAppearScale, 0.f, 1.f);
}

void AWishCraftCharacter::UpdateDamageNumber(float DeltaSeconds)
{
	if (!DamageNumberLabel)
	{
		return;
	}

	DamageNumberSinceHit += DeltaSeconds;
	DamageNumberAge += DeltaSeconds;

	// Appear: the number pops up to full size, which is what makes it read as arriving rather than as being there.
	const float Appearance = FMath::Clamp(DamageNumberAge / FMath::Max(KINDA_SMALL_NUMBER, DamageNumberAppearSeconds),
		0.f, 1.f);
	float Scale = FMath::Lerp(DamageNumberAppearScale, 1.f, Appearance);
	float Tilt = 0.f;
	float Alpha = 1.f;

	// Settle: once nothing has landed for a moment, a slight grow and a tilt carry the eye off the pawn. The pose
	// holds through the fade, so the number leaves bigger and leaning rather than shrinking away.
	if (DamageNumberSinceHit >= DamageNumberSettleDelay)
	{
		const float Settle = FMath::Clamp(
			(DamageNumberSinceHit - DamageNumberSettleDelay) / FMath::Max(KINDA_SMALL_NUMBER, DamageNumberSettleSeconds),
			0.f, 1.f);

		Scale = FMath::Lerp(1.f, DamageNumberSettleScale, Settle);
		Tilt = DamageNumberSettleTilt * Settle;
	}

	// Fade last, timed from the last amount rather than from the birth: a long Burn keeps the same number up for as
	// long as it ticks. Both timings restart the moment another amount lands, in ShowDamageNumber.
	if (DamageNumberSinceHit >= DamageNumberLifetime)
	{
		const float Fade = FMath::Clamp(
			(DamageNumberSinceHit - DamageNumberLifetime) / FMath::Max(KINDA_SMALL_NUMBER, DamageNumberFadeSeconds),
			0.f, 1.f);

		Alpha = 1.f - Fade;

		if (Fade >= 1.f)
		{
			DamageNumberLabel->RemoveFromParent();
			DamageNumberLabel = nullptr;
			DamageNumberTotal = 0.f;
			return;
		}
	}

	// The label owns how the words look, this owns when: a pop in, a lean once the amounts stop, then the fade. These
	// are literal now, so the tilt and the grow show at the angle and size written above.
	DamageNumberLabel->SetPose(Scale, Tilt, Alpha);
}

void AWishCraftCharacter::ApplyPlayerIdentity()
{
	if (bIdentityApplied)
	{
		return;
	}

	UWorld* World = GetWorld();
	const APlayerState* MyPlayerState = GetPlayerState();
	const AWishCraftGameState* GameState = World ? World->GetGameState<AWishCraftGameState>() : nullptr;

	// No PlayerState yet, or no roster to read: a client's remote pawn is unpossessed for its first frames. The next
	// Tick asks again, so nothing has to be resent or hooked up.
	if (!MyPlayerState || !GameState)
	{
		return;
	}

	// Roster position, not this machine's PlayerArray order: GetOrderedPlayers sorts by the server-assigned PlayerId,
	// so every screen numbers the players the same way and two bodies cannot trade colours between clients.
	const int32 Index = GameState->IndexOfPlayer(MyPlayerState);
	if (Index == INDEX_NONE)
	{
		return;
	}

	const FLinearColor Tint = PlayerTintColors.IsEmpty()
		? FLinearColor::White
		: PlayerTintColors[Index % PlayerTintColors.Num()];

	// A dynamic instance per slot, never the shared asset: the tint belongs to this pawn, so two pawns on one machine
	// paint only themselves. A material without the parameter ignores the write.
	if (USkeletalMeshComponent* AvatarMesh = GetMesh())
	{
		for (int32 Slot = 0; Slot < AvatarMesh->GetNumMaterials(); ++Slot)
		{
			if (UMaterialInstanceDynamic* Painted = AvatarMesh->CreateDynamicMaterialInstance(Slot))
			{
				Painted->SetVectorParameterValue(PlayerTintParameter, Tint);
			}
		}
	}

	NameplateLabel = UWorldLabelWidget::Spawn(World, URecipeSettings::GetWorldLabelClass(),
		GetActorLocation() + FVector(0.f, 0.f, GetSimpleCollisionHalfHeight() + NameplateHeightOffset),
		GameState->GetPlayerLabel(Index), Tint);

	if (NameplateLabel)
	{
		NameplateLabel->SetPose(NameplateScale, 0.f, 1.f);
	}

	bIdentityApplied = true;
}

void AWishCraftCharacter::UpdateNameplate()
{
	if (!NameplateLabel)
	{
		return;
	}

	NameplateLabel->SetAnchorLocation(GetActorLocation()
		+ FVector(0.f, 0.f, GetSimpleCollisionHalfHeight() + NameplateHeightOffset));
}

void AWishCraftCharacter::BeginHitFlash()
{
	USkeletalMeshComponent* AvatarMesh = GetMesh();
	if (!AvatarMesh || !HitFlashMaterial)
	{
		return;
	}

	// Overlay pass: the body keeps its own material underneath, so there is nothing to cache and restore and a
	// second hit inside the first simply restarts the timer.
	AvatarMesh->SetOverlayMaterial(HitFlashMaterial);
	GetWorldTimerManager().SetTimer(HitFlashTimer, this, &AWishCraftCharacter::EndHitFlash,
		FMath::Max(0.f, HitFlashSeconds), false);
}

void AWishCraftCharacter::EndHitFlash()
{
	if (USkeletalMeshComponent* AvatarMesh = GetMesh())
	{
		AvatarMesh->SetOverlayMaterial(nullptr);
	}
}

void AWishCraftCharacter::EnterDeathRagdoll()
{
	USkeletalMeshComponent* AvatarMesh = GetMesh();
	if (!AvatarMesh)
	{
		return;
	}

	// Stop blocking with the shape the body was standing in, or it hangs on its own capsule.
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// Physics is not replicated, so every machine settles its own copy of the corpse.
	AvatarMesh->SetCollisionProfileName(TEXT("Ragdoll"));
	AvatarMesh->SetAllBodiesSimulatePhysics(true);
	AvatarMesh->SetSimulatePhysics(true);
	AvatarMesh->WakeAllRigidBodies();
	AvatarMesh->bBlendPhysics = true;

	UE_LOG(LogSandbox, Log, TEXT("%s went limp"), *GetNameSafe(this));
}
