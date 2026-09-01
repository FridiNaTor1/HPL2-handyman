/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_DATA_OPTIMIZATION_POLICY_H
#define LUX_VITA_DATA_OPTIMIZATION_POLICY_H

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

enum eLuxVitaInstallAssetClass
{
	eLuxVitaInstallAssetClass_Keep = 0,
	eLuxVitaInstallAssetClass_TextureEager,
	eLuxVitaInstallAssetClass_TextureLazyCustomStory,
	eLuxVitaInstallAssetClass_PcOnly,
	eLuxVitaInstallAssetClass_IncompatibleRetailMapCache
};

enum eLuxVitaOptimizationPhase
{
	eLuxVitaOptimizationPhase_NotStarted = 0,
	eLuxVitaOptimizationPhase_Scanning,
	eLuxVitaOptimizationPhase_Optimizing,
	eLuxVitaOptimizationPhase_Cancelling,
	eLuxVitaOptimizationPhase_Complete,
	eLuxVitaOptimizationPhase_Failed
};

struct cLuxVitaOptimizationSpacePlan
{
	cLuxVitaOptimizationSpacePlan()
		: mlCacheBytes(0), mlLargestTemporaryBytes(0), mlReserveBytes(0),
		  mlRequiredFreeBytes(0) {}

	std::uint64_t mlCacheBytes;
	std::uint64_t mlLargestTemporaryBytes;
	std::uint64_t mlReserveBytes;
	std::uint64_t mlRequiredFreeBytes;
};

static const std::uint32_t kLuxVitaTextureCachePolicyVersion = 1u;
static const std::uint64_t kLuxVitaOptimizationReserveBytes =
	UINT64_C(128) * 1024u * 1024u;

inline bool LuxVitaPathStartsWith(const std::string& asPath,
	const char* apPrefix)
{
	const std::size_t length = std::strlen(apPrefix);
	return asPath.size() >= length &&
		asPath.compare(0, length, apPrefix) == 0;
}

inline bool LuxVitaPathEndsWith(const std::string& asPath,
	const char* apSuffix)
{
	const std::size_t length = std::strlen(apSuffix);
	return asPath.size() >= length &&
		asPath.compare(asPath.size() - length, length, apSuffix) == 0;
}

inline bool LuxVitaNormalizeRelativePath(const std::string& asInput,
	std::string& asOutput)
{
	asOutput.clear();
	if(asInput.empty() || asInput[0] == '/' || asInput[0] == '\\' ||
		(asInput.size() > 1 && asInput[1] == ':'))
		return false;
	bool previousSlash = false;
	std::string component;
	for(std::size_t i = 0; i <= asInput.size(); ++i)
	{
		const char input = i == asInput.size() ? '/' : asInput[i];
		if(input == '/' || input == '\\')
		{
			if(component == "..") return false;
			if(!component.empty() && component != ".")
			{
				if(!asOutput.empty() && !previousSlash) asOutput += '/';
				asOutput += component;
				previousSlash = false;
			}
			component.clear();
			continue;
		}
		char normalized = input;
		if(normalized >= 'A' && normalized <= 'Z')
			normalized = static_cast<char>(normalized - 'A' + 'a');
		component += normalized;
	}
	return !asOutput.empty();
}

inline bool LuxVitaIsCustomStoryPath(const std::string& asRelativePath)
{
	std::string path;
	if(!LuxVitaNormalizeRelativePath(asRelativePath, path)) return false;
	return path == "custom_stories" || path == "customstories" ||
		LuxVitaPathStartsWith(path, "custom_stories/") ||
		LuxVitaPathStartsWith(path, "customstories/");
}

