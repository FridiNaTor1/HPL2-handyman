/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "graphics/VitaForwardFalloffPolicy.h"

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#ifndef HPL2_LIGHT_SOURCE_PATH
#error HPL2_LIGHT_SOURCE_PATH must identify Light.cpp
#endif
#ifndef HPL2_LIGHT_SPOT_SOURCE_PATH
#error HPL2_LIGHT_SPOT_SOURCE_PATH must identify LightSpot.cpp
#endif
#ifndef HPL2_ENGINE_FILE_LOADING_SOURCE_PATH
#error HPL2_ENGINE_FILE_LOADING_SOURCE_PATH must identify EngineFileLoading.cpp
#endif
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

	bool NearlyRetailByte(float afActual, int alExpectedByte)
	{
		return std::fabs(afActual - static_cast<float>(alExpectedByte) /
			255.0f) <= 1.01f / 255.0f;
	}

	std::string ReadFile(const char *apPath)
	{
		std::ifstream input(apPath, std::ios::in | std::ios::binary);
		std::ostringstream text;
		text << input.rdbuf();
		Check(input.good() || input.eof(), "source wiring file can be read");
		return text.str();
	}

	void TestClassification()
	{
		using namespace hpl;
		Check(VitaForwardClassifyFalloffMap(NULL) ==
			eVitaForwardFalloffMode_Core &&
			VitaForwardClassifyFalloffMap("") ==
				eVitaForwardFalloffMode_Core &&
			VitaForwardClassifyFalloffMap("core_falloff_linear.png") ==
				eVitaForwardFalloffMode_Core,
			"empty and core maps select the retail default curve");
		Check(VitaForwardClassifyFalloffMap(
			"E:\\Lux\\LIGHTS\\LIGHT_FALLOFF_SHORT_FADE.TGA") ==
				eVitaForwardFalloffMode_ShortFade &&
			VitaForwardClassifyFalloffMap(
				"lights/light_falloff_short_fade.tga") ==
				eVitaForwardFalloffMode_ShortFade,
			"short-fade matching ignores case, directory and extension");
		Check(VitaForwardClassifyFalloffMap(
			"lights/FALLOFF_INSTANT_FADE.TGA") ==
				eVitaForwardFalloffMode_InstantFade,
			"instant-fade matching ignores case, directory and extension");
		Check(VitaForwardFalloffMapIsKnown("") &&
			VitaForwardFalloffMapIsKnown("core_falloff_linear") &&
			VitaForwardFalloffMapIsKnown("lights/light_falloff_short_fade.tga") &&
			!VitaForwardFalloffMapIsKnown("custom/unknown_falloff.tga") &&
			VitaForwardClassifyFalloffMap("custom/unknown_falloff.tga") ==
				eVitaForwardFalloffMode_Core,
			"unknown authored maps are detectable and conservatively use core");
		Check(VitaForwardClassifyFalloffMap(
			"custom/my_not_short_fade.tga") ==
				eVitaForwardFalloffMode_Core &&
			!VitaForwardFalloffMapIsKnown(
				"custom/my_not_short_fade.tga") &&
			VitaForwardClassifyFalloffMap(
				"custom/not_falloff_instant_fade.tga") ==
				eVitaForwardFalloffMode_Core,
			"substring lookalikes cannot impersonate a retail falloff basename");
	}

	void TestRetailCurveSamples()
	{
		using namespace hpl;
		struct cSample
		{
			eVitaForwardFalloffMode mMode;
			int mlTexel;
			int mlExpectedByte;
		};
		const cSample samples[] = {
			{ eVitaForwardFalloffMode_Core, 0, 255 },
			{ eVitaForwardFalloffMode_Core, 14, 255 },
			{ eVitaForwardFalloffMode_Core, 64, 215 },
			{ eVitaForwardFalloffMode_Core, 128, 137 },
			{ eVitaForwardFalloffMode_Core, 192, 56 },
			{ eVitaForwardFalloffMode_Core, 255, 1 },
			{ eVitaForwardFalloffMode_ShortFade, 192, 255 },
			{ eVitaForwardFalloffMode_ShortFade, 208, 203 },
			{ eVitaForwardFalloffMode_ShortFade, 223, 128 },
			{ eVitaForwardFalloffMode_ShortFade, 240, 43 },
			{ eVitaForwardFalloffMode_ShortFade, 253, 0 },
			{ eVitaForwardFalloffMode_InstantFade, 0, 252 },
			{ eVitaForwardFalloffMode_InstantFade, 245, 252 },
			{ eVitaForwardFalloffMode_InstantFade, 247, 201 },
			{ eVitaForwardFalloffMode_InstantFade, 249, 126 },
			{ eVitaForwardFalloffMode_InstantFade, 251, 51 },
			{ eVitaForwardFalloffMode_InstantFade, 253, 0 }
		};
		for(unsigned int i = 0; i < sizeof(samples) / sizeof(samples[0]); ++i)
		{
			const float coordinate = static_cast<float>(samples[i].mlTexel) /
				255.0f;
			Check(NearlyRetailByte(VitaForwardEvaluateFalloff(samples[i].mMode,
				coordinate), samples[i].mlExpectedByte),
				"analytic curve matches a pinned retail texture sample");
		}

		float previous = 2.0f;
		for(int i = 0; i <= 256; ++i)
		{
			const float value = VitaForwardEvaluateFalloff(
				eVitaForwardFalloffMode_Core, static_cast<float>(i) / 256.0f);
			Check(value <= previous && value >= 0.0f && value <= 1.0f,
				"core envelope is bounded and monotonically decreasing");
			previous = value;
		}
		Check(VitaForwardEvaluateFalloff(eVitaForwardFalloffMode_ShortFade,
			0.75f) > 0.99f &&
			VitaForwardEvaluateFalloff(eVitaForwardFalloffMode_Core, 0.75f) <
				0.25f,
			"short fade preserves authored energy until its late-radius window");
	}

	void TestPackedShaderAbi()
	{
		using namespace hpl;
		for(int radial = 0; radial < eVitaForwardFalloffMode_Count; ++radial)
		{
			for(int spot = 0; spot < eVitaForwardFalloffMode_Count; ++spot)
			{
				const int packed = VitaForwardPackFalloffModes(
					static_cast<eVitaForwardFalloffMode>(radial),
					static_cast<eVitaForwardFalloffMode>(spot));
				Check(VitaForwardUnpackRadialFalloffMode(packed) == radial &&
					VitaForwardUnpackSpotFalloffMode(packed) == spot,
					"one exact scalar round-trips both three-state modes");
			}
		}
		Check(VitaForwardUnpackRadialFalloffMode(-1) ==
			eVitaForwardFalloffMode_Core &&
			VitaForwardUnpackSpotFalloffMode(9) ==
				eVitaForwardFalloffMode_Core,
			"invalid packed values fail closed to the core curve");
	}

	void TestSourceWiring()
	{
		const std::string light = ReadFile(HPL2_LIGHT_SOURCE_PATH);
		const std::string spot = ReadFile(HPL2_LIGHT_SPOT_SOURCE_PATH);
		const std::string loader = ReadFile(HPL2_ENGINE_FILE_LOADING_SOURCE_PATH);
		const std::string renderer = ReadFile(HPL2_VITA_FORWARD_SOURCE_PATH);
		Check(light.find("SetVitaFalloffMapName(sFalloffImage);") !=
			std::string::npos &&
			light.find("unknown radial falloff map") != std::string::npos,
			"legacy light XML classifies FalloffImage and logs unknown maps");
		Check(spot.find("mVitaSpotFalloffMode = eVitaForwardFalloffMode_Core;") !=
			std::string::npos &&
			spot.find("unknown spotlight falloff map") != std::string::npos,
			"spotlights retain a default mode and log unknown authored maps");
		Check(loader.find("SetVitaFalloffMapName(sFalloffMap);") !=
			std::string::npos &&
			loader.find("SetVitaSpotFalloffMapName(sSpotFalloffMap);") !=
				std::string::npos &&
			loader.find("Create1D(sFalloffMap,true)") != std::string::npos &&
			loader.find("Create1D(sSpotFalloffMap,true)") != std::string::npos,
			"map XML classifies both modes on Vita and preserves desktop loading");
		Check(renderer.find(
			"VitaForwardEvaluateFalloff(apLight->GetVitaFalloffMode()") !=
				std::string::npos &&
			renderer.find("VitaForwardPackFalloffModes(") != std::string::npos &&
			renderer.find("GetVitaSpotFalloffMode()") != std::string::npos &&
			renderer.find("GetVariableId(\"uLightFalloffModes\")") !=
				std::string::npos &&
			renderer.find("SetVec4f(vars.mlLightFalloffModes") !=
				std::string::npos,
			"selection, radial scoring and all solid programs share the packed ABI");
	}
}

int main()
{
	TestClassification();
	TestRetailCurveSamples();
	TestPackedShaderAbi();
	TestSourceWiring();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita forward falloff test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita forward falloff policy tests passed\n";
	return EXIT_SUCCESS;
}
