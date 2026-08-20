/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_ANDROID_LEAN_INPUT_H
#define HPL_ANDROID_LEAN_INPUT_H

#include "input/MobileLeanInput.h"

namespace hpl
{
	enum eAndroidLeanOrientation
	{
		eAndroidLeanOrientation_Unknown,
		eAndroidLeanOrientation_Landscape,
		eAndroidLeanOrientation_LandscapeFlipped,
		eAndroidLeanOrientation_Portrait,
		eAndroidLeanOrientation_PortraitFlipped
	};

	// Compatibility names retain the Android low-level input API while the
	// common roll/calibration/recentering implementation is shared with Vita.
	typedef cMobileLeanSettings cAndroidLeanSettings;
	typedef cMobileLeanFilter cAndroidLeanFilter;

	inline float AndroidLeanWrapAngle(float afAngle)
	{
		return MobileLeanWrapAngle(afAngle);
	}

	inline bool AndroidLeanOrientGravity(eAndroidLeanOrientation aOrientation,
		float afDeviceX, float afDeviceY, float& afScreenX, float& afScreenY)
	{
		switch(aOrientation)
		{
		case eAndroidLeanOrientation_Landscape:
			// SDL calls this the orientation with the device's right side up.
			afScreenX = -afDeviceY;
			afScreenY = afDeviceX;
			return true;
		case eAndroidLeanOrientation_LandscapeFlipped:
			afScreenX = afDeviceY;
			afScreenY = -afDeviceX;
			return true;
		case eAndroidLeanOrientation_Portrait:
			afScreenX = afDeviceX;
			afScreenY = afDeviceY;
			return true;
		case eAndroidLeanOrientation_PortraitFlipped:
			afScreenX = -afDeviceX;
			afScreenY = -afDeviceY;
			return true;
		default:
			afScreenX = 0.0f;
			afScreenY = 0.0f;
			return false;
		}
	}
}

#endif // HPL_ANDROID_LEAN_INPUT_H