inline eLuxVitaInstallAssetClass LuxVitaClassifyInstallAsset(
	const std::string& asRelativePath)
{
	std::string path;
	if(!LuxVitaNormalizeRelativePath(asRelativePath, path))
		return eLuxVitaInstallAssetClass_Keep;

	const bool customStory = LuxVitaIsCustomStoryPath(path);
	if(LuxVitaPathEndsWith(path, ".dds"))
		return customStory ?
			eLuxVitaInstallAssetClass_TextureLazyCustomStory :
			eLuxVitaInstallAssetClass_TextureEager;
	if(customStory) return eLuxVitaInstallAssetClass_Keep;

	if(LuxVitaPathEndsWith(path, ".map_cache") ||
		LuxVitaPathEndsWith(path, ".map_cache_fastload"))
		return eLuxVitaInstallAssetClass_IncompatibleRetailMapCache;

	if(LuxVitaPathEndsWith(path, ".exe") ||
		LuxVitaPathEndsWith(path, ".dll") ||
		LuxVitaPathEndsWith(path, ".pdb") ||
		LuxVitaPathEndsWith(path, ".bat") ||
		LuxVitaPathEndsWith(path, ".cmd") ||
		LuxVitaPathEndsWith(path, ".dylib") ||
		LuxVitaPathEndsWith(path, ".so") ||
		LuxVitaPathEndsWith(path, ".so.1") ||
		path == "super_secret.rar" ||
		LuxVitaPathStartsWith(path, "redist/") ||
		LuxVitaPathStartsWith(path, "directx/") ||
		LuxVitaPathStartsWith(path, "_commonredist/"))
		return eLuxVitaInstallAssetClass_PcOnly;

	return eLuxVitaInstallAssetClass_Keep;
}

inline bool LuxVitaAssetUsesEagerTextureOptimization(
	eLuxVitaInstallAssetClass aClass)
{
	return aClass == eLuxVitaInstallAssetClass_TextureEager;
}

inline bool LuxVitaAssetUsesLazyTextureOptimization(
	eLuxVitaInstallAssetClass aClass)
{
	return aClass == eLuxVitaInstallAssetClass_TextureLazyCustomStory;
}

inline bool LuxVitaTextureUsesRuntimeSelectedResolution(
	const std::string& asRelativePath)
{
	std::string path;
	if(!LuxVitaNormalizeRelativePath(asRelativePath, path)) return true;
	// The hand fills a large part of the Vita display and is deliberately loaded
	// at full resolution. Let the runtime create the correctly keyed cache entry
	// instead of eagerly creating the normal quarter-resolution variant.
	return path == "models/player/hands/hands.dds";
}

inline bool LuxVitaMayCompactAsset(eLuxVitaInstallAssetClass aClass,
	bool abReplacementValidated, bool abJournalSynced,
	bool abUserConfirmed)
{
	(void)abReplacementValidated;
	if(!abUserConfirmed || !abJournalSynced) return false;
	return aClass == eLuxVitaInstallAssetClass_PcOnly ||
		aClass == eLuxVitaInstallAssetClass_IncompatibleRetailMapCache;
}

inline cLuxVitaOptimizationSpacePlan LuxVitaMakeOptimizationSpacePlan(
	std::uint64_t alCacheBytes, std::uint64_t alLargestTemporaryBytes,
	std::uint64_t alReserveBytes = kLuxVitaOptimizationReserveBytes)
{
	cLuxVitaOptimizationSpacePlan plan;
	plan.mlCacheBytes = alCacheBytes;
	plan.mlLargestTemporaryBytes = alLargestTemporaryBytes;
	plan.mlReserveBytes = alReserveBytes;
	const std::uint64_t maximum = UINT64_MAX;
	if(alCacheBytes > maximum - alLargestTemporaryBytes ||
		alCacheBytes + alLargestTemporaryBytes > maximum - alReserveBytes)
		plan.mlRequiredFreeBytes = maximum;
	else
		plan.mlRequiredFreeBytes = alCacheBytes +
			alLargestTemporaryBytes + alReserveBytes;
	return plan;
}

inline bool LuxVitaHasOptimizationSpace(
	const cLuxVitaOptimizationSpacePlan& aPlan,
	std::uint64_t alAvailableBytes)
{
	return aPlan.mlRequiredFreeBytes != UINT64_MAX &&
		alAvailableBytes >= aPlan.mlRequiredFreeBytes;
}

inline std::uint64_t LuxVitaOptimizationFnv1a64(const void* apData,
	std::size_t alSize, std::uint64_t alHash =
		UINT64_C(14695981039346656037))
{
	const unsigned char* bytes =
		static_cast<const unsigned char*>(apData);
	for(std::size_t i = 0; i < alSize; ++i)
	{
		alHash ^= bytes[i];
		alHash *= UINT64_C(1099511628211);
	}
	return alHash;
}

#endif // LUX_VITA_DATA_OPTIMIZATION_POLICY_H
