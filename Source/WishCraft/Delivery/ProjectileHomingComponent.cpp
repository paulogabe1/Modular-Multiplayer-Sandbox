#include "Delivery/ProjectileHomingComponent.h"

#include "Core/RecipeSettings.h"
#include "Core/WishCraftGameState.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/ProjectileMovementComponent.h"

UProjectileHomingComponent::UProjectileHomingComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void UProjectileHomingComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (DeltaTime <= 0.f)
	{
		return;
	}

	AActor* Projectile = GetOwner();
	if (!Projectile || !Projectile->HasAuthority())
	{
		return;
	}

	const URecipeSettings& Settings = URecipeSettings::Get();
	if (Settings.ProjectileHomingTurnRate <= 0.f)
	{
		return;
	}

	UProjectileMovementComponent* Movement = Projectile->FindComponentByClass<UProjectileMovementComponent>();
	if (!Movement)
	{
		return;
	}

	const float Speed = Movement->Velocity.Size();
	if (Speed <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	const APawn* CasterPawn = Projectile->GetInstigator();
	const UWorld* World = Projectile->GetWorld();
	const AWishCraftGameState* GameState = World ? World->GetGameState<AWishCraftGameState>() : nullptr;
	const APawn* Target = GameState && CasterPawn ? GameState->GetOpponentPawn(CasterPawn) : nullptr;
	if (!Target)
	{
		return;
	}

	// Aim at the same point on the target the launch aim used, so the bend agrees with the initial shot.
	const FVector AimPoint = Target->GetActorLocation()
		+ FVector(0.f, 0.f, Target->GetSimpleCollisionHalfHeight() * Settings.AimHeightFraction);
	const FVector ToTarget = AimPoint - Projectile->GetActorLocation();
	if (ToTarget.IsNearlyZero())
	{
		return;
	}

	const FVector NewDirection = SteerToward(Movement->Velocity / Speed, ToTarget, Settings.ProjectileHomingTurnRate, DeltaTime);
	Movement->Velocity = NewDirection * Speed;
}

FVector UProjectileHomingComponent::SteerToward(const FVector& CurrentDirection, const FVector& DesiredDirection,
	float TurnRateDegreesPerSecond, float DeltaTime)
{
	const FVector Current = CurrentDirection.GetSafeNormal();
	const FVector Desired = DesiredDirection.GetSafeNormal();
	if (Current.IsNearlyZero() || Desired.IsNearlyZero())
	{
		return Current.IsNearlyZero() ? Desired : Current;
	}

	const float Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(Current, Desired), -1.f, 1.f));
	const float MaxStep = FMath::DegreesToRadians(FMath::Max(0.f, TurnRateDegreesPerSecond)) * DeltaTime;
	if (Angle <= MaxStep || Angle <= KINDA_SMALL_NUMBER)
	{
		return Desired;
	}

	// Rotate along the shortest arc around the axis both directions share. Opposite directions have no
	// unique shortest arc, so pick a stable perpendicular to avoid a degenerate zero axis.
	FVector Axis = FVector::CrossProduct(Current, Desired);
	if (!Axis.Normalize())
	{
		Axis = FVector::CrossProduct(Current, FVector::UpVector);
		if (!Axis.Normalize())
		{
			Axis = FVector::CrossProduct(Current, FVector::RightVector);
			Axis = Axis.IsNearlyZero() ? FVector::UpVector : Axis.GetSafeNormal();
		}
	}

	return (FQuat(Axis, MaxStep) * Current).GetSafeNormal();
}
