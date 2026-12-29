// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/AnimNotifyState_GunFire.h"

#include "Combat/SwordCombatComponent.h"
#include "Components/SkeletalMeshComponent.h"

void UAnimNotifyState_GunFire::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);
	if (USwordCombatComponent* Combat = MeshComp && MeshComp->GetOwner() ? MeshComp->GetOwner()->FindComponentByClass<USwordCombatComponent>() : nullptr)
	{
		Combat->HandleGunFireBegin(Animation);
	}
}

void UAnimNotifyState_GunFire::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);
	if (USwordCombatComponent* Combat = MeshComp && MeshComp->GetOwner() ? MeshComp->GetOwner()->FindComponentByClass<USwordCombatComponent>() : nullptr)
	{
		Combat->HandleGunFireEnd(Animation);
	}
}

FString UAnimNotifyState_GunFire::GetNotifyName_Implementation() const
{
	return FString(TEXT("Gun Fire"));
}
