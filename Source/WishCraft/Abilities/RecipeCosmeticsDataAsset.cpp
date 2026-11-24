#include "Abilities/RecipeCosmeticsDataAsset.h"

#include "Camera/CameraShakeBase.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"

void FDeliveryCosmetics::Resolve(FResolvedDeliveryCosmetics& Out) const
{
	// Synchronous on purpose: these are read once per spawn, on the frame the delivery is cast, and a
	// streamed-in body would mean a projectile that is briefly invisible.
	Out.BodyMesh = BodyMesh.LoadSynchronous();
	Out.BodyMaterial = BodyMaterial.LoadSynchronous();
	Out.BodyScale = BodyScale;
	Out.TrailEffect = TrailEffect.LoadSynchronous();
	Out.GlowColor = GlowColor;
	Out.GlowIntensity = GlowIntensity;
	Out.GlowRadius = GlowRadius;
	Out.ImpactEffect = ImpactEffect.LoadSynchronous();
	Out.ImpactSound = ImpactSound.LoadSynchronous();
	Out.ImpactShake = ImpactShake.LoadSynchronous();
}

UNiagaraSystem* URecipeCosmeticsDataAsset::FindEffect(EDelivery Delivery) const
{
	const TObjectPtr<UNiagaraSystem>* Found = DeliveryEffects.Find(Delivery);
	return Found ? Found->Get() : nullptr;
}

const FDeliveryCosmetics* URecipeCosmeticsDataAsset::FindBody(EDelivery Delivery) const
{
	return DeliveryBodies.Find(Delivery);
}
