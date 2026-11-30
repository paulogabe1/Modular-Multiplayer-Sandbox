// Copyright Epic Games, Inc. All Rights Reserved.

#include "Data/ElementColorCurveCustomization.h"

#if WITH_EDITOR

#include "Data/RecipeDefinitions.h"

#include "Curves/CurveOwnerInterface.h"
#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "IPropertyUtilities.h"
#include "NiagaraDataInterfaceColorCurve.h"
#include "PropertyHandle.h"
#include "SColorGradientEditor.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "ElementColorCurveCustomization"

namespace
{
	/** The four curves a colour-curve interface holds, by the property names the interface declares them under. */
	const TArray<FName>& GetColorCurveNames()
	{
		static const TArray<FName> Names = {
			GET_MEMBER_NAME_CHECKED(UNiagaraDataInterfaceColorCurve, RedCurve),
			GET_MEMBER_NAME_CHECKED(UNiagaraDataInterfaceColorCurve, GreenCurve),
			GET_MEMBER_NAME_CHECKED(UNiagaraDataInterfaceColorCurve, BlueCurve),
			GET_MEMBER_NAME_CHECKED(UNiagaraDataInterfaceColorCurve, AlphaCurve)
		};
		return Names;
	}

	/**
	 * Exposes a row's colour-curve interface as the four curves SColorGradientEditor edits.
	 *
	 * The editor draws a colour strip by evaluating the owner, and writes stops back through it, so this has to point
	 * at the interface's own curves rather than a copy - a copy would leave the gradient and the interface holding
	 * different data, which is exactly the split this row must not have.
	 */
	class FElementColorCurveOwner : public FCurveOwnerInterface
	{
	public:
		explicit FElementColorCurveOwner(UNiagaraDataInterfaceColorCurve& InInterface)
			: Interface(&InInterface)
		{
			Curves.Add(FRichCurveEditInfo(&InInterface.RedCurve, TEXT("Red")));
			Curves.Add(FRichCurveEditInfo(&InInterface.GreenCurve, TEXT("Green")));
			Curves.Add(FRichCurveEditInfo(&InInterface.BlueCurve, TEXT("Blue")));
			Curves.Add(FRichCurveEditInfo(&InInterface.AlphaCurve, TEXT("Alpha")));

			for (const FRichCurveEditInfo& Curve : Curves)
			{
				ConstCurves.Add(FRichCurveEditInfoConst(Curve.CurveToEdit, Curve.CurveName));
			}
		}

		//~ FCurveOwnerInterface
		UE_DEPRECATED(5.6, "Use version taking a TAdderReserverRef")
		virtual TArray<FRichCurveEditInfoConst> GetCurves() const override
		{
			return ConstCurves;
		}

		virtual void GetCurves(TAdderReserverRef<FRichCurveEditInfoConst> OutCurves) const override
		{
			for (const FRichCurveEditInfoConst& Curve : ConstCurves)
			{
				OutCurves.Add(Curve);
			}
		}

		virtual TArray<FRichCurveEditInfo> GetCurves() override
		{
			return Curves;
		}

		virtual void ModifyOwner() override
		{
			if (UNiagaraDataInterfaceColorCurve* CurveInterface = Interface.Get())
			{
				CurveInterface->Modify();
			}
		}

		virtual TArray<const UObject*> GetOwners() const override
		{
			TArray<const UObject*> Owners;
			if (UNiagaraDataInterfaceColorCurve* CurveInterface = Interface.Get())
			{
				Owners.Add(CurveInterface);
			}
			return Owners;
		}

		virtual void MakeTransactional() override {}

		virtual void OnCurveChanged(const TArray<FRichCurveEditInfo>& ChangedCurveEditInfos) override
		{
			UNiagaraDataInterfaceColorCurve* CurveInterface = Interface.Get();
			if (!CurveInterface)
			{
				return;
			}

			// The interface samples a LUT baked from these curves, so it is rebuilt before anything is notified - the
			// notify path copies the curves into the cooked cache, and stale curves there would bake the old colours.
			CurveInterface->UpdateLUT();

			TArray<TSharedRef<IPropertyHandle>> CurveHandles;
			if (TSharedPtr<IPropertyHandle> CurveInterfaceHandle = InterfaceHandle.Pin())
			{
				for (const FRichCurveEditInfo& Curve : Curves)
				{
					if (TSharedPtr<IPropertyHandle> CurveHandle = CurveInterfaceHandle->GetChildHandle(Curve.CurveName))
					{
						CurveHandles.Add(CurveHandle.ToSharedRef());
					}
				}
			}

			for (const FRichCurveEditInfo& Changed : ChangedCurveEditInfos)
			{
				for (const TSharedRef<IPropertyHandle>& CurveHandle : CurveHandles)
				{
					TArray<void*> RawData;
					CurveHandle->AccessRawData(RawData);
					if (RawData.Num() == 1 && RawData[0] == Changed.CurveToEdit)
					{
						CurveHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
						break;
					}
				}
			}
		}

