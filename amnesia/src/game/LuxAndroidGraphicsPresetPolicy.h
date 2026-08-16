/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_ANDROID_GRAPHICS_PRESET_POLICY_H
#define LUX_ANDROID_GRAPHICS_PRESET_POLICY_H

#include <cctype>
#include <string>

enum eLuxAndroidGraphicsPreset
{
	eLuxAndroidGraphicsPreset_Low = 0,
	eLuxAndroidGraphicsPreset_Medium,
	eLuxAndroidGraphicsPreset_High,
	eLuxAndroidGraphicsPreset_Ultra,
	eLuxAndroidGraphicsPreset_UltraPlus,
	eLuxAndroidGraphicsPreset_Count
};

struct cLuxAndroidDeviceIdentity
{
	std::string msManufacturer;
	std::string msModel;
	std::string msDevice;
	std::string msSocModel;
};

// Values intentionally use the persistent config representation rather than
// engine enums so this policy stays platform-independent and easy to test.
struct cLuxAndroidGraphicsPresetSettings
{
	cLuxAndroidGraphicsPresetSettings()
		: mlTextureQuality(1), mlTextureFilter(1), mfTextureAnisotropy(2.0f),
		mbShadowsActive(true), mlShadowQuality(0), mlShadowResolution(1),
		mbWorldReflection(false), mbRefraction(true),
		mbParallaxEnabled(false), mlParallaxQuality(0),
		mbEdgeSmooth(false), mbSSAOActive(true), mlSSAOSamples(4),
		mlSSAOResolution(0), mbPostEffectBloom(true),
		mbPostEffectImageTrail(true), mbPostEffectSepia(true),
		mbPostEffectRadialBlur(true), mbPostEffectInsanity(true),
		mfPostEffectImageTrailAmountScale(0.5f),
		mbDynamicResolutionEnabled(true), mfRenderScale(0.625f),
		mfDynamicResolutionMinimumScale(0.5f),
		mfDynamicResolutionMaximumScale(0.75f),
		mfDynamicResolutionTargetFPS(60.0f)
	{
	}

	int mlTextureQuality; // 0 is full-resolution; 2 is the lowest level.
	int mlTextureFilter; // 0 nearest, 1 bilinear, 2 trilinear.
	float mfTextureAnisotropy;

	bool mbShadowsActive;
	int mlShadowQuality;
	int mlShadowResolution;
	bool mbWorldReflection;
	bool mbRefraction;
	bool mbParallaxEnabled;
	int mlParallaxQuality;
	bool mbEdgeSmooth;

	bool mbSSAOActive;
	int mlSSAOSamples;
	int mlSSAOResolution; // 0 half-resolution, 1 full-resolution.

	bool mbPostEffectBloom;
	bool mbPostEffectImageTrail;
	bool mbPostEffectSepia;
	bool mbPostEffectRadialBlur;
	bool mbPostEffectInsanity;
	float mfPostEffectImageTrailAmountScale;

	bool mbDynamicResolutionEnabled;
	float mfRenderScale;
	float mfDynamicResolutionMinimumScale;
	float mfDynamicResolutionMaximumScale;
	float mfDynamicResolutionTargetFPS;
};

inline eLuxAndroidGraphicsPreset LuxAndroidGraphicsPresetFromIndex(int alIndex)
{
	if(alIndex < eLuxAndroidGraphicsPreset_Low ||
		alIndex >= eLuxAndroidGraphicsPreset_Count)
	{
		return eLuxAndroidGraphicsPreset_Medium;
	}
	return static_cast<eLuxAndroidGraphicsPreset>(alIndex);
}

inline const char* LuxAndroidGraphicsPresetName(
	eLuxAndroidGraphicsPreset aPreset)
{
	switch(aPreset)
	{
	case eLuxAndroidGraphicsPreset_Low: return "Low";
	case eLuxAndroidGraphicsPreset_Medium: return "Medium";
	case eLuxAndroidGraphicsPreset_High: return "High";
	case eLuxAndroidGraphicsPreset_Ultra: return "Ultra";
	case eLuxAndroidGraphicsPreset_UltraPlus: return "Ultra+";
	default: return "Medium";
	}
}

inline std::string LuxAndroidGraphicsPresetNormalizeIdentity(
	const std::string& asText)
{
	std::string sResult;
	sResult.reserve(asText.size());
	for(std::string::const_iterator it = asText.begin(); it != asText.end(); ++it)
	{
		const unsigned char c = static_cast<unsigned char>(*it);
		if(std::isspace(c)) continue;
		sResult.push_back(static_cast<char>(std::tolower(c)));
	}
	return sResult;
}

inline eLuxAndroidGraphicsPreset LuxAndroidGraphicsPresetForDevice(
	const cLuxAndroidDeviceIdentity& aIdentity)
{
	const std::string sManufacturer =
		LuxAndroidGraphicsPresetNormalizeIdentity(aIdentity.msManufacturer);
	const std::string sModel =
		LuxAndroidGraphicsPresetNormalizeIdentity(aIdentity.msModel);
	const std::string sDevice =
		LuxAndroidGraphicsPresetNormalizeIdentity(aIdentity.msDevice);
	const std::string sSoc =
		LuxAndroidGraphicsPresetNormalizeIdentity(aIdentity.msSocModel);

	// Samsung's SM-S948B / m3q family is the first calibrated target. Keep the
	// SoC alias as a guarded fallback for regional firmware that reports a
	// different public model string.
	if(sManufacturer == "samsung" &&
		(sModel == "sm-s948b" || sDevice == "m3q" || sSoc == "sm8850"))
	{
		return eLuxAndroidGraphicsPreset_Ultra;
	}

	// Unknown devices start conservatively. This is only used once; the user's
	// selection is persisted and is never re-detected on later launches.
	return eLuxAndroidGraphicsPreset_Medium;
}

