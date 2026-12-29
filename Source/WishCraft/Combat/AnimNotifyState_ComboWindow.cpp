// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/AnimNotifyState_ComboWindow.h"

#include "Combat/SwordCombatComponent.h"
#include "Components/SkeletalMeshComponent.h"

void UAnimNotifyState_ComboWindow::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);
	if (USwordCombatComponent* Combat = MeshComp && MeshComp->GetOwner() ? MeshComp->GetOwner()->FindComponentByClass<USwordCombatComponent>() : nullptr)
	{
		Combat->HandleComboWindowBegin(Animation);
	}
}

void UAnimNotifyState_ComboWindow::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);
	if (USwordCombatComponent* Combat = MeshComp && MeshComp->GetOwner() ? MeshComp->GetOwner()->FindComponentByClass<USwordCombatComponent>() : nullptr)
	{
		Combat->HandleComboWindowEnd(Animation);
	}
}

FString UAnimNotifyState_ComboWindow::GetNotifyName_Implementation() const
{
	return FString(TEXT("Combo Window"));
}
