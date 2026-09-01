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
#include <limits>
#include <string>

namespace
{
	bool Expect(bool abCondition, const char* asMessage)
	{
		if(abCondition) return true;
		std::cerr << asMessage << '\n';
		return false;
	}

	bool CheckSanityProjectionEnvelope(float afTimeStep)
	{
		float aspect = 1.0f;
		float fov = 1.0f;
		float alpha = 0.0f;
		bool zoomingIn = true;
		for(int i = 0; i < 480; ++i)
		{
			if(zoomingIn)
			{
				alpha += afTimeStep * 3.5f;
				if(alpha >= 1.0f)
				{
					alpha = 1.0f;
					zoomingIn = false;
				}
			}
			else
			{
				alpha -= afTimeStep * 0.6f;
				if(alpha < 0.0f) alpha = 0.0f;
			}
			const float aspectGoal = 1.0f - alpha * 0.15f;
			const float fovGoal = 1.0f - alpha * 0.06f;
			const float nextAspect = LuxVitaAdvanceProjectionMultiplier(
				aspect, aspectGoal, 100.0f, afTimeStep);
			const float nextFov = LuxVitaAdvanceProjectionMultiplier(
				fov, fovGoal, 100.0f, afTimeStep);
			if(!std::isfinite(nextAspect) || nextAspect <= 0.0f ||
				!std::isfinite(nextFov) || nextFov <= 0.0f ||
				nextAspect < std::fmin(aspect, aspectGoal) ||
				nextAspect > std::fmax(aspect, aspectGoal) ||
				nextFov < std::fmin(fov, fovGoal) ||
				nextFov > std::fmax(fov, fovGoal))
			{
				return false;
			}
			aspect = nextAspect;
			fov = nextFov;
		}
		return alpha == 0.0f && aspect == 1.0f && fov == 1.0f;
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
	const cLuxVitaClockSettings clockSettings =
		LuxVitaFixedClockSettings();
	if(!Expect(clockSettings.mlArmMHz == 444 &&
		clockSettings.mlBusMHz == 222 && clockSettings.mlGpuMHz == 222 &&
		clockSettings.mlGpuXbarMHz == 166,
		"Vita must request the fixed standard maximum performance clocks"))
	{
		return 1;
	}
	if(!Expect(LuxVitaLogicUpdatesPerSecond() == 60 &&
		LuxVitaMaximumCatchUpUpdates() == 3,
		"Vita must retain 60 Hz gameplay with a bounded three-tick catch-up"))
	{
		return 1;
	}
	const float regularProjectionFade = LuxVitaAdvanceProjectionMultiplier(
		1.0f, 0.5f, 1.0f, 1.0f / 30.0f);
	if(!Expect(std::fabs(regularProjectionFade -
		(1.0f + (0.5f - 1.0f) / 30.0f)) < 0.000001f,
		"ordinary Vita projection fades must retain their authored Euler step"))
	{
		return 1;
	}
	if(!Expect(LuxVitaAdvanceProjectionMultiplier(
			1.0f, 0.85f, 100.0f, 1.0f / 30.0f) == 0.85f &&
		LuxVitaAdvanceProjectionMultiplier(
			std::numeric_limits<float>::infinity(), 0.9f, 1.0f,
			1.0f / 60.0f) == 0.9f &&
		LuxVitaAdvanceProjectionMultiplier(
			std::numeric_limits<float>::quiet_NaN(), 1.1f, 1.0f,
			1.0f / 60.0f) == 1.1f,
		"high-speed and corrupt Vita projection fades must recover monotonically"))
	{
		return 1;
	}
	if(!Expect(CheckSanityProjectionEnvelope(1.0f / 30.0f) &&
		CheckSanityProjectionEnvelope(1.0f / 60.0f),
		"the complete 30/60 Hz sanity-hit projection envelopes must stay finite and recover"))
	{
		return 1;
	}

	if(!Expect(LuxVitaTextureQualityOverride() == 2,
		"the production Vita texture-quality policy must use quarter-resolution textures"))
	{
		return 1;
	}
	if(!Expect(LuxVitaVisualDefaultsVersion() == 7 &&
		LuxVitaShouldApplyVisualDefaults(0) &&
		LuxVitaShouldApplyVisualDefaults(-1) &&
		LuxVitaShouldApplyVisualDefaults(1) &&
		LuxVitaShouldApplyVisualDefaults(2) &&
		LuxVitaShouldApplyVisualDefaults(3) &&
		LuxVitaShouldApplyVisualDefaults(4) &&
		LuxVitaShouldApplyVisualDefaults(5) &&
		LuxVitaShouldApplyVisualDefaults(6) &&
		!LuxVitaShouldApplyVisualDefaults(7),
		"the fixed Vita hardware policy must carry the current visual version")) return 1;
	if(!Expect(std::string(LuxVitaGraphicsPolicyName()) ==
			"Fixed hardware policy",
		"the Vita visual policy must advertise one measured hardware policy"))
		return 1;
	if(!Expect(!LuxVitaExposeGraphicsQualityControls() &&
		!LuxVitaExposeVSyncControl() &&
		!LuxVitaExposeFrameLimitControl() &&
		LuxVitaExposeGammaControl(),
		"Vita graphics options must expose Gamma only")) return 1;

	const cLuxVitaGraphicsSettings settings =
		LuxVitaFixedGraphicsSettings();
	if(!Expect(settings.mlScreenWidth == 960 &&
		settings.mlScreenHeight == 544 && settings.mlDisplay == 0 &&
		settings.mbFullscreen && settings.mbVSync &&
		!settings.mbAdaptiveVSync && settings.mbLimitFPS &&
		settings.mlMaxRenderFPS == 30,
		"Vita must use native fullscreen presentation and fixed 30 FPS pacing"))
	{
		return 1;
	}
	if(!Expect(settings.mlTextureQuality == 2 &&
		settings.mlTextureFilter == 1 &&
		settings.mfTextureAnisotropy == 1.0f,
		"the fixed policy must use the measured low-cost texture baseline")) return 1;
	if(!Expect(!settings.mbShadowsActive &&
		settings.mlShadowQuality == 0 &&
		settings.mlShadowResolution == 0,
		"the measured hardware policy must disable the costly spotlight-shadow path"))
		return 1;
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
		settings.mfDynamicResolutionTargetFPS == 30.0f,
		"the game config must leave scaling to the fixed GXM policy"))
	{
		return 1;
	}

	const hpl::cVitaForwardPerformanceSettings performanceRenderer =
		hpl::VitaForwardPerformanceSettings();
	if(!Expect(
		performanceRenderer.mlSceneWidth == 480 &&
		performanceRenderer.mlSceneHeight == 272 &&
		performanceRenderer.mlMaximumLights == 1 &&
		!performanceRenderer.mbNormalMaps &&
		!performanceRenderer.mbSpecularMaps &&
		!performanceRenderer.mbSpotGobos,
		"the single Vita renderer policy must retain the measured low-cost path"))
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
