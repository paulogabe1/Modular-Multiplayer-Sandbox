#include "Combat/AnimNotify_TriggerReactionRagdoll.h"

#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/Components/WishCraftCombatFeedbackComponent.h"
#include "GameFramework/Actor.h"

FString UAnimNotify_TriggerReactionRagdoll::GetNotifyName_Implementation() const
{
	return TEXT("Trigger Ragdoll");
}

void UAnimNotify_TriggerReactionRagdoll::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	const UAnimMontage* Montage = Cast<UAnimMontage>(Animation);
	AActor* Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	if (Montage && Owner)
	{
		if (UWishCraftCombatFeedbackComponent* Feedback = Owner->FindComponentByClass<UWishCraftCombatFeedbackComponent>())
		{
			Feedback->HandleRagdollNotify(*MeshComp, *Montage);
		}
	}
}

#if WITH_EDITOR
bool UAnimNotify_TriggerReactionRagdoll::CanBePlaced(UAnimSequenceBase* Animation) const
{
	return Animation && Animation->IsA<UAnimMontage>();
}
#endif
