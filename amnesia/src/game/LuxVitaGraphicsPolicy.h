/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_GRAPHICS_POLICY_H
#define LUX_VITA_GRAPHICS_POLICY_H

#include "graphics/VitaForwardPerformancePolicy.h"

#include <cmath>

#ifndef HPL2_VITA_TEXTURE_QUALITY_OVERRIDE
#define HPL2_VITA_TEXTURE_QUALITY_OVERRIDE -1
#endif

static_assert(HPL2_VITA_TEXTURE_QUALITY_OVERRIDE >= -1 &&
	HPL2_VITA_TEXTURE_QUALITY_OVERRIDE <= 2,
	"the Vita texture-quality diagnostic override must be -1, 0, 1 or 2");

inline int LuxVitaTextureQualityOverride()
{
	if(HPL2_VITA_TEXTURE_QUALITY_OVERRIDE >= 0)
		return HPL2_VITA_TEXTURE_QUALITY_OVERRIDE;
	return 2;
}

// Keep this policy independent of engine and VitaSDK headers.  The values are
// the persistent integer representations used by main_settings.cfg.
struct cLuxVitaGraphicsSettings
{
	cLuxVitaGraphicsSettings()
		: mlScreenWidth(960), mlScreenHeight(544), mlDisplay(0),
		mbFullscreen(true), mbVSync(true), mbAdaptiveVSync(false),
		mbLimitFPS(true), mlMaxRenderFPS(60),
		mlTextureQuality(LuxVitaTextureQualityOverride()),
		mlTextureFilter(1), mfTextureAnisotropy(1.0f),
		mbShadowsActive(false), mlShadowQuality(0), mlShadowResolution(0),
		mbWorldReflection(false), mbRefraction(false),
		mbParallaxEnabled(false), mlParallaxQuality(0),
		mbEdgeSmooth(false), mbSSAOActive(false), mlSSAOSamples(4),
		mlSSAOResolution(0), mbPostEffectBloom(false),
		mbPostEffectImageTrail(false), mbPostEffectSepia(false),
		mbPostEffectRadialBlur(false), mbPostEffectInsanity(false),
		mfPostEffectImageTrailAmountScale(0.5f),
		mbOcclusionTestLights(false), mlGBufferType(0),
		mlNumGBufferTextures(3), mbDynamicResolutionEnabled(false),
		mfRenderScale(1.0f), mfDynamicResolutionMinimumScale(1.0f),
		mfDynamicResolutionMaximumScale(1.0f),
		mfDynamicResolutionTargetFPS(60.0f)
	{
		const hpl::cVitaForwardPerformanceSettings rendererSettings =
			hpl::VitaForwardPerformanceSettings();
		mlMaxRenderFPS = rendererSettings.mlTargetRenderFPS;
		mfDynamicResolutionTargetFPS =
			static_cast<float>(rendererSettings.mlTargetRenderFPS);
		mbShadowsActive = rendererSettings.mbSpotShadows;
	}

	int mlScreenWidth;
	int mlScreenHeight;
	int mlDisplay;
	bool mbFullscreen;
	bool mbVSync;
	bool mbAdaptiveVSync;
	bool mbLimitFPS;
	int mlMaxRenderFPS;

	int mlTextureQuality; // 0 full, 1 half, 2 quarter resolution.
	int mlTextureFilter; // 0 nearest, 1 bilinear, 2 trilinear.
	float mfTextureAnisotropy;

	bool mbShadowsActive;
	int mlShadowQuality; // 0 low, 1 medium, 2 high.
	int mlShadowResolution; // 0 low, 1 medium, 2 high.
	bool mbWorldReflection;
	bool mbRefraction;
	bool mbParallaxEnabled;
	int mlParallaxQuality;
	bool mbEdgeSmooth;

	bool mbSSAOActive;
	int mlSSAOSamples;
	int mlSSAOResolution;

	bool mbPostEffectBloom;
	bool mbPostEffectImageTrail;
	bool mbPostEffectSepia;
	bool mbPostEffectRadialBlur;
	bool mbPostEffectInsanity;
	float mfPostEffectImageTrailAmountScale;

	bool mbOcclusionTestLights;
	int mlGBufferType; // 0 is the memory-saving 32-bit G-buffer.
	int mlNumGBufferTextures;

	bool mbDynamicResolutionEnabled;
	float mfRenderScale;
	float mfDynamicResolutionMinimumScale;
	float mfDynamicResolutionMaximumScale;
	float mfDynamicResolutionTargetFPS;
};

inline int LuxVitaVisualDefaultsVersion()
{
	// Version 6 moves 3D resolution, native bloom and material cost into the GXM
	// renderer policy.
	// The fixed policy is reapplied at every Vita launch, so legacy selectable
	// profile values cannot restore a configuration that performed poorly on
	// measured hardware.
	return 6;
}

inline bool LuxVitaShouldApplyVisualDefaults(int alPersistedVersion)
{
	return alPersistedVersion < LuxVitaVisualDefaultsVersion();
}

inline const char* LuxVitaGraphicsPolicyName()
{
	return "Fixed hardware policy";
}

inline bool LuxVitaExposeGraphicsQualityControls()
{
	return false;
}

inline bool LuxVitaExposeVSyncControl()
{
	return false;
}

inline bool LuxVitaExposeFrameLimitControl()
{
	return false;
}

inline bool LuxVitaExposeGammaControl()
{
	return true;
}

// SDL cannot apply a hardware gamma ramp on Vita. The forward renderer applies
// one final scene composite transfer (or the same per-object transfer in its
// direct fallback), while GUI images are submitted afterward through the fixed
// GUI path. Use the same transfer for the two dark reference patches in
// menu_gamma.tga so the calibration image remains meaningful.
inline float LuxVitaGammaPreviewLuminance(unsigned int alSourceLevel,
	float afGamma)
{
	const float fSource = alSourceLevel >= 255
		? 1.0f
		: static_cast<float>(alSourceLevel) / 255.0f;
	const float fSafeGamma = afGamma > 0.01f ? afGamma : 0.01f;
	return static_cast<float>(std::pow(fSource, 1.0f / fSafeGamma));
}

inline cLuxVitaGraphicsSettings LuxVitaFixedGraphicsSettings()
{
	return cLuxVitaGraphicsSettings();
}

#endif // LUX_VITA_GRAPHICS_POLICY_H
