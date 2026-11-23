#include "Abilities/AbilityRecipeDataAsset.h"
#include "Abilities/DeliveryBehavior.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftRecipeDeliveryTest,
	"WishCraft.Recipe.Delivery", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftRecipeDeliveryTest::RunTest(const FString& Parameters)
{
	// A delivery is chosen from the recipe, with no asset of its own to author or get wrong.
	UDeliveryBehavior* Self = UDeliveryBehavior::MakeFor(EDelivery::Self, GetTransientPackage());
	TestNotNull(TEXT("Self has a behaviour"), Self);
	TestTrue(TEXT("Self resolves to the self delivery"), Self && Self->IsA(USelfDelivery::StaticClass()));

	UDeliveryBehavior* Projectile = UDeliveryBehavior::MakeFor(EDelivery::Projectile, GetTransientPackage());
	TestNotNull(TEXT("Projectile has a behaviour"), Projectile);
	TestTrue(TEXT("Projectile resolves to the projectile delivery"),
		Projectile && Projectile->IsA(UProjectileDelivery::StaticClass()));

	// Melee and Placed are in the enum but have no behaviour yet, and must say so instead of guessing.
	TestNull(TEXT("Melee has no behaviour yet"), UDeliveryBehavior::MakeFor(EDelivery::Melee, GetTransientPackage()));
	TestNull(TEXT("Placed has no behaviour yet"), UDeliveryBehavior::MakeFor(EDelivery::Placed, GetTransientPackage()));

	// Single is pure selection, so it is testable without a world.
	AActor* Hit = NewObject<AActor>();
	AActor* Caster = NewObject<AActor>();

	TArray<AActor*> Targets;
	RecipeShape::GatherTargets(nullptr, EShape::Single, FVector::ZeroVector, FVector::ForwardVector, Hit, nullptr, Targets);
	TestEqual(TEXT("Single takes the direct hit and nobody else"), Targets.Num(), 1);
	TestTrue(TEXT("The direct hit is the victim"), Targets.Num() == 1 && Targets[0] == Hit);

	// A projectile that hits its own caster must not damage it: the caster is the ignored actor.
	RecipeShape::GatherTargets(nullptr, EShape::Single, FVector::ZeroVector, FVector::ForwardVector, Caster, Caster, Targets);
	TestEqual(TEXT("The caster is never its own target"), Targets.Num(), 0);

	// Nothing to hit is empty rather than a crash.
	RecipeShape::GatherTargets(nullptr, EShape::Single, FVector::ZeroVector, FVector::ForwardVector, nullptr, Caster, Targets);
	TestEqual(TEXT("A miss has no targets"), Targets.Num(), 0);

	// Cone includes the pawn its projectile struck. With no world to query, the angle test has nothing else
	// to consider, which is what keeps this testable without one.
	RecipeShape::GatherTargets(nullptr, EShape::Cone, FVector::ZeroVector, FVector::ForwardVector, Hit, nullptr, Targets);
	TestEqual(TEXT("A cone includes the pawn its projectile struck"), Targets.Num(), 1);
	TestTrue(TEXT("The struck pawn is the cone's victim"), Targets.Num() == 1 && Targets[0] == Hit);

	RecipeShape::GatherTargets(nullptr, EShape::Cone, FVector::ZeroVector, FVector::ForwardVector, nullptr, Caster, Targets);
	TestEqual(TEXT("A cone with nothing to hit is empty"), Targets.Num(), 0);

	// Wall is still unimplemented. It logs a warning and hits nothing; only an Error fails a test.
	RecipeShape::GatherTargets(nullptr, EShape::Wall, FVector::ZeroVector, FVector::ForwardVector, Hit, nullptr, Targets);
	TestEqual(TEXT("An unimplemented shape hits nothing rather than pretending"), Targets.Num(), 0);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
