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
		inputs.mlMaximumTextureUnits = 2;
		inputs.mbRequestedTargetIsDisplay = true;
		cVitaForwardPostPlan plan;
		Check(VitaForwardBuildPostPlan(inputs, plan) && plan.mbEnabled &&
			plan.mlSceneWidth == 960 && plan.mlSceneHeight == 544 &&
			plan.mlBloomWidth == 240 && plan.mlBloomHeight == 136,
			"native display builds the fixed full/quarter-resolution plan");

		inputs.mlMaximumTextureUnits = 1;
		Check(!VitaForwardBuildPostPlan(inputs, plan) && !plan.mbEnabled,
			"a backend without fragment units zero and one fails closed");
		inputs.mlMaximumTextureUnits = 2;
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
		Check(kVitaForwardBloomWidth * 4 == kVitaForwardSceneWidth &&
			kVitaForwardBloomHeight * 4 == kVitaForwardSceneHeight,
			"bloom storage is exactly quarter resolution on both axes");
		Check(VitaForwardPostRequiredSceneCount(false) == 6 &&
			VitaForwardPostRequiredSceneCount(true) == 8 &&
			VitaForwardPostSceneBudgetFits(false) &&
			VitaForwardPostSceneBudgetFits(true),
			"one shadow refresh plus four post transitions fits eight scenes");
		Check(VitaForwardPresentedCaptureSceneCount() == 0 &&
			VitaForwardPostAndPresentedCaptureSceneCount(false) == 6 &&
			VitaForwardPostAndPresentedCaptureSceneCount(true) == 8 &&
			VitaForwardPostAndPresentedCaptureBudgetFits(false) &&
			VitaForwardPostAndPresentedCaptureBudgetFits(true),
			"completed-display capture adds no scene even after a shadow refresh");
		Check(kVitaForwardPostMaximumTextureUnit == 1 &&
			kVitaForwardBloomThreshold > 0.5f &&
			kVitaForwardBloomThreshold < 1.0f &&
			kVitaForwardBloomIntensity > 0.0f &&
			kVitaForwardBloomIntensity <= 0.25f,
			"post sampling is bounded and bloom stays subtle");
		Check(NearlyEqual(VitaForwardSceneInverseGamma(true, 2.0f), 1.0f) &&
			NearlyEqual(VitaForwardSceneInverseGamma(false, 2.0f), 0.5f) &&
			NearlyEqual(VitaForwardCompositeInverseGamma(2.0f), 0.5f) &&
			NearlyEqual(VitaForwardCompositeInverseGamma(0.0f), 100.0f),
			"scene color defers gamma exactly once while direct fallback retains it");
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
			source.find("kVitaForwardSceneWidth") != std::string::npos &&
			source.find("kVitaForwardBloomWidth") != std::string::npos &&
			source.find("CreateDepthStencilBuffer") != std::string::npos,
			"renderer allocates fixed RGBA8 scene/bloom storage with scene depth");
		Check(source.find("CopyFrameBufferToTexure") == std::string::npos,
			"renderer never performs a synchronous framebuffer copy");
		Check(source.find("VitaForwardSceneInverseGamma") != std::string::npos &&
			source.find("VitaForwardCompositeInverseGamma") != std::string::npos,
			"renderer routes gamma through the one-transfer policy");
		Check(source.find(
			"afBloomIntensity > 0.0f ? mpBloomTextures[0] :") !=
				std::string::npos &&
			source.find("mpSceneColorTexture);") != std::string::npos,
			"failure composite binds known-valid scene color instead of an "
			"uninitialized bloom target");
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
