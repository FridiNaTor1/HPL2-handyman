/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "graphics/VitaForwardPostPolicy.h"

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#ifndef HPL2_VITA_FORWARD_SOURCE_PATH
#error HPL2_VITA_FORWARD_SOURCE_PATH must identify RendererVitaForward.cpp
#endif

namespace
{
	int gFailures = 0;

	void Check(bool abCondition, const char *apMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << apMessage << '\n';
		++gFailures;
	}

	bool NearlyEqual(float afLeft, float afRight)
	{
		return std::fabs(afLeft - afRight) < 0.00001f;
	}

	std::string ReadRendererSource()
	{
		std::ifstream input(HPL2_VITA_FORWARD_SOURCE_PATH,
			std::ios::in | std::ios::binary);
		std::ostringstream source;
		source << input.rdbuf();
		Check(input.good() || input.eof(),
			"RendererVitaForward.cpp can be read");
		return source.str();
	}

	void TestPlanAdmission()
	{
		using namespace hpl;
		cVitaForwardPostInputs inputs;
		inputs.mlTargetWidth = 960;
		inputs.mlTargetHeight = 544;
		inputs.mlMaximumTextureUnits = 6;
		inputs.mbRequestedTargetIsDisplay = true;
		cVitaForwardPostPlan plan;
		const cVitaForwardPerformanceSettings performance =
			VitaForwardPerformanceSettings();
		Check(VitaForwardBuildPostPlan(inputs, performance, plan) && plan.mbEnabled &&
			plan.mlSceneWidth == 360 && plan.mlSceneHeight == 204 &&
			plan.mlBloomWidth == 90 && plan.mlBloomHeight == 51 &&
			!plan.mbNativeBloom,
			"native display builds the fixed 37.5-percent 3D plan");

		inputs.mlMaximumTextureUnits = 4;
		Check(!VitaForwardBuildPostPlan(inputs, plan) && !plan.mbEnabled,
			"a backend without fragment units zero through four fails closed");
		inputs.mlMaximumTextureUnits = 5;
		inputs.mbStandardPostChainActive = true;
		Check(!VitaForwardBuildPostPlan(inputs, plan),
			"the renderer-owned chain never nests in the standard post chain");
		inputs.mbStandardPostChainActive = false;
		inputs.mbReflectionView = true;
		Check(!VitaForwardBuildPostPlan(inputs, plan),
			"reflection views stay on the direct-render fallback");
		inputs.mbReflectionView = false;
		inputs.mlTargetWidth = 959;
		Check(!VitaForwardBuildPostPlan(inputs, plan),
			"non-native target extents stay on the direct-render fallback");
		inputs.mlTargetWidth = 960;
		inputs.mlTargetX = 1;
		Check(!VitaForwardBuildPostPlan(inputs, plan),
			"sub-viewports stay on the direct-render fallback");
	}

	void TestBudgetAndGamma()
	{
		using namespace hpl;
		const cVitaForwardPerformanceSettings performance =
			VitaForwardPerformanceSettings();
		Check(performance.mlBloomWidth * 4 == performance.mlSceneWidth &&
			performance.mlBloomHeight * 4 == performance.mlSceneHeight,
			"optional bloom storage remains quarter resolution in the fixed policy");
		Check(VitaForwardPostRequiredSceneCount(false) == 3 &&
			VitaForwardPostRequiredSceneCount(true) == 5 &&
			VitaForwardPostRequiredSceneCount(false, true) == 4 &&
			VitaForwardPostRequiredSceneCount(true, true) == 5 &&
			VitaForwardPostSceneBudgetFits(false) &&
			VitaForwardPostSceneBudgetFits(true) &&
			VitaForwardPostSceneBudgetFits(false, true) &&
			VitaForwardPostSceneBudgetFits(true, true) &&
			VitaForwardImageTrailAccumulationAllowed(false) &&
			!VitaForwardImageTrailAccumulationAllowed(true),
			"the bloom-free policy preserves effects and trails within five GXM scenes");
		Check(VitaForwardPostRequiredSceneCount(false, false, true) == 6 &&
			VitaForwardPostRequiredSceneCount(true, false, true) == 8,
			"the scene audit still accounts for three dormant legacy bloom passes");
		Check(VitaForwardShadowRefreshWinsTrailFrame(false) &&
			!VitaForwardShadowRefreshWinsTrailFrame(true),
			"continuous dynamic shadows alternate with trail accumulation instead of starving it");
		Check(VitaForwardPresentedCaptureSceneCount() == 0 &&
			VitaForwardPostAndPresentedCaptureSceneCount(false) == 3 &&
			VitaForwardPostAndPresentedCaptureSceneCount(true) == 5 &&
			VitaForwardPostAndPresentedCaptureSceneCount(false, true) == 4 &&
			VitaForwardPostAndPresentedCaptureSceneCount(true, true) == 5 &&
			VitaForwardPostAndPresentedCaptureBudgetFits(false) &&
			VitaForwardPostAndPresentedCaptureBudgetFits(true) &&
			VitaForwardPostAndPresentedCaptureBudgetFits(false, true),
			"completed-display capture adds no scene even after a shadow refresh");
		Check(kVitaForwardPostMaximumTextureUnit == 4 &&
			NearlyEqual(kVitaForwardMaximumRadialBlurSize, 1.0f),
			"bloom-free post sampling is bounded and retail radial ranges survive");
		Check(NearlyEqual(VitaForwardSceneInverseGamma(true, 2.0f), 1.0f) &&
			NearlyEqual(VitaForwardSceneInverseGamma(false, 2.0f), 0.5f) &&
			NearlyEqual(VitaForwardCompositeInverseGamma(2.0f), 0.5f) &&
			NearlyEqual(VitaForwardCompositeInverseGamma(0.0f), 100.0f),
			"scene color defers gamma exactly once while direct fallback retains it");
		Check(NearlyEqual(VitaForwardPublishedEffectAmount(true, 0.37f),
			0.37f) &&
			NearlyEqual(VitaForwardPublishedEffectAmount(false, 0.37f), 0.0f),
			"gameplay deactivation clears renderer-owned effect uniforms");
	}

