// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "AnimNotifyState_GunFire.generated.h"

/**
 * Marks the span of a gun attack montage during which the gun fires.
 * When the state begins the server fires one hitscan shot from the gun muzzle (damage, knockback, hit reaction
 * and the muzzle flash, tracer and impact multicast). When it ends the attack leaves its windup/active lock and
 * recovers until the montage ends or the Combo Window chains the next gun attack. One state window is one shot,
 * so a burst animation can carry several.
 */
UCLASS(meta = (DisplayName = "Gun Fire"))
class UAnimNotifyState_GunFire : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;

	virtual FString GetNotifyName_Implementation() const override;
};
