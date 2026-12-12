#include "Delivery/DeliveryBehavior.h"

#include "Effects/RecipeEffectRunner.h"
#include "Delivery/RecipeProjectile.h"
#include "Data/RulesetDataAsset.h"
#include "CollisionQueryParams.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Core/RecipeSettings.h"
#include "Core/WishCraftCharacter.h"
#include "Core/WishCraftGameState.h"
#include "Core/WishCraftPlayerController.h"

namespace
{

	/**
	 * True when this caster's screen is on the shared framing camera.
	 *
	 * The view target cannot answer this on the server: a client's controller is non-local there, so
	 * ApplyPreferredCamera skips it and its view target stays the pawn. The replicated preference is the
	 * record of which camera that player wants; the roster decides whether that camera is allowed at all
	 * (exactly two players), the same rule ApplyPreferredCamera applies to the screen.
	 */
	bool UsesSharedCameraForDelivery(const APawn* Caster)
	{
		const AWishCraftPlayerController* PlayerController =
			Caster ? Cast<AWishCraftPlayerController>(Caster->GetController()) : nullptr;

		const AWishCraftGameState* WishGameState =
			Caster && Caster->GetWorld() ? Caster->GetWorld()->GetGameState<AWishCraftGameState>() : nullptr;

		return PlayerController && PlayerController->bPrefersSharedCamera
			&& WishGameState && WishGameState->IsSharedCameraAvailable();
	}

	/** The other player pawn in the match - what a shared-camera shot should lock onto. */
	APawn* FindOtherPawnForDelivery(const APawn* Caster)
	{
		if (!Caster || !Caster->GetWorld())
		{
			return nullptr;
		}

		for (FConstPlayerControllerIterator It = Caster->GetWorld()->GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* Other = It->Get();
			if (Other && Other->GetPawn() && Other->GetPawn() != Caster)
			{
				return Other->GetPawn();
			}
		}

		return nullptr;
	}
}

namespace RecipeShape
{
	bool IsImplemented(EShape Shape)
	{
		switch (Shape)
		{
		case EShape::Single:
		case EShape::Cone:
		case EShape::Orb:
			return true;

		case EShape::Wall:
		default:
			return false;
		}
	}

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
			const URecipeSettings& Settings = URecipeSettings::Get();

			if (World->OverlapMultiByChannel(Overlaps, Origin, FQuat::Identity, ECC_Pawn,
				FCollisionShape::MakeSphere(Settings.OrbRadius), Params))
			{
				for (const FOverlapResult& Result : Overlaps)
				{
					Accept(Result.GetActor());
				}
			}

			break;
		}

		case EShape::Cone:
		{
			// The direct hit is always in. It is the pawn the projectile actually struck, and at point-blank
			// range its offset from the origin is degenerate, so an angle test cannot classify it.
			Accept(DirectHit);

			if (!World)
			{
				break;
			}

			TArray<FOverlapResult> Overlaps;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(RecipeCone), false, Ignored);
			const URecipeSettings& Settings = URecipeSettings::Get();

			if (World->OverlapMultiByChannel(Overlaps, Origin, FQuat::Identity, ECC_Pawn,
				FCollisionShape::MakeSphere(Settings.ConeRange), Params))
			{
				// A sphere overlap is the broad phase; the narrow phase is the angle, so the result is the
				// wedge in front rather than everything on every side.
				const FVector Axis = Direction.GetSafeNormal();
				const float MinDot = FMath::Cos(FMath::DegreesToRadians(Settings.ConeHalfAngleDegrees));

				for (const FOverlapResult& Result : Overlaps)
				{
					AActor* Candidate = Result.GetActor();
					if (!Candidate)
					{
						continue;
					}

					const FVector ToCandidate = Candidate->GetActorLocation() - Origin;
					if (ToCandidate.IsNearlyZero() || FVector::DotProduct(ToCandidate.GetSafeNormal(), Axis) >= MinDot)
					{
						Accept(Candidate);
					}
				}
			}

			break;
		}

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

