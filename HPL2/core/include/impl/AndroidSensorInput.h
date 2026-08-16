/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_ANDROID_SENSOR_INPUT_H
#define HPL_ANDROID_SENSOR_INPUT_H

#include <cstdint>

namespace hpl
{
	enum eAndroidLeanSensorKind
	{
		eAndroidLeanSensorKind_None = 0,
		eAndroidLeanSensorKind_Gravity = 1,
		eAndroidLeanSensorKind_Accelerometer = 2
	};

	struct cAndroidLeanSensorSnapshot
	{
		cAndroidLeanSensorSnapshot()
			: mbAvailable(false), mbHasSample(false),
			mSensorKind(eAndroidLeanSensorKind_None),
			mlGeneration(0), mlSampleSequence(0),
			mfX(0.0f), mfY(0.0f), mfZ(0.0f),
			mfTimestampSeconds(0.0), mfSampleAgeSeconds(0.0)
		{
		}

		bool mbAvailable;
		bool mbHasSample;
		eAndroidLeanSensorKind mSensorKind;
		std::uint64_t mlGeneration;
		std::uint64_t mlSampleSequence;
		float mfX;
		float mfY;
		float mfZ;
		double mfTimestampSeconds;
		double mfSampleAgeSeconds;
	};

	void AndroidSensorInput_GetLeanSnapshot(
		cAndroidLeanSensorSnapshot& aSnapshot);
}

#endif // HPL_ANDROID_SENSOR_INPUT_H