inline cLuxAndroidGraphicsPresetSettings LuxAndroidGraphicsPresetSettings(
	eLuxAndroidGraphicsPreset aPreset)
{
	cLuxAndroidGraphicsPresetSettings settings;

	switch(aPreset)
	{
	case eLuxAndroidGraphicsPreset_Low:
		settings.mlTextureQuality = 2;
		settings.mlTextureFilter = 0;
		settings.mfTextureAnisotropy = 1.0f;
		settings.mbShadowsActive = false;
		settings.mlShadowQuality = 0;
		settings.mlShadowResolution = 0;
		settings.mbWorldReflection = false;
		settings.mbRefraction = false;
		settings.mbParallaxEnabled = false;
		settings.mlParallaxQuality = 0;
		settings.mbEdgeSmooth = false;
		settings.mbSSAOActive = false;
		settings.mlSSAOSamples = 4;
		settings.mlSSAOResolution = 0;
		settings.mbPostEffectBloom = false;
		settings.mbPostEffectImageTrail = false;
		settings.mbPostEffectSepia = false;
		settings.mbPostEffectRadialBlur = false;
		settings.mbPostEffectInsanity = false;
		settings.mfPostEffectImageTrailAmountScale = 0.25f;
		settings.mbDynamicResolutionEnabled = true;
		settings.mfRenderScale = 0.5f;
		settings.mfDynamicResolutionMinimumScale = 0.5f;
		settings.mfDynamicResolutionMaximumScale = 0.625f;
		break;

	case eLuxAndroidGraphicsPreset_Medium:
		// The constructor is the safe general-device baseline.
		break;

	case eLuxAndroidGraphicsPreset_High:
		settings.mlTextureQuality = 0;
		settings.mlTextureFilter = 2;
		settings.mfTextureAnisotropy = 8.0f;
		settings.mbShadowsActive = true;
		settings.mlShadowQuality = 1;
		settings.mlShadowResolution = 2;
		settings.mbWorldReflection = true;
		settings.mbRefraction = true;
		settings.mbParallaxEnabled = false;
		settings.mlParallaxQuality = 0;
		settings.mbEdgeSmooth = false;
		settings.mbSSAOActive = true;
		settings.mlSSAOSamples = 8;
		settings.mlSSAOResolution = 0;
		settings.mbDynamicResolutionEnabled = true;
		settings.mfRenderScale = 0.7f;
		settings.mfDynamicResolutionMinimumScale = 0.5f;
		settings.mfDynamicResolutionMaximumScale = 0.875f;
		break;

	case eLuxAndroidGraphicsPreset_Ultra:
		// Calibrated for the SM-S948B: maximum material/shadow quality while
		// retaining the proven half-resolution SSAO and adaptive render scale.
		settings.mlTextureQuality = 0;
		settings.mlTextureFilter = 2;
		settings.mfTextureAnisotropy = 16.0f;
		settings.mbShadowsActive = true;
		settings.mlShadowQuality = 2;
		settings.mlShadowResolution = 2;
		settings.mbWorldReflection = true;
		settings.mbRefraction = true;
		settings.mbParallaxEnabled = false;
		settings.mlParallaxQuality = 0;
		settings.mbEdgeSmooth = false;
		settings.mbSSAOActive = true;
		settings.mlSSAOSamples = 8;
		settings.mlSSAOResolution = 0;
		settings.mbDynamicResolutionEnabled = true;
		settings.mfRenderScale = 0.75f;
		settings.mfDynamicResolutionMinimumScale = 0.5f;
		settings.mfDynamicResolutionMaximumScale = 1.0f;
		break;

	case eLuxAndroidGraphicsPreset_UltraPlus:
		// Ultra+ is deliberately literal: every exposed quality control is at
		// its maximum, and rendering stays at the native drawable resolution.
		settings.mlTextureQuality = 0;
		settings.mlTextureFilter = 2;
		settings.mfTextureAnisotropy = 16.0f;
		settings.mbShadowsActive = true;
		settings.mlShadowQuality = 2;
		settings.mlShadowResolution = 2;
		settings.mbWorldReflection = true;
		settings.mbRefraction = true;
		settings.mbParallaxEnabled = true;
		settings.mlParallaxQuality = 2;
		settings.mbEdgeSmooth = true;
		settings.mbSSAOActive = true;
		settings.mlSSAOSamples = 32;
		settings.mlSSAOResolution = 1;
		settings.mbPostEffectBloom = true;
		settings.mbPostEffectImageTrail = true;
		settings.mbPostEffectSepia = true;
		settings.mbPostEffectRadialBlur = true;
		settings.mbPostEffectInsanity = true;
		settings.mfPostEffectImageTrailAmountScale = 1.0f;
		settings.mbDynamicResolutionEnabled = false;
		settings.mfRenderScale = 1.0f;
		settings.mfDynamicResolutionMinimumScale = 1.0f;
		settings.mfDynamicResolutionMaximumScale = 1.0f;
		break;

	default:
		break;
	}

	return settings;
}

#endif // LUX_ANDROID_GRAPHICS_PRESET_POLICY_H
