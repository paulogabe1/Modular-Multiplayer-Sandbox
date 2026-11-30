#include "Delivery/RecipeProjectile.h"

#include "Abilities/RecipeTypes.h"
#include "Camera/CameraShakeBase.h"
#include "Components/PointLightComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/RecipeSettings.h"
#include "Data/RecipeDefinitions.h"
#include "Data/RulesetDataAsset.h"
#include "Delivery/DeliveryBehavior.h"
#include "Effects/RecipeEffectRunner.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"

ARecipeProjectile::ARecipeProjectile()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetReplicateMovement(true);

	CollisionComponent = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	CollisionComponent->InitSphereRadius(CollisionRadius);
	CollisionComponent->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	CollisionComponent->SetCollisionObjectType(ECC_WorldDynamic);
	CollisionComponent->SetCollisionResponseToAllChannels(ECR_Ignore);
	CollisionComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	CollisionComponent->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Overlap);
	CollisionComponent->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Overlap);
	CollisionComponent->SetGenerateOverlapEvents(true);
	CollisionComponent->OnComponentBeginOverlap.AddDynamic(this, &ARecipeProjectile::HandleOverlap);
	SetRootComponent(CollisionComponent);

	// The body, its material, its scale and the flight's light are all the delivery's cosmetic row. This
	// actor owns the components; it does not own any opinion about what they look like.
	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	MeshComponent->SetupAttachment(CollisionComponent);
	MeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// The trail rides the projectile, but its emitters are world-space: particles are left behind
	// where they spawned, so the trail streams instead of dragging along with the ball.
	TrailComponent = CreateDefaultSubobject<UNiagaraComponent>(TEXT("Trail"));
	TrailComponent->SetupAttachment(CollisionComponent);
	TrailComponent->bAutoActivate = false;

	GlowLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("GlowLight"));
	GlowLight->SetupAttachment(CollisionComponent);
	GlowLight->SetMobility(EComponentMobility::Movable);
	GlowLight->SetCastShadows(false);
	GlowLight->SetVisibility(false);

	// Speed and velocity are set by LaunchProjectile, which is the only thing that knows how fast this
	// delivery should fly. Nothing here guesses a number the settings already carry.
	ProjectileMovement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("ProjectileMovement"));
	ProjectileMovement->ProjectileGravityScale = 0.f;
	ProjectileMovement->bRotationFollowsVelocity = true;
	ProjectileMovement->bShouldBounce = false;
}

void ARecipeProjectile::BeginPlay()
{
	Super::BeginPlay();

	// A Blueprint subclass's radius is applied here rather than in the constructor, because the constructor
	// runs before the subclass has had a say.
	if (CollisionComponent)
	{
		CollisionComponent->SetSphereRadius(CollisionRadius);
	}

	ApplyCosmetics();
}

void ARecipeProjectile::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ARecipeProjectile, InstigatorController);
	DOREPLIFETIME(ARecipeProjectile, Delivery);
	DOREPLIFETIME(ARecipeProjectile, Form);
	DOREPLIFETIME(ARecipeProjectile, TrailColor);
	DOREPLIFETIME(ARecipeProjectile, Element);
}

void ARecipeProjectile::SetRecipe(const FAbilityRecipe& InRecipe, URulesetDataAsset* InRules)
{
	Recipe = InRecipe;
	Rules = InRules;

	// Before the delivery is applied, so the trail's first pass already knows whose materials to wear.
	Element = InRecipe.Element;

	// Which look this shot wears is a property of the recipe. Setting it here replicates the delivery id,
	// so every machine resolves the same cosmetic row and no asset reference is ever sent over the wire.
	SetDelivery(Recipe.Delivery, Recipe.Form);

	// The trail is one shared system per delivery, so the element supplies the colour. Resolved here because
	// the server is the side holding the ruleset; the colour replicates with the projectile.
	const UElementDefinition* Definition = Rules ? Rules->FindElement(Recipe.Element) : nullptr;
	if (const URecipeCosmeticsDataAsset* CosmeticsSource = URecipeSettings::GetCosmetics())
	{
		const FElementColorParameter* Signature = Definition ? Definition->FindSignatureColor() : nullptr;
		SetTrailColor(Signature ? Signature->Color : CosmeticsSource->FallbackColor);
	}

	// The materials are not replicated, only the element is, so this side resolves them for itself.
	ApplyTrailElement();
}