	void TestRendererIntegrationSource()
	{
		const std::string source = ReadRendererSource();
		Check(source.find("CreateScenePostResources") != std::string::npos &&
			source.find("BeginScenePostProcess") != std::string::npos &&
			source.find("RunScenePostProcess") != std::string::npos,
			"renderer owns explicit allocation, begin and composite phases");
		const std::string::size_type createPrograms =
			source.find("CreatePrograms();");
		const std::string::size_type finalizeCatalog =
			source.find("FinalizeShaderCatalogStartup");
		Check(createPrograms != std::string::npos &&
			finalizeCatalog != std::string::npos &&
			createPrograms < finalizeCatalog,
			"all post programs join the startup catalog before compiler teardown");
		Check(source.find("ePixelFormat_RGBA") != std::string::npos &&
			source.find("mPerformanceSettings.mlSceneWidth") != std::string::npos &&
			source.find("mPerformanceSettings.mlBloomWidth") != std::string::npos &&
			source.find("CreateDepthStencilBuffer") != std::string::npos &&
			source.find("VitaForwardImageTrailHistory") != std::string::npos &&
			source.find("DrawImageTrailAccumulation") != std::string::npos,
			"renderer allocates fixed RGBA8 scene/bloom/history storage with scene depth");
		Check(source.find("CopyFrameBufferToTexure") == std::string::npos,
			"renderer never performs a synchronous framebuffer copy");
		Check(source.find("VitaForwardSceneInverseGamma") != std::string::npos &&
			source.find("VitaForwardCompositeInverseGamma") != std::string::npos,
			"renderer routes gamma through the one-transfer policy");
		Check(source.find("kVitaForwardBloomThreshold") == std::string::npos &&
			source.find("mlThreshold") == std::string::npos,
			"renderer bloom downsample has no high-pass threshold state");
		Check(source.find("afBloomIntensity") == std::string::npos &&
			source.find("SetTextureRange(NULL, 1)") != std::string::npos,
			"performance composites bind only known-valid scene color and omit "
			"disabled bloom state");
		Check(source.find(
			"mpInsanityAmpMap[0] != NULL ? mpInsanityAmpMap[0] :") !=
				std::string::npos &&
			source.find(
				"mpInsanityAmpMap[1] != NULL ? mpInsanityAmpMap[1] :") !=
				std::string::npos &&
			source.find(
				"mpInsanityZoomMap != NULL ? mpInsanityZoomMap :") !=
				std::string::npos &&
			source.find(
				"mpSepiaColorMap != NULL ? mpSepiaColorMap :") !=
				std::string::npos,
			"missing authored effect textures bind valid scene storage");
		Check(source.find("PostEffectImageTrailSourceAlpha") !=
				std::string::npos &&
			source.find("mfImageTrailPendingFrameTime") !=
				std::string::npos &&
			source.find("eMaterialBlendMode_Alpha") != std::string::npos &&
			source.find("mbImageTrailHistoryNeedsClear") != std::string::npos &&
			source.find("mbSkipImageTrailAccumulationThisFrame") !=
				std::string::npos &&
			source.find(
				"mbShadowRefreshWonPreviousImageTrailFrame") !=
					std::string::npos &&
			source.find("InvalidateWorldCaches") != std::string::npos &&
			source.find("mLightSlotCache.clear();") != std::string::npos &&
			source.find("mShadowCache.mlFrameCount = -1;") !=
				std::string::npos &&
			source.find("mtxCapturedShadowViewProjection") !=
				std::string::npos,
			"temporal recurrence clears deterministically, alpha-accumulates before display and yields one accumulation frame to a due shadow refresh");
	}
}

int main()
{
	TestPlanAdmission();
	TestBudgetAndGamma();
	TestRendererIntegrationSource();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita forward post policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita forward post policy tests passed\n";
	return EXIT_SUCCESS;
}
