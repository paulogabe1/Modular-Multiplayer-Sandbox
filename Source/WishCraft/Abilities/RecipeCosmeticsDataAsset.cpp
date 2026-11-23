#include "Abilities/RecipeCosmeticsDataAsset.h"

#include "NiagaraSystem.h"

UNiagaraSystem* URecipeCosmeticsDataAsset::FindEffect(EDelivery Delivery) const
{
	const TObjectPtr<UNiagaraSystem>* Found = DeliveryEffects.Find(Delivery);
	return Found ? Found->Get() : nullptr;
}
