/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxCustomStoryAndroidBridge.h"

#include <mutex>

#ifdef __ANDROID__
#include <jni.h>
#include <SDL_system.h>
#endif

namespace
{
	struct cPickerExchange
	{
		cPickerExchange()
			: mlSequence(0),
			mStatus(eLuxCustomStoryAndroidPickerStatus_None)
		{
		}

		std::mutex mMutex;
		std::uint64_t mlSequence;
		eLuxCustomStoryAndroidPickerStatus mStatus;
		std::string msArchivePath;
		std::string msDisplayName;
		std::string msMessage;
	};

	cPickerExchange gPickerExchange;

#ifdef __ANDROID__
	std::string FromJString(JNIEnv* apEnv, jstring asText)
	{
		if(asText == NULL) return std::string();
		const char* pText = apEnv->GetStringUTFChars(asText, NULL);
		if(pText == NULL) return std::string();
		const std::string result(pText);
		apEnv->ReleaseStringUTFChars(asText, pText);
		return result;
	}
#endif
}

bool LuxCustomStoryAndroid_RequestArchivePicker(std::string& asError)
{
	asError.clear();
#ifdef __ANDROID__
	JNIEnv* pEnv = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
		jobject activity = static_cast<jobject>(SDL_AndroidGetActivity());
	if(pEnv == NULL || activity == NULL)
	{
		asError = "Android's document picker is not available.";
		return false;
	}

	jclass activityClass = pEnv->GetObjectClass(activity);
	if(activityClass == NULL)
	{
		pEnv->DeleteLocalRef(activity);
		asError = "Could not access the Android game activity.";
		return false;
	}

	jmethodID requestMethod = pEnv->GetMethodID(activityClass,
		"requestCustomStoryArchiveImport", "()V");
	if(requestMethod == NULL)
	{
		pEnv->ExceptionClear();
		pEnv->DeleteLocalRef(activityClass);
		pEnv->DeleteLocalRef(activity);
		asError = "This build does not provide the Custom Story picker.";
		return false;
	}

	pEnv->CallVoidMethod(activity, requestMethod);
	const bool hadException = pEnv->ExceptionCheck() == JNI_TRUE;
	if(hadException) pEnv->ExceptionClear();
	pEnv->DeleteLocalRef(activityClass);
	pEnv->DeleteLocalRef(activity);
	if(hadException)
	{
		asError = "Android could not open the document picker.";
		return false;
	}
	return true;
#else
	asError = "Android's document picker is unavailable on this platform.";
	return false;
#endif
}

void LuxCustomStoryAndroid_GetPickerSnapshot(
	cLuxCustomStoryAndroidPickerSnapshot& aSnapshot)
{
	std::lock_guard<std::mutex> lock(gPickerExchange.mMutex);
	aSnapshot.mlSequence = gPickerExchange.mlSequence;
	aSnapshot.mStatus = gPickerExchange.mStatus;
	aSnapshot.msArchivePath = gPickerExchange.msArchivePath;
	aSnapshot.msDisplayName = gPickerExchange.msDisplayName;
	aSnapshot.msMessage = gPickerExchange.msMessage;
}

#ifdef __ANDROID__
extern "C"
{
	JNIEXPORT void JNICALL
	Java_com_frictionalgames_amnesia_AmnesiaActivity_nativeOnCustomStoryArchiveResult(
		JNIEnv* apEnv, jclass, jint alStatus, jstring asArchivePath,
		jstring asDisplayName, jstring asMessage)
	{
		std::lock_guard<std::mutex> lock(gPickerExchange.mMutex);
		switch(alStatus)
		{
		case eLuxCustomStoryAndroidPickerStatus_Selected:
			gPickerExchange.mStatus =
				eLuxCustomStoryAndroidPickerStatus_Selected;
			break;
		case eLuxCustomStoryAndroidPickerStatus_Cancelled:
			gPickerExchange.mStatus =
				eLuxCustomStoryAndroidPickerStatus_Cancelled;
			break;
		default:
			gPickerExchange.mStatus =
				eLuxCustomStoryAndroidPickerStatus_Error;
			break;
		}
		gPickerExchange.msArchivePath = FromJString(apEnv, asArchivePath);
		gPickerExchange.msDisplayName = FromJString(apEnv, asDisplayName);
		gPickerExchange.msMessage = FromJString(apEnv, asMessage);
		++gPickerExchange.mlSequence;
	}
}
#endif
