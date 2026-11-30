// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

#include "IPropertyTypeCustomization.h"

class FCurveOwnerInterface;
class IPropertyHandle;
class IPropertyUtilities;
struct FElementColorCurve;

/**
 * Details customization for one element colour-curve row.
 *
 * The row stores the Niagara data interface, because that is what the parameter holds. Niagara's own details
 * customization for that class - the one with the Curves / Gradient switch - is registered per class and only runs
 * when the interface itself is the object being inspected. Inlined inside a data asset it never runs, so the row
 * falls back to the interface's raw properties: four rich curves plus its LUT settings, with no gradient view.
 *
 * A property-type layout applies wherever the struct appears, so the switch and the gradient editor are built here,
 * over the same four curves the interface holds - not over a copy of them.
 */
class FElementColorCurveCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance();

	//~ IPropertyTypeCustomization
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle, FDetailWidgetRow& HeaderRow,
		IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> StructPropertyHandle, IDetailChildrenBuilder& StructBuilder,
		IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;

private:
	/** The row being drawn, reached through the struct's raw data. Null when several rows are selected at once. */
	FElementColorCurve* GetRow() const;

	bool IsShowingGradient() const;
	void SetShowGradient(bool bInShowGradient);

	TSharedPtr<IPropertyHandle> StructHandle;
	TSharedPtr<IPropertyUtilities> PropertyUtilities;

	/** Reads and writes the row's interface in place, which is what SColorGradientEditor needs. */
	TSharedPtr<FCurveOwnerInterface> CurveOwner;
};

#endif // WITH_EDITOR
