#include "LuxVitaDataOptimizationPolicy.h"
#include "LuxVitaMaterialCachePolicy.h"

#include <cstdio>
#include <string>

namespace {
	int gFailures = 0;
	void Check(bool condition, const char* message)
	{
		if(condition) return;
		std::fprintf(stderr, "FAIL: %s\n", message);
		++gFailures;
	}
}

int main()
{
	std::string normalized;
	Check(LuxVitaNormalizeRelativePath(
		"Textures\\Dungeon//WALL.DDS", normalized) &&
		normalized == "textures/dungeon/wall.dds",
		"relative paths should normalize deterministically");
	Check(!LuxVitaNormalizeRelativePath("../escape.dds", normalized) &&
		!LuxVitaNormalizeRelativePath("/absolute.dds", normalized) &&
		!LuxVitaNormalizeRelativePath("C:\\absolute.dds", normalized),
		"unsafe paths should be rejected");

	Check(LuxVitaClassifyInstallAsset("textures/wall.dds") ==
		eLuxVitaInstallAssetClass_TextureEager,
		"retail DDS should be optimized eagerly");
	Check(LuxVitaClassifyInstallAsset(
		"custom_stories/The Machine/textures/wall.dds") ==
		eLuxVitaInstallAssetClass_TextureLazyCustomStory,
		"Custom Story DDS should be optimized lazily");
	Check(LuxVitaClassifyInstallAsset(
		"custom_stories/The Machine/story_config.xml") ==
		eLuxVitaInstallAssetClass_Keep,
		"Custom Story originals must remain available");
	Check(LuxVitaIsCustomStoryPath("CUSTOM_STORIES/The Machine") &&
		LuxVitaIsCustomStoryPath("customstories/story/maps/01.map") &&
		!LuxVitaIsCustomStoryPath("entities/custom_stories_prop.ent"),
		"first-run traversal should prune only complete Custom Story roots");
	Check(LuxVitaClassifyInstallAsset("maps/main/01.map_cache") ==
		eLuxVitaInstallAssetClass_IncompatibleRetailMapCache &&
		LuxVitaClassifyInstallAsset("maps/main/01.map_cache_n231") ==
		eLuxVitaInstallAssetClass_Keep,
		"only incompatible retail cache suffixes should be removable");
	Check(LuxVitaClassifyInstallAsset("Amnesia.exe") ==
		eLuxVitaInstallAssetClass_PcOnly &&
		LuxVitaClassifyInstallAsset("redist/vcredist_x86.exe") ==
		eLuxVitaInstallAssetClass_PcOnly,
		"reviewed PC-only assets should be classified narrowly");
	Check(LuxVitaClassifyInstallAsset("resources.cfg") ==
		eLuxVitaInstallAssetClass_Keep,
		"runtime data should stay outside the compaction allowlist");
	Check(LuxVitaTextureUsesRuntimeSelectedResolution(
		"models/player/hands/hands.dds") &&
		!LuxVitaTextureUsesRuntimeSelectedResolution("textures/wall.dds"),
		"full-resolution exceptions should be deferred to runtime caching");

	std::string referenced = "unchanged";
	Check(LuxVitaTryRetainedStatic2DDdsReference("Diffuse", "2D", "None",
		"E:\\lux\\redist\\entities\\door.dds", referenced) &&
		referenced == "door.dds",
		"retained static 2D material units should resolve to DDS basenames");
	Check(LuxVitaTryRetainedStatic2DDdsReference("Illumination", "", "",
		"lamp_illum", referenced) && referenced == "lamp_illum.dds",
		"material defaults and extensionless DDS lookup should mirror the engine");
	referenced = "unchanged";
	Check(!LuxVitaTryRetainedStatic2DDdsReference("NMap", "2D", "None",
		"wall_nrm.dds", referenced) && referenced == "unchanged" &&
		!LuxVitaTryRetainedStatic2DDdsReference("Specular", "2D", "None",
			"wall_spec.dds", referenced) &&
		!LuxVitaTryRetainedStatic2DDdsReference("Height", "2D", "None",
			"wall_height.dds", referenced),
		"disabled material semantics should never become eager candidates");
	Check(!LuxVitaTryRetainedStatic2DDdsReference("Diffuse", "Cube", "None",
		"sky.dds", referenced) &&
		!LuxVitaTryRetainedStatic2DDdsReference("Diffuse", "2D", "Loop",
			"water01.dds", referenced) &&
		!LuxVitaTryRetainedStatic2DDdsReference("Diffuse", "2D", "None",
			"ui.png", referenced),
		"cubemaps, animations and non-DDS files should stay outside prewarm");

	Check(!LuxVitaMayCompactAsset(eLuxVitaInstallAssetClass_TextureEager,
		true, true, false), "compaction always requires user confirmation");
	Check(!LuxVitaMayCompactAsset(eLuxVitaInstallAssetClass_TextureEager,
		true, true, true), "texture originals are never compacted");
	Check(!LuxVitaMayCompactAsset(
		eLuxVitaInstallAssetClass_TextureLazyCustomStory, true, true, true),
		"Custom Story textures must never be removed");
	Check(LuxVitaMayCompactAsset(eLuxVitaInstallAssetClass_PcOnly,
			false, true, true),
		"confirmed journaled allowlist entries should compact");

	const cLuxVitaOptimizationSpacePlan plan =
		LuxVitaMakeOptimizationSpacePlan(100, 20, 30);
	Check(plan.mlRequiredFreeBytes == 150 &&
		LuxVitaHasOptimizationSpace(plan, 150) &&
		!LuxVitaHasOptimizationSpace(plan, 149),
		"space plan should include output, largest temp and reserve");
	const cLuxVitaOptimizationSpacePlan completed =
		LuxVitaMakeOptimizationSpacePlan(0, 0, 0);
	Check(completed.mlRequiredFreeBytes == 0 &&
		LuxVitaHasOptimizationSpace(completed, 0),
		"a fully validated cache should not need the creation reserve again");
	const cLuxVitaOptimizationSpacePlan overflow =
		LuxVitaMakeOptimizationSpacePlan(UINT64_MAX, 1, 1);
	Check(overflow.mlRequiredFreeBytes == UINT64_MAX &&
		!LuxVitaHasOptimizationSpace(overflow, UINT64_MAX),
		"overflowed plans should fail closed");

	if(gFailures)
	{
		std::fprintf(stderr,
			"LuxVitaDataOptimizationPolicyTest: %d failure(s)\n", gFailures);
		return 1;
	}
	std::puts("LuxVitaDataOptimizationPolicyTest: passed");
	return 0;
}
