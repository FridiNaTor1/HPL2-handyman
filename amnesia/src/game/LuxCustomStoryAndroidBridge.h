/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_CUSTOM_STORY_ANDROID_BRIDGE_H
#define LUX_CUSTOM_STORY_ANDROID_BRIDGE_H

#include <cstdint>
#include <string>

enum eLuxCustomStoryAndroidPickerStatus
{
	eLuxCustomStoryAndroidPickerStatus_None = 0,
	eLuxCustomStoryAndroidPickerStatus_Selected = 1,
	eLuxCustomStoryAndroidPickerStatus_Cancelled = 2,
	eLuxCustomStoryAndroidPickerStatus_Error = 3
};

struct cLuxCustomStoryAndroidPickerSnapshot
{
	cLuxCustomStoryAndroidPickerSnapshot()
		: mlSequence(0),
		mStatus(eLuxCustomStoryAndroidPickerStatus_None)
	{
	}

	std::uint64_t mlSequence;
	eLuxCustomStoryAndroidPickerStatus mStatus;
	std::string msArchivePath;
	std::string msDisplayName;
	std::string msMessage;
};

bool LuxCustomStoryAndroid_RequestArchivePicker(std::string& asError);
void LuxCustomStoryAndroid_GetPickerSnapshot(
	cLuxCustomStoryAndroidPickerSnapshot& aSnapshot);

#endif // LUX_CUSTOM_STORY_ANDROID_BRIDGE_H