		virtual bool IsLinearColorCurve() const override
		{
			return true;
		}

		virtual FLinearColor GetLinearColorValue(float InTime) const override
		{
			const UNiagaraDataInterfaceColorCurve* CurveInterface = Interface.Get();
			if (!CurveInterface)
			{
				return FLinearColor::White;
			}

			return FLinearColor(
				CurveInterface->RedCurve.Eval(InTime),
				CurveInterface->GreenCurve.Eval(InTime),
				CurveInterface->BlueCurve.Eval(InTime),
				CurveInterface->AlphaCurve.Eval(InTime));
		}

		virtual bool HasAnyAlphaKeys() const override
		{
			const UNiagaraDataInterfaceColorCurve* CurveInterface = Interface.Get();
			return CurveInterface != nullptr && CurveInterface->AlphaCurve.GetNumKeys() != 0;
		}

		virtual bool IsValidCurve(FRichCurveEditInfo CurveInfo) override
		{
			return Curves.Contains(CurveInfo);
		}

		/** The gradient editor sits the four curves on top of each other, so all four are drawn in the same colour. */
		virtual FLinearColor GetCurveColor(FRichCurveEditInfo CurveInfo) const override
		{
			return FLinearColor::White;
		}

		void SetInterfaceHandle(TSharedPtr<IPropertyHandle> InInterfaceHandle)
		{
			InterfaceHandle = InInterfaceHandle;
		}

	private:
		TWeakObjectPtr<UNiagaraDataInterfaceColorCurve> Interface;
		TWeakPtr<IPropertyHandle> InterfaceHandle;
		TArray<FRichCurveEditInfo> Curves;
		TArray<FRichCurveEditInfoConst> ConstCurves;
	};
}

TSharedRef<IPropertyTypeCustomization> FElementColorCurveCustomization::MakeInstance()
{
	return MakeShared<FElementColorCurveCustomization>();
}

FElementColorCurve* FElementColorCurveCustomization::GetRow() const
{
	if (!StructHandle.IsValid())
	{
		return nullptr;
	}

	// One value only: with several rows selected there is no single row to toggle, and writing to the first would
	// change a row the user did not click.
	TArray<void*> RawData;
	StructHandle->AccessRawData(RawData);
	return RawData.Num() == 1 ? static_cast<FElementColorCurve*>(RawData[0]) : nullptr;
}

bool FElementColorCurveCustomization::IsShowingGradient() const
{
	const FElementColorCurve* Row = GetRow();
	return Row != nullptr ? Row->bShowGradient : true;
}

void FElementColorCurveCustomization::SetShowGradient(bool bInShowGradient)
{
	FElementColorCurve* Row = GetRow();
	if (!Row || Row->bShowGradient == bInShowGradient)
	{
		return;
	}

	// Presentation state, not data: it is a plain member, so flipping it neither dirties the asset nor survives a
	// reload. The refresh rebuilds this row against the new choice.
	Row->bShowGradient = bInShowGradient;
	if (PropertyUtilities.IsValid())
	{
		PropertyUtilities->RequestForceRefresh();
	}
}

void FElementColorCurveCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle,
	FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& StructCustomizationUtils)
{
	StructHandle = StructPropertyHandle;
	PropertyUtilities = StructCustomizationUtils.GetPropertyUtilities();

	// The parameter name is what identifies the row, so it belongs in the header rather than in the body.
	TSharedPtr<IPropertyHandle> ParameterHandle = StructPropertyHandle->GetChildHandle(
		GET_MEMBER_NAME_CHECKED(FElementColorCurve, Parameter));

	HeaderRow
		.NameContent()
		[
			ParameterHandle.IsValid() ? ParameterHandle->CreatePropertyValueWidget() : SNullWidget::NullWidget
		]
		.ValueContent()
		.MinDesiredWidth(170.0f)
		[
			SNew(SSegmentedControl<bool>)
			.OnValueChanged(this, &FElementColorCurveCustomization::SetShowGradient)
			.Value(this, &FElementColorCurveCustomization::IsShowingGradient)
			+ SSegmentedControl<bool>::Slot(false)
			.Text(LOCTEXT("CurvesLabel", "Curves"))
			.ToolTip(LOCTEXT("CurvesToolTip", "Show the red, green, blue and alpha curves."))
			+ SSegmentedControl<bool>::Slot(true)
			.Text(LOCTEXT("GradientLabel", "Gradient"))
			.ToolTip(LOCTEXT("GradientToolTip", "Show the same four curves as a colour gradient."))
		];
}

void FElementColorCurveCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> StructPropertyHandle,
	IDetailChildrenBuilder& StructBuilder, IPropertyTypeCustomizationUtils& StructCustomizationUtils)
{
	// Shown in the header instead.
	if (TSharedPtr<IPropertyHandle> ParameterHandle = StructPropertyHandle->GetChildHandle(
		GET_MEMBER_NAME_CHECKED(FElementColorCurve, Parameter)))
	{
		ParameterHandle->MarkHiddenByCustomization();
	}

	TSharedPtr<IPropertyHandle> CurveHandle = StructPropertyHandle->GetChildHandle(
		GET_MEMBER_NAME_CHECKED(FElementColorCurve, Curve));

	UObject* CurveObject = nullptr;
	if (CurveHandle.IsValid())
	{
		TArray<void*> RawData;
		CurveHandle->AccessRawData(RawData);
		if (RawData.Num() == 1 && RawData[0] != nullptr)
		{
			CurveObject = static_cast<TObjectPtr<UObject>*>(RawData[0])->Get();
		}
	}

	UNiagaraDataInterfaceColorCurve* CurveInterface = Cast<UNiagaraDataInterfaceColorCurve>(CurveObject);

	// Curves mode: the interface's own four curve rows are the editor. They are added by name because a property-type
	// layout owns the complete child list - the panel builds rows only from this builder and never falls back to the
	// struct's own properties, so a row that is not added here cannot appear.
	if (!IsShowingGradient())
	{
		if (!CurveInterface)
		{
			if (CurveHandle.IsValid())
			{
				StructBuilder.AddProperty(CurveHandle.ToSharedRef());
			}
			return;
		}

		for (const FName& CurveName : GetColorCurveNames())
		{
			if (TSharedPtr<IPropertyHandle> CurveRowHandle = CurveHandle->GetChildHandle(CurveName))
			{
				StructBuilder.AddProperty(CurveRowHandle.ToSharedRef());
			}
		}

		return;
	}

	if (!CurveInterface)
	{
		// Nothing to draw a gradient from. Say so instead of showing an empty strip that looks editable.
		StructBuilder.AddCustomRow(LOCTEXT("NoCurveSearch", "Gradient"))
			.WholeRowContent()
			[
				SNew(STextBlock)
				.Text(LOCTEXT("NoCurve", "No curve assigned to this row."))
			];
		return;
	}

	// The whole interface is replaced by the gradient here: its raw curves would be a second, contradictory view of the
	// same data. Hiding the parent handle alone does not hide rows built from its children.
	if (CurveHandle.IsValid())
	{
		CurveHandle->MarkHiddenByCustomization();

		uint32 NumChildren = 0;
		if (CurveHandle->GetNumChildren(NumChildren) == FPropertyAccess::Success)
		{
			for (uint32 ChildIndex = 0; ChildIndex < NumChildren; ++ChildIndex)
			{
				if (TSharedPtr<IPropertyHandle> ChildHandle = CurveHandle->GetChildHandle(ChildIndex))
				{
					ChildHandle->MarkHiddenByCustomization();
				}
			}
		}
	}

	TSharedPtr<FElementColorCurveOwner> Owner = MakeShared<FElementColorCurveOwner>(*CurveInterface);
	Owner->SetInterfaceHandle(CurveHandle);
	CurveOwner = Owner;

	TSharedPtr<SColorGradientEditor> GradientEditor;
	StructBuilder.AddCustomRow(LOCTEXT("GradientRowSearch", "Gradient"))
		.WholeRowContent()
		[
			SNew(SBox)
			.Padding(FMargin(0.0f, 2.0f, 5.0f, 2.0f))
			[
				SAssignNew(GradientEditor, SColorGradientEditor)
				.ViewMinInput(0.0f)
				.ViewMaxInput(1.0f)
				.ClampStopsToViewRange(true)
			]
		];

	GradientEditor->SetCurveOwner(CurveOwner.Get());
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_EDITOR