bool UDeliveryBehavior::IsImplemented(EDelivery Delivery)
{
	switch (Delivery)
	{
	case EDelivery::Projectile:
	case EDelivery::Self:
		return true;

	case EDelivery::Melee:
	case EDelivery::Placed:
	default:
		return false;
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

bool UDeliveryBehavior::Execute(AActor* Caster, const FAbilityRecipe& Recipe, const URulesetDataAsset* Rules)
{
	return false;
}

EDelivery UDeliveryBehavior::GetDelivery() const
{
	return EDelivery::Self;
}

bool USelfDelivery::Execute(AActor* Caster, const FAbilityRecipe& Recipe, const URulesetDataAsset* Rules)
{
	if (!Caster || !Caster->HasAuthority())
	{
		return false;
	}

	TArray<AActor*> Targets;
	RecipeShape::GatherTargets(Caster->GetWorld(), Recipe.Shape, Caster->GetActorLocation(),
		Caster->GetActorForwardVector(), Caster, nullptr, Targets);

	// A Self recipe lands on its caster whatever the shape caught, so the caster is added explicitly rather
	// than depending on an overlap query happening to include the pawn at its centre.
	Targets.AddUnique(Caster);

	for (AActor* Target : Targets)
	{
		const FEffectContext Context = URecipeEffectRunner::MakeContext(Target, Caster, Recipe, Rules);
		URecipeEffectRunner::ApplyAll(Context, Recipe.Effects, Rules);
	}

	return true;
}

FRotator UProjectileDelivery::ResolveAimRotation(const AActor* Caster, const FVector& SpawnOrigin)
{
	if (!Caster)
	{
		return FRotator::ZeroRotator;
	}

	FRotator AimRotation = Caster->GetActorRotation();

	const APawn* CasterPawn = Cast<APawn>(Caster);
	if (!CasterPawn)
	{
		return AimRotation;
	}

	if (AController* Controller = CasterPawn->GetController())
	{
		FVector ViewLocation;
		FRotator ViewRotation;
		Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
		AimRotation = ViewRotation;
	}

	// The framing camera is aimed at the midpoint of both players and mouse look is ignored while it owns the
	// view, so a view-relative shot flies straight between them. Lock onto the other player instead.
	if (UsesSharedCameraForDelivery(CasterPawn))
	{
		if (const APawn* Target = FindOtherPawnForDelivery(CasterPawn))
		{
			const FVector AimPoint = Target->GetActorLocation() +
				FVector(0.f, 0.f, Target->GetSimpleCollisionHalfHeight() * URecipeSettings::Get().AimHeightFraction);
			AimRotation = (AimPoint - SpawnOrigin).Rotation();
		}
	}

	return AimRotation;
}

bool UProjectileDelivery::Execute(AActor* Caster, const FAbilityRecipe& Recipe, const URulesetDataAsset* Rules)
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

	// Reach, spawn offset and speed are project settings, not constants: they are feel and balance, and
	// neither should need a rebuild.
	const URecipeSettings& Settings = URecipeSettings::Get();

	// Spawned from the character, not the camera: while the framing camera owns the view its eye point sits in
	// mid-air between the two players.
	FVector SpawnOrigin = Caster->GetActorLocation();
	SpawnOrigin.Z += Caster->GetSimpleCollisionHalfHeight() * Settings.AimHeightFraction;

	// Resolved by the shared rule, so the actor that flies and the muzzle effect played beside it cannot
	// disagree about which way the shot goes.
	const FRotator AimRotation = ResolveAimRotation(Caster, SpawnOrigin);

	// Point-blank: a projectile created this close is already inside its target, so it reads as passing
	// through it. The shot lands as a melee instead - same effects, same impact, no actor in between.
	if (Settings.PointBlankRange > 0.f)
	{
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(RecipePointBlank), false, Caster);
		const FVector ProbeEnd = SpawnOrigin + AimRotation.Vector() * Settings.PointBlankRange;

		if (World->SweepSingleByChannel(Hit, SpawnOrigin, ProbeEnd, FQuat::Identity, ECC_Pawn,
			FCollisionShape::MakeSphere(Settings.PointBlankProbeRadius), Params) && Hit.GetActor())
		{
			TArray<AActor*> Targets;
			RecipeShape::GatherTargets(World, Recipe.Shape, Hit.ImpactPoint, AimRotation.Vector(),
				Hit.GetActor(), Caster, Targets);

			for (AActor* Target : Targets)
			{
				const FEffectContext Context = URecipeEffectRunner::MakeContext(Target, Caster, Recipe, Rules);
				URecipeEffectRunner::ApplyAll(Context, Recipe.Effects, Rules);
			}

			if (AWishCraftCharacter* CasterCharacter = Cast<AWishCraftCharacter>(Caster))
			{
				CasterCharacter->MulticastPlayDeliveryImpact(Hit.ImpactPoint, AimRotation, Recipe.Delivery,
					Recipe.Element, Recipe.Form, 1.f);
			}

			return true;
		}
	}

	// Ahead of the origin rather than at it, so it cannot overlap its own caster on the first tick.
	const FVector SpawnLocation = SpawnOrigin + AimRotation.Vector() * Settings.ProjectileSpawnOffset;

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = Caster;
	SpawnParams.Instigator = Cast<APawn>(Caster);
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Project-level, not per recipe: a recipe that arrives from a parsed sentence has no asset to carry
	// a class on, and which actor flies is a delivery detail rather than part of the ability's identity.
	UClass* ProjectileClass = URecipeSettings::GetProjectileClass();

	ARecipeProjectile* Projectile = World->SpawnActor<ARecipeProjectile>(ProjectileClass, SpawnLocation, AimRotation, SpawnParams);
	if (!Projectile)
	{
		UE_LOG(LogRecipe, Error, TEXT("Failed to spawn the projectile for %s."), *Recipe.ToString());
		return false;
	}

	// The recipe is server state: the impact resolves on the server, and the cosmetic half replicates
	// through the base class's multicast.
	Projectile->SetRecipe(Recipe, const_cast<URulesetDataAsset*>(Rules));
	Projectile->LaunchProjectile(Caster->GetInstigatorController(), FMath::Max(0.f, Settings.ProjectileSpeed), 0.f);

	return true;
}
