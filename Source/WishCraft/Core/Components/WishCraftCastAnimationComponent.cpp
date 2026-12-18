// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/Components/WishCraftCastAnimationComponent.h"

#include "Animation/AnimCurveTypes.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimationPoseData.h"
#include "Animation/AttributesRuntime.h"
#include "Animation/Skeleton.h"
#include "BoneContainer.h"
#include "BonePose.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/RecipeSettings.h"
#include "Data/RecipeDefinitions.h"
#include "Data/RulesetDataAsset.h"
#include "Delivery/DeliveryBehavior.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/MemStack.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

namespace
{
	void InitializeCastPoseBones(const USkeleton& Skeleton, FBoneContainer& BoneContainer)
	{
		TArray<FBoneIndexType> RequiredBones;
		RequiredBones.SetNumUninitialized(Skeleton.GetReferenceSkeleton().GetNum());
		for (int32 BoneIndex = 0; BoneIndex < RequiredBones.Num(); ++BoneIndex)
		{
			RequiredBones[BoneIndex] = static_cast<FBoneIndexType>(BoneIndex);
		}

		BoneContainer.InitializeTo(RequiredBones, UE::Anim::FCurveFilterSettings(UE::Anim::ECurveFilterMode::None), Skeleton);
	}

	void SampleCastComponentPose(const UAnimSequenceBase& Clip, const FBoneContainer& BoneContainer,
		double ClipTime, FCSPose<FCompactPose>& ComponentPose)
	{
		FCompactPose Pose;
		Pose.SetBoneContainer(&BoneContainer);
		FBlendedCurve Curve;
		Curve.InitFrom(BoneContainer);
		UE::Anim::FStackAttributeContainer Attributes;
		FAnimationPoseData PoseData(Pose, Curve, Attributes);
		Clip.GetAnimationPose(PoseData, FAnimExtractContext(ClipTime, false));
		ComponentPose.InitPose(Pose);
	}
}

UWishCraftCastAnimationComponent::UWishCraftCastAnimationComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UWishCraftCastAnimationComponent::PlayCastAnimation(EDelivery Delivery, EElement Element)
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	// A cast already in flight ends before the new one starts, so a listener pairing started/finished stays
	// balanced when a second cast replaces the first.
	if (bCastInProgress)
	{
		FinishCast();
	}

	bCastInProgress = true;
	ActiveCastDelivery = Delivery;
	ActiveCastElement = Element;
	OnCastStarted.Broadcast(Delivery, Element);

	// The cast's own noise, before the clip is resolved: an element with a sound is heard even for a delivery
	// that has no clip authored. Every machine plays it, because the element travels with the multicast.
	if (const URulesetDataAsset* CastRules = URecipeSettings::GetRuleset())
	{
		if (const UElementDefinition* CastElement = CastRules->FindElement(Element))
		{
			if (CastElement->CastSound)
			{
				UGameplayStatics::PlaySoundAtLocation(Owner, CastElement->CastSound, Owner->GetActorLocation());
			}
		}
	}

	// Self recipes land on the caster, so they get the clip made for that; everything that throws something
	// away from the body reads the same. A delivery with no clip authored simply does not animate.
	const FWishCraftAnimationPlayback& CastSettings = Delivery == EDelivery::Self ? SelfCastAnimation : ProjectileCastAnimation;
	UAnimSequenceBase* Clip = CastSettings.Animation;
	USkeletalMeshComponent* AvatarMesh = Owner->FindComponentByClass<USkeletalMeshComponent>();
	UAnimInstance* AnimInstance = AvatarMesh ? AvatarMesh->GetAnimInstance() : nullptr;

	const float CastRate = FMath::IsNearlyZero(CastSettings.PlayRate) ? 1.f : FMath::Abs(CastSettings.PlayRate);
	float ClipSeconds = 0.f;
	if (Clip && !CastSlot.IsNone() && AnimInstance)
	{
		// Through the upper-body slot: the AnimBP layers it over spine_01, so the legs keep whatever locomotion is
		// doing and a cast can start mid-stride. A second cast replaces the first rather than stacking on it.
		AnimInstance->PlaySlotAnimationAsDynamicMontage(Clip, CastSlot, CastSettings.BlendIn,
			CastSettings.BlendOut, CastSettings.PlayRate, CastSettings.LoopCount);

		const int32 CastLoops = FMath::Max(1, CastSettings.LoopCount);
		ClipSeconds = Clip->GetPlayLength() * static_cast<float>(CastLoops) / CastRate;

		UE_LOG(LogSandbox, Log, TEXT("Cast animation %s on %s (%.2fs)"), *GetNameSafe(Clip), *GetNameSafe(Owner),
			Clip->GetPlayLength());
	}

	// The aim warp turns the clip's stretched arm toward the direction the shot flies. Only a cast with a clip that
	// wants warping gets one; its reference arm is sampled from the clip the first time that clip is cast.
	const bool bWantsWarp = Clip && ((Delivery == EDelivery::Projectile && bWarpProjectileCast)
		|| (Delivery == EDelivery::Self && bWarpSelfCast));
	if (bWantsWarp && CastWarpReferenceClip.Get() != Clip)
	{
		bCastWarpReferenceValid = BuildCastWarpReference(Clip);
		CastWarpReferenceClip = Clip;
	}
	bActiveCastWarp = bWantsWarp && bCastWarpReferenceValid && ClipSeconds > 0.f;
	ActiveCastSeconds = ClipSeconds;
	ActiveCastPlayRate = CastRate;
	CastStartTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

	// The finished event closes the cast after the clip. A delivery with no clip still casts, so it closes at once
	// rather than leaving a listener holding a target for a clip that will never end.
	if (ClipSeconds > 0.f)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(CastFinishTimer, this, &UWishCraftCastAnimationComponent::FinishCast,
				ClipSeconds, false);
			return;
		}
	}

	FinishCast();
}

