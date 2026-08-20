/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_GRAPHICS_POLICY_H
#define LUX_VITA_GRAPHICS_POLICY_H

// Keep this policy independent of engine and VitaSDK headers.  The values are
// the persistent integer representations used by main_settings.cfg.
struct cLuxVitaGraphicsSettings
{
	cLuxVitaGraphicsSettings()
		: mlTextureQuality(1), mlTextureFilter(1),
		mfTextureAnisotropy(2.0f), mbShadowsActive(false),
		mlShadowQuality(0), mlShadowResolution(1),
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
	}

	int mlTextureQuality; // 0 full resolution, 1 half resolution.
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
	// Version 2 makes the first forward-renderer migration fail safe.  Its
	// single-target direct-to-display path cannot yet provide the source texture
	// required by HPL2's deferred post-effect chain, and it deliberately omits
	// shadow/refraction passes.  Bumping the marker also repairs configs created
	// by an earlier diagnostic preview without repeatedly overriding later user
	// changes.
	return 2;
}

inline bool LuxVitaShouldApplyVisualDefaults(int alPersistedVersion)
{
	return alPersistedVersion < LuxVitaVisualDefaultsVersion();
}

inline const char* LuxVitaGraphicsPresetName()
{
	return "Medium";
}

inline cLuxVitaGraphicsSettings LuxVitaMediumGraphicsSettings()
{
	return cLuxVitaGraphicsSettings();
}

#endif // LUX_VITA_GRAPHICS_POLICY_H
