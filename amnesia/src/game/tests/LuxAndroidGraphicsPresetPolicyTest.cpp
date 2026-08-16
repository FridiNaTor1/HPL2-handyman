/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxAndroidGraphicsPresetPolicy.h"

#include <iostream>

namespace
{
	bool Expect(bool abCondition, const char* asMessage)
	{
		if(abCondition) return true;
		std::cerr << asMessage << '\n';
		return false;
	}
}

int main()
{
	cLuxAndroidDeviceIdentity phone;
	phone.msManufacturer = " Samsung ";
	phone.msModel = "SM-S948B";
	phone.msDevice = "m3q";
	phone.msSocModel = "SM8850";
	if(!Expect(LuxAndroidGraphicsPresetForDevice(phone) ==
		eLuxAndroidGraphicsPreset_Ultra,
		"the calibrated SM-S948B must receive Ultra on first configuration"))
	{
		return 1;
	}

	phone.msModel = "regional-alias";
	if(!Expect(LuxAndroidGraphicsPresetForDevice(phone) ==
		eLuxAndroidGraphicsPreset_Ultra,
		"the Samsung m3q/SM8850 family aliases must retain the calibration"))
	{
		return 1;
	}

	cLuxAndroidDeviceIdentity unknown;
	unknown.msManufacturer = "unknown";
	unknown.msModel = "new-phone";
	unknown.msSocModel = "SM8850";
	if(!Expect(LuxAndroidGraphicsPresetForDevice(unknown) ==
		eLuxAndroidGraphicsPreset_Medium,
		"an uncalibrated manufacturer must use the safe general fallback"))
	{
		return 1;
	}

	if(!Expect(LuxAndroidGraphicsPresetFromIndex(-1) ==
		eLuxAndroidGraphicsPreset_Medium &&
		LuxAndroidGraphicsPresetFromIndex(999) ==
		eLuxAndroidGraphicsPreset_Medium,
		"invalid persisted preset values must repair to Medium"))
	{
		return 1;
	}

	const cLuxAndroidGraphicsPresetSettings low =
		LuxAndroidGraphicsPresetSettings(eLuxAndroidGraphicsPreset_Low);
	const cLuxAndroidGraphicsPresetSettings medium =
		LuxAndroidGraphicsPresetSettings(eLuxAndroidGraphicsPreset_Medium);
	const cLuxAndroidGraphicsPresetSettings high =
		LuxAndroidGraphicsPresetSettings(eLuxAndroidGraphicsPreset_High);
	const cLuxAndroidGraphicsPresetSettings ultra =
		LuxAndroidGraphicsPresetSettings(eLuxAndroidGraphicsPreset_Ultra);
	const cLuxAndroidGraphicsPresetSettings ultraPlus =
		LuxAndroidGraphicsPresetSettings(eLuxAndroidGraphicsPreset_UltraPlus);

	if(!Expect(low.mlTextureQuality == 2 && !low.mbShadowsActive &&
		!low.mbSSAOActive && low.mfDynamicResolutionMaximumScale == 0.625f,
		"Low must provide a genuinely inexpensive fallback")) return 1;
	if(!Expect(medium.mlTextureQuality == 1 && medium.mbShadowsActive &&
		medium.mfDynamicResolutionMaximumScale == 0.75f,
		"Medium must be a conservative but complete default")) return 1;
	if(!Expect(high.mlTextureQuality == 0 && high.mlShadowQuality == 1 &&
		high.mfTextureAnisotropy == 8.0f,
		"High must improve material and shadow quality coherently")) return 1;
	if(!Expect(ultra.mlShadowQuality == 2 &&
		ultra.mfTextureAnisotropy == 16.0f &&
		ultra.mbDynamicResolutionEnabled && ultra.mfRenderScale == 0.75f &&
		ultra.mlSSAOSamples == 8 && ultra.mlSSAOResolution == 0 &&
		!ultra.mbParallaxEnabled && !ultra.mbEdgeSmooth,
		"Ultra must retain the calibrated performance-balanced phone path"))
	{
		return 1;
	}
	if(!Expect(ultraPlus.mlTextureQuality == 0 &&
		ultraPlus.mlTextureFilter == 2 &&
		ultraPlus.mfTextureAnisotropy == 16.0f &&
		ultraPlus.mbShadowsActive && ultraPlus.mlShadowQuality == 2 &&
		ultraPlus.mlShadowResolution == 2 &&
		ultraPlus.mbWorldReflection && ultraPlus.mbRefraction &&
		ultraPlus.mbParallaxEnabled && ultraPlus.mlParallaxQuality == 2 &&
		ultraPlus.mbEdgeSmooth && ultraPlus.mbSSAOActive &&
		ultraPlus.mlSSAOSamples == 32 && ultraPlus.mlSSAOResolution == 1 &&
		ultraPlus.mbPostEffectBloom && ultraPlus.mbPostEffectImageTrail &&
		ultraPlus.mbPostEffectSepia && ultraPlus.mbPostEffectRadialBlur &&
		ultraPlus.mbPostEffectInsanity &&
		ultraPlus.mfPostEffectImageTrailAmountScale == 1.0f &&
		!ultraPlus.mbDynamicResolutionEnabled &&
		ultraPlus.mfRenderScale == 1.0f &&
		ultraPlus.mfDynamicResolutionMinimumScale == 1.0f &&
		ultraPlus.mfDynamicResolutionMaximumScale == 1.0f,
		"Ultra+ must put every exposed graphics option at its literal maximum"))
	{
		return 1;
	}

	std::cout << "Android graphics-preset policy tests passed\n";
	return 0;
}
