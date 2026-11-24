#include "Abilities/AbilityProjectile.h"

#include "Abilities/AbilityTypes.h"
#include "Abilities/HealthComponent.h"
#include "Camera/CameraShakeBase.h"
#include "Components/PointLightComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "RecipeSettings.h"

AAbilityProjectile::AAbilityProjectile()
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
	CollisionComponent->OnComponentBeginOverlap.AddDynamic(this, &AAbilityProjectile::HandleOverlap);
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

void AAbilityProjectile::BeginPlay()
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

void AAbilityProjectile::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AAbilityProjectile, InstigatorController);
	DOREPLIFETIME(AAbilityProjectile, Delivery);
}

void AAbilityProjectile::SetDelivery(EDelivery InDelivery)
{
	if (Delivery == InDelivery && bCosmeticsApplied)
	{
		return;
	}

	Delivery = InDelivery;
	ApplyCosmetics();
}

void AAbilityProjectile::OnRep_Delivery()
{
	ApplyCosmetics();
}

void AAbilityProjectile::ApplyCosmetics()
{
	const URecipeCosmeticsDataAsset* Source = URecipeSettings::GetCosmetics();
	const FDeliveryCosmetics* Row = Source ? Source->FindBody(Delivery) : nullptr;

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
			TrailComponent->Activate();
		}
		else
		{
			TrailComponent->Deactivate();
		}
	}
}

void AAbilityProjectile::LaunchProjectile(AController* InInstigatorController, float InSpeed, float InDamage)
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

void AAbilityProjectile::HandleOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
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

void AAbilityProjectile::Explode(AActor* DirectHitActor)
{
	if (!HasAuthority())
	{
		return;
	}

	if (DirectHitActor)
	{
		if (UHealthComponent* TargetHealth = DirectHitActor->FindComponentByClass<UHealthComponent>())
		{
			TargetHealth->ApplyDamage(Damage, GetInstigator());
		}
	}

	MulticastExplode();
	Destroy();
}

void AAbilityProjectile::MulticastExplode_Implementation()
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
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Cosmetics.ImpactEffect, ImpactLocation, ImpactRotation,
			FVector(1.f), /*bAutoDestroy*/ true);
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