void ARecipeProjectile::SetDelivery(EDelivery InDelivery, FName InForm)
{
	if (Delivery == InDelivery && Form == InForm && bCosmeticsApplied)
	{
		return;
	}

	Delivery = InDelivery;
	Form = InForm;
	ApplyCosmetics();
}

const UElementDefinition* ARecipeProjectile::ResolveElementRow(EElement InElement) const
{
	// The server holds the match ruleset the shot was cast under; a client has the project's settings, which
	// is the same asset in a single-player match and the closest answer it can get in a session.
	if (Rules)
	{
		if (const UElementDefinition* Definition = Rules->FindElement(InElement))
		{
			return Definition;
		}
	}

	if (const URulesetDataAsset* SettingsRules = URecipeSettings::GetRuleset())
	{
		return SettingsRules->FindElement(InElement);
	}

	return nullptr;
}

void ARecipeProjectile::SetTrailColor(const FLinearColor& InColor)
{
	TrailColor = InColor;

	// Only the fallback colour replicates; the element row is resolved locally by the call below, so the trail
	// wears the same whole look the cast effect and the impact do.
	ApplyTrailElement();
}

void ARecipeProjectile::OnRep_TrailColor()
{
	SetTrailColor(TrailColor);
}

void ARecipeProjectile::OnRep_Delivery()
{
	ApplyCosmetics();
}

void ARecipeProjectile::ApplyCosmetics()
{
	const URecipeCosmeticsDataAsset* Source = URecipeSettings::GetCosmetics();
	const FDeliveryCosmetics* Row = Source ? Source->FindBody(Delivery, Form) : nullptr;

	if (!Row)
	{
		// Louder than usual on purpose: a delivery that flies with no body and lands silently looks like a
		// broken cast, so the missing row is reported instead of being covered by another delivery's art.
		UE_LOG(LogRecipe, Warning,
			TEXT("No cosmetic row for delivery %s in %s; the projectile flies with no body, trail or impact."),
			*RecipeText::Delivery(Delivery), Source ? *Source->GetName() : TEXT("an unset cosmetics asset"));
		return;
	}

	Row->Resolve(Cosmetics);
	bCosmeticsApplied = true;

	if (MeshComponent)
	{
		MeshComponent->SetStaticMesh(Cosmetics.BodyMesh);
		MeshComponent->SetRelativeScale3D(FVector(Cosmetics.BodyScale));

		if (Cosmetics.BodyMaterial)
		{
			MeshComponent->SetMaterial(0, Cosmetics.BodyMaterial);
		}
	}

	if (GlowLight)
	{
		GlowLight->SetLightColor(Cosmetics.GlowColor);
		GlowLight->SetIntensity(Cosmetics.GlowIntensity);
		GlowLight->SetAttenuationRadius(Cosmetics.GlowRadius);
		GlowLight->SetVisibility(Cosmetics.GlowIntensity > 0.f);
	}

	if (TrailComponent)
	{
		TrailComponent->SetAsset(Cosmetics.TrailEffect);

			if (Cosmetics.TrailEffect)
			{
				// One shared system per delivery, so the element supplies its whole look through the same
				// single call the cast effect, the ring and the impact make.
				ApplyTrailElement();
				TrailComponent->Activate();
			}
		else
		{
			TrailComponent->Deactivate();
		}
	}
}

void ARecipeProjectile::OnRep_Element()
{
	ApplyTrailElement();
}

void ARecipeProjectile::ApplyTrailElement()
{
	if (!bCosmeticsApplied || !TrailComponent || !Cosmetics.TrailEffect)
	{
		return;
	}

	URecipeCosmeticsDataAsset::ApplyElementLook(TrailComponent, ResolveElementRow(Element), TrailColor);
}

