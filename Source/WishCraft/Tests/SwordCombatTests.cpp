#include "Animation/AnimMontage.h"
#include "Camera/CameraComponent.h"
#include "Combat/AnimNotifyState_BladeTrace.h"
#include "Combat/ComboWindowSlowdown.h"
#include "Combat/CombatDataAsset.h"
#include "Combat/CombatResolver.h"
#include "Combat/SwordCombatComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/SpringArmComponent.h"
#include "Match/HealthComponent.h"
#include "Misc/AutomationTest.h"
#include "SharedCameraManager.h"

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

	FCombatAttackDefinition MakeAttack(const TCHAR* ActionId, const TCHAR* ComboNext)
	{
		FCombatAttackDefinition Attack;
		Attack.ActionId = FName(ActionId);
		Attack.ComboNext = ComboNext ? FName(ComboNext) : NAME_None;
		return Attack;
	}

	struct FComboInputTestRig
	{
		UWorld* World = nullptr;
		AActor* Owner = nullptr;
		USwordCombatComponent* Combat = nullptr;
		UCombatDataAsset* Data = nullptr;
		UAnimMontage* Montage = nullptr;

		explicit FComboInputTestRig(FAutomationTestBase& Test)
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			if (!Test.TestNotNull(TEXT("Test world created"), World))
			{
				return;
			}
			World->AddToRoot();
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldContext.SetCurrentWorld(World);

			Owner = World->SpawnActor<AActor>();
			Combat = Owner ? NewObject<USwordCombatComponent>(Owner) : nullptr;
			Data = NewObject<UCombatDataAsset>();
			Montage = NewObject<UAnimMontage>(GetTransientPackage());
			Test.TestNotNull(TEXT("Test actor spawned"), Owner);
			if (Test.TestNotNull(TEXT("Combat component created"), Combat))
			{
				Combat->CombatData = Data;
				Combat->RegisterComponent();
			}
		}

		~FComboInputTestRig()
		{
			if (World)
			{
				World->RemoveFromRoot();
				GEngine->DestroyWorldContext(World);
				World->DestroyWorld(false);
			}
		}

		void SetTime(double Seconds) const
		{
			if (World)
			{
				World->TimeSeconds = Seconds;
			}
		}
	};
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FComboWindowSlowdownTest, "WishCraft.Combat.ComboWindowSlowdown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FComboWindowSlowdownTest::RunTest(const FString& Parameters)
{
	FComboWindowSlowdown Slowdown;
	TestTrue(TEXT("Normal before the notify"), FMath::IsNearlyEqual(Slowdown.ToNormalizedMontageSeconds(-0.1), -0.1));
	TestTrue(TEXT("Ramp down integrates the changing rate"), FMath::IsNearlyEqual(Slowdown.ToNormalizedMontageSeconds(0.08), 0.062, 1e-6));
	TestTrue(TEXT("The hold advances at 55 percent"), FMath::IsNearlyEqual(Slowdown.ToNormalizedMontageSeconds(0.18), 0.117, 1e-6));
	TestTrue(TEXT("The full envelope adds 90 ms to playback"), FMath::IsNearlyEqual(Slowdown.ToNormalizedMontageSeconds(0.30), 0.210, 1e-6));
	TestTrue(TEXT("Normal after the envelope"), FMath::IsNearlyEqual(Slowdown.ToNormalizedMontageSeconds(0.40), 0.310, 1e-6));
	for (const double Time : { -0.05, 0.0, 0.04, 0.08, 0.12, 0.18, 0.24, 0.30, 0.40 })
	{
		const double Position = Slowdown.ToNormalizedMontageSeconds(Time);
		TestTrue(TEXT("Montage position and elapsed time map to the same point"), FMath::IsNearlyEqual(Slowdown.ToGameSeconds(Position), Time, 1e-6));
	}

	Slowdown.EaseInSeconds = 0.f;
	Slowdown.EaseOutSeconds = 0.f;
	TestTrue(TEXT("Zero ramps can go directly to and from the hold rate"), FMath::IsNearlyEqual(Slowdown.ToGameSeconds(0.0275), 0.05, 1e-6));
	Slowdown.RateScale = 1.f;
	TestFalse(TEXT("A multiplier of one disables the slowdown"), Slowdown.IsEnabled());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatComboInputPostWindowPressTest, "WishCraft.Combat.ComboInput.PostWindowPress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatComboInputPostWindowPressTest::RunTest(const FString& Parameters)
{
	FComboInputTestRig Rig(*this);
	if (!Rig.Combat)
	{
		return false;
	}

	Rig.Data->FirstAttack = FName(TEXT("A"));
	Rig.Data->InputBufferSeconds = 0.2f;
	Rig.Data->Attacks = { MakeAttack(TEXT("A"), TEXT("B")), MakeAttack(TEXT("B"), TEXT("C")), MakeAttack(TEXT("C"), nullptr) };

	Rig.SetTime(10.0);
	Rig.Combat->RequestAttack();
	TestTrue(TEXT("Neutral press starts A"), Rig.Combat->GetCurrentAction() == FName(TEXT("A")));
	Rig.Combat->TestSetActiveMontage(Rig.Montage);

	Rig.Combat->HandleComboWindowBegin(Rig.Montage);
	Rig.Combat->HandleComboWindowEnd(Rig.Montage);
	Rig.SetTime(10.15);
	Rig.Combat->RequestAttack();
	TestTrue(TEXT("Press after the window closes leaves A playing"), Rig.Combat->GetCurrentAction() == FName(TEXT("A")));
	TestTrue(TEXT("Press after the window queues the combo's first attack"), Rig.Combat->TestGetBufferedAction() == FName(TEXT("A")));

	Rig.SetTime(10.25);
	Rig.Combat->TestMontageBlendingOut(Rig.Montage);
	TestTrue(TEXT("A still-valid press starts A again when the montage reaches its end"), Rig.Combat->GetCurrentAction() == FName(TEXT("A")));
	TestTrue(TEXT("The replayed swing is active"), Rig.Combat->GetPhase() == ECombatPhase::AttackWindup);
	TestTrue(TEXT("The press is consumed once"), Rig.Combat->TestGetBufferedAction().IsNone());

	// The natural end queued both events: the replaced play's Ended arrives right after the replay has begun.
	Rig.Combat->TestMontageEnded(Rig.Montage);
	TestTrue(TEXT("The old montage's end event does not cancel the replayed swing"),
		Rig.Combat->GetCurrentAction() == FName(TEXT("A")) && Rig.Combat->GetPhase() == ECombatPhase::AttackWindup);

	Rig.Combat->TestSetActiveMontage(Rig.Montage);
	Rig.Combat->HandleComboWindowBegin(Rig.Montage);
	Rig.SetTime(10.35);
	Rig.Combat->RequestAttack();
	TestTrue(TEXT("A press inside the window still chains to B"), Rig.Combat->GetCurrentAction() == FName(TEXT("B")));
	TestTrue(TEXT("Chaining in the window leaves nothing buffered"), Rig.Combat->TestGetBufferedAction().IsNone());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatBladeTraceWindowsTest, "WishCraft.Combat.BladeTrace.MultipleWindows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatBladeTraceWindowsTest::RunTest(const FString& Parameters)
{
	FComboInputTestRig Rig(*this);
	if (!Rig.Combat)
	{
		return false;
	}

	Rig.Data->FirstAttack = FName(TEXT("Finisher"));
	Rig.Data->Attacks = { MakeAttack(TEXT("Finisher"), TEXT("FollowUp")), MakeAttack(TEXT("FollowUp"), nullptr) };
	Rig.SetTime(10.0);
	Rig.Combat->RequestAttack();
	Rig.Combat->TestSetActiveMontage(Rig.Montage);

	Rig.Combat->HandleBladeTraceBegin(Rig.Montage);
	TestEqual(TEXT("First blade window is active"), Rig.Combat->GetPhase(), ECombatPhase::AttackActive);
	Rig.Combat->HandleBladeTraceEnd(Rig.Montage);
	TestEqual(TEXT("First blade window ends in recovery"), Rig.Combat->GetPhase(), ECombatPhase::AttackRecovery);
	Rig.Combat->HandleBladeTraceBegin(Rig.Montage);
	TestEqual(TEXT("Second blade window is active"), Rig.Combat->GetPhase(), ECombatPhase::AttackActive);
	Rig.Combat->HandleGunFireEnd(Rig.Montage);
	TestEqual(TEXT("The gun window ending does not close the blade window"), Rig.Combat->GetPhase(), ECombatPhase::AttackActive);

	Rig.Combat->RequestAttack();
	Rig.Combat->HandleComboWindowBegin(Rig.Montage);
	Rig.Combat->TickComponent(0.016f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("A buffered follow-up waits for the blade window to close"), Rig.Combat->GetCurrentAction(), FName(TEXT("Finisher")));
	Rig.Combat->HandleBladeTraceEnd(Rig.Montage);
	Rig.Combat->TickComponent(0.016f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("The buffered follow-up starts after the final sweep"), Rig.Combat->GetCurrentAction(), FName(TEXT("FollowUp")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatComboInputChainEndTest, "WishCraft.Combat.ComboInput.ChainEnd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatComboInputChainEndTest::RunTest(const FString& Parameters)
{
	FComboInputTestRig Rig(*this);
	if (!Rig.Combat)
	{
		return false;
	}

	Rig.Data->FirstAttack = FName(TEXT("A"));
	Rig.Data->InputBufferSeconds = 0.2f;
	Rig.Data->Attacks = { MakeAttack(TEXT("A"), TEXT("B")), MakeAttack(TEXT("B"), nullptr) };

	Rig.SetTime(20.0);
	Rig.Combat->RequestAttack();
	Rig.Combat->TestSetActiveMontage(Rig.Montage);
	Rig.Combat->HandleComboWindowBegin(Rig.Montage);
	Rig.Combat->RequestAttack();
	TestTrue(TEXT("Setup: A chains to B inside the window"), Rig.Combat->GetCurrentAction() == FName(TEXT("B")));

	// B has no ComboNext: its Combo Window must not cut it short, and a press queues the combo's first attack.
	Rig.Combat->TestSetActiveMontage(Rig.Montage);
	Rig.Combat->HandleComboWindowBegin(Rig.Montage);
	Rig.SetTime(20.1);
	Rig.Combat->RequestAttack();
	TestTrue(TEXT("B keeps playing when attack is pressed in its window"), Rig.Combat->GetCurrentAction() == FName(TEXT("B")));
	TestTrue(TEXT("The press queues A for after B finishes"), Rig.Combat->TestGetBufferedAction() == FName(TEXT("A")));

	Rig.Combat->TickComponent(0.016f, LEVELTICK_All, nullptr);
	TestTrue(TEXT("Tick does not cut B short while its window is open"), Rig.Combat->GetCurrentAction() == FName(TEXT("B")));

	Rig.Combat->HandleComboWindowEnd(Rig.Montage);
	Rig.SetTime(20.2);
	Rig.Combat->TestMontageBlendingOut(Rig.Montage);
	TestTrue(TEXT("B finishes, then the still-valid buffered press starts A"), Rig.Combat->GetCurrentAction() == FName(TEXT("A")));
	TestTrue(TEXT("A is in its windup"), Rig.Combat->GetPhase() == ECombatPhase::AttackWindup);
	TestTrue(TEXT("The press is consumed once"), Rig.Combat->TestGetBufferedAction().IsNone());

	// A press that expires before B reaches its end does not start anything.
	Rig.Combat->TestSetActiveMontage(Rig.Montage);
	Rig.Combat->HandleComboWindowBegin(Rig.Montage);
	Rig.SetTime(20.3);
	Rig.Combat->RequestAttack();
	TestTrue(TEXT("Setup: A chains to B again"), Rig.Combat->GetCurrentAction() == FName(TEXT("B")));
	Rig.Combat->TestSetActiveMontage(Rig.Montage);
	Rig.Combat->HandleComboWindowBegin(Rig.Montage);
	Rig.SetTime(20.4);
	Rig.Combat->RequestAttack();
	Rig.SetTime(20.65);
	Rig.Combat->TestMontageBlendingOut(Rig.Montage);
	TestTrue(TEXT("An expired press leaves B as the last action"), Rig.Combat->GetCurrentAction() == FName(TEXT("B")));
	Rig.Combat->TestMontageEnded(Rig.Montage);
	TestTrue(TEXT("B returns to idle after its blend-out"), Rig.Combat->GetPhase() == ECombatPhase::Idle);
	return true;
}

namespace
{
	struct FImpactConfirmTestRig
	{
		UWorld* World = nullptr;
		AActor* Attacker = nullptr;
		USwordCombatComponent* Combat = nullptr;
		UCombatDataAsset* Data = nullptr;
		UAnimMontage* Montage = nullptr;
		APawn* Defender = nullptr;
		UHealthComponent* DefenderHealth = nullptr;

		explicit FImpactConfirmTestRig(FAutomationTestBase& Test, const FCombatImpactConfirmation& Confirmation, int32 ImpactCount = 1)
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			if (!Test.TestNotNull(TEXT("Test world created"), World))
			{
				return;
			}
			World->AddToRoot();
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldContext.SetCurrentWorld(World);

			Attacker = World->SpawnActor<AActor>();
			Combat = Attacker ? NewObject<USwordCombatComponent>(Attacker) : nullptr;
			Data = NewObject<UCombatDataAsset>();
			Montage = NewObject<UAnimMontage>(GetTransientPackage());
			Test.TestNotNull(TEXT("Test actor spawned"), Attacker);
			if (Test.TestNotNull(TEXT("Combat component created"), Combat))
			{
				Combat->CombatData = Data;
				Combat->RegisterComponent();
			}

			FCombatAttackDefinition Attack = MakeAttack(TEXT("Combo"), TEXT("FollowUp"));
			Attack.Damage = 10.f;
			Attack.KnockbackImpulse = 0.f;
			for (int32 Index = 0; Index < FMath::Max(1, ImpactCount); ++Index)
			{
				Attack.ImpactConfirmations.Add(Confirmation);
			}
			FCombatAttackDefinition FollowUp = MakeAttack(TEXT("FollowUp"), nullptr);
			FollowUp.Damage = 10.f;
			FollowUp.KnockbackImpulse = 0.f;
			FollowUp.ImpactConfirmations.Add(Confirmation);
			Data->FirstAttack = FName(TEXT("Combo"));
			Data->Attacks = { Attack, FollowUp };
		}

		~FImpactConfirmTestRig()
		{
			if (World)
			{
				World->RemoveFromRoot();
				GEngine->DestroyWorldContext(World);
				World->DestroyWorld(false);
			}
		}

		void SetTime(double Seconds) const
		{
			if (World)
			{
				World->TimeSeconds = Seconds;
			}
		}

		APawn* SpawnDefender(const FVector& Location)
		{
			if (!World)
			{
				return nullptr;
			}
			APawn* Pawn = World->SpawnActor<APawn>();
			if (!Pawn)
			{
				return nullptr;
			}
			UCapsuleComponent* Capsule = NewObject<UCapsuleComponent>(Pawn, TEXT("ImpactTestCapsule"));
			Capsule->InitCapsuleSize(42.f, 96.f);
			Capsule->SetCollisionObjectType(ECC_Pawn);
			Capsule->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			Capsule->SetCollisionResponseToAllChannels(ECR_Block);
			Pawn->SetRootComponent(Capsule);
			Capsule->RegisterComponent();
			Pawn->SetActorLocation(Location);

			UHealthComponent* Health = NewObject<UHealthComponent>(Pawn, TEXT("Health"));
			Health->MaxHealth = 100.f;
			Health->Health = 100.f;
			Health->RegisterComponent();
			Defender = Pawn;
			DefenderHealth = Health;
			return Pawn;
		}

		AActor* SpawnWall(const FVector& Location, const FVector& Extent)
		{
			if (!World)
			{
				return nullptr;
			}
			AActor* Wall = World->SpawnActor<AActor>();
			if (!Wall)
			{
				return nullptr;
			}
			UBoxComponent* Box = NewObject<UBoxComponent>(Wall, TEXT("ImpactTestWall"));
			Box->InitBoxExtent(Extent);
			Box->SetCollisionObjectType(ECC_WorldStatic);
			Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			Box->SetCollisionResponseToAllChannels(ECR_Block);
			Wall->SetRootComponent(Box);
			Box->RegisterComponent();
			Wall->SetActorLocation(Location);
			return Wall;
		}

		UAnimMontage* MakeBladeTraceMontage(const TArray<FVector2D>& Windows)
		{
			UAnimMontage* TraceMontage = NewObject<UAnimMontage>(GetTransientPackage());
			for (const FVector2D& Window : Windows)
			{
				FAnimNotifyEvent& Event = TraceMontage->Notifies.AddDefaulted_GetRef();
				Event.NotifyName = FName(TEXT("Blade Trace"));
				Event.NotifyStateClass = NewObject<UAnimNotifyState_BladeTrace>(TraceMontage, UAnimNotifyState_BladeTrace::StaticClass());
				Event.Link(TraceMontage, static_cast<float>(Window.X));
				Event.SetDuration(static_cast<float>(Window.Y - Window.X));
				Event.EndLink.Link(TraceMontage, Event.EndLink.GetTime());
			}
			return TraceMontage;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatImpactConfirmationTest, "WishCraft.Combat.BladeTrace.ImpactConfirmation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatImpactConfirmationTest::RunTest(const FString& Parameters)
{
	FCombatImpactConfirmation Confirmation;
	Confirmation.Reach = 200.f;
	Confirmation.HalfAngleDegrees = 60.f;
	Confirmation.VerticalTolerance = 120.f;

	FImpactConfirmTestRig Rig(*this, Confirmation);
	if (!Rig.Combat)
	{
		return false;
	}
	APawn* Defender = Rig.SpawnDefender(FVector(100.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Defender spawned"), Defender) || !TestNotNull(TEXT("Defender health created"), Rig.DefenderHealth))
	{
		return false;
	}

	auto StartOpener = [&Rig](double Now)
	{
		Rig.SetTime(Now);
		Rig.Combat->RequestAttack();
		Rig.Combat->TestSetActiveMontage(Rig.Montage);
		Rig.Combat->HandleBladeTraceBegin(Rig.Montage);
	};
	auto FinishAttack = [&Rig](double Now)
	{
		Rig.SetTime(Now);
		Rig.Combat->TestMontageEnded(Rig.Montage);
	};

	// Empty sweep: the opener fallback lands on the defender ahead and confirms them.
	StartOpener(10.0);
	Rig.Combat->HandleBladeTraceEnd(Rig.Montage);
	TestEqual(TEXT("Opener fallback deals the attack damage"), Rig.DefenderHealth->GetHealth(), 90.f);
	TestTrue(TEXT("A clean opener hit confirms the defender"),
		Rig.Combat->TestHasConfirmedDefender() && Rig.Combat->TestGetConfirmedDefender() == Defender);
	TestTrue(TEXT("The window closes into recovery"), Rig.Combat->GetPhase() == ECombatPhase::AttackRecovery);

	// Range: the same opener misses a defender beyond Reach.
	FinishAttack(10.1);
	TestFalse(TEXT("The combo end clears the confirmed defender"), Rig.Combat->TestHasConfirmedDefender());
	Rig.DefenderHealth->Health = 100.f;
	Defender->SetActorLocation(FVector(250.f, 0.f, 0.f));
	StartOpener(11.0);
	Rig.Combat->HandleBladeTraceEnd(Rig.Montage);
	TestEqual(TEXT("A defender beyond Reach is not confirmed"), Rig.DefenderHealth->GetHealth(), 100.f);
	TestFalse(TEXT("No defender is confirmed out of reach"), Rig.Combat->TestHasConfirmedDefender());

	// Forward cone: a defender within Reach but outside the half-angle misses.
	FinishAttack(11.1);
	Defender->SetActorLocation(FVector(50.f, 100.f, 0.f));
	StartOpener(12.0);
	Rig.Combat->HandleBladeTraceEnd(Rig.Montage);
	TestEqual(TEXT("A defender outside the forward cone is not confirmed"), Rig.DefenderHealth->GetHealth(), 100.f);
	FinishAttack(12.1);

	// Vertical tolerance: an airborne defender above the tolerance misses.
	Defender->SetActorLocation(FVector(100.f, 0.f, 300.f));
	StartOpener(13.0);
	Rig.Combat->HandleBladeTraceEnd(Rig.Montage);
	TestEqual(TEXT("A defender above the vertical tolerance is not confirmed"), Rig.DefenderHealth->GetHealth(), 100.f);
	FinishAttack(13.1);

	// Wall: a blocker between attacker and defender stops the clearance trace.
	Defender->SetActorLocation(FVector(100.f, 0.f, 0.f));
	AActor* Wall = Rig.SpawnWall(FVector(50.f, 0.f, 0.f), FVector(10.f, 60.f, 60.f));
	StartOpener(14.0);
	Rig.Combat->HandleBladeTraceEnd(Rig.Montage);
	TestEqual(TEXT("A wall between the fighters blocks the fallback"), Rig.DefenderHealth->GetHealth(), 100.f);
	FinishAttack(14.1);
	if (Wall)
	{
		Wall->Destroy();
	}

	// Sweep and fallback share the window's attempt: a sweep contact first means the fallback adds no second hit.
	StartOpener(15.0);
	TestTrue(TEXT("Setup: the sweep contact lands clean"), Rig.Combat->TestApplyBladeHit(Defender, 15.0));
	TestEqual(TEXT("Setup: the sweep dealt damage"), Rig.DefenderHealth->GetHealth(), 90.f);
	Rig.Combat->HandleBladeTraceEnd(Rig.Montage);
	TestEqual(TEXT("The fallback does not hit a defender the sweep already hit this window"), Rig.DefenderHealth->GetHealth(), 90.f);

	// Follow-up: a chained attack keeps checking the confirmed defender, without the opener's forward cone.
	FinishAttack(15.1);
	Rig.DefenderHealth->Health = 100.f;
	Defender->SetActorLocation(FVector(100.f, 0.f, 0.f));
	StartOpener(16.0);
	Rig.Combat->HandleBladeTraceEnd(Rig.Montage);
	TestEqual(TEXT("Setup: the new opener hits and confirms the defender"), Rig.DefenderHealth->GetHealth(), 90.f);
	TestTrue(TEXT("Setup: the defender is confirmed"), Rig.Combat->TestHasConfirmedDefender());
	Rig.Combat->HandleComboWindowBegin(Rig.Montage);
	Rig.SetTime(16.2);
	Rig.Combat->RequestAttack();
	TestTrue(TEXT("Setup: the press chains to the follow-up"), Rig.Combat->GetCurrentAction() == FName(TEXT("FollowUp")));
	Defender->SetActorLocation(FVector(-100.f, 60.f, 0.f));
	Rig.Combat->TestSetActiveMontage(Rig.Montage);
	Rig.Combat->HandleBladeTraceBegin(Rig.Montage);
	Rig.Combat->HandleBladeTraceEnd(Rig.Montage);
	TestEqual(TEXT("The follow-up hits the confirmed defender outside the opener cone"), Rig.DefenderHealth->GetHealth(), 80.f);
	TestTrue(TEXT("The follow-up ends in recovery"), Rig.Combat->GetPhase() == ECombatPhase::AttackRecovery);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatImpactConfirmationWindowsTest, "WishCraft.Combat.BladeTrace.ImpactConfirmationWindows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatImpactConfirmationWindowsTest::RunTest(const FString& Parameters)
{
	FCombatImpactConfirmation Confirmation;
	Confirmation.Reach = 200.f;
	Confirmation.HalfAngleDegrees = 60.f;
	Confirmation.VerticalTolerance = 120.f;

	FImpactConfirmTestRig Rig(*this, Confirmation, 2);
	if (!Rig.Combat)
	{
		return false;
	}
	APawn* Defender = Rig.SpawnDefender(FVector(100.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Defender spawned"), Defender) || !TestNotNull(TEXT("Defender health created"), Rig.DefenderHealth))
	{
		return false;
	}

	UAnimMontage* TraceMontage = Rig.MakeBladeTraceMontage({ FVector2D(0.100, 0.200), FVector2D(0.500, 0.600) });
	Rig.Data->Attacks[0].Animation.Animation = TraceMontage;

	// A single frame that spans both windows never opens them: the impact backstop resolves them before idle.
	Rig.SetTime(30.0);
	Rig.Combat->RequestAttack();
	Rig.Combat->TestSetActiveMontage(TraceMontage);
	Rig.Combat->TestMontageBlendingOut(TraceMontage);
	TestEqual(TEXT("A skipped blade window still resolves its opener hit before the combo can chain"), Rig.DefenderHealth->GetHealth(), 80.f);
	TestTrue(TEXT("The skipped window confirmed the defender"), Rig.Combat->TestHasConfirmedDefender());
	Rig.Combat->TestMontageEnded(TraceMontage);
	TestTrue(TEXT("The combo end returns to idle"), Rig.Combat->GetPhase() == ECombatPhase::Idle);

	// Each blade window gets its own attempt: both windows of one attack land on the confirmed defender.
	Rig.DefenderHealth->Health = 100.f;
	Rig.SetTime(31.0);
	Rig.Combat->RequestAttack();
	Rig.Combat->TestSetActiveMontage(TraceMontage);
	Rig.Combat->HandleBladeTraceBegin(TraceMontage);
	Rig.Combat->HandleBladeTraceEnd(TraceMontage);
	TestEqual(TEXT("First blade window hits the opener"), Rig.DefenderHealth->GetHealth(), 90.f);
	Rig.Combat->HandleBladeTraceBegin(TraceMontage);
	Rig.Combat->HandleBladeTraceEnd(TraceMontage);
	TestEqual(TEXT("Second blade window gets its own attempt on the confirmed defender"), Rig.DefenderHealth->GetHealth(), 80.f);
	Rig.Combat->TestMontageEnded(TraceMontage);
	TestTrue(TEXT("Back to idle after both windows"), Rig.Combat->GetPhase() == ECombatPhase::Idle);

	// The montage ending without either notify also resolves one attempt per remaining window.
	Rig.DefenderHealth->Health = 100.f;
	Rig.SetTime(32.0);
	Rig.Combat->RequestAttack();
	Rig.Combat->TestSetActiveMontage(TraceMontage);
	Rig.Combat->TestMontageEnded(TraceMontage);
	TestEqual(TEXT("Two skipped windows each get their own attempt"), Rig.DefenderHealth->GetHealth(), 80.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatSharedCameraMeleeFlagTest, "WishCraft.Combat.SharedCameraMeleeFlag",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatSharedCameraMeleeFlagTest::RunTest(const FString& Parameters)
{
	FComboInputTestRig Rig(*this);
	if (!TestNotNull(TEXT("Combat component created"), Rig.Combat))
	{
		return false;
	}

	USwordCombatComponent* First = Rig.Combat;
	USwordCombatComponent* Second = NewObject<USwordCombatComponent>(Rig.Owner);

	TestFalse(TEXT("Idle with no predicted action is not a combat action"), First->IsInCombatAction());
	const ECombatPhase CombatPhases[] = { ECombatPhase::AttackWindup, ECombatPhase::AttackActive, ECombatPhase::AttackRecovery,
		ECombatPhase::Parry, ECombatPhase::Block, ECombatPhase::Dodge, ECombatPhase::Stunned };
	for (const ECombatPhase InPhase : CombatPhases)
	{
		First->TestSetPhase(InPhase);
		TestTrue(TEXT("Every non-idle phase counts as a combat action"), First->IsInCombatAction());
	}
	First->TestSetPhase(ECombatPhase::Idle);
	First->TestSetPredictedLock(true);
	TestTrue(TEXT("A predicted action awaiting the server counts as a combat action"), First->IsInCombatAction());
	First->TestSetPredictedLock(false);

	TestFalse(TEXT("Two idle fighters are not in melee combat"), USwordCombatComponent::IsSharedCameraMeleeActive(First, Second));
	TestFalse(TEXT("No opponent and an idle fighter are not in melee combat"), USwordCombatComponent::IsSharedCameraMeleeActive(First, nullptr));
	TestFalse(TEXT("No fighters at all are not in melee combat"), USwordCombatComponent::IsSharedCameraMeleeActive(nullptr, nullptr));
	Second->TestSetPhase(ECombatPhase::AttackActive);
	TestTrue(TEXT("Either fighter attacking puts the pair in melee combat"), USwordCombatComponent::IsSharedCameraMeleeActive(First, Second));
	Second->TestSetPhase(ECombatPhase::Idle);
	First->TestSetPhase(ECombatPhase::Parry);
	TestTrue(TEXT("The local fighter's own action puts the pair in melee combat"), USwordCombatComponent::IsSharedCameraMeleeActive(First, Second));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftSharedCameraMeleeRotationTest,
	"WishCraft.Camera.SharedCameraMeleeRotation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWishCraftSharedCameraMeleeRotationTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world created"), World))
	{
		return false;
	}
	World->AddToRoot();
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->DeltaTimeSeconds = 1.f / 60.f;

	const auto SpawnPlayerAt = [World](const FVector& Location) -> AActor*
	{
		AActor* Player = World->SpawnActor<AActor>();
		if (Player)
		{
			USceneComponent* Root = NewObject<USceneComponent>(Player, TEXT("Root"));
			Player->SetRootComponent(Root);
			Root->RegisterComponent();
			Player->SetActorLocation(Location);
		}
		return Player;
	};
	// Side by side, both stationary and inside both the melee (75 cm) and general (100 cm) overlap thresholds.
	AActor* First = SpawnPlayerAt(FVector(0.f, 0.f, 88.f));
	AActor* Second = SpawnPlayerAt(FVector(0.f, 45.f, 88.f));
	if (TestNotNull(TEXT("First player spawned"), First) && TestNotNull(TEXT("Second player spawned"), Second))
	{
		const auto MeasureFirstTickYaw = [World, First, Second, this](bool bMelee) -> float
		{
			ASharedCameraManager* Manager = World->SpawnActor<ASharedCameraManager>();
			USpringArmComponent* Arm = Manager ? Manager->FindComponentByClass<USpringArmComponent>() : nullptr;
			if (!TestNotNull(TEXT("Manager spawned"), Manager) || !TestNotNull(TEXT("Arm found"), Arm))
			{
				return 0.f;
			}
			Manager->SetPlayer(First);
			Manager->SetPlayer(Second);
			Manager->SetMeleeAttacking(bMelee);
			TestTrue(TEXT("The melee flag reads back from the setter"), Manager->IsMeleeAttacking() == bMelee);
			const float YawBefore = Manager->GetActorRotation().Yaw;
			Manager->Tick(1.f / 60.f);
			Arm->TickComponent(1.f / 60.f, LEVELTICK_All, nullptr);
			return FMath::Abs(FMath::FindDeltaAngleDegrees(YawBefore, Manager->GetActorRotation().Yaw));
		};
		const float GeneralYaw = MeasureFirstTickYaw(false);
		const float MeleeYaw = MeasureFirstTickYaw(true);
		TestTrue(FString::Printf(TEXT("The general overlap handling rotates the rig (%.3f deg)"), GeneralYaw), GeneralYaw > 0.1f);
		TestTrue(FString::Printf(TEXT("The melee flag rotates clearly more than the general handling (melee %.3f deg, general %.3f deg)"), MeleeYaw, GeneralYaw),
			MeleeYaw > GeneralYaw * 5.f);
	}

	World->RemoveFromRoot();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatAttackClipEndTest, "WishCraft.Combat.AttackClipEnd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCombatAttackClipEndTest::RunTest(const FString& Parameters)
{
	// Combo_End_Montage shape: 3.645 s long, auto blend-out on with a 0.7 s BlendOut and no custom trigger time.
	// The clip visibly ends where the engine starts its own blend-out (2.945 s), not at the end of the fade tail.
	TestTrue(TEXT("The clip ends where the montage's own auto blend-out begins"),
		FMath::IsNearlyEqual(USwordCombatComponent::ComputeAttackClipEndSeconds(3.645f, true, -1.f, 0.7f, 1.f), 2.945f, 0.001f));
	TestTrue(TEXT("Without auto blend-out the clip runs to the authored end"),
		FMath::IsNearlyEqual(USwordCombatComponent::ComputeAttackClipEndSeconds(3.645f, false, -1.f, 0.7f, 1.f), 3.645f, 0.001f));
	TestTrue(TEXT("A custom blend-out trigger time moves the clip end"),
		FMath::IsNearlyEqual(USwordCombatComponent::ComputeAttackClipEndSeconds(3.645f, true, 0.4f, 0.7f, 1.f), 3.245f, 0.001f));
	TestTrue(TEXT("The instance's blend time multiplier scales the auto blend-out window"),
		FMath::IsNearlyEqual(USwordCombatComponent::ComputeAttackClipEndSeconds(3.645f, true, -1.f, 0.7f, 2.f), 2.245f, 0.001f));
	TestTrue(TEXT("A blend-out longer than the montage never puts the clip end before zero"),
		FMath::IsNearlyEqual(USwordCombatComponent::ComputeAttackClipEndSeconds(0.5f, true, -1.f, 0.7f, 1.f), 0.f, 0.001f));
	return true;
}

#endif
