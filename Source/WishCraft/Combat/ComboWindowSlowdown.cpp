// Copyright Epic Games, Inc. All Rights Reserved.

#include "Combat/ComboWindowSlowdown.h"

namespace
{
	double RampDistance(double Time, double Duration, double FromRate, double ToRate)
	{
		return Time * (FromRate + (ToRate - FromRate) * (0.5 * Time / Duration));
	}

	double RampTime(double Distance, double Duration, double FromRate, double ToRate)
	{
		// Inverse of the integral of a linear rate ramp.
		const double RateAtDistance = FMath::Sqrt(FMath::Square(FromRate) + 2.0 * (ToRate - FromRate) * Distance / Duration);
		return 2.0 * Distance / (FromRate + RateAtDistance);
	}
}

bool FComboWindowSlowdown::IsEnabled() const
{
	return RateScale < 1.f && (EaseInSeconds > 0.f || HoldSeconds > 0.f || EaseOutSeconds > 0.f);
}

double FComboWindowSlowdown::ToNormalizedMontageSeconds(double GameSeconds) const
{
	if (GameSeconds <= 0.0)
	{
		return GameSeconds;
	}

	const double SlowRate = FMath::Clamp(RateScale, 0.05f, 1.f);
	const double EaseIn = FMath::Max(0.f, EaseInSeconds);
	const double Hold = FMath::Max(0.f, HoldSeconds);
	const double EaseOut = FMath::Max(0.f, EaseOutSeconds);
	const double MeanRampRate = (1.0 + SlowRate) * 0.5;

	if (GameSeconds < EaseIn)
	{
		return RampDistance(GameSeconds, EaseIn, 1.0, SlowRate);
	}
	GameSeconds -= EaseIn;
	const double EaseInDistance = EaseIn * MeanRampRate;
	if (GameSeconds < Hold)
	{
		return EaseInDistance + GameSeconds * SlowRate;
	}
	GameSeconds -= Hold;
	const double HoldEndDistance = EaseInDistance + Hold * SlowRate;
	if (GameSeconds < EaseOut)
	{
		return HoldEndDistance + RampDistance(GameSeconds, EaseOut, SlowRate, 1.0);
	}
	return HoldEndDistance + EaseOut * MeanRampRate + (GameSeconds - EaseOut);
}

double FComboWindowSlowdown::ToGameSeconds(double NormalizedMontageSeconds) const
{
	if (NormalizedMontageSeconds <= 0.0)
	{
		return NormalizedMontageSeconds;
	}

	const double SlowRate = FMath::Clamp(RateScale, 0.05f, 1.f);
	const double EaseIn = FMath::Max(0.f, EaseInSeconds);
	const double Hold = FMath::Max(0.f, HoldSeconds);
	const double EaseOut = FMath::Max(0.f, EaseOutSeconds);
	const double MeanRampRate = (1.0 + SlowRate) * 0.5;

	const double EaseInDistance = EaseIn * MeanRampRate;
	if (NormalizedMontageSeconds < EaseInDistance)
	{
		return RampTime(NormalizedMontageSeconds, EaseIn, 1.0, SlowRate);
	}
	NormalizedMontageSeconds -= EaseInDistance;
	const double HoldDistance = Hold * SlowRate;
	if (NormalizedMontageSeconds < HoldDistance)
	{
		return EaseIn + NormalizedMontageSeconds / SlowRate;
	}
	NormalizedMontageSeconds -= HoldDistance;
	const double EaseOutDistance = EaseOut * MeanRampRate;
	if (NormalizedMontageSeconds < EaseOutDistance)
	{
		return EaseIn + Hold + RampTime(NormalizedMontageSeconds, EaseOut, SlowRate, 1.0);
	}
	return EaseIn + Hold + EaseOut + (NormalizedMontageSeconds - EaseOutDistance);
}
