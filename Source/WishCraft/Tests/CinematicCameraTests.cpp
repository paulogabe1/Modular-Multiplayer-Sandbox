#include "Camera/CinematicFramingSolver.h"
#include "Camera/CinematicCameraModifier.h"
#include "Camera/WishCraftCinematicCameraSubsystem.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/SpringArmComponent.h"
#include "Misc/AutomationTest.h"
#include "SharedCameraManager.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftCinematicFramingTest,
	"WishCraft.Camera.CinematicFraming", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftCinematicFramingTest::RunTest(const FString& Parameters)
{
	FCinematicShotDefinition Shot;
	Shot.SideAngleDegrees = 90.f;
	Shot.PitchDegrees = -15.f;
	Shot.Distance = 400.f;
	Shot.FOV = 60.f;
	Shot.MinDistance = 100.f;
	Shot.MaxDistance = 2000.f;
	Shot.PushInEndScale = 1.f;
	Shot.FOVPunch = 0.f;

	FCinematicFramingTargets Targets;
	Targets.AttackerLocation = FVector(0.f, 0.f, 0.f);
	Targets.AttackerForward = FVector(1.f, 0.f, 0.f);
	Targets.bHasOpponent = true;
	Targets.OpponentLocation = FVector(300.f, 0.f, 0.f);

	// A side profile sits on the Y axis, halfway between the two fighters, and looks back at the midpoint.
	const FCinematicFramingResult Midpoint = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.f);
	TestTrue(TEXT("Midpoint focus lies between the fighters"), Midpoint.FocusPoint.Equals(FVector(150.f, 0.f, Shot.FocusHeight), 0.1f));
	TestTrue(TEXT("A 90 degree side shot sits on the perpendicular axis"), FMath::IsNearlyEqual(Midpoint.Location.X, 150.f, 0.5f));
	TestTrue(TEXT("The camera looks back across the line between the fighters"), FMath::Abs(Midpoint.Location.Y) > 100.f);
	TestTrue(TEXT("The shot distance is honoured when both fighters fit"), FMath::IsNearlyEqual(FVector::Dist(Midpoint.Location, Midpoint.FocusPoint), 400.f, 1.f));
	TestTrue(TEXT("The camera looks at its focus point"), (Midpoint.FocusPoint - Midpoint.Location).GetSafeNormal().Equals(Midpoint.Rotation.Vector(), 1.e-3f));
	TestTrue(TEXT("A downward pitch puts the camera above the focus"), Midpoint.Location.Z > Midpoint.FocusPoint.Z);

	// Pushing in shortens the distance at elapsed time and the FOV punch widens the lens mid-shot.
	Shot.PushInEndScale = 0.8f;
	Shot.MaxHoldSeconds = 1.5f;
	Shot.FOVPunch = 5.f;
	const FCinematicFramingResult Late = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.75f);
	TestTrue(TEXT("The push-in shortens the camera distance over the hold"), FVector::Dist(Late.Location, Late.FocusPoint) < FVector::Dist(Midpoint.Location, Midpoint.FocusPoint) * 0.9f);
	TestTrue(TEXT("The FOV punch widens the lens"), Late.FOV > Shot.FOV);

	// Fighters far apart pull the camera back so both still fit in frame.
	Shot.PushInEndScale = 1.f;
	Shot.FOVPunch = 0.f;
	Targets.OpponentLocation = FVector(1600.f, 0.f, 0.f);
	const FCinematicFramingResult Wide = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.f);
	TestTrue(TEXT("A wide target spread pulls the camera back beyond its base distance"), FVector::Dist(Wide.Location, Wide.FocusPoint) > 400.f);
	TestTrue(TEXT("The fit distance never exceeds the shot's maximum"), FVector::Dist(Wide.Location, Wide.FocusPoint) <= Shot.MaxDistance + 1.f);

	// A projectile between the fighters stays inside the frame in ProjectileSide mode.
	Shot.FramingMode = ECinematicFramingMode::ProjectileSide;
	Shot.MaxDistance = 3000.f;
	Targets.OpponentLocation = FVector(600.f, 0.f, 0.f);
	Targets.bHasProjectile = true;
	Targets.ProjectileLocation = FVector(450.f, 120.f, 180.f);
	const FCinematicFramingResult Tracked = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.f);
	TestTrue(TEXT("Projectile framing pulls focus toward the projectile"), Tracked.FocusPoint.Y > 0.f);
	TestTrue(TEXT("Projectile framing keeps every target in front of the camera"),
		FVector::DotProduct(Tracked.Rotation.Vector(), (Targets.ProjectileLocation - Tracked.Location).GetSafeNormal()) > 0.9f);

	// Once the projectile has flown past the framing range it drops out of the frame and stops pulling the camera.
	TestTrue(TEXT("A projectile inside the frame radius is in frame"), FCinematicFramingSolver::IsProjectileInFrame(Shot, Targets));
	Targets.ProjectileLocation = FVector(4000.f, 0.f, 180.f);
	TestFalse(TEXT("A projectile far past the frame radius is out of frame"), FCinematicFramingSolver::IsProjectileInFrame(Shot, Targets));
	const FCinematicFramingResult LeftBehind = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.f);
	TestTrue(TEXT("A projectile out of range stops pulling the focus"),
		LeftBehind.FocusPoint.Equals(FVector(300.f, 0.f, Shot.FocusHeight), 0.1f));

	// Single player: the frame holds the lone caster whatever the projectile does, so the camera never slides
	// off with it and loses the subject.
	Shot.FramingMode = ECinematicFramingMode::ProjectileSide;
	Shot.Distance = 500.f;
	Shot.MaxDistance = 1100.f;
	Targets = FCinematicFramingTargets();
	Targets.AttackerLocation = FVector(0.f, 0.f, 0.f);
	Targets.AttackerForward = FVector(1.f, 0.f, 0.f);
	Targets.bHasProjectile = true;
	Targets.ProjectileLocation = FVector(300.f, 0.f, 50.f);
	const FCinematicFramingResult NearCast = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.f);
	Targets.ProjectileLocation = FVector(2500.f, 0.f, 50.f);
	const FCinematicFramingResult FarCast = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.f);
	TestTrue(TEXT("A lone caster keeps the frame when the projectile has left"),
		FarCast.FocusPoint.Equals(FVector(120.f, 0.f, Shot.FocusHeight), 0.1f));
	TestTrue(TEXT("A far projectile leaves the shot distance unchanged"),
		FMath::IsNearlyEqual(FVector::Dist(NearCast.Location, NearCast.FocusPoint), FVector::Dist(FarCast.Location, FarCast.FocusPoint), 1.f));
	TestTrue(TEXT("The caster stays inside the frame when the projectile is far away"),
		FVector::DotProduct(FarCast.Rotation.Vector(), (FVector(0.f, 0.f, Shot.FocusHeight) - FarCast.Location).GetSafeNormal()) > 0.9f);

	// Opponent mode mirrors Attacker: it centres the opponent from the attacker's side of the fight line. A pair
	// of Attacker and Opponent beats with mirrored side angles (30 and 150) sits on the same side of the line, so
	// the smoothed switch between them sweeps beside both fighters instead of through them.
	Targets = FCinematicFramingTargets();
	Targets.AttackerLocation = FVector(0.f, 0.f, 0.f);
	Targets.AttackerForward = FVector(1.f, 0.f, 0.f);
	Targets.bHasOpponent = true;
	Targets.OpponentLocation = FVector(300.f, 0.f, 0.f);
	Shot.FramingMode = ECinematicFramingMode::Opponent;
	Shot.SideAngleDegrees = 150.f;
	Shot.PitchDegrees = -6.f;
	Shot.Distance = 380.f;
	Shot.FOV = 50.f;
	Shot.TargetPadding = 0.15f;
	Shot.MaxDistance = 950.f;
	const FCinematicFramingResult Opponent = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.f);
	TestTrue(TEXT("Opponent framing centres the opponent"), Opponent.FocusPoint.Equals(FVector(265.f, 0.f, Shot.FocusHeight), 0.1f));
	TestTrue(TEXT("Opponent framing sits behind the attacker on the attacker's side of the line"),
		Opponent.Location.X < Targets.AttackerLocation.X && Opponent.Location.Y > 0.f);
	TestTrue(TEXT("Opponent framing looks at its focus point"),
		(Opponent.FocusPoint - Opponent.Location).GetSafeNormal().Equals(Opponent.Rotation.Vector(), 1.e-3f));

	Shot.FramingMode = ECinematicFramingMode::Attacker;
	Shot.SideAngleDegrees = 30.f;
	Shot.PitchDegrees = -8.f;
	const FCinematicFramingResult Attacker = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.f);
	TestTrue(TEXT("Attacker framing sits beyond the opponent on the same side as the Opponent beat"),
		Attacker.Location.X > Targets.OpponentLocation.X && Attacker.Location.Y > 0.f);
	TestTrue(TEXT("The switch between Attacker and Opponent beats keeps the camera clear of the fight line"),
		FMath::Min(Attacker.Location.Y, Opponent.Location.Y) > 100.f);

	// Head-on attacker beat: straight in front of the attacker on the fight line, fitting only the attacker so a
	// lifted opponent does not pull it back into a wide two-shot.
	Shot.FramingMode = ECinematicFramingMode::AttackerHeadOn;
	Shot.SideAngleDegrees = 0.f;
	Shot.PitchDegrees = -3.f;
	Shot.Distance = 380.f;
	Shot.FOV = 50.f;
	Shot.PushInEndScale = 1.f;
	Shot.FOVPunch = 0.f;
	Shot.MaxHoldSeconds = 2.f;
	Targets.OpponentLocation = FVector(300.f, 0.f, 600.f);
	const FCinematicFramingResult HeadOn = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.f);
	TestTrue(TEXT("Head-on framing focuses the attacker"), HeadOn.FocusPoint.Equals(FVector(0.f, 0.f, Shot.FocusHeight), 0.1f));
	TestTrue(TEXT("Head-on framing sits straight in front of the attacker on the fight line"),
		FMath::IsNearlyEqual(HeadOn.Location.Y, 0.f, 1.f) && HeadOn.Location.X > 300.f);
	TestTrue(TEXT("Head-on framing is not pulled back by a lifted opponent"),
		FVector::Dist(HeadOn.Location, HeadOn.FocusPoint) < 450.f);
	TestTrue(TEXT("Head-on framing looks back at the attacker"),
		FVector::DotProduct(HeadOn.Rotation.Vector(), FVector(-1.f, 0.f, 0.f)) > 0.95f);

	// The visible character mesh can be rotated relative to the actor root. Head-on framing follows the mesh facing,
	// not the actor forward or the fight line, or the "front" shot turns into a profile.
	Targets.AttackerForward = FVector(1.f, 0.f, 0.f);
	Targets.AttackerFacing = FVector(0.f, -1.f, 0.f);
	const FCinematicFramingResult HeadOnFacing = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.f);
	TestTrue(TEXT("Head-on framing sits in front of the visible character facing, not the actor forward"),
		HeadOnFacing.Location.Y < -300.f && FMath::IsNearlyEqual(HeadOnFacing.Location.X, 0.f, 1.f));
	TestTrue(TEXT("Head-on framing looks back along the visible character facing"),
		FVector::DotProduct(HeadOnFacing.Rotation.Vector(), FVector(0.f, 1.f, 0.f)) > 0.95f);
	Targets.AttackerFacing = FVector(1.f, 0.f, 0.f);

	// Gun POV: the camera sits just behind the gun on the line to the opponent and looks past the gun at them.
	Shot.FramingMode = ECinematicFramingMode::GunPOV;
	Shot.Distance = 100.f;
	Shot.SideAngleDegrees = 0.f;
	Shot.PitchDegrees = 0.f;
	Shot.FOV = 55.f;
	Shot.FocusHeight = 130.f;
	Targets = FCinematicFramingTargets();
	Targets.AttackerLocation = FVector(0.f, 0.f, 0.f);
	Targets.AttackerForward = FVector(1.f, 0.f, 0.f);
	Targets.bHasOpponent = true;
	Targets.OpponentLocation = FVector(400.f, 0.f, 0.f);
	Targets.bHasGun = true;
	Targets.GunLocation = FVector(120.f, 20.f, 130.f);
	Targets.GunDirection = FVector(1.f, 0.f, 0.f);
	const FCinematicFramingResult Gun = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.f);
	const FVector ToOpponent = (Gun.FocusPoint - Targets.GunLocation).GetSafeNormal();
	TestTrue(TEXT("Gun POV focuses the opponent"), Gun.FocusPoint.Equals(FVector(400.f, 0.f, Shot.FocusHeight), 0.1f));
	TestTrue(TEXT("Gun POV sits the shot distance directly behind the gun along the line to the opponent"),
		(Gun.Location - Targets.GunLocation).Equals(-ToOpponent * Shot.Distance, 0.5f));
	TestTrue(TEXT("Gun POV looks past the gun at the opponent"),
		(Gun.FocusPoint - Gun.Location).GetSafeNormal().Equals(Gun.Rotation.Vector(), 1.e-3f));

	// Side angle and pitch orbit around the gun while keeping the standoff.
	Shot.SideAngleDegrees = 30.f;
	Shot.PitchDegrees = -10.f;
	const FCinematicFramingResult GunAngled = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.f);
	TestTrue(TEXT("Gun POV keeps its standoff when orbiting the gun"),
		FMath::IsNearlyEqual(FVector::Dist(GunAngled.Location, Targets.GunLocation), Shot.Distance, 0.5f));
	TestTrue(TEXT("A negative pitch raises the gun POV camera above the gun"), GunAngled.Location.Z > Targets.GunLocation.Z);

	// Without an opponent it still sits behind the gun and aims along the attacker's forward line.
	Targets.bHasOpponent = false;
	Shot.SideAngleDegrees = 0.f;
	Shot.PitchDegrees = 0.f;
	const FCinematicFramingResult GunSolo = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.f);
	TestTrue(TEXT("Gun POV without an opponent sits just behind the gun"),
		(GunSolo.Location - Targets.GunLocation).Equals(FVector(-Shot.Distance, 0.f, 0.f), 0.5f));
	TestTrue(TEXT("Gun POV without an opponent aims along the attacker's forward line"),
		FVector::DotProduct(GunSolo.Rotation.Vector(), FVector(1.f, 0.f, 0.f)) > 0.999f);

	// The gun is raised overhead pointing at the sky during the wind-up: with nobody to face, the solo fallback
	// must still frame the arena ahead instead of staring down the barrel into empty sky.
	Targets.GunDirection = FVector(0.2f, 0.f, 0.98f).GetSafeNormal();
	const FCinematicFramingResult GunSoloRaised = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.f);
	TestTrue(TEXT("Gun POV solo fallback ignores a raised barrel and keeps the arena in view"),
		GunSoloRaised.Rotation.Vector().X > 0.999f && FMath::Abs(GunSoloRaised.Rotation.Vector().Z) < 0.01f);
	TestTrue(TEXT("Gun POV solo fallback keeps the camera behind the gun along the attacker's heading"),
		(GunSoloRaised.Location - Targets.GunLocation).Equals(FVector(-Shot.Distance, 0.f, 0.f), 0.5f));
	Targets.GunDirection = FVector(1.f, 0.f, 0.f);

	// A gun aimed steeply up at a lifted opponent is still filmed from behind its barrel along the 3D aim line.
	Shot.FocusHeight = 0.f;
	Targets.bHasOpponent = true;
	Targets.OpponentLocation = FVector(400.f, 0.f, 400.f);
	const FCinematicFramingResult GunUp = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.f);
	const FVector UpAim = (GunUp.FocusPoint - Targets.GunLocation).GetSafeNormal();
	TestTrue(TEXT("Gun POV stays on the 3D line behind a gun aimed upward"),
		(GunUp.Location - Targets.GunLocation).Equals(-UpAim * Shot.Distance, 0.5f));
	TestTrue(TEXT("Gun POV aimed upward looks down the aim line at the opponent"),
		(GunUp.FocusPoint - GunUp.Location).GetSafeNormal().Equals(GunUp.Rotation.Vector(), 1.e-3f));

	// A positive side angle moves the camera to the right of the aim line, measured in the aim's own frame.
	Shot.FocusHeight = 130.f;
	Shot.SideAngleDegrees = 30.f;
	Shot.PitchDegrees = 0.f;
	Targets.OpponentLocation = FVector(400.f, 0.f, 0.f);
	const FCinematicFramingResult GunRight = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.f);
	const FVector RightAim = (GunRight.FocusPoint - Targets.GunLocation).GetSafeNormal();
	const FVector AimRight = FVector::CrossProduct(FVector::UpVector, RightAim).GetSafeNormal();
	const FVector FromGunToCamera = GunRight.Location - Targets.GunLocation;
	TestTrue(TEXT("A positive gun POV side angle swings the camera to the right of the aim line"),
		FVector::DotProduct(FromGunToCamera, AimRight) > 10.f && FVector::DotProduct(FromGunToCamera, RightAim) < 0.f);
	Shot.SideAngleDegrees = 0.f;

	// Without a gun pose GunPOV falls back to the opponent framing instead of producing a broken pose.
	Targets.bHasGun = false;
	Targets.bHasOpponent = true;
	const FCinematicFramingResult GunFallback = FCinematicFramingSolver::ComputePOV(Shot, Targets, 0.f);
	TestTrue(TEXT("Gun POV without a weapon falls back to the opponent focus"),
		GunFallback.FocusPoint.Equals(FVector(400.f - 35.f, 0.f, Shot.FocusHeight), 0.1f));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftCinematicModifierBlendTest,
	"WishCraft.Camera.CinematicModifierBlend", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftCinematicModifierBlendTest::RunTest(const FString& Parameters)
{
	const FVector Focus(25.f, 25.f, 318.f);
	const FVector ShotLocation(-350.f, 341.f, 406.f);
	const FRotator ShotRotation(-10.f, -40.f, 0.f);
	const float ShotFOV = 62.f;

	FMinimalViewInfo BasePOV;
	BasePOV.Location = FVector(-246.f, -189.f, 340.f);
	BasePOV.Rotation = FRotator(0.f, 45.f, 0.f);
	BasePOV.FOV = 80.f;

	UCinematicCameraModifier* Modifier = NewObject<UCinematicCameraModifier>();
	Modifier->ClearShot();
	Modifier->SetShotTarget(ShotLocation, ShotRotation, ShotFOV, Focus, 1.f, 0.24f);
	TestFalse(TEXT("A shot target enables the modifier"), Modifier->IsDisabled());

	// Half-way through the blend in: the camera must travel on an arc around the focus, not the straight
	// chord, and keep pointing at the focus so the subject stays in frame.
	FMinimalViewInfo MidPOV = BasePOV;
	Modifier->ModifyCamera(0.12f, MidPOV);
	const float BaseRadius = FVector::Dist(BasePOV.Location, Focus);
	const float ShotRadius = FVector::Dist(ShotLocation, Focus);
	const float MidRadius = FVector::Dist(MidPOV.Location, Focus);
	TestTrue(TEXT("The blended camera stays between the two orbit radii"),
		MidRadius > FMath::Min(BaseRadius, ShotRadius) - 1.f && MidRadius < FMath::Max(BaseRadius, ShotRadius) + 1.f);
	const FVector ChordMid = FMath::Lerp(BasePOV.Location, ShotLocation, 0.5f);
	TestTrue(TEXT("The orbit keeps the camera further from the focus than the straight chord does"),
		MidRadius > FVector::Dist(ChordMid, Focus) + 5.f);
	TestTrue(TEXT("The blended camera keeps looking at the focus"),
		FVector::DotProduct(MidPOV.Rotation.Vector(), (Focus - MidPOV.Location).GetSafeNormal()) > 0.985f);

	// Finishing the blend lands on the shot pose.
	FMinimalViewInfo EndPOV = BasePOV;
	for (int32 Step = 0; Step < 10; ++Step)
	{
		EndPOV = BasePOV;
		Modifier->ModifyCamera(0.05f, EndPOV);
	}
	TestTrue(TEXT("The blend in lands on the shot location"), EndPOV.Location.Equals(ShotLocation, 0.5f));
	TestTrue(TEXT("The blend in lands on the shot lens"), FMath::IsNearlyEqual(EndPOV.FOV, ShotFOV, 0.1f));

	// Blending back orbits the other way and lands exactly on the live base camera.
	Modifier->SetShotTarget(ShotLocation, ShotRotation, ShotFOV, Focus, 0.f, 0.42f);
	FMinimalViewInfo BackPOV = BasePOV;
	for (int32 Step = 0; Step < 20; ++Step)
	{
		BackPOV = BasePOV;
		Modifier->ModifyCamera(0.05f, BackPOV);
	}
	TestTrue(TEXT("Blending out lands back on the base camera"), BackPOV.Location.Equals(BasePOV.Location, 0.5f));
	TestTrue(TEXT("Blending out restores the base lens"), FMath::IsNearlyEqual(BackPOV.FOV, BasePOV.FOV, 0.1f));
	TestTrue(TEXT("The modifier disables itself once the blend out lands"), Modifier->IsDisabled());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftCinematicMeleeLatchTest,
	"WishCraft.Camera.CinematicMeleeLatch", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftCinematicMeleeLatchTest::RunTest(const FString& Parameters)
{
	APawn* Attacker = NewObject<APawn>(GetTransientPackage(), NAME_None, RF_Transient);
	APawn* OtherPawn = NewObject<APawn>(GetTransientPackage(), NAME_None, RF_Transient);
	FWishCraftCinematicView View;
	const FName HeavyCleave(TEXT("HeavyCleave"));
	const FName LightSlash(TEXT("LightSlash"));
	const FName HeavyCleaveShotA(TEXT("HeavyCleaveA"));
	const FName HeavyCleaveShotB(TEXT("HeavyCleaveB"));

	TestTrue(TEXT("An unlatched attack can start its melee shot"),
		UWishCraftCinematicCameraSubsystem::CanStartMeleeShot(View, Attacker, true, HeavyCleave, HeavyCleaveShotA));
	TestFalse(TEXT("No melee shot starts without a pawn or an attack"),
		UWishCraftCinematicCameraSubsystem::CanStartMeleeShot(View, nullptr, true, HeavyCleave, HeavyCleaveShotA));

	// Once a shot has fired for a Heavy Cleave, the same continuous action cannot fire it again even after the shot
	// has ended (for example when a chained Heavy Cleave outlasts the shot's MaxHoldSeconds).
	UWishCraftCinematicCameraSubsystem::LatchMeleeShot(View, Attacker, HeavyCleave, HeavyCleaveShotA);
	TestFalse(TEXT("A latched shot cannot re-trigger while its attack keeps running"),
		UWishCraftCinematicCameraSubsystem::CanStartMeleeShot(View, Attacker, true, HeavyCleave, HeavyCleaveShotA));
	TestTrue(TEXT("A different shot sharing the same attack can still fire in this run"),
		UWishCraftCinematicCameraSubsystem::CanStartMeleeShot(View, Attacker, true, HeavyCleave, HeavyCleaveShotB));
	TestTrue(TEXT("Another pawn's attack is not blocked by this pawn's latch"),
		UWishCraftCinematicCameraSubsystem::CanStartMeleeShot(View, OtherPawn, true, HeavyCleave, HeavyCleaveShotA));
	TestFalse(TEXT("Checking another pawn leaves this pawn's latch in place"),
		UWishCraftCinematicCameraSubsystem::CanStartMeleeShot(View, Attacker, true, HeavyCleave, HeavyCleaveShotA));
	UWishCraftCinematicCameraSubsystem::LatchMeleeShot(View, Attacker, HeavyCleave, HeavyCleaveShotB);
	TestFalse(TEXT("After both shots fired, neither can trigger again in the same run"),
		UWishCraftCinematicCameraSubsystem::CanStartMeleeShot(View, Attacker, true, HeavyCleave, HeavyCleaveShotB));

	// Chaining into a different attack releases the latch.
	TestTrue(TEXT("A different attack releases the latch"),
		UWishCraftCinematicCameraSubsystem::CanStartMeleeShot(View, Attacker, true, LightSlash, HeavyCleaveShotA));
	TestTrue(TEXT("The pawn is re-armed once it has left the latched action"),
		UWishCraftCinematicCameraSubsystem::CanStartMeleeShot(View, Attacker, true, HeavyCleave, HeavyCleaveShotA));

	// Idling out clears the latch, so a later Heavy Cleave gets its own shot.
	UWishCraftCinematicCameraSubsystem::LatchMeleeShot(View, Attacker, HeavyCleave, HeavyCleaveShotA);
	TestFalse(TEXT("Returning to idle ends the latch"),
		UWishCraftCinematicCameraSubsystem::CanStartMeleeShot(View, Attacker, false, HeavyCleave, HeavyCleaveShotA));
	TestTrue(TEXT("A new Heavy Cleave after idling can trigger again"),
		UWishCraftCinematicCameraSubsystem::CanStartMeleeShot(View, Attacker, true, HeavyCleave, HeavyCleaveShotA));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftCinematicSequenceHoldTest,
	"WishCraft.Camera.CinematicSequenceHold", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftCinematicSequenceHoldTest::RunTest(const FString& Parameters)
{
	const float HeldTime = 4.2f;

	TestTrue(TEXT("While the shot's attack is playing the sequence follows the montage"),
		FMath::IsNearlyEqual(UWishCraftCinematicCameraSubsystem::ResolveMeleeSequenceTime(false, true, HeldTime, 2.5f, 0.f), 2.5f, 0.001f));
	TestTrue(TEXT("The sequence start offset is subtracted while following the montage"),
		FMath::IsNearlyEqual(UWishCraftCinematicCameraSubsystem::ResolveMeleeSequenceTime(false, true, HeldTime, 2.5f, 1.f), 1.5f, 0.001f));
	TestTrue(TEXT("While blending out, the same attack keeps the sequence following the montage forward"),
		FMath::IsNearlyEqual(UWishCraftCinematicCameraSubsystem::ResolveMeleeSequenceTime(true, true, 1.f, 2.5f, 0.f), 2.5f, 0.001f));
	TestTrue(TEXT("During blend-out the sequence time is held when a new attack starts"),
		FMath::IsNearlyEqual(UWishCraftCinematicCameraSubsystem::ResolveMeleeSequenceTime(true, true, HeldTime, 0.f, 0.f), HeldTime, 0.001f));
	TestTrue(TEXT("A different attack run does not move the sequence time"),
		FMath::IsNearlyEqual(UWishCraftCinematicCameraSubsystem::ResolveMeleeSequenceTime(false, false, HeldTime, 0.f, 0.f), HeldTime, 0.001f));
	TestTrue(TEXT("Between montages the last animated time is held"),
		FMath::IsNearlyEqual(UWishCraftCinematicCameraSubsystem::ResolveMeleeSequenceTime(false, true, HeldTime, -1.f, 0.f), HeldTime, 0.001f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftCinematicBlendOutStartTest,
	"WishCraft.Camera.CinematicBlendOutStartPosition", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftCinematicBlendOutStartTest::RunTest(const FString& Parameters)
{
	// BlendOutSeconds 2, BlendOutStartPosition 0.5: the blend starts 1 second before the clip ends.
	TestFalse(TEXT("Position 0.5 waits while more than 1 s of clip remains"),
		UWishCraftCinematicCameraSubsystem::IsBlendOutDue(true, 1.2f, 2.f, 0.5f));
	TestTrue(TEXT("Position 0.5 starts the blend 1 s before the clip end"),
		UWishCraftCinematicCameraSubsystem::IsBlendOutDue(true, 1.0f, 2.f, 0.5f));
	TestTrue(TEXT("Position 0.5 stays due closer to the clip end"),
		UWishCraftCinematicCameraSubsystem::IsBlendOutDue(true, 0.2f, 2.f, 0.5f));

	// Position 0 starts the blend a full BlendOutSeconds before the clip ends, so the blend lands as the clip ends.
	TestFalse(TEXT("Position 0 waits while more than BlendOutSeconds of clip remains"),
		UWishCraftCinematicCameraSubsystem::IsBlendOutDue(true, 2.1f, 2.f, 0.f));
	TestTrue(TEXT("Position 0 starts the blend BlendOutSeconds before the clip end"),
		UWishCraftCinematicCameraSubsystem::IsBlendOutDue(true, 2.0f, 2.f, 0.f));

	// Position 1 leaves the blend-out where it was: when the attack has finished.
	TestFalse(TEXT("Position 1 does not blend out before the clip ends"),
		UWishCraftCinematicCameraSubsystem::IsBlendOutDue(true, 0.05f, 2.f, 1.f));
	TestTrue(TEXT("The end of the attack always starts the blend-out"),
		UWishCraftCinematicCameraSubsystem::IsBlendOutDue(false, 5.f, 2.f, 0.f));

	// An unknown clip end (no montage playing or paused) only blends out when the action ends.
	TestFalse(TEXT("An unknown clip end does not start the blend early"),
		UWishCraftCinematicCameraSubsystem::IsBlendOutDue(true, -1.f, 2.f, 0.f));
	TestTrue(TEXT("An unknown clip end still blends out at the end of the action"),
		UWishCraftCinematicCameraSubsystem::IsBlendOutDue(false, -1.f, 2.f, 0.f));

	// Out-of-range authoring is clamped: above 1 behaves like 1, below 0 like 0; zero blend-out starts at the clip end.
	TestFalse(TEXT("A position above 1 behaves like 1"),
		UWishCraftCinematicCameraSubsystem::IsBlendOutDue(true, 0.5f, 2.f, 1.5f));
	TestTrue(TEXT("A negative position behaves like 0"),
		UWishCraftCinematicCameraSubsystem::IsBlendOutDue(true, 2.0f, 2.f, -0.5f));
	TestFalse(TEXT("A zero blend-out never starts before the clip ends"),
		UWishCraftCinematicCameraSubsystem::IsBlendOutDue(true, 0.1f, 0.f, 0.f));
	TestTrue(TEXT("A zero blend-out starts at the clip end"),
		UWishCraftCinematicCameraSubsystem::IsBlendOutDue(true, 0.f, 0.f, 0.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftCinematicSequenceBeatGuardTest,
	"WishCraft.Camera.CinematicSequenceBeatGuard", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftCinematicSequenceBeatGuardTest::RunTest(const FString& Parameters)
{
	const float MinAirtime = 0.2f;

	// The SideEnd cut (beat 3) lands 0.09 s before the blend becomes due, so the cut is skipped and the GunPOV beat
	// (beat 2) is held for the blend to start from.
	TestEqual(TEXT("A cut landing 0.09 s before the blend-out is skipped"),
		UWishCraftCinematicCameraSubsystem::ResolveSequenceBeat(false, INDEX_NONE, 3, 0.f, 0.09f, MinAirtime), 2);
	TestEqual(TEXT("The skipped cut stays skipped as its airtime grows while the blend approaches"),
		UWishCraftCinematicCameraSubsystem::ResolveSequenceBeat(false, INDEX_NONE, 3, 0.13f, 0.f, MinAirtime), 2);

	// A sequence shot's clip ends with its sequence (3.1 s) and its last camera cut is at 2.6 s: the final authored
	// beat still plays when the blend starts 0.3 s after that cut (position 0.9 with a 2 s blend), and is only
	// skipped when the blend lands within MinAirtime of the cut.
	TestEqual(TEXT("The final beat plays when the blend starts 0.3 s after its cut"),
		UWishCraftCinematicCameraSubsystem::ResolveSequenceBeat(false, INDEX_NONE, 3, 0.f, 0.3f, MinAirtime), 3);
	TestEqual(TEXT("A cut landing 0.1 s before the blend-out is still skipped"),
		UWishCraftCinematicCameraSubsystem::ResolveSequenceBeat(false, INDEX_NONE, 3, 0.f, 0.1f, MinAirtime), 2);

	// A cut with at least MinAirtime left before the blend-out is taken normally.
	TestEqual(TEXT("A cut with 0.5 s of airtime before the blend-out is taken"),
		UWishCraftCinematicCameraSubsystem::ResolveSequenceBeat(false, INDEX_NONE, 3, 0.f, 0.5f, MinAirtime), 3);
	TestEqual(TEXT("A beat already on screen for a while is never retroactively skipped"),
		UWishCraftCinematicCameraSubsystem::ResolveSequenceBeat(false, INDEX_NONE, 2, 0.5f, 0.1f, MinAirtime), 2);

	// No pre-end blend scheduled (position 1, unknown clip end, manual preview): every cut plays as authored.
	TestEqual(TEXT("With no pre-end blend-out no cut is skipped"),
		UWishCraftCinematicCameraSubsystem::ResolveSequenceBeat(false, INDEX_NONE, 3, 0.f, -1.f, MinAirtime), 3);

	// The opening beat has nothing before it to hold.
	TestEqual(TEXT("The first beat is always shown"),
		UWishCraftCinematicCameraSubsystem::ResolveSequenceBeat(false, INDEX_NONE, 0, 0.f, 0.f, MinAirtime), 0);

	// While blending out, a cut that would fire mid-blend is never taken: the blend holds the beat it started in.
	TestEqual(TEXT("A cut due during the blend-out is held back on the locked beat"),
		UWishCraftCinematicCameraSubsystem::ResolveSequenceBeat(true, 2, 3, 0.f, 0.5f, MinAirtime), 2);
	TestEqual(TEXT("The locked beat keeps playing while it is still the current beat"),
		UWishCraftCinematicCameraSubsystem::ResolveSequenceBeat(true, 2, 2, 0.4f, 0.f, MinAirtime), 2);
	TestEqual(TEXT("A blend-out that started in the final beat stays in it"),
		UWishCraftCinematicCameraSubsystem::ResolveSequenceBeat(true, 3, 3, 0.05f, 0.f, MinAirtime), 3);
	TestEqual(TEXT("Without a locked beat the current beat is used"),
		UWishCraftCinematicCameraSubsystem::ResolveSequenceBeat(true, INDEX_NONE, 3, 0.f, 0.f, MinAirtime), 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftSharedCameraBlendBackTest,
	"WishCraft.Camera.SharedCameraBlendBack", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftSharedCameraBlendBackTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world created"), World))
	{
		return false;
	}
	World->AddToRoot();
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->DeltaTimeSeconds = 0.f;

	// The pose the MegaCombo8 sequence camera ends on (measured on Lvl_ArenaDressed) and the row's blend-out time.
	const FVector ShotLocation(-279.f, 392.f, 133.f);
	const FRotator ShotRotation(-6.f, -45.f, 0.f);
	const float ShotFOV = 59.f;
	const float BlendOutSeconds = 0.36f;
	const float FrameStep = 1.f / 60.f;

	ASharedCameraManager* Manager = World->SpawnActor<ASharedCameraManager>();
	if (TestNotNull(TEXT("Shared camera manager spawned"), Manager))
	{
		UCameraComponent* Camera = Manager->FindComponentByClass<UCameraComponent>();
		USpringArmComponent* Arm = Manager->FindComponentByClass<USpringArmComponent>();
		if (TestNotNull(TEXT("Camera component found"), Camera) && TestNotNull(TEXT("Spring arm component found"), Arm))
		{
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
			AActor* First = SpawnPlayerAt(FVector(-150.f, 0.f, 88.f));
			AActor* Second = SpawnPlayerAt(FVector(150.f, 0.f, 88.f));
			if (TestNotNull(TEXT("First player spawned"), First) && TestNotNull(TEXT("Second player spawned"), Second))
			{
				Manager->SetPlayer(First);
				Manager->SetPlayer(Second);
				const FVector Focus = First->GetActorLocation() + FVector(0.f, 0.f, 20.f);

				// Start of the blend: the shared camera's regular calculation is seeded from the shot's last pose.
				Manager->ContinueFromCameraPose(ShotLocation, ShotRotation);

				// The shot is fully on screen (alpha 1) and now blends out: target alpha 0 over BlendOutSeconds.
				UCinematicCameraModifier* Modifier = NewObject<UCinematicCameraModifier>();
				Modifier->ClearShot();
				Modifier->SetShotTarget(ShotLocation, ShotRotation, ShotFOV, Focus, 1.f, 0.f);
				FMinimalViewInfo ShotPOV;
				ShotPOV.Location = Camera->GetComponentLocation();
				ShotPOV.Rotation = Camera->GetComponentRotation();
				ShotPOV.FOV = Camera->FieldOfView;
				Modifier->ModifyCamera(0.f, ShotPOV);
				TestTrue(TEXT("With alpha 1 the shot owns the pose"),
					ShotPOV.Location.Equals(ShotLocation, 0.5f) && FMath::IsNearlyEqual(ShotPOV.FOV, ShotFOV, 0.1f));

				Modifier->SetShotTarget(ShotLocation, ShotRotation, ShotFOV, Focus, 0.f, BlendOutSeconds);

				const auto ReadSharedCameraPOV = [Camera]()
				{
					FMinimalViewInfo POV;
					POV.Location = Camera->GetComponentLocation();
					POV.Rotation = Camera->GetComponentRotation();
					POV.FOV = Camera->FieldOfView;
					return POV;
				};

				float DistToBaseEarly = 0.f;
				float DistToShotEarly = 0.f;
				float DistToBaseLate = 0.f;
				float DistToShotLate = 0.f;
				FMinimalViewInfo LivePOV;
				FMinimalViewInfo POV;
				for (int32 Frame = 0; Frame < 30; ++Frame)
				{
					// The shared camera keeps running its regular calculation under the blend.
					Manager->Tick(FrameStep);
					Arm->TickComponent(FrameStep, LEVELTICK_All, nullptr);
					LivePOV = ReadSharedCameraPOV();
					POV = LivePOV;
					Modifier->ModifyCamera(FrameStep, POV);

					if (Frame == 0)
					{
						TestTrue(TEXT("The first blended frame still sits on the shot pose"), POV.Location.Equals(ShotLocation, 2.f));
						TestTrue(TEXT("The first blended frame still shows the shot lens"), FMath::IsNearlyEqual(POV.FOV, ShotFOV, 1.f));
					}
					if (Frame == 5)
					{
						DistToBaseEarly = FVector::Dist(POV.Location, LivePOV.Location);
						DistToShotEarly = FVector::Dist(POV.Location, ShotLocation);
					}
					if (Frame == 15)
					{
						DistToBaseLate = FVector::Dist(POV.Location, LivePOV.Location);
						DistToShotLate = FVector::Dist(POV.Location, ShotLocation);
					}
				}

				// The view's weight on the shot rather than the live shared camera pose is its distance from the live
				// pose over its distance from the shot pose. It must fall as the blend-out alpha falls, even while the
				// shared camera's own eased handoff is still moving the live pose slowly.
				const float EarlyShotWeight = DistToBaseEarly / FMath::Max(DistToShotEarly, 0.001f);
				const float LateShotWeight = DistToBaseLate / FMath::Max(DistToShotLate, 0.001f);
				TestTrue(TEXT("The alpha carries the view from the shot toward the live shared camera pose"), LateShotWeight < EarlyShotWeight);
				TestTrue(TEXT("The view moves off the shot transform as the blend proceeds"), DistToShotLate > DistToShotEarly);
				TestTrue(TEXT("The shared camera's own ticks carry the framing on while the blend runs"),
					FVector::Dist(LivePOV.Location, ShotLocation) > 10.f);
				TestTrue(TEXT("The blend lands exactly on the shared camera pose"), POV.Location.Equals(LivePOV.Location, 0.01f) && POV.Rotation.Equals(LivePOV.Rotation, 0.01f));
				TestTrue(TEXT("The blend lands on the shared camera lens"), FMath::IsNearlyEqual(POV.FOV, LivePOV.FOV, 0.1f));
				TestTrue(TEXT("The modifier disables itself once the blend out lands"), Modifier->IsDisabled());
			}
		}
	}

	World->RemoveFromRoot();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftSharedCameraHandoffTest,
	"WishCraft.Camera.SharedCameraHandoff", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftSharedCameraHandoffTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world created"), World))
	{
		return false;
	}
	World->AddToRoot();
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	// Real frame time so the shared camera's own edge rotation and arm-length integration run.
	const float FrameStep = 1.f / 60.f;
	World->DeltaTimeSeconds = FrameStep;

	// The pose the MegaCombo8 sequence camera ends on (measured on Lvl_ArenaDressed).
	const FVector ShotLocation(-279.f, 392.f, 133.f);
	const FRotator ShotRotation = (-ShotLocation).Rotation();
	const float ShotFOV = 63.f;

	ASharedCameraManager* Manager = World->SpawnActor<ASharedCameraManager>();
	if (TestNotNull(TEXT("Shared camera manager spawned"), Manager))
	{
		UCameraComponent* Camera = Manager->FindComponentByClass<UCameraComponent>();
		USpringArmComponent* Arm = Manager->FindComponentByClass<USpringArmComponent>();
		if (TestNotNull(TEXT("Camera component found"), Camera) && TestNotNull(TEXT("Spring arm component found"), Arm))
		{
			TestFalse(TEXT("No pair is active before players are registered"), Manager->HasActivePair());
			const float BaseFOV = Camera->FieldOfView;

			Manager->ContinueFromCameraPose(ShotLocation, ShotRotation, ShotFOV);

			TestTrue(TEXT("The handed-off camera starts exactly on the shot pose"), Camera->GetComponentLocation().Equals(ShotLocation, 0.5f));
			TestTrue(TEXT("The handed-off camera starts looking along the shot rotation"), Camera->GetComponentRotation().Equals(ShotRotation, 0.1f));
			TestTrue(TEXT("The handed-off lens starts on the shot FOV"), FMath::IsNearlyEqual(Camera->FieldOfView, ShotFOV, 0.1f));
			TestTrue(TEXT("The arm length is seeded with the rig's distance to the shot camera"),
				FMath::IsNearlyEqual(Arm->TargetArmLength, FVector::Dist(Manager->GetActorLocation(), ShotLocation), 1.f));

			// A plain AActor has no root, so SetActorLocation would be a no-op: give each a scene root first.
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
			AActor* First = SpawnPlayerAt(FVector(-150.f, 0.f, 88.f));
			AActor* Second = SpawnPlayerAt(FVector(150.f, 0.f, 88.f));
			if (TestNotNull(TEXT("First player spawned"), First) && TestNotNull(TEXT("Second player spawned"), Second))
			{
				Manager->SetPlayer(First);
				Manager->SetPlayer(Second);
				TestTrue(TEXT("The pair is active once both players are registered"), Manager->HasActivePair());

				// First normal tick after the handoff: the eased targets start from rest, so the camera and lens
				// barely move on the first tick (no velocity kick at the cut).
				Manager->Tick(FrameStep);
				Arm->TickComponent(FrameStep, LEVELTICK_All, nullptr);
				const FVector AfterOneTick = Camera->GetComponentLocation();
				const float FirstStep = FVector::Dist(ShotLocation, AfterOneTick);
				const float FirstFOVStep = FMath::Abs(Camera->FieldOfView - ShotFOV);
				TestTrue(TEXT("The first normal tick starts the handoff from rest instead of kicking the camera"), FirstStep < 0.5f);
				TestTrue(TEXT("The first normal tick starts the lens handoff from rest"), FirstFOVStep < 0.5f);

				// Run through the handoff: every tick takes a small step (the camera eases to the duel framing rather
				// than snapping), and the rig finishes on the regular framing and lens with no handoff offset left.
				FVector PreviousLocation = AfterOneTick;
				float PreviousFOV = Camera->FieldOfView;
				float MaxStep = FirstStep;
				float MaxFOVStep = FirstFOVStep;
				for (int32 TickIndex = 0; TickIndex < 150; ++TickIndex)
				{
					Manager->Tick(FrameStep);
					Arm->TickComponent(FrameStep, LEVELTICK_All, nullptr);
					const FVector Location = Camera->GetComponentLocation();
					MaxStep = FMath::Max(MaxStep, FVector::Dist(PreviousLocation, Location));
					MaxFOVStep = FMath::Max(MaxFOVStep, FMath::Abs(Camera->FieldOfView - PreviousFOV));
					PreviousLocation = Location;
					PreviousFOV = Camera->FieldOfView;
				}
				TestTrue(TEXT("The camera keeps reframing over the following ticks"), FVector::Dist(ShotLocation, PreviousLocation) > 5.f);
				TestTrue(TEXT("No tick of the handoff snaps the camera"), MaxStep < 8.f);
				TestTrue(TEXT("No tick of the handoff snaps the lens"), MaxFOVStep < 2.f);
				TestTrue(TEXT("The lens finishes on the shared camera's own FOV"),
					FMath::IsNearlyEqual(Camera->FieldOfView, BaseFOV, 0.2f));
				// Players 300 cm apart: P1ToP2CenterLength 150 + Lerp(270, 400, 0.25) = 150 + 302.5.
				TestTrue(TEXT("The arm length settles on the regular framing length"),
					FMath::IsNearlyEqual(Arm->TargetArmLength, 452.5f, 5.f));
				TestTrue(TEXT("The spring arm finishes with no handoff offset"), Arm->TargetOffset.IsNearlyZero(0.02f));
			}
		}
	}

	World->RemoveFromRoot();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWishCraftSharedCameraNearestEquilibriumTest,
	"WishCraft.Camera.SharedCameraNearestEquilibrium", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWishCraftSharedCameraNearestEquilibriumTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world created"), World))
	{
		return false;
	}
	World->AddToRoot();
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	// Real frame time so the shared camera's own edge rotation and arm-length integration run.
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
	// P1 = Players[0] sits on -X, P2 on +X: the fight line runs along X and the root is at (0, 0, 113).
	AActor* First = SpawnPlayerAt(FVector(-150.f, 0.f, 88.f));
	AActor* Second = SpawnPlayerAt(FVector(150.f, 0.f, 88.f));
	if (TestNotNull(TEXT("First player spawned"), First) && TestNotNull(TEXT("Second player spawned"), Second))
	{
		// One case per side of the perpendicular (the +-Y line through the midpoint, where the two equilibria are
		// equally far away). The shot camera sits 20 degrees onto one player's side of it and still looks at the
		// attacker's frozen anchor, which is behind the live midpoint: seeding the rig from that shot yaw used to put
		// the controller on the wrong side and send the camera round to the far equilibrium.
		struct FEquilibriumCase
		{
			FVector ShotLocation;
			FVector Anchor;
			const TCHAR* Label;
			bool bExpectP1Side;
		};
		const FEquilibriumCase Cases[] = {
			{ FVector(-171.f, 470.f, 130.f), FVector(-254.f, 0.f, 100.f), TEXT("P1 side"), true },
			{ FVector(171.f, 470.f, 130.f), FVector(254.f, 0.f, 100.f), TEXT("P2 side"), false },
		};
		for (const FEquilibriumCase& Case : Cases)
		{
			ASharedCameraManager* Manager = World->SpawnActor<ASharedCameraManager>();
			UCameraComponent* Camera = Manager ? Manager->FindComponentByClass<UCameraComponent>() : nullptr;
			USpringArmComponent* Arm = Manager ? Manager->FindComponentByClass<USpringArmComponent>() : nullptr;
			if (!TestNotNull(TEXT("Manager spawned"), Manager) || !TestNotNull(TEXT("Camera found"), Camera) || !TestNotNull(TEXT("Arm found"), Arm))
			{
				continue;
			}
			Manager->SetPlayer(First);
			Manager->SetPlayer(Second);

			const FRotator ShotRotation = (Case.Anchor - Case.ShotLocation).Rotation();
			const float ExpectedSeedYaw = (FVector(0.f, 0.f, 113.f) - Case.ShotLocation).Rotation().Yaw;

			Manager->ContinueFromCameraPose(Case.ShotLocation, ShotRotation);
			TestTrue(FString::Printf(TEXT("The seeded heading aims the rig from the shot camera at the pair midpoint (%s)"), Case.Label),
				FMath::IsNearlyEqual(Manager->GetActorRotation().Yaw, ExpectedSeedYaw, 1.f));

			for (int32 Frame = 0; Frame < 240; ++Frame)
			{
				Manager->Tick(1.f / 60.f);
				Arm->TickComponent(1.f / 60.f, LEVELTICK_All, nullptr);
			}

			const FVector CameraLocation = Camera->GetComponentLocation();
			const float CameraAzimuth = FMath::RadiansToDegrees(FMath::Atan2(CameraLocation.Y, CameraLocation.X));
			TestTrue(FString::Printf(TEXT("The shared camera settles on the equilibrium behind the player on the shot camera's side (%s: camera=(%.0f, %.0f, %.0f) azimuth=%.1f rootYaw=%.1f)"),
				Case.Label, CameraLocation.X, CameraLocation.Y, CameraLocation.Z, CameraAzimuth, Manager->GetActorRotation().Yaw),
				Case.bExpectP1Side
					? (CameraLocation.X < -100.f && CameraAzimuth > 100.f && CameraAzimuth < 145.f)
					: (CameraLocation.X > 100.f && CameraAzimuth > 35.f && CameraAzimuth < 80.f));
		}
	}

	World->RemoveFromRoot();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

#endif
