/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "impl/AndroidSensorInput.h"

#include <chrono>
#include <jni.h>
#include <mutex>

namespace
{
	struct cLeanSensorExchange
	{
		cLeanSensorExchange()
			: mbAvailable(false), mbHasSample(false),
			mSensorKind(hpl::eAndroidLeanSensorKind_None),
			mlGeneration(0), mlSampleSequence(0),
			mfX(0.0f), mfY(0.0f), mfZ(0.0f),
			mfTimestampSeconds(0.0)
		{
		}

		std::mutex mMutex;
		bool mbAvailable;
		bool mbHasSample;
		hpl::eAndroidLeanSensorKind mSensorKind;
		std::uint64_t mlGeneration;
		std::uint64_t mlSampleSequence;
		float mfX;
		float mfY;
		float mfZ;
		double mfTimestampSeconds;
		std::chrono::steady_clock::time_point mReceivedAt;
	};

	cLeanSensorExchange gLeanSensorExchange;

	hpl::eAndroidLeanSensorKind ToSensorKind(jint alKind)
	{
		switch(alKind)
		{
		case hpl::eAndroidLeanSensorKind_Gravity:
			return hpl::eAndroidLeanSensorKind_Gravity;
		case hpl::eAndroidLeanSensorKind_Accelerometer:
			return hpl::eAndroidLeanSensorKind_Accelerometer;
		default:
			return hpl::eAndroidLeanSensorKind_None;
		}
	}
}

namespace hpl
{
	void AndroidSensorInput_GetLeanSnapshot(
		cAndroidLeanSensorSnapshot& aSnapshot)
	{
		const std::chrono::steady_clock::time_point now =
			std::chrono::steady_clock::now();
		std::lock_guard<std::mutex> lock(gLeanSensorExchange.mMutex);
		aSnapshot.mbAvailable = gLeanSensorExchange.mbAvailable;
		aSnapshot.mbHasSample = gLeanSensorExchange.mbHasSample;
		aSnapshot.mSensorKind = gLeanSensorExchange.mSensorKind;
		aSnapshot.mlGeneration = gLeanSensorExchange.mlGeneration;
		aSnapshot.mlSampleSequence = gLeanSensorExchange.mlSampleSequence;
		aSnapshot.mfX = gLeanSensorExchange.mfX;
		aSnapshot.mfY = gLeanSensorExchange.mfY;
		aSnapshot.mfZ = gLeanSensorExchange.mfZ;
		aSnapshot.mfTimestampSeconds =
			gLeanSensorExchange.mfTimestampSeconds;
		aSnapshot.mfSampleAgeSeconds = gLeanSensorExchange.mbHasSample ?
			std::chrono::duration<double>(
				now - gLeanSensorExchange.mReceivedAt).count() : 0.0;
	}
}

extern "C"
{
	JNIEXPORT void JNICALL
	Java_com_frictionalgames_amnesia_AmnesiaActivity_nativeSetLeanSensorKind(
		JNIEnv*, jclass, jint alKind)
	{
		const hpl::eAndroidLeanSensorKind sensorKind = ToSensorKind(alKind);
		std::lock_guard<std::mutex> lock(gLeanSensorExchange.mMutex);
		gLeanSensorExchange.mSensorKind = sensorKind;
		gLeanSensorExchange.mbAvailable =
			sensorKind != hpl::eAndroidLeanSensorKind_None;
		gLeanSensorExchange.mbHasSample = false;
		gLeanSensorExchange.mfX = 0.0f;
		gLeanSensorExchange.mfY = 0.0f;
		gLeanSensorExchange.mfZ = 0.0f;
		gLeanSensorExchange.mfTimestampSeconds = 0.0;
		++gLeanSensorExchange.mlGeneration;
	}

	JNIEXPORT void JNICALL
	Java_com_frictionalgames_amnesia_AmnesiaActivity_nativeOnLeanSensorSample(
		JNIEnv*, jclass, jfloat afX, jfloat afY, jfloat afZ,
		jlong alTimestampNanoseconds)
	{
		std::lock_guard<std::mutex> lock(gLeanSensorExchange.mMutex);
		if(!gLeanSensorExchange.mbAvailable) return;

		gLeanSensorExchange.mfX = afX;
		gLeanSensorExchange.mfY = afY;
		gLeanSensorExchange.mfZ = afZ;
		gLeanSensorExchange.mfTimestampSeconds =
			static_cast<double>(alTimestampNanoseconds) * 0.000000001;
		gLeanSensorExchange.mReceivedAt = std::chrono::steady_clock::now();
		gLeanSensorExchange.mbHasSample = true;
		++gLeanSensorExchange.mlSampleSequence;
	}
}
