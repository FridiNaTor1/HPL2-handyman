/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxVitaGraphicsPolicy.h"

#include <iostream>
#include <string>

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
	if(!Expect(LuxVitaVisualDefaultsVersion() == 2 &&
		LuxVitaShouldApplyVisualDefaults(0) &&
		LuxVitaShouldApplyVisualDefaults(-1) &&
		LuxVitaShouldApplyVisualDefaults(1) &&
		!LuxVitaShouldApplyVisualDefaults(2),
		"Vita Medium defaults must be a one-time versioned migration")) return 1;
	if(!Expect(std::string(LuxVitaGraphicsPresetName()) == "Medium",
		"the initial Vita visual preset must be Medium")) return 1;

	const cLuxVitaGraphicsSettings settings =
		LuxVitaMediumGraphicsSettings();
	if(!Expect(settings.mlTextureQuality == 1 &&
		settings.mlTextureFilter == 1 &&
		settings.mfTextureAnisotropy == 2.0f,
		"Medium must use the memory-aware texture baseline")) return 1;
	if(!Expect(!settings.mbShadowsActive &&
		settings.mlShadowQuality == 0 &&
		settings.mlShadowResolution == 1,
		"the first Vita forward path must keep shadow work disabled")) return 1;
	if(!Expect(!settings.mbWorldReflection && !settings.mbRefraction &&
		!settings.mbParallaxEnabled && settings.mlParallaxQuality == 0 &&
		!settings.mbEdgeSmooth,
		"Medium must disable unsupported or expensive surface paths")) return 1;
	if(!Expect(!settings.mbSSAOActive && settings.mlSSAOSamples == 4 &&
		settings.mlSSAOResolution == 0,
		"Medium must keep SSAO disabled with safe dormant values")) return 1;
	if(!Expect(!settings.mbPostEffectBloom &&
		!settings.mbPostEffectImageTrail && !settings.mbPostEffectSepia &&
		!settings.mbPostEffectRadialBlur && !settings.mbPostEffectInsanity &&
		settings.mfPostEffectImageTrailAmountScale == 0.5f,
		"direct-to-display Vita rendering must disable the deferred post chain"))
	{
		return 1;
	}
	if(!Expect(!settings.mbOcclusionTestLights &&
		settings.mlGBufferType == 0 && settings.mlNumGBufferTextures == 3,
		"Medium must use the compact stable deferred-renderer configuration"))
	{
		return 1;
	}
	if(!Expect(!settings.mbDynamicResolutionEnabled &&
		settings.mfRenderScale == 1.0f &&
		settings.mfDynamicResolutionMinimumScale == 1.0f &&
		settings.mfDynamicResolutionMaximumScale == 1.0f &&
		settings.mfDynamicResolutionTargetFPS == 60.0f,
		"Vita must stay native-resolution and retain the 60 FPS acceptance target"))
	{
		return 1;
	}

	std::cout << "Vita graphics policy tests passed\n";
	return 0;
}
