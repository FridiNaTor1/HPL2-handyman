/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxVitaAudioPolicy.h"
#include "LuxVitaGraphicsPolicy.h"
#include "LuxVitaMemoryPolicy.h"
#include "LuxMapPathPolicy.h"

#include <cmath>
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
	if(!Expect(
		LuxComposeMapPath("maps/main/ch01/", "01_old_archives.map") ==
			"maps/main/ch01/01_old_archives.map" &&
		LuxComposeMapPath("maps/main/ch01/",
			"maps/main/ch01/01_old_archives.map") ==
			"maps/main/ch01/01_old_archives.map" &&
		LuxComposeMapPath("maps\\main\\ch01\\",
			"maps/main/ch01/01_old_archives.map") ==
			"maps/main/ch01/01_old_archives.map" &&
		LuxComposeMapPath("maps/main/ch01/",
			"maps/main/ch010/duplicate.map") ==
			"maps/main/ch01/maps/main/ch010/duplicate.map",
		"map loading must qualify bare names exactly once and keep path-component boundaries"))
	{
		return 1;
	}
	if(!Expect(LuxVitaNewlibHeapSizeBytes() == 192u * 1024u * 1024u,
		"Vita must reserve the bounded extended-memory newlib heap"))
	{
		return 1;
	}

	const cLuxVitaAudioSettings audioSettings =
		LuxVitaFixedAudioSettings();
	if(!Expect(audioSettings.mlStreamBufferCount == 2 &&
		audioSettings.mlStreamBufferSize == 64 * 1024 &&
		audioSettings.mbScriptSoundPreloadEnabled == false,
		"Vita streaming audio must use the bounded two-buffer policy"))
	{
		return 1;
	}

	if(!Expect(LuxVitaTextureQualityOverride() == 1,
		"the production Vita texture-quality default must remain half-resolution"))
	{
		return 1;
	}
	if(!Expect(LuxVitaVisualDefaultsVersion() == 5 &&
		LuxVitaShouldApplyVisualDefaults(0) &&
		LuxVitaShouldApplyVisualDefaults(-1) &&
		LuxVitaShouldApplyVisualDefaults(1) &&
		LuxVitaShouldApplyVisualDefaults(2) &&
		LuxVitaShouldApplyVisualDefaults(3) &&
		LuxVitaShouldApplyVisualDefaults(4) &&
		!LuxVitaShouldApplyVisualDefaults(5),
		"Vita fixed-policy profiles must carry the current version")) return 1;
	if(!Expect(std::string(LuxVitaGraphicsPolicyName()) == "Fixed",
		"the Vita visual policy must not advertise a user preset")) return 1;
	if(!Expect(!LuxVitaExposeGraphicsQualityControls() &&
		!LuxVitaExposeVSyncControl() &&
		!LuxVitaExposeFrameLimitControl() &&
		LuxVitaExposeGammaControl(),
		"Vita options must expose Gamma but no hardware-tuned controls")) return 1;

	const cLuxVitaGraphicsSettings settings =
		LuxVitaFixedGraphicsSettings();
	if(!Expect(settings.mlScreenWidth == 960 &&
		settings.mlScreenHeight == 544 && settings.mlDisplay == 0 &&
		settings.mbFullscreen && settings.mbVSync &&
		!settings.mbAdaptiveVSync && settings.mbLimitFPS,
		"Vita must use native fullscreen presentation and fixed 60 FPS pacing"))
	{
		return 1;
	}
	if(!Expect(settings.mlTextureQuality == 1 &&
		settings.mlTextureFilter == 1 &&
		settings.mfTextureAnisotropy == 2.0f,
		"the fixed policy must use the memory-aware texture baseline")) return 1;
	if(!Expect(settings.mbShadowsActive &&
		settings.mlShadowQuality == 0 &&
		settings.mlShadowResolution == 1,
		"the Vita policy must enable its bounded spotlight-shadow path")) return 1;
	if(!Expect(!settings.mbWorldReflection && !settings.mbRefraction &&
		!settings.mbParallaxEnabled && settings.mlParallaxQuality == 0 &&
		!settings.mbEdgeSmooth,
		"the fixed policy must disable unsupported or expensive surface paths")) return 1;
	if(!Expect(!settings.mbSSAOActive && settings.mlSSAOSamples == 4 &&
		settings.mlSSAOResolution == 0,
		"the fixed policy must keep SSAO disabled with safe dormant values")) return 1;
	if(!Expect(!settings.mbPostEffectBloom &&
		!settings.mbPostEffectImageTrail && !settings.mbPostEffectSepia &&
		!settings.mbPostEffectRadialBlur && !settings.mbPostEffectInsanity &&
		settings.mfPostEffectImageTrailAmountScale == 0.5f,
		"renderer-owned Vita bloom must keep the deferred post chain disabled"))
	{
		return 1;
	}
	if(!Expect(!settings.mbOcclusionTestLights &&
		settings.mlGBufferType == 0 && settings.mlNumGBufferTextures == 3,
		"the fixed policy must use the compact stable renderer configuration"))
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

	const float fLeftNeutral = LuxVitaGammaPreviewLuminance(6, 1.0f);
	const float fRightNeutral = LuxVitaGammaPreviewLuminance(2, 1.0f);
	const float fLeftBright = LuxVitaGammaPreviewLuminance(6, 1.6f);
	const float fRightBright = LuxVitaGammaPreviewLuminance(2, 1.6f);
	const float fBlackBright = LuxVitaGammaPreviewLuminance(0, 2.0f);
	if(!Expect(std::fabs(fLeftNeutral - (6.0f / 255.0f)) < 0.00001f &&
		std::fabs(fRightNeutral - (2.0f / 255.0f)) < 0.00001f &&
		fLeftBright > fLeftNeutral && fRightBright > fRightNeutral &&
		fLeftBright <= 1.0f && fRightBright <= 1.0f &&
		fBlackBright == 0.0f,
		"the Vita gamma reference patches must follow the renderer transfer"))
	{
		return 1;
	}

	std::cout << "Vita graphics policy tests passed\n";
	return 0;
}
