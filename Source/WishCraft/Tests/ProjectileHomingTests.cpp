#include "Delivery/ProjectileHomingComponent.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	float DirectionAngleDegrees(const FVector& A, const FVector& B)
	{
		return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(A.GetSafeNormal(), B.GetSafeNormal()), -1.f, 1.f)));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftProjectileHomingTest,
	"WishCraft.Delivery.ProjectileHoming", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftProjectileHomingTest::RunTest(const FString& Parameters)
{
	const FVector Current = FVector::ForwardVector;
	const FVector OffAxis = FVector(1.f, 1.f, 0.f).GetSafeNormal();

	// Within the per-tick budget the direction lands exactly on the target.
	const FVector SmallTurn = UProjectileHomingComponent::SteerToward(Current, FVector(1.f, 0.1f, 0.f), 60.f, 0.5f);
	TestTrue(TEXT("A small correction reaches the desired direction"), SmallTurn.Equals(FVector(1.f, 0.1f, 0.f).GetSafeNormal(), 1.e-4f));

	// At 45 deg/s for 0.2s a 45 degree target is still capped to a 9 degree turn, with speed preserved.
	const FVector Capped = UProjectileHomingComponent::SteerToward(Current, OffAxis, 45.f, 0.2f);
	TestTrue(TEXT("The capped turn is bounded by turn rate times delta time"),
		FMath::IsNearlyEqual(DirectionAngleDegrees(Current, Capped), 9.f, 0.05f));
	TestTrue(TEXT("Turning preserves the unit length"), FMath::IsNearlyEqual(Capped.Size(), 1.f, 1.e-4f));
	TestTrue(TEXT("The capped turn moves toward the target, not away"),
		FVector::DotProduct(Capped, OffAxis) > FVector::DotProduct(Current, OffAxis));

	// Zero turn rate leaves the flight direction untouched.
	const FVector Straight = UProjectileHomingComponent::SteerToward(Current, OffAxis, 0.f, 0.2f);
	TestTrue(TEXT("A zero turn rate leaves the direction unchanged"), Straight.Equals(Current, 1.e-4f));

	// Exactly opposite directions still produce a defined, bounded turn.
	const FVector Reversed = UProjectileHomingComponent::SteerToward(Current, -Current, 45.f, 0.2f);
	TestTrue(TEXT("An opposite target turns by the capped step"), FMath::IsNearlyEqual(DirectionAngleDegrees(Current, Reversed), 9.f, 0.05f));

	return true;
}

#endif
