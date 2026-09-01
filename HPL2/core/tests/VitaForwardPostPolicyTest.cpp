/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "graphics/VitaForwardPostPolicy.h"
#include "graphics/VitaForwardSolidTimingPolicy.h"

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

	unsigned int CountSolidTimingSamples(unsigned int alObjectCount,
		unsigned int alRenderFrame)
	{
		using namespace hpl;
		const cVitaForwardSolidTimingSamplePlan plan =
			cVitaForwardSolidTimingSamplePolicy::BuildPlan(
				alObjectCount, alRenderFrame);
		unsigned int count = 0;
		for(unsigned int i = 0; i < alObjectCount; ++i)
			if(cVitaForwardSolidTimingSamplePolicy::ShouldSample(i, plan))
				++count;
		return count;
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

	std::size_t CountOccurrences(const std::string& asText,
		const std::string& asNeedle)
	{
		if(asNeedle.empty()) return 0;
		std::size_t count = 0;
		std::string::size_type position = 0;
		while((position = asText.find(asNeedle, position)) !=
			std::string::npos)
		{
			++count;
			position += asNeedle.size();
		}
		return count;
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
			plan.mlSceneWidth == 480 && plan.mlSceneHeight == 272 &&
			plan.mlBloomWidth == 120 && plan.mlBloomHeight == 68 &&
			!plan.mbNativeBloom,
			"native display builds the fixed production 3D plan");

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
		Check(performance.mlBloomWidth * 4 >= performance.mlSceneWidth &&
			performance.mlBloomWidth * 4 - performance.mlSceneWidth <= 3 &&
			performance.mlBloomHeight * 4 >= performance.mlSceneHeight &&
			performance.mlBloomHeight * 4 - performance.mlSceneHeight <= 3,
			"optional bloom storage covers quarter resolution in the fixed policy");
		Check(performance.mlMaximumLights == 1 &&
			VitaForwardLightUniformWriteSlotCount(
				performance.mlMaximumLights, 4) == 1 &&
			VitaForwardLightUniformWriteSlotCount(2, 4) == 4 &&
			VitaForwardLightUniformWriteSlotCount(4, 4) == 4 &&
			VitaForwardLightUniformWriteSlotCount(1, 0) == 0,
			"one-light rendering skips only permanently inactive uniform slots");
		Check(VitaForwardPostRequiredSceneCount(false) == 2 &&
			VitaForwardPostRequiredSceneCount(true) == 4 &&
			VitaForwardPostRequiredSceneCount(false, true) == 3 &&
			VitaForwardPostRequiredSceneCount(true, true) == 4 &&
			VitaForwardPostSceneBudgetFits(false) &&
			VitaForwardPostSceneBudgetFits(true) &&
			VitaForwardPostSceneBudgetFits(false, true) &&
			VitaForwardPostSceneBudgetFits(true, true) &&
			VitaForwardImageTrailAccumulationAllowed(false) &&
			!VitaForwardImageTrailAccumulationAllowed(true),
			"the bloom-free policy preserves effects and trails within five GXM scenes");
		Check(VitaForwardPostRequiredSceneCount(false, false, false, true) == 3 &&
			VitaForwardPostRequiredSceneCount(false, true, false, true) == 4 &&
			VitaForwardPostRequiredSceneCount(true, true, false, true) == 5 &&
			VitaForwardPostRequiredSceneCount(true, false, true, true) == 8 &&
			VitaForwardPostSceneBudgetFits(false, false, false, true) &&
			VitaForwardPostSceneBudgetFits(false, true, false, true) &&
			VitaForwardPostSceneBudgetFits(true, true, false, true) &&
			VitaForwardPostSceneBudgetFits(true, false, true, true),
			"internal-resolution effects add one bounded scene and preserve the hard eight-scene ceiling");
		Check(VitaForwardPostRequiredSceneCount(false, false, true) == 5 &&
			VitaForwardPostRequiredSceneCount(true, false, true) == 7,
			"the scene audit still accounts for three dormant legacy bloom passes");
		Check(VitaForwardShadowRefreshWinsTrailFrame(false) &&
			!VitaForwardShadowRefreshWinsTrailFrame(true),
			"continuous dynamic shadows alternate with trail accumulation instead of starving it");
		Check(kVitaForwardImageTrailHistoryScaleDivisor == 2 &&
			VitaForwardImageTrailHistoryDimension(768) == 384 &&
			VitaForwardImageTrailHistoryDimension(435) == 218 &&
			VitaForwardImageTrailHistoryDimension(1) == 1 &&
			VitaForwardImageTrailHistoryDimension(0) == 0 &&
			VitaForwardImageTrailHistoryDimension(-1) == 0,
			"trail history retains cadence at rounded-up half resolution");
		Check(VitaForwardInternalEffectsResolveDimension(480) == 480 &&
			VitaForwardInternalEffectsResolveDimension(272) == 272 &&
			VitaForwardInternalEffectsResolveDimension(0) == 0 &&
			VitaForwardInternalEffectsResolveDimension(-1) == 0,
			"effects resolve at the selected scene extent without another quality reduction");
		Check(VitaForwardPresentedCaptureSceneCount() == 0 &&
			VitaForwardPostAndPresentedCaptureSceneCount(false) == 2 &&
			VitaForwardPostAndPresentedCaptureSceneCount(true) == 4 &&
			VitaForwardPostAndPresentedCaptureSceneCount(false, true) == 3 &&
			VitaForwardPostAndPresentedCaptureSceneCount(true, true) == 4 &&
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
			NearlyEqual(VitaForwardCompositeInverseGamma(0.0f), 100.0f) &&
			NearlyEqual(VitaForwardInternalEffectsInverseGamma(), 1.0f),
			"scene color defers gamma exactly once while direct fallback retains it");
		Check(NearlyEqual(VitaForwardCompositeAbInverseGamma(2.0f, true),
			0.5f) &&
			NearlyEqual(VitaForwardCompositeAbInverseGamma(2.0f, false),
				1.0f) &&
			VitaForwardCompositeProbeAdditionalSceneCount(false) == 0 &&
			VitaForwardCompositeProbeAdditionalSceneCount(true) == 2 &&
			VitaForwardPostRequiredSceneCount(false, true) +
				VitaForwardCompositeProbeAdditionalSceneCount(true) <=
				kVitaForwardPostMaximumScenesPerFrame,
			"diagnostic gamma bypass is identity and the fixed probe stays within the GXM scene budget");
		Check(kVitaForwardRadialBlurSampleCount == 3 &&
			NearlyEqual(kVitaForwardRadialBlurCenterWeight +
				2.0f * kVitaForwardRadialBlurSideWeight, 1.0f) &&
			NearlyEqual(kVitaForwardRadialBlurSideOffset, 2.0f / 3.0f) &&
			NearlyEqual(kVitaForwardRadialBlurSideWeight *
				kVitaForwardRadialBlurSideOffset, 2.0f / 11.0f),
			"three-tap bilinear radial approximation preserves normalized energy and each side's authored first moment");
		Check(NearlyEqual(VitaForwardPublishedEffectAmount(true, 0.37f),
			0.37f) &&
			NearlyEqual(VitaForwardPublishedEffectAmount(false, 0.37f), 0.0f),
			"gameplay deactivation clears renderer-owned effect uniforms");
	}

	void TestSolidTimingSampling()
	{
		using namespace hpl;
		const cVitaForwardSolidTimingSamplePlan emptyPlan =
			cVitaForwardSolidTimingSamplePolicy::BuildPlan(0, 73);
		Check(emptyPlan.mlStride == 0 && emptyPlan.mlLane == 0 &&
			!cVitaForwardSolidTimingSamplePolicy::ShouldSample(0, emptyPlan),
			"empty solid lists produce a disabled timing sample plan");

		const cVitaForwardSolidTimingSamplePlan singlePlan =
			cVitaForwardSolidTimingSamplePolicy::BuildPlan(1, 91);
		Check(singlePlan.mlStride == 1 && singlePlan.mlLane == 0 &&
			CountSolidTimingSamples(1, 91) == 1 &&
			CountSolidTimingSamples(7, 3) == 7 &&
			CountSolidTimingSamples(8, 4) == 8,
			"lists up to the sample budget time every solid");

		const cVitaForwardSolidTimingSamplePlan ninthPlan0 =
			cVitaForwardSolidTimingSamplePolicy::BuildPlan(9, 0);
		const cVitaForwardSolidTimingSamplePlan ninthPlan1 =
			cVitaForwardSolidTimingSamplePolicy::BuildPlan(9, 1);
		Check(ninthPlan0.mlStride == 2 && ninthPlan0.mlLane == 0 &&
			ninthPlan1.mlStride == 2 && ninthPlan1.mlLane == 1 &&
			CountSolidTimingSamples(9, 0) == 5 &&
			CountSolidTimingSamples(9, 1) == 4,
			"the first over-budget list rotates between both residue lanes");

		const unsigned int lLargeObjectCount = 535;
		const cVitaForwardSolidTimingSamplePlan largePlan =
			cVitaForwardSolidTimingSamplePolicy::BuildPlan(
				lLargeObjectCount, 0);
		unsigned int vCoverage[lLargeObjectCount] = { 0 };
		bool bCursorMatchesPolicy = true;
		bool bSampleBudgetHeld = true;
		for(unsigned int frame = 0; frame < largePlan.mlStride; ++frame)
		{
			const cVitaForwardSolidTimingSamplePlan plan =
				cVitaForwardSolidTimingSamplePolicy::BuildPlan(
					lLargeObjectCount, frame);
			unsigned int sampleCount = 0;
			unsigned int sampleIndex = plan.mlLane;
			while(sampleIndex < lLargeObjectCount)
			{
				bCursorMatchesPolicy = bCursorMatchesPolicy &&
					cVitaForwardSolidTimingSamplePolicy::ShouldSample(
						sampleIndex, plan);
				++vCoverage[sampleIndex];
				++sampleCount;
				sampleIndex =
					cVitaForwardSolidTimingSamplePolicy::NextSampleIndex(
						sampleIndex, lLargeObjectCount, plan);
			}
			bSampleBudgetHeld = bSampleBudgetHeld && sampleCount > 0 &&
				sampleCount <= static_cast<unsigned int>(
					cVitaForwardSolidTimingSamplePolicy::
						kMaximumSamplesPerFrame);
		}
		bool bCoveredExactlyOnce = true;
		for(unsigned int i = 0; i < lLargeObjectCount; ++i)
			bCoveredExactlyOnce = bCoveredExactlyOnce && vCoverage[i] == 1;
		Check(largePlan.mlStride == 67 && largePlan.mlLane == 0 &&
			CountSolidTimingSamples(lLargeObjectCount, 0) == 8 &&
			CountSolidTimingSamples(lLargeObjectCount, 66) == 7 &&
			CountSolidTimingSamples(lLargeObjectCount, 67) == 8 &&
			bCursorMatchesPolicy && bSampleBudgetHeld && bCoveredExactlyOnce,
			"535 solids stay within eight samples and receive full rotating coverage");

		const cVitaForwardSolidTimingSamplePlan maximumPlan =
			cVitaForwardSolidTimingSamplePolicy::BuildPlan(
				0xFFFFFFFFu, 0xFFFFFFFFu);
		Check(maximumPlan.mlStride == 0x20000000u &&
			maximumPlan.mlLane == 0x1FFFFFFFu,
			"sample stride construction cannot overflow at UINT32_MAX");

		Check(cVitaForwardSolidTimingSamplePolicy::ScaleToObjectCount(
				100, 535, 8) == 6687 &&
			cVitaForwardSolidTimingSamplePolicy::ScaleToObjectCount(
				0, 535, 8) == 0 &&
			cVitaForwardSolidTimingSamplePolicy::ScaleToObjectCount(
				100, 0, 8) == 0 &&
			cVitaForwardSolidTimingSamplePolicy::ScaleToObjectCount(
				100, 535, 0) == 0,
			"sampled phase totals scale with floor division and safe zero cases");
		Check(cVitaForwardSolidTimingSamplePolicy::ScaleToObjectCount(
				~static_cast<uint64_t>(0), 535, 8) == 0xFFFFFFFFu &&
			cVitaForwardSolidTimingSamplePolicy::ScaleToObjectCount(
				static_cast<uint64_t>(0xFFFFFFFFu), 0xFFFFFFFFu,
				0xFFFFFFFFu) == 0xFFFFFFFFu &&
			cVitaForwardSolidTimingSamplePolicy::ScaleToObjectCount(
				2, 0xFFFFFFFFu, 1) == 0xFFFFFFFFu,
			"sample extrapolation saturates without overflowing U64 products");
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
		Check(source.find("VitaForwardSceneEffectsResolve") !=
				std::string::npos &&
			source.find("mpSceneEffectsResolveFrameBuffer") !=
				std::string::npos &&
			source.find("bInternalEffectsResolved") != std::string::npos &&
			source.find(
				"DrawSceneEffectsComposite(pFinalSceneTexture,") !=
					std::string::npos &&
			source.find(
				"DrawSceneComposite(mpSceneEffectsResolveTexture, false)") !=
					std::string::npos &&
			CountOccurrences(source,
				"VitaForwardInternalEffectsInverseGamma()") == 2 &&
			source.find(
				"effects will use the full-display fallback") !=
					std::string::npos,
			"visible effects resolve at scene resolution before one cheap display gamma pass and retain a visible full-display fallback");
		Check(source.find("CopyFrameBufferToTexure") == std::string::npos,
			"renderer never performs a synchronous framebuffer copy");
		Check(source.find("VitaForwardSceneInverseGamma") != std::string::npos &&
			source.find("VitaForwardCompositeInverseGamma") != std::string::npos,
			"renderer routes gamma through the one-transfer policy");
		Check(CountOccurrences(source,
				"VitaForwardCompositeAbInverseGamma") == 2 &&
			CountOccurrences(source, "mpLowLevelGraphics->WaitAndFinishRendering()") ==
				2 &&
			source.find("mbCompositeGammaEnabledForDiagnostics(true)") !=
				std::string::npos &&
			source.find("mbCompositeProbeEnabledForDiagnostics(false)") !=
				std::string::npos &&
			source.find("mlLastCompositePreFenceUsForDiagnostics") !=
				std::string::npos &&
			source.find("mlLastCompositeFenceUsForDiagnostics") !=
				std::string::npos,
			"diagnostic composite A/B defaults to production gamma with the synchronization probe disabled");
		Check(source.find("VitaForwardLightUniformWriteSlotCount(") !=
				std::string::npos &&
			source.find("static_cast<float>(lActiveLightCount)") !=
				std::string::npos,
			"renderer bounds active light reads before reducing uniform writes");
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
			source.find("bHistoryNeedsFinalEffects") != std::string::npos &&
			source.find(
				"iTexture *pFinalSceneTexture = bImageTrailHistoryReady") !=
					std::string::npos &&
			source.find("DrawSceneComposite(pFinalSceneTexture)") !=
					std::string::npos &&
			source.find("mbSkipImageTrailAccumulationThisFrame") !=
				std::string::npos &&
			source.find("VitaForwardImageTrailHistoryDimension(") !=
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
			"temporal recurrence clears deterministically, alpha-accumulates before display, takes the cheap composite when no later history effect remains, and yields one accumulation frame to a due shadow refresh");
	}
}

int main()
{
	TestPlanAdmission();
	TestBudgetAndGamma();
	TestSolidTimingSampling();
	TestRendererIntegrationSource();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita forward post policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita forward post policy tests passed\n";
	return EXIT_SUCCESS;
}
