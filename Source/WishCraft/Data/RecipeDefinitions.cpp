#include "Data/RecipeDefinitions.h"

#include "NiagaraDataInterfaceColorCurve.h"
#include "NiagaraParameterStore.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Modules/ModuleManager.h"
#include "UObject/UnrealType.h"
#endif

namespace
{
	/**
	 * Adds every entry the source carries that the target has no row for, matched on the parameter name.
	 *
	 * The first row that carries an entry wins, so a value already authored somewhere is copied rather than
	 * invented, and running the sync a second time changes nothing.
	 */
	template <typename TEntry>
	void AddMissingElementEntries(TArray<TEntry>& Target, const TArray<TEntry>& Source)
	{
		for (const TEntry& Entry : Source)
		{
			if (Entry.Parameter.IsNone())
			{
				continue;
			}

			const bool bKnown = Target.ContainsByPredicate([&Entry](const TEntry& Existing)
			{
				return Existing.Parameter == Entry.Parameter;
			});

			if (!bKnown)
			{
				Target.Add(Entry);
			}
		}
	}
}

FName UElementDefinition::QualifyParameterName(FName AuthoredName)
{
	// Names are authored bare - "elementcolor" - because every system declares the same ones, so the namespace is
	// added in one place and no row can be written half-qualified. None stays None: an entry with no name paints
	// nothing, and pretending otherwise would write to a parameter the system may not own.
	if (AuthoredName.IsNone())
	{
		return NAME_None;
	}

	const FString Authored = AuthoredName.ToString();
	return Authored.StartsWith(TEXT("User."), ESearchCase::IgnoreCase)
		? AuthoredName
		: FName(*FString::Printf(TEXT("User.%s"), *Authored));
}

FName UElementDefinition::DefaultColorParameter()
{
	// Qualified already: this is the one name that is not element-specific, so the callers that need a name with no
	// element row to read it from use it exactly as it stands.
	return FName(TEXT("User.ElementColor"));
}

FName UElementDefinition::DefaultShapeRadiusParameter()
{
	return FName(TEXT("User.radius"));
}

const FElementColorParameter* UElementDefinition::FindSignatureColor() const
{
	// The entry named DefaultColorParameter() is this element's signature colour - the one gameplay also uses for
	// the effect context, the projectile tint and the shield tint - so an element should always carry it.
	const FName Signature = DefaultColorParameter();

	for (const FElementColorParameter& Entry : Colors)
	{
		if (QualifyParameterName(Entry.Parameter) == Signature)
		{
			return &Entry;
		}
	}

	return nullptr;
}

void UElementDefinition::EnsureColorCurves()
{
	for (const FElementColorParameter& Entry : Colors)
	{
		if (Entry.Parameter.IsNone())
		{
			continue;
		}

		// Every colour gets a gradient slot so the two arrays read side by side in the details panel; an existing
		// slot is left alone, because a curve the author already picked is not the editor's to replace.
		const bool bKnown = ColorCurves.ContainsByPredicate([&Entry](const FElementColorCurve& Existing)
		{
			return Existing.Parameter == Entry.Parameter;
		});

		if (!bKnown)
		{
			ColorCurves.AddDefaulted_GetRef().Parameter = Entry.Parameter;
		}
	}
}

void UElementDefinition::CopyColorCurvesFromSystem()
{
	// Curves out of CurveSourceSystem, so the element starts from the values the VFX already uses rather than from
	// an empty gradient. The system holds the authored curve on its parameter store, so that store is what is read.
	if (!CurveSourceSystem)
	{
		return;
	}

	FNiagaraUserRedirectionParameterStore& Store = CurveSourceSystem->GetExposedParameters();

	for (FElementColorCurve& Entry : ColorCurves)
	{
		if (Entry.Parameter.IsNone())
		{
			continue;
		}

		// A colour-curve parameter holds the data interface itself, so it is addressed by its own type, and the
		// store keys its entries under the system's namespace: the same two steps the runtime path takes.
		const FNiagaraVariable Parameter(FNiagaraTypeDefinition(UNiagaraDataInterfaceColorCurve::StaticClass()),
			QualifyParameterName(Entry.Parameter));

		FNiagaraVariable Stored = Parameter;
		if (!Store.RedirectUserVariable(Stored))
		{
			continue;
		}

		const UNiagaraDataInterfaceColorCurve* Source =
			Cast<UNiagaraDataInterfaceColorCurve>(Store.GetDataInterface(Stored));
		if (!Source)
		{
			continue;
		}

		Modify();
		Entry.Curve = DuplicateObject<UNiagaraDataInterfaceColorCurve>(Source, this);
	}
}

void UElementDefinition::SyncMissingEntriesFromOtherElements()
{
#if WITH_EDITOR
	// The vocabulary an element carries is the union of what the project already uses, so this reads the other
	// element assets rather than a central list: a system that starts exposing a new parameter only has to be
	// authored once, and every other element picks the name up from the button.
	FAssetRegistryModule& AssetRegistry =
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));

	FARFilter Filter;
	Filter.ClassPaths.Add(UElementDefinition::StaticClass()->GetClassPathName());
	Filter.bRecursiveClasses = true;

	TArray<FAssetData> Found;
	AssetRegistry.Get().GetAssets(Filter, Found);

	Modify();

	for (const FAssetData& Data : Found)
	{
		const UElementDefinition* Other = Cast<UElementDefinition>(Data.GetAsset());
		if (!Other || Other == this)
		{
			continue;
		}

		AddMissingElementEntries(Colors, Other->Colors);
		AddMissingElementEntries(Materials, Other->Materials);
		AddMissingElementEntries(ColorCurves, Other->ColorCurves);
	}

	EnsureColorCurves();
#endif
}

#if WITH_EDITOR
void UElementDefinition::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// A colour added by hand gets its gradient slot as soon as the row is committed, so the two arrays never sit at
	// different lengths in the details panel.
	EnsureColorCurves();
}
#endif
