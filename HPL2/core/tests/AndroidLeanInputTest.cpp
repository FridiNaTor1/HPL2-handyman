/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "input/AndroidLeanInput.h"

#include <cmath>
#include <iostream>

namespace
{
	const float kPi = 3.14159265358979323846f;
	const float kGravity = 9.80665f;

	bool Expect(bool abCondition, const char* apMessage)
	{
		if(abCondition) return true;
		std::cerr << apMessage << '\n';
		return false;
	}

	float DegreesToRadians(float afDegrees)
	{
		return afDegrees * kPi / 180.0f;
	}

	bool FeedAngle(hpl::cAndroidLeanFilter& aFilter, float afDegrees,
		double afTimestampSeconds, float& afLean,
		bool abAccelerometerFallback = false)
	{
		const float fAngle = DegreesToRadians(afDegrees);
		return aFilter.Update(-kGravity * std::sin(fAngle),
			kGravity * std::cos(fAngle), 0.0f, afTimestampSeconds,
			abAccelerometerFallback, afLean);
	}

	bool FeedRollAndPitch(hpl::cAndroidLeanFilter& aFilter,
		float afRollDegrees, float afPitchDegrees,
		double afTimestampSeconds, float& afLean,
		bool abAccelerometerFallback = false)
	{
		const float fRoll = DegreesToRadians(afRollDegrees);
		const float fPitch = DegreesToRadians(afPitchDegrees);
		const float fNonLateralGravity = kGravity * std::cos(fRoll);
		return aFilter.Update(-kGravity * std::sin(fRoll),
			fNonLateralGravity * std::cos(fPitch),
			fNonLateralGravity * std::sin(fPitch), afTimestampSeconds,
			abAccelerometerFallback, afLean);
	}

	bool Calibrate(hpl::cAndroidLeanFilter& aFilter, double& afTime,
		float afNeutralDegrees = 0.0f, bool abAccelerometerFallback = false)
	{
		float fLean = 0.0f;
		for(int i = 0; i < 10; ++i)
		{
			afTime += 0.02;
			FeedAngle(aFilter, afNeutralDegrees, afTime, fLean,
				abAccelerometerFallback);
		}
		return aFilter.IsCalibrated();
	}
}

