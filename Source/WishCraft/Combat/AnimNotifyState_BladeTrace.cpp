// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/AnimNotifyState_BladeTrace.h"

#include "Combat/SwordCombatComponent.h"
#include "Components/SkeletalMeshComponent.h"

void UAnimNotifyState_BladeTrace::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);
	if (USwordCombatComponent* Combat = MeshComp && MeshComp->GetOwner() ? MeshComp->GetOwner()->FindComponentByClass<USwordCombatComponent>() : nullptr)
	{
		Combat->HandleBladeTraceBegin(Animation);
	}
}

void UAnimNotifyState_BladeTrace::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);
	if (USwordCombatComponent* Combat = MeshComp && MeshComp->GetOwner() ? MeshComp->GetOwner()->FindComponentByClass<USwordCombatComponent>() : nullptr)
	{
		Combat->HandleBladeTraceEnd(Animation);
	}
}

FString UAnimNotifyState_BladeTrace::GetNotifyName_Implementation() const
{
	return FString(TEXT("Blade Trace"));
}