void UWishCraftCastAnimationComponent::FinishCast()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CastFinishTimer);
	}

	if (!bCastInProgress)
	{
		return;
	}

	bCastInProgress = false;
	OnCastFinished.Broadcast(ActiveCastDelivery, ActiveCastElement);
}

bool UWishCraftCastAnimationComponent::BuildCastWarpReference(UAnimSequenceBase* Clip)
{
	const USkeleton* Skeleton = Clip ? Clip->GetSkeleton() : nullptr;
	if (!Skeleton)
	{
		return false;
	}

	FBoneContainer BoneContainer;
	InitializeCastPoseBones(*Skeleton, BoneContainer);

	const int32 ShoulderIndex = BoneContainer.GetPoseBoneIndexForBoneName(CastWarpUpperArmBone);
	const int32 HandIndex = BoneContainer.GetPoseBoneIndexForBoneName(CastWarpHandBone);
	if (ShoulderIndex == INDEX_NONE || HandIndex == INDEX_NONE)
	{
		UE_LOG(LogSandbox, Warning, TEXT("Cast warp: %s has no %s/%s bone to sample"), *GetNameSafe(Clip),
			*CastWarpUpperArmBone.ToString(), *CastWarpHandBone.ToString());
		return false;
	}

	const FCompactPoseBoneIndex ShoulderBone(ShoulderIndex);
	const FCompactPoseBoneIndex HandBone(HandIndex);

	// Sample the clip across its length and keep the pose where the hand reaches furthest from the shoulder: that
	// is the stretched arm the warp turns toward the aim direction. The clip's own motion is never played from
	// here - only its transforms are read, to know how long the cast arm is and which way it points.
	const float ClipLength = Clip->GetPlayLength();
	constexpr int32 SampleCount = 32;
	float BestReach = 0.f;
	FTransform BestShoulder;
	FTransform BestHand;

	for (int32 Sample = 0; Sample <= SampleCount; ++Sample)
	{
		const float SampleTime = ClipLength * static_cast<float>(Sample) / static_cast<float>(SampleCount);

		FMemMark Mark(FMemStack::Get());
		FCSPose<FCompactPose> ComponentPose;
		SampleCastComponentPose(*Clip, BoneContainer, SampleTime, ComponentPose);
		const FTransform Shoulder = ComponentPose.GetComponentSpaceTransform(ShoulderBone);
		const FTransform Hand = ComponentPose.GetComponentSpaceTransform(HandBone);
		const float Reach = FVector::Dist(Shoulder.GetLocation(), Hand.GetLocation());
		if (Reach > BestReach)
		{
			BestReach = Reach;
			BestShoulder = Shoulder;
			BestHand = Hand;
		}
	}

	if (BestReach <= KINDA_SMALL_NUMBER)
	{
		return false;
	}

	const FVector Direction = (BestHand.GetLocation() - BestShoulder.GetLocation()).GetSafeNormal();
	if (Direction.IsNearlyZero())
	{
		return false;
	}

	CastWarpReference.Shoulder = BestShoulder.GetLocation();
	CastWarpReference.Direction = Direction;
	CastWarpReference.HandRotation = BestHand.GetRotation();
	CastWarpReference.Reach = BestReach;

	UE_LOG(LogSandbox, Log, TEXT("Cast warp reference from %s: reach %.1f cm, direction (%.2f, %.2f, %.2f)"),
		*GetNameSafe(Clip), BestReach, Direction.X, Direction.Y, Direction.Z);
	return true;
}

