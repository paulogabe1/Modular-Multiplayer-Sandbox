#include "Abilities/DeliveryBehavior.h"

#include "Abilities/AbilityRecipeDataAsset.h"
#include "Abilities/RecipeEffectRunner.h"
#include "Abilities/RecipeProjectile.h"
#include "Abilities/RulesetDataAsset.h"
#include "CollisionQueryParams.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

namespace RecipeShape
{
	const float OrbRadius = 250.f;

	void GatherTargets(UWorld* World, EShape Shape, const FVector& Origin, const FVector& Direction,
		AActor* DirectHit, const AActor* Ignored, TArray<AActor*>& OutTargets)
	{
		OutTargets.Reset();

		auto Accept = [Ignored, &OutTargets](AActor* Candidate)
		{
			if (Candidate && Candidate != Ignored && !OutTargets.Contains(Candidate))
			{
				OutTargets.Add(Candidate);
			}
		};

		switch (Shape)
		{
		case EShape::Single:
			Accept(DirectHit);
			break;

		case EShape::Orb:
		{
			if (!World)
			{
				break;
			}

			TArray<FOverlapResult> Overlaps;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(RecipeOrb), false, Ignored);

			if (World->OverlapMultiByChannel(Overlaps, Origin, FQuat::Identity, ECC_Pawn,
				FCollisionShape::MakeSphere(OrbRadius), Params))
			{
				for (const FOverlapResult& Result : Overlaps)
				{
					Accept(Result.GetActor());
				}
			}

			break;
		}

		case EShape::Cone:
		case EShape::Wall:
		default:
			// Loud rather than silent: a recipe built with this shape deals nothing, and that has to be
			// visible in the log instead of looking like a balance problem.
			UE_LOG(LogRecipe, Warning, TEXT("Shape %s has no delivery implementation yet; nothing is hit."),
				*RecipeText::Shape(Shape));
			break;
		}
	}
}

UDeliveryBehavior* UDeliveryBehavior::MakeFor(EDelivery Delivery, UObject* Outer)
{
	switch (Delivery)
	{
	case EDelivery::Projectile:
		return NewObject<UProjectileDelivery>(Outer ? Outer : GetTransientPackage());

	case EDelivery::Self:
		return NewObject<USelfDelivery>(Outer ? Outer : GetTransientPackage());

	default:
		UE_LOG(LogRecipe, Warning, TEXT("Delivery %s has no behaviour yet."), *RecipeText::Delivery(Delivery));
		return nullptr;
	}
}

bool UDeliveryBehavior::Execute(AActor* Caster, const UAbilityRecipeDataAsset& Source, const URulesetDataAsset* Rules)
{
	return false;
}

EDelivery UDeliveryBehavior::GetDelivery() const
{
	return EDelivery::Self;
}

bool USelfDelivery::Execute(AActor* Caster, const UAbilityRecipeDataAsset& Source, const URulesetDataAsset* Rules)
{
	if (!Caster || !Caster->HasAuthority())
	{
		return false;
	}

	TArray<AActor*> Targets;
	RecipeShape::GatherTargets(Caster->GetWorld(), Source.Recipe.Shape, Caster->GetActorLocation(),
		Caster->GetActorForwardVector(), Caster, nullptr, Targets);

	for (AActor* Target : Targets)
	{
		const FEffectContext Context = URecipeEffectRunner::MakeContext(Target, Caster);
		URecipeEffectRunner::ApplyAll(Context, Source.Recipe.Effects, Rules);
	}

	return true;
}

bool UProjectileDelivery::Execute(AActor* Caster, const UAbilityRecipeDataAsset& Source, const URulesetDataAsset* Rules)
{
	if (!Caster || !Caster->HasAuthority())
	{
		return false;
	}

	UWorld* World = Caster->GetWorld();
	if (!World)
	{
		return false;
	}

	// Spawned ahead of the eyes rather than at them, so it cannot overlap its own caster on the first tick.
	FVector EyeLocation = Caster->GetActorLocation();
	FRotator EyeRotation = Caster->GetActorRotation();
	Caster->GetActorEyesViewPoint(EyeLocation, EyeRotation);

	const FVector SpawnLocation = EyeLocation + EyeRotation.Vector() * 60.f;

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = Caster;
	SpawnParams.Instigator = Cast<APawn>(Caster);
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Resolved to UClass* first: a conditional mixing TSubclassOf with UClass* has no single result type.
	UClass* ProjectileClass = Source.ProjectileClass ? Source.ProjectileClass.Get() : ARecipeProjectile::StaticClass();

	ARecipeProjectile* Projectile = World->SpawnActor<ARecipeProjectile>(ProjectileClass, SpawnLocation, EyeRotation, SpawnParams);
	if (!Projectile)
	{
		UE_LOG(LogRecipe, Error, TEXT("Failed to spawn the projectile for %s."), *Source.GetName());
		return false;
	}

	// The recipe is server state: the impact resolves on the server, and the cosmetic half replicates
	// through the base class's multicast.
	Projectile->SetRecipe(Source.Recipe, const_cast<URulesetDataAsset*>(Rules));
	Projectile->LaunchProjectile(Caster->GetInstigatorController(), Source.ProjectileSpeed, 0.f);

	return true;
}
