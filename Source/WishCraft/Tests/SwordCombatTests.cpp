#include "Combat/CombatResolver.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FCombatDefenderSnapshot MakeSnapshot(ECombatPhase Phase, bool bGuardHeld, double PhaseStart, double ParryEnd)
	{
		FCombatDefenderSnapshot Snapshot;
		Snapshot.Phase = Phase;
		Snapshot.bGuardHeld = bGuardHeld;
		Snapshot.PhaseStartServerTime = PhaseStart;
		Snapshot.ParryEndServerTime = ParryEnd;
		Snapshot.DodgeInvulnerableStartSeconds = 0.05f;
		Snapshot.DodgeInvulnerableEndSeconds = 0.36f;
		Snapshot.LatencyPadSeconds = 0.f;
		return Snapshot;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatResolverParryWindowTest, "WishCraft.Combat.Resolver.ParryWindow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatResolverParryWindowTest::RunTest(const FString& Parameters)
{
	const FCombatDefenderSnapshot Snapshot = MakeSnapshot(ECombatPhase::Parry, true, 10.0, 10.25);

	TestTrue(TEXT("Hit at parry start is parried"),
		FCombatResolver::ResolveIncomingHit(Snapshot, 10.0) == ECombatHitResult::Parried);
	TestTrue(TEXT("Hit inside window is parried"),
		FCombatResolver::ResolveIncomingHit(Snapshot, 10.1) == ECombatHitResult::Parried);
	TestTrue(TEXT("Hit at parry end is parried"),
		FCombatResolver::ResolveIncomingHit(Snapshot, 10.25) == ECombatHitResult::Parried);
	TestTrue(TEXT("Hit before the press is a clean hit"),
		FCombatResolver::ResolveIncomingHit(Snapshot, 9.95) == ECombatHitResult::Hit);
	TestTrue(TEXT("Hit after the window with guard held is blocked"),
		FCombatResolver::ResolveIncomingHit(Snapshot, 10.4) == ECombatHitResult::Blocked);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatResolverParryLatencyPadTest, "WishCraft.Combat.Resolver.ParryLatencyPad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatResolverParryLatencyPadTest::RunTest(const FString& Parameters)
{
	FCombatDefenderSnapshot Snapshot = MakeSnapshot(ECombatPhase::Parry, true, 10.0, 10.25);
	Snapshot.LatencyPadSeconds = 0.1f;

	TestTrue(TEXT("Hit inside the leading latency pad is parried"),
		FCombatResolver::ResolveIncomingHit(Snapshot, 9.95) == ECombatHitResult::Parried);
	TestTrue(TEXT("Hit before the leading pad is a clean hit"),
		FCombatResolver::ResolveIncomingHit(Snapshot, 9.8) == ECombatHitResult::Hit);
	TestTrue(TEXT("Hit inside the trailing latency pad is parried"),
		FCombatResolver::ResolveIncomingHit(Snapshot, 10.3) == ECombatHitResult::Parried);
	TestTrue(TEXT("Hit past the trailing pad is blocked"),
		FCombatResolver::ResolveIncomingHit(Snapshot, 10.4) == ECombatHitResult::Blocked);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatResolverDodgeWindowTest, "WishCraft.Combat.Resolver.DodgeWindow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatResolverDodgeWindowTest::RunTest(const FString& Parameters)
{
	const FCombatDefenderSnapshot Snapshot = MakeSnapshot(ECombatPhase::Dodge, false, 20.0, 0.0);

	TestTrue(TEXT("Hit at dodge start is not dodged"),
		FCombatResolver::ResolveIncomingHit(Snapshot, 20.0) == ECombatHitResult::Hit);
	TestTrue(TEXT("Hit inside the invulnerable window is dodged"),
		FCombatResolver::ResolveIncomingHit(Snapshot, 20.1) == ECombatHitResult::Dodged);
	TestTrue(TEXT("Hit at the end of the invulnerable window is dodged"),
		FCombatResolver::ResolveIncomingHit(Snapshot, 20.36) == ECombatHitResult::Dodged);
	TestTrue(TEXT("Hit after the invulnerable window lands"),
		FCombatResolver::ResolveIncomingHit(Snapshot, 20.4) == ECombatHitResult::Hit);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatResolverBlockAndIdleTest, "WishCraft.Combat.Resolver.BlockAndIdle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatResolverBlockAndIdleTest::RunTest(const FString& Parameters)
{
	const FCombatDefenderSnapshot Blocking = MakeSnapshot(ECombatPhase::Block, true, 5.0, 0.0);
	const FCombatDefenderSnapshot BlockReleased = MakeSnapshot(ECombatPhase::Block, false, 5.0, 0.0);
	const FCombatDefenderSnapshot Idle = MakeSnapshot(ECombatPhase::Idle, false, 5.0, 0.0);

	TestTrue(TEXT("Guard held in block answers with Blocked"),
		FCombatResolver::ResolveIncomingHit(Blocking, 5.5) == ECombatHitResult::Blocked);
	TestTrue(TEXT("Block with guard released is a clean hit"),
		FCombatResolver::ResolveIncomingHit(BlockReleased, 5.5) == ECombatHitResult::Hit);
	TestTrue(TEXT("Idle defender takes a clean hit"),
		FCombatResolver::ResolveIncomingHit(Idle, 5.5) == ECombatHitResult::Hit);

	return true;
}

#endif
