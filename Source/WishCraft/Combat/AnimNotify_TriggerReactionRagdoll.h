#pragma once

#include "Animation/AnimNotifies/AnimNotify.h"
#include "AnimNotify_TriggerReactionRagdoll.generated.h"

UCLASS(meta = (DisplayName = "Trigger Ragdoll"))
class UAnimNotify_TriggerReactionRagdoll : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual FString GetNotifyName_Implementation() const override;
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;

#if WITH_EDITOR
	virtual bool CanBePlaced(UAnimSequenceBase* Animation) const override;
	virtual bool ShouldFireInEditor() override { return false; }
#endif
};
