// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/CombatMontageAuthoring.h"

#if WITH_EDITOR

#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Animation/AnimTypes.h"
#include "Combat/AnimNotifyState_BladeTrace.h"
#include "Combat/AnimNotifyState_ComboWindow.h"
#include "Combat/AnimNotifyState_GunFire.h"

namespace
{
	FName BladeTraceTrackName(TEXT("Blade Trace"));
	FName ComboWindowTrackName(TEXT("Combo Window"));
	FName GunFireTrackName(TEXT("Gun Fire"));

	int32 FindOrAddNotifyTrack(UAnimSequenceBase* Asset, FName TrackName, const FLinearColor& TrackColor)
	{
		for (int32 Index = 0; Index < Asset->AnimNotifyTracks.Num(); ++Index)
		{
			if (Asset->AnimNotifyTracks[Index].TrackName == TrackName)
			{
				return Index;
			}
		}

		FAnimNotifyTrack NewTrack;
		NewTrack.TrackName = TrackName;
		NewTrack.TrackColor = TrackColor;
		return Asset->AnimNotifyTracks.Add(NewTrack);
	}

	bool SetNotifyStateWindow(UAnimSequenceBase* Asset, TSubclassOf<UAnimNotifyState> StateClass, FName TrackName,
		const FLinearColor& TrackColor, const FColor& NotifyColor, float StartTime, float EndTime)
	{
		if (!Asset || !StateClass)
		{
			return false;
		}

		const float PlayLength = Asset->GetPlayLength();
		if (PlayLength <= 0.f)
		{
			return false;
		}

		const float ClampedStart = FMath::Clamp(StartTime, 0.f, FMath::Max(0.f, PlayLength - 0.001f));
		const float ClampedEnd = FMath::Clamp(EndTime, ClampedStart + 0.001f, PlayLength);

		Asset->Modify();
		Asset->Notifies.RemoveAll([StateClass](const FAnimNotifyEvent& Event)
		{
			return Event.NotifyStateClass && Event.NotifyStateClass->IsA(StateClass);
		});

		FAnimNotifyEvent& NewEvent = Asset->Notifies.AddDefaulted_GetRef();
		NewEvent.NotifyName = NAME_None;
		NewEvent.Link(Asset, ClampedStart);
		NewEvent.TriggerTimeOffset = GetTriggerTimeOffsetForType(Asset->CalculateOffsetForNotify(ClampedStart));
		NewEvent.TrackIndex = FindOrAddNotifyTrack(Asset, TrackName, TrackColor);
		NewEvent.Notify = nullptr;
		NewEvent.NotifyStateClass = nullptr;
		NewEvent.Guid = FGuid::NewGuid();
		NewEvent.NotifyColor = NotifyColor;
		NewEvent.bTriggerOnDedicatedServer = true;
		NewEvent.MontageTickType = EMontageNotifyTickType::Queued;

		UAnimNotifyState* NotifyState = NewObject<UAnimNotifyState>(Asset, StateClass, NAME_None, RF_Transactional);
		NewEvent.NotifyStateClass = NotifyState;
		NotifyState->NotifyColor = NotifyColor;
		NewEvent.NotifyName = FName(*NotifyState->GetNotifyName());
		NewEvent.SetDuration(ClampedEnd - ClampedStart);
		NewEvent.EndLink.Link(Asset, NewEvent.EndLink.GetTime());
		NotifyState->OnAnimNotifyCreatedInEditor(NewEvent);

		Asset->MarkPackageDirty();
		Asset->RefreshCacheData();
		return true;
	}
}

bool UCombatMontageAuthoring::SetBladeTraceWindow(UAnimMontage* Montage, float StartTime, float EndTime)
{
	return SetNotifyStateWindow(Montage, UAnimNotifyState_BladeTrace::StaticClass(), BladeTraceTrackName,
		FLinearColor(0.95f, 0.42f, 0.10f), FColor(240, 110, 30, 255), StartTime, EndTime);
}

bool UCombatMontageAuthoring::SetComboWindow(UAnimMontage* Montage, float StartTime, float EndTime)
{
	return SetNotifyStateWindow(Montage, UAnimNotifyState_ComboWindow::StaticClass(), ComboWindowTrackName,
		FLinearColor(0.10f, 0.58f, 0.90f), FColor(30, 150, 230, 255), StartTime, EndTime);
}

bool UCombatMontageAuthoring::SetGunFireWindow(UAnimMontage* Montage, float StartTime, float EndTime)
{
	return SetNotifyStateWindow(Montage, UAnimNotifyState_GunFire::StaticClass(), GunFireTrackName,
		FLinearColor(0.95f, 0.80f, 0.10f), FColor(240, 200, 30, 255), StartTime, EndTime);
}

FString UCombatMontageAuthoring::DescribeCombatNotifies(UAnimMontage* Montage)
{
	if (!Montage)
	{
		return TEXT("no montage");
	}

	FString Description;
	for (const FAnimNotifyEvent& Event : Montage->Notifies)
	{
		if (Event.NotifyStateClass)
		{
			if (!Description.IsEmpty())
			{
				Description += TEXT(" | ");
			}
			Description += FString::Printf(TEXT("%s %.3f-%.3f"), *Event.NotifyStateClass->GetClass()->GetName(),
				Event.GetTriggerTime(), Event.GetEndTriggerTime());
		}
		else if (Event.Notify)
		{
			if (!Description.IsEmpty())
			{
				Description += TEXT(" | ");
			}
			Description += FString::Printf(TEXT("%s @ %.3f"), *Event.Notify->GetClass()->GetName(), Event.GetTriggerTime());
		}
	}
	return Description.IsEmpty() ? FString(TEXT("(no notifies)")) : Description;
}

#else

bool UCombatMontageAuthoring::SetBladeTraceWindow(UAnimMontage* Montage, float StartTime, float EndTime)
{
	return false;
}

bool UCombatMontageAuthoring::SetComboWindow(UAnimMontage* Montage, float StartTime, float EndTime)
{
	return false;
}

bool UCombatMontageAuthoring::SetGunFireWindow(UAnimMontage* Montage, float StartTime, float EndTime)
{
	return false;
}

FString UCombatMontageAuthoring::DescribeCombatNotifies(UAnimMontage* Montage)
{
	return FString();
}

#endif // WITH_EDITOR