void ARecipeProjectile::LaunchProjectile(AController* InInstigatorController, float InSpeed, float InDamage)
{
	APawn* OwningPawn = InInstigatorController ? InInstigatorController->GetPawn() : nullptr;
	InstigatorController = InInstigatorController;
	Damage = InDamage;

	SetOwner(OwningPawn);
	SetInstigator(OwningPawn);

	ProjectileMovement->InitialSpeed = InSpeed;
	ProjectileMovement->MaxSpeed = InSpeed;
	ProjectileMovement->Velocity = GetActorForwardVector() * InSpeed;

	SetLifeSpan(LifeSeconds);

	UE_LOG(LogSandbox, Log, TEXT("Projectile launched from %s (speed %.0f, damage %.0f)"),
		*GetActorLocation().ToCompactString(), InSpeed, InDamage);
}

void ARecipeProjectile::HandleOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	if (!HasAuthority() || !OtherActor || OtherActor == this)
	{
		return;
	}

	if (const APawn* OwningPawn = Cast<APawn>(GetOwner()))
	{
		if (OtherActor == OwningPawn)
		{
			return;
		}
	}

	Explode(OtherActor);
}

void ARecipeProjectile::Explode(AActor* DirectHitActor)
{
	if (!HasAuthority())
	{
		return;
	}

	TArray<AActor*> Targets;
	RecipeShape::GatherTargets(GetWorld(), Recipe.Shape, GetActorLocation(), GetActorForwardVector(),
		DirectHitActor, GetOwner(), Targets);

	for (AActor* Target : Targets)
	{
		const FEffectContext Context = URecipeEffectRunner::MakeContext(Target, GetInstigator(), Recipe, Rules);
		URecipeEffectRunner::ApplyAll(Context, Recipe.Effects, Rules);
	}

	// The cosmetic half: the impact system, the sound, the shake and the destroy.
	MulticastExplode();
	Destroy();
}

void ARecipeProjectile::MulticastExplode_Implementation()
{
	// A client can hear the impact before the delivery has replicated, so the row is resolved here as well;
	// an already-applied row costs one bool.
	if (!bCosmeticsApplied)
	{
		ApplyCosmetics();
	}

	const FVector ImpactLocation = GetActorLocation();
	const FRotator ImpactRotation = GetActorRotation();

	if (MeshComponent)
	{
		MeshComponent->SetVisibility(false, true);
	}

	if (CollisionComponent)
	{
		CollisionComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	if (TrailComponent)
	{
		TrailComponent->Deactivate();
	}

	if (GlowLight)
	{
		GlowLight->SetVisibility(false);
	}

	if (Cosmetics.ImpactEffect)
	{
		UNiagaraComponent* Impact = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Cosmetics.ImpactEffect,
			ImpactLocation, ImpactRotation, FVector(1.f), /*bAutoDestroy*/ true);

		// One impact system serves every element, so the element's whole look is written onto the instance that
		// was spawned: flat colours, materials and every gradient the element names. A system that declares none
		// of them keeps the colours it was authored with.
		if (Impact)
		{
			const URecipeCosmeticsDataAsset* Source = URecipeSettings::GetCosmetics();
			URecipeCosmeticsDataAsset::ApplyElementLook(Impact, ResolveElementRow(Recipe.Element),
				Source ? Source->FallbackColor : FLinearColor::White);
		}
	}

	if (Cosmetics.ImpactSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Cosmetics.ImpactSound, ImpactLocation);
	}

	// A hit you can feel. Local controllers only: a remote client's view is its own business.
	if (UClass* ShakeClass = Cosmetics.ImpactShake.Get())
	{
		if (UWorld* World = GetWorld())
		{
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			{
				if (APlayerController* PlayerController = It->Get())
				{
					if (PlayerController->IsLocalController())
					{
						PlayerController->ClientStartCameraShake(ShakeClass, ImpactShakeScale);
					}
				}
			}
		}
	}

	UE_LOG(LogSandbox, Verbose, TEXT("Projectile exploded"));
}