int main()
{
	using namespace hpl;

	float fScreenX = 0.0f;
	float fScreenY = 0.0f;
	if(!Expect(AndroidLeanOrientGravity(eAndroidLeanOrientation_Landscape,
		kGravity, 0.0f, fScreenX, fScreenY) &&
		std::fabs(fScreenX) < 0.0001f && fScreenY > 9.0f,
		"right-side-up landscape must orient neutral gravity upward")) return 1;
	if(!Expect(AndroidLeanOrientGravity(
		eAndroidLeanOrientation_LandscapeFlipped,
		-kGravity, 0.0f, fScreenX, fScreenY) &&
		std::fabs(fScreenX) < 0.0001f && fScreenY > 9.0f,
		"left-side-up landscape must orient neutral gravity upward")) return 1;
	const float fRightTilt = DegreesToRadians(10.0f);
	AndroidLeanOrientGravity(eAndroidLeanOrientation_Landscape,
		kGravity * std::cos(fRightTilt),
		kGravity * std::sin(fRightTilt), fScreenX, fScreenY);
	if(!Expect(std::atan2(-fScreenX, fScreenY) > 0.0f,
		"right tilt must stay positive in right-side-up landscape")) return 1;
	AndroidLeanOrientGravity(eAndroidLeanOrientation_LandscapeFlipped,
		-kGravity * std::cos(fRightTilt),
		-kGravity * std::sin(fRightTilt), fScreenX, fScreenY);
	if(!Expect(std::atan2(-fScreenX, fScreenY) > 0.0f,
		"right tilt must stay positive in left-side-up landscape")) return 1;
	if(!Expect(!AndroidLeanOrientGravity(eAndroidLeanOrientation_Unknown,
		1.0f, 2.0f, fScreenX, fScreenY),
		"unknown display orientation must stay unavailable")) return 1;

	cAndroidLeanFilter filter;
	double fTime = 0.0;
	if(!Expect(Calibrate(filter, fTime),
		"ten stable gravity samples must calibrate neutral")) return 1;

	float fLean = 1.0f;
	fTime += 0.02;
	if(!Expect(FeedAngle(filter, 3.0f, fTime, fLean) && fLean == 0.0f,
		"tilt inside the dead zone must remain centered")) return 1;

	fTime += 0.02;
	if(!Expect(FeedAngle(filter, 18.0f, fTime, fLean) &&
		fLean > 0.0f && fLean < 1.0f,
		"right tilt must be positive and smoothed rather than jumping")) return 1;
	for(int i = 0; i < 60; ++i)
	{
		fTime += 0.02;
		FeedAngle(filter, 18.0f, fTime, fLean);
	}
	if(!Expect(fLean > 0.99f && fLean <= 1.0f,
		"sustained full right tilt must settle at positive full lean")) return 1;

	filter.Reset();
	fTime = 0.0;
	if(!Expect(Calibrate(filter, fTime),
		"reset filter must calibrate again")) return 1;
	for(int i = 0; i < 60; ++i)
	{
		fTime += 0.02;
		FeedAngle(filter, -18.0f, fTime, fLean);
	}
	if(!Expect(fLean < -0.99f && fLean >= -1.0f,
		"sustained full left tilt must settle at negative full lean")) return 1;

	cAndroidLeanFilter pitchOnly;
	fTime = 0.0;
	if(!Expect(Calibrate(pitchOnly, fTime),
		"pitch-invariance filter must calibrate")) return 1;
	for(int i = 0; i < 60; ++i)
	{
		fTime += 0.02;
		FeedRollAndPitch(pitchOnly, 0.0f, 65.0f, fTime, fLean);
	}
	if(!Expect(std::fabs(fLean) < 0.005f,
		"pitching up or down must not produce any lean")) return 1;
	for(int i = 0; i < 60; ++i)
	{
		fTime += 0.02;
		FeedRollAndPitch(pitchOnly, 12.0f, -55.0f, fTime, fLean);
	}
	const float fPitchedRollLean = fLean;

	cAndroidLeanFilter levelRoll;
	fTime = 0.0;
	if(!Expect(Calibrate(levelRoll, fTime),
		"level-roll comparison filter must calibrate")) return 1;
	for(int i = 0; i < 60; ++i)
	{
		fTime += 0.02;
		FeedRollAndPitch(levelRoll, 12.0f, 0.0f, fTime, fLean);
	}
	if(!Expect(std::fabs(fLean - fPitchedRollLean) < 0.001f,
		"equal left/right roll must produce equal lean at any pitch")) return 1;

	cAndroidLeanFilter adjustableCenter;
	fTime = 0.0;
	if(!Expect(Calibrate(adjustableCenter, fTime),
		"adjustable-center filter must calibrate")) return 1;
	for(int i = 0; i < 60; ++i)
	{
		fTime += 0.02;
		FeedAngle(adjustableCenter, 18.0f, fTime, fLean);
	}
	if(!Expect(fLean > 0.99f &&
		std::fabs(adjustableCenter.GetNeutralAngle()) < 0.001f,
		"reaching full lean alone must not move the neutral point")) return 1;
	for(int i = 0; i <= 120; ++i)
	{
		fTime += 0.02;
		FeedAngle(adjustableCenter, 18.0f + i * 0.1f, fTime, fLean);
	}
	if(!Expect(std::fabs(adjustableCenter.GetNeutralAngle() -
		DegreesToRadians(12.0f)) < 0.001f && fLean > 0.99f,
		"a gradual overshoot must continuously ratchet the neutral point"))
		return 1;
	for(int i = 1; i <= 500; ++i)
	{
		fTime += 0.02;
		FeedAngle(adjustableCenter, 30.0f - i * 0.002f, fTime, fLean);
	}
	if(!Expect(std::fabs(adjustableCenter.GetNeutralAngle() -
		DegreesToRadians(12.0f)) < 0.001f,
		"a slow return must preserve the neutral point captured at peak roll"))
		return 1;
	for(int i = 0; i < 60; ++i)
	{
		fTime += 0.02;
		FeedAngle(adjustableCenter, 12.0f, fTime, fLean);
	}
	if(!Expect(std::fabs(fLean) < 0.005f,
		"returning to the adjusted centre must settle at neutral")) return 1;

	adjustableCenter.Reset();
	if(!Expect(std::fabs(adjustableCenter.GetNeutralAngle()) < 0.001f,
		"lifecycle reset must discard the adjusted centre")) return 1;
	fTime = 0.0;
	if(!Expect(Calibrate(adjustableCenter, fTime),
		"left adjustable-center filter must calibrate")) return 1;
	fTime += 0.02;
	FeedAngle(adjustableCenter, -30.0f, fTime, fLean);
	if(!Expect(std::fabs(adjustableCenter.GetNeutralAngle() -
		DegreesToRadians(-12.0f)) < 0.001f,
		"left overshoot must ratchet the neutral point symmetrically")) return 1;

	cAndroidLeanFilter unstableCalibration;
	fTime = 0.0;
	for(int i = 0; i < 9; ++i)
	{
		fTime += 0.02;
		FeedAngle(unstableCalibration, 0.0f, fTime, fLean);
	}
	fTime += 0.02;
	FeedAngle(unstableCalibration, 12.0f, fTime, fLean);
	if(!Expect(!unstableCalibration.IsCalibrated() &&
		unstableCalibration.GetCalibrationSampleCount() == 1,
		"movement during calibration must restart the stable sample window"))
		return 1;

	cAndroidLeanFilter accelerationFallback;
	fTime = 0.0;
	if(!Expect(Calibrate(accelerationFallback, fTime, 0.0f, true),
		"accelerometer fallback must calibrate from stable gravity")) return 1;
	fTime += 0.02;
	if(!Expect(!accelerationFallback.Update(30.0f, 0.0f, 0.0f,
		fTime, true, fLean),
		"linear-acceleration magnitude spikes must be rejected")) return 1;
	fTime += 0.02;
	if(!Expect(!FeedAngle(accelerationFallback, 80.0f, fTime, fLean, true),
		"implausible accelerometer direction spikes must be rejected")) return 1;

	cAndroidLeanFilter fallbackPitchInvariant;
	fTime = 0.0;
	float fFallbackReference = 0.0f;
	for(int i = 0; i < 10; ++i)
	{
		fTime += 0.02;
		FeedRollAndPitch(fallbackPitchInvariant, 0.0f, 65.0f,
			fTime, fLean, true);
	}
	if(!Expect(fallbackPitchInvariant.IsCalibrated(),
		"accelerometer pitch-invariance filter must calibrate")) return 1;
	for(int i = 0; i < 80; ++i)
	{
		fTime += 0.02;
		FeedRollAndPitch(fallbackPitchInvariant, 12.0f, 65.0f,
			fTime, fLean, true);
	}
	fFallbackReference = fLean;
	for(int i = 0; i < 80; ++i)
	{
		fTime += 0.02;
		const float fPitch = 65.0f - i * (130.0f / 79.0f);
		FeedRollAndPitch(fallbackPitchInvariant, 12.0f, fPitch,
			fTime, fLean, true);
		if(!Expect(std::fabs(fLean - fFallbackReference) < 0.002f &&
			std::fabs(fallbackPitchInvariant.GetNeutralAngle()) < 0.001f,
			"accelerometer fallback pitch changes must not alter lean or centre"))
			return 1;
	}

	filter.Reset();
	if(!Expect(!filter.IsCalibrated() && filter.GetFilteredLean() == 0.0f,
		"lifecycle reset must clear calibration and return neutral")) return 1;

	if(!Expect(std::fabs(AndroidLeanWrapAngle(DegreesToRadians(181.0f)) -
		DegreesToRadians(-179.0f)) < 0.0001f,
		"angular differences must remain continuous across the wrap boundary"))
		return 1;

	std::cout << "Android lean input policy tests passed\n";
	return 0;
}
