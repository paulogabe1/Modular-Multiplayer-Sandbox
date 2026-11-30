// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/WishCraft.h"
#include "Data/ElementColorCurveCustomization.h"
#include "Modules/ModuleManager.h"

#if WITH_EDITOR
#include "PropertyEditorModule.h"
#endif

/**
 * The module exists so it can register the element colour-curve row layout.
 *
 * A property-type layout is the only kind that applies to a struct inlined inside another asset. Niagara registers a
 * class layout for the colour-curve data interface, and a class layout only runs when that object is the one being
 * inspected - which is why the row's Curves / Gradient switch is invisible in a data asset without this.
 */
class FWishCraftModule : public FDefaultGameModuleImpl
{
public:
	//~ IModuleInterface
	void StartupModule() override
	{
		FDefaultGameModuleImpl::StartupModule();

#if WITH_EDITOR
		FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
		PropertyEditor.RegisterCustomPropertyTypeLayout(
			TEXT("ElementColorCurve"),
			FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FElementColorCurveCustomization::MakeInstance));
#endif
	}

	void ShutdownModule() override
	{
#if WITH_EDITOR
		if (FModuleManager::Get().IsModuleLoaded(TEXT("PropertyEditor")))
		{
			FPropertyEditorModule& PropertyEditor = FModuleManager::GetModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
			PropertyEditor.UnregisterCustomPropertyTypeLayout(TEXT("ElementColorCurve"));
		}
#endif

		FDefaultGameModuleImpl::ShutdownModule();
	}
};

IMPLEMENT_PRIMARY_GAME_MODULE( FWishCraftModule, WishCraft, "WishCraft" );

DEFINE_LOG_CATEGORY(LogWishCraft)
