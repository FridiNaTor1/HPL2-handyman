/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "input/MobileLeanInput.h"

#include <cmath>
#include <iostream>
#include <limits>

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

	bool NearlyEqual(float afA, float afB, float afTolerance = 0.0001f)
	{
		return std::fabs(afA - afB) <= afTolerance;
	}

	float DegreesToRadians(float afDegrees)
	{
		return afDegrees * kPi / 180.0f;
	}

	bool FeedRollPitch(hpl::cMobileLeanFilter& aFilter,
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

	bool Calibrate(hpl::cMobileLeanFilter& aFilter, double& afTime,
		float afPitchDegrees = 0.0f, bool abAccelerometerFallback = false)
	{
		float fLean = 0.0f;
		for(int i = 0; i < 10; ++i)
		{
			afTime += 0.02;
			FeedRollPitch(aFilter, 0.0f, afPitchDegrees, afTime, fLean,
				abAccelerometerFallback);
		}
		return aFilter.IsCalibrated();
	}
}

int main()
{
	using namespace hpl;

	float fX = 0.0f;
	float fY = 0.0f;
	float fZ = 0.0f;
	if(!Expect(MobileLeanConvertGravityToMetersPerSecondSquared(
		0.25f, 1.0f, -0.5f, 1.0f, fX, fY, fZ) &&
		NearlyEqual(fX, kGravity * 0.25f) && NearlyEqual(fY, kGravity) &&
		NearlyEqual(fZ, -kGravity * 0.5f),
		"a sensor expressed in g must normalize to m/s²")) return 1;
	if(!Expect(MobileLeanConvertGravityToMetersPerSecondSquared(
		2.0f, kGravity, -4.0f, kGravity, fX, fY, fZ) &&
		NearlyEqual(fX, 2.0f) && NearlyEqual(fY, kGravity) &&
		NearlyEqual(fZ, -4.0f),
		"an Android-style m/s² sample must pass through unchanged")) return 1;
	if(!Expect(!MobileLeanConvertGravityToMetersPerSecondSquared(
		1.0f, 2.0f, 3.0f, 0.0f, fX, fY, fZ) &&
		fX == 0.0f && fY == 0.0f && fZ == 0.0f,
		"an invalid gravity-unit scale must fail closed")) return 1;
	if(!Expect(!MobileLeanConvertGravityToMetersPerSecondSquared(
		std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f, 1.0f,
		fX, fY, fZ),
		"non-finite motion samples must be rejected")) return 1;

	cMobileLeanFilter pitchOnly;
	double fTime = 0.0;
	if(!Expect(Calibrate(pitchOnly, fTime, 65.0f),
		"the common filter must calibrate while the device is pitched")) return 1;
	float fLean = 1.0f;
	for(int i = 0; i < 60; ++i)
	{
		fTime += 0.02;
		FeedRollPitch(pitchOnly, 0.0f, -65.0f, fTime, fLean);
	}
	if(!Expect(std::fabs(fLean) < 0.005f,
		"up/down pitch changes must not create left/right lean")) return 1;

	cMobileLeanFilter levelRoll;
	cMobileLeanFilter pitchedRoll;
	double fLevelTime = 0.0;
	double fPitchedTime = 0.0;
	if(!Expect(Calibrate(levelRoll, fLevelTime) &&
		Calibrate(pitchedRoll, fPitchedTime, 60.0f),
		"comparison filters must calibrate")) return 1;
	float fLevelLean = 0.0f;
	float fPitchedLean = 0.0f;
	for(int i = 0; i < 80; ++i)
	{
		fLevelTime += 0.02;
		fPitchedTime += 0.02;
		FeedRollPitch(levelRoll, 12.0f, 0.0f, fLevelTime, fLevelLean);
		FeedRollPitch(pitchedRoll, 12.0f, -55.0f, fPitchedTime,
			fPitchedLean);
	}
	if(!Expect(fLevelLean > 0.0f &&
		NearlyEqual(fLevelLean, fPitchedLean, 0.001f),
		"equal right roll must produce equal positive lean at any pitch")) return 1;
	for(int i = 0; i < 160; ++i)
	{
		fLevelTime += 0.02;
		FeedRollPitch(levelRoll, -18.0f, 30.0f, fLevelTime, fLevelLean);
	}
	if(!Expect(fLevelLean < -0.99f,
		"left roll must settle at negative full lean")) return 1;

	cMobileLeanFilter adjustableCenter;
	fTime = 0.0;
	if(!Expect(Calibrate(adjustableCenter, fTime),
		"adaptive-center filter must calibrate")) return 1;
	fTime += 0.02;
	FeedRollPitch(adjustableCenter, 30.0f, 0.0f, fTime, fLean);
	if(!Expect(NearlyEqual(adjustableCenter.GetNeutralAngle(),
		DegreesToRadians(12.0f), 0.001f),
		"deliberate roll past full lean must move the comfortable center"))
		return 1;
	for(int i = 0; i < 80; ++i)
	{
		fTime += 0.02;
		FeedRollPitch(adjustableCenter, 12.0f, 45.0f, fTime, fLean);
	}
	if(!Expect(std::fabs(fLean) < 0.005f,
		"returning upright relative to the adjusted center must settle neutral"))
		return 1;

	const float fBeforeOldTimestamp = fLevelLean;
	if(!Expect(levelRoll.Update(0.0f, kGravity, 0.0f,
		fLevelTime - 1.0, false, fLean) &&
		NearlyEqual(fLean, fBeforeOldTimestamp),
		"out-of-order sensor timestamps must preserve the last stable output"))
		return 1;

	cMobileLeanFilter rawAcceleration;
	fTime = 0.0;
	if(!Expect(Calibrate(rawAcceleration, fTime, 0.0f, true),
		"raw-accelerometer mode must calibrate from stable gravity")) return 1;
	fTime += 0.02;
	if(!Expect(!rawAcceleration.Update(30.0f, 0.0f, 0.0f,
		fTime, true, fLean),
		"linear acceleration magnitude spikes must be rejected")) return 1;

	rawAcceleration.Reset();
	if(!Expect(!rawAcceleration.IsCalibrated() &&
		rawAcceleration.GetFilteredLean() == 0.0f,
		"suspend/mode-change reset must clear motion calibration")) return 1;

	std::cout << "Platform-neutral mobile lean policy tests passed\n";
	return 0;
}
