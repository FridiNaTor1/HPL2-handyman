/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "resources/VitaMaterialTexturePolicy.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#ifndef HPL2_MATERIAL_MANAGER_SOURCE_PATH
#error HPL2_MATERIAL_MANAGER_SOURCE_PATH must identify MaterialManager.cpp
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

	std::string ReadMaterialManagerSource()
	{
		std::ifstream input(HPL2_MATERIAL_MANAGER_SOURCE_PATH,
			std::ios::in | std::ios::binary);
		std::ostringstream source;
		source << input.rdbuf();
		Check(input.good() || input.eof(), "MaterialManager.cpp can be read");
		return source.str();
	}

	void TestSemanticPolicy()
	{
		using namespace hpl;
		const cVitaMaterialTextureSamplingPolicy fixed(false, false, false,
			false);

		Check(VitaMaterialTextureShouldLoad(eMaterialTexture_Diffuse, fixed) &&
			VitaMaterialTextureShouldLoad(eMaterialTexture_Alpha, fixed) &&
			VitaMaterialTextureShouldLoad(eMaterialTexture_Illumination, fixed) &&
			VitaMaterialTextureShouldLoad(eMaterialTexture_DissolveAlpha, fixed) &&
			VitaMaterialTextureShouldLoad(eMaterialTexture_Special, fixed),
			"fixed Vita policy preserves every sampled and indirect material semantic");
		Check(!VitaMaterialTextureShouldLoad(eMaterialTexture_NMap, fixed) &&
			!VitaMaterialTextureShouldLoad(eMaterialTexture_Specular, fixed) &&
			!VitaMaterialTextureShouldLoad(eMaterialTexture_Height, fixed) &&
			!VitaMaterialTextureShouldLoad(eMaterialTexture_CubeMap, fixed) &&
			!VitaMaterialTextureShouldLoad(eMaterialTexture_CubeMapAlpha, fixed),
			"fixed Vita policy rejects only material inputs the renderer cannot sample");

		const cVitaMaterialTextureSamplingPolicy restored(true, true, true, true);
		Check(VitaMaterialTextureShouldLoad(eMaterialTexture_NMap, restored) &&
			VitaMaterialTextureShouldLoad(eMaterialTexture_Specular, restored) &&
			VitaMaterialTextureShouldLoad(eMaterialTexture_Height, restored) &&
			VitaMaterialTextureShouldLoad(eMaterialTexture_CubeMap, restored) &&
			VitaMaterialTextureShouldLoad(eMaterialTexture_CubeMapAlpha, restored),
			"explicitly restored renderer features retain all of their authored inputs");
		Check(!VitaMaterialTextureShouldLoad(eMaterialTexture_LastEnum, restored),
			"the enum sentinel is never treated as a loadable texture unit");
	}

	void TestCompiledFeaturePolicy()
	{
		using namespace hpl;
		const cVitaMaterialTextureSamplingPolicy active =
			VitaActiveMaterialTextureSamplingPolicy();
		Check(!active.mbNormalMaps && !active.mbSpecularMaps &&
			!active.mbParallaxMaps,
			"the fixed Vita renderer omits normal, specular and parallax inputs");
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
		Check(active.mbCubeMaps &&
			VitaMaterialTextureShouldLoad(eMaterialTexture_CubeMap) &&
			VitaMaterialTextureShouldLoad(eMaterialTexture_CubeMapAlpha),
			"a compiled cubemap renderer retains both authored cubemap inputs");
#else
		Check(!active.mbCubeMaps &&
			!VitaMaterialTextureShouldLoad(eMaterialTexture_CubeMap) &&
			!VitaMaterialTextureShouldLoad(eMaterialTexture_CubeMapAlpha),
			"the retail renderer omits cubemap inputs with the program family");
#endif
	}

	void TestMaterialManagerIntegration()
	{
		const std::string source = ReadMaterialManagerSource();
		const std::string::size_type loop = source.find(
			"pMatType->GetUsedTextureNum()");
		const std::string::size_type semantic = source.find(
			"VitaMaterialTextureShouldLoad(pUsedTexture->mType)", loop);
		const std::string::size_type lookup = source.find(
			"GetTextureString(pUsedTexture->mType)", loop);
		const std::string::size_type filename = source.find(
			"tString sFile =", loop);
		Check(loop != std::string::npos && semantic != std::string::npos &&
			lookup != std::string::npos && filename != std::string::npos &&
			loop < semantic && semantic < lookup && lookup < filename,
			"semantic admission runs before XML lookup and filename resolution");
		Check(source.find(
			"#include \"resources/VitaMaterialTexturePolicy.h\"") !=
			std::string::npos,
			"MaterialManager uses the shared semantic policy");
		if(loop != std::string::npos && semantic != std::string::npos &&
			loop < semantic)
		{
			const std::string admission = source.substr(loop, semantic - loop);
			Check(admission.find("sFile") == std::string::npos &&
				admission.find(".dds") == std::string::npos,
				"material-slot admission never relies on asset filenames");
		}
	}
}

int main()
{
	TestSemanticPolicy();
	TestCompiledFeaturePolicy();
	TestMaterialManagerIntegration();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita material texture policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita material texture policy tests passed\n";
	return EXIT_SUCCESS;
}