bool UWishCraftCastAnimationComponent::SampleCastWarpShoulder(float ClipTime, FVector& OutShoulder) const
{
	UAnimSequenceBase* Clip = CastWarpReferenceClip.Get();
	const USkeleton* Skeleton = Clip ? Clip->GetSkeleton() : nullptr;
	if (!Clip || !Skeleton)
	{
		return false;
	}

	FBoneContainer BoneContainer;
	InitializeCastPoseBones(*Skeleton, BoneContainer);
	const int32 ShoulderIndex = BoneContainer.GetPoseBoneIndexForBoneName(CastWarpUpperArmBone);
	if (ShoulderIndex == INDEX_NONE)
	{
		return false;
	}

	FMemMark Mark(FMemStack::Get());
	FCSPose<FCompactPose> ComponentPose;
	SampleCastComponentPose(*Clip, BoneContainer, ClipTime, ComponentPose);
	OutShoulder = ComponentPose.GetComponentSpaceTransform(FCompactPoseBoneIndex(ShoulderIndex)).GetLocation();
	return true;
}

bool UWishCraftCastAnimationComponent::GetCastWarpTarget(FTransform& OutHandTarget, float& OutAlpha) const
{
	OutHandTarget = FTransform::Identity;
	OutAlpha = 0.f;

	if (!bCastInProgress || !bActiveCastWarp || !bCastWarpReferenceValid)
	{
		return false;
	}

	const AActor* Owner = GetOwner();
	const USkeletalMeshComponent* AvatarMesh = Owner ? Owner->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
	const UWorld* World = GetWorld();
	if (!AvatarMesh || !World)
	{
		return false;
	}

	// Resolve the hand target from the same aim function as projectile delivery.
	const URecipeSettings& Settings = URecipeSettings::Get();
	FVector SpawnOrigin = Owner->GetActorLocation();
	SpawnOrigin.Z += Owner->GetSimpleCollisionHalfHeight() * Settings.AimHeightFraction;
	const FRotator AimRotation = UProjectileDelivery::ResolveAimRotation(Owner, SpawnOrigin);

	// The AnimBP's control rig solves in the avatar mesh's component space, so the aim direction is taken there.
	const FVector AimDirection = AvatarMesh->GetComponentTransform().InverseTransformVectorNoScale(AimRotation.Vector())
		.GetSafeNormal();

	const double WorldNow = World->GetTimeSeconds();
	const float Elapsed = static_cast<float>(WorldNow - CastStartTime);

	// Read the shoulder from the clip to avoid feeding the previous IK result back into the solver.
	FVector AnchorShoulder = CastWarpReference.Shoulder;
	if (UAnimSequenceBase* Clip = CastWarpReferenceClip.Get())
	{
		// Follow the montage position when available, with elapsed cast time as the fallback.
		float ClipTime = FMath::Max(Elapsed, 0.f) * ActiveCastPlayRate;
		if (const UAnimInstance* Anim = AvatarMesh->GetAnimInstance())
		{
			if (Anim->DynamicMontage_IsPlayingFrom(Clip))
			{
				if (const FAnimMontageInstance* Instance = Anim->GetActiveMontageInstance())
				{
					ClipTime = Instance->GetPosition();
				}
			}
		}
		const float ClipLength = Clip->GetPlayLength();
		const float SampleTime = ClipLength > KINDA_SMALL_NUMBER
			? FMath::Clamp(FMath::Fmod(ClipTime, ClipLength), 0.f, ClipLength)
			: 0.f;
		FVector SampledShoulder;
		if (SampleCastWarpShoulder(SampleTime, SampledShoulder))
		{
			AnchorShoulder = SampledShoulder;
		}
	}

	// Turn the sampled stretched arm from the direction it points in the clip to the aim direction, put the hand on
	// that direction at the clip's own reach (just inside it, so the solver reaches), and turn the hand with it.
	const FQuat AimDelta = FQuat::FindBetweenNormals(CastWarpReference.Direction, AimDirection);
	const float AimReach = CastWarpReference.Reach * FMath::Clamp(CastWarpReachScale, 0.1f, 1.0f);
	OutHandTarget = FTransform(AimDelta * CastWarpReference.HandRotation, AnchorShoulder + AimDirection * AimReach);

	const float Remaining = ActiveCastSeconds - Elapsed;
	const float BlendIn = CastWarpBlendIn > KINDA_SMALL_NUMBER ? Elapsed / CastWarpBlendIn : 1.f;
	const float BlendOut = CastWarpBlendOut > KINDA_SMALL_NUMBER ? Remaining / CastWarpBlendOut : 1.f;
	// Ease the IK weight at both ends of the cast.
	const float LinearAlpha = FMath::Clamp(FMath::Min(BlendIn, BlendOut), 0.f, 1.f);
	OutAlpha = FMath::SmoothStep(0.f, 1.f, LinearAlpha);
	return OutAlpha > 0.f;
}
