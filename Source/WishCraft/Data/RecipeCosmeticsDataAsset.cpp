#include "Data/RecipeCosmeticsDataAsset.h"

#include "Camera/CameraShakeBase.h"
#include "Data/RecipeDefinitions.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraDataInterfaceColorCurve.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"
#include "NiagaraVariant.h"
#include "Sound/SoundBase.h"

namespace
{
}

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

const FDeliveryCosmetics* URecipeCosmeticsDataAsset::FindBody(EDelivery Delivery, FName Form) const
{
	if (!Form.IsNone())
	{
		for (const FDeliveryFormCosmetics& Row : DeliveryForms)
		{
			if (Row.Delivery == Delivery && Row.Form == Form)
			{
				return &Row.Cosmetics;
			}
		}
	}

	return DeliveryBodies.Find(Delivery);
}

void URecipeCosmeticsDataAsset::ApplyElementLook(UNiagaraComponent* Effect, const UElementDefinition* Element,
	const FLinearColor& FallbackColor)
{
	if (!Effect)
	{
		return;
	}

	// A recipe naming an element the ruleset has no row for still gets one visible colour, written to the name
	// every element defaults to. There is no palette to read, so nothing else is painted.
	if (!Element)
	{
		Effect->SetVariableLinearColor(UElementDefinition::DefaultColorParameter(), FallbackColor);
		return;
	}

	// Flat colours are plain parameters, so they reach the running instance with no restart. An entry left at
	// NAME_None means this element does not paint that part of the effect, which is the same contract an entry
	// with no curve has below.
	for (const FElementColorParameter& Entry : Element->Colors)
	{
		const FName Parameter = UElementDefinition::QualifyParameterName(Entry.Parameter);
		if (!Parameter.IsNone())
		{
			Effect->SetVariableLinearColor(Parameter, Entry.Color);
		}
	}

	// Materials are read by the renderers straight from the parameter store, so these land on a running instance
	// with no restart. An entry with no material means this element leaves that slot to the system's own art.
	for (const FElementMaterialParameter& Entry : Element->Materials)
	{
		const FName Parameter = UElementDefinition::QualifyParameterName(Entry.Parameter);
		if (Entry.Material && !Parameter.IsNone())
		{
			Effect->SetVariableMaterial(Parameter, Entry.Material);
		}
	}

	bool bOverrodeAny = false;
	TArray<FString> Missing;

	for (const FElementColorCurve& Entry : Element->ColorCurves)
	{
		if (Entry.Parameter.IsNone() || Entry.Curve == nullptr)
		{
			// An entry with no curve means "this element leaves that curve alone", which is what keeps the
			// system's own colours on the parts the element does not paint.
			continue;
		}

		// The parameter holds the data interface itself rather than a value, so it is addressed by its own
		// type: the curve object is what the parameter points at, not something Niagara samples.
		const FNiagaraVariable Parameter(FNiagaraTypeDefinition(UNiagaraDataInterfaceColorCurve::StaticClass()),
			UElementDefinition::QualifyParameterName(Entry.Parameter));

		// The store keys its entries by the system's own namespace, so the User. name has to be resolved
		// through the redirection table first, or the write lands nowhere at all.
		FNiagaraVariable Stored = Parameter;
		const bool bKnownParameter = Effect->GetOverrideParameters().RedirectUserVariable(Stored);

		// Two routes are closed here. SetParameterOverride exists only in editor builds, and the parameter
		// store refuses data interfaces in SetParameter_InternalUseOnly ("We do not support setting data
		// interfaces..."), so SetVariable would silently do nothing in a packaged game. What the editor path
		// does underneath is give the component its own copy of the interface and put it in the override store:
		// the element asset is never mutated, and every effect gets its own curves. That is safe in both builds.
		UNiagaraDataInterface* CurveInterface = Entry.Curve;
		if (UNiagaraDataInterface* CurveCopy = DuplicateObject(CurveInterface, Effect))
		{
			CurveCopy->SetUsedWithCPUScript(CurveInterface->IsUsedWithCPUScript());
			CurveCopy->SetUsedWithGPUScript(CurveInterface->IsUsedWithGPUScript());
			Effect->GetOverrideParameters().SetDataInterface(CurveCopy, Stored);
		}

		// The component copies the interface onto itself, so an empty lookup afterwards means this system
		// has no parameter of that name - a typo in the row, not a silent success.
		if (!bKnownParameter || Effect->GetOverrideParameters().GetDataInterface(Stored) == nullptr)
		{
			Missing.Add(Entry.Parameter.ToString());
			continue;
		}

		bOverrodeAny = true;
	}

	if (Missing.Num() > 0)
	{
		// One line for all of them: a delivery effect authored with a single flat colour is expected to miss
		// the gradients, and six separate warnings per cast would drown the log for no extra information.
		UE_LOG(LogSandbox, Warning, TEXT("%s does not declare colour-curve parameter(s): %s."),
			*GetNameSafe(Effect), *FString::Join(Missing, TEXT(", ")));
	}

	if (bOverrodeAny)
	{
		// Only now does the running system pick the overrides up: the instance is built from the component's
		// parameters, and it is restarted rather than left showing the previous element's curves.
		Effect->ReinitializeSystem();
	}
}
