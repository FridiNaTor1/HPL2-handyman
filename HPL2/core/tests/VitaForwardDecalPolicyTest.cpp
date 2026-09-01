/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "graphics/VitaForwardDecalPolicy.h"
#include "impl/VitaGxmForwardShaderSources.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>

#ifndef HPL2_VITA_FORWARD_SOURCE_PATH
#error HPL2_VITA_FORWARD_SOURCE_PATH must identify RendererVitaForward.cpp
#endif

#ifndef HPL2_VITA_WORLD_LOADER_SOURCE_PATH
#error HPL2_VITA_WORLD_LOADER_SOURCE_PATH must identify WorldLoaderHplMap.cpp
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

	std::string ReadWorldLoaderSource()
	{
		std::ifstream input(HPL2_VITA_WORLD_LOADER_SOURCE_PATH,
			std::ios::in | std::ios::binary);
		std::ostringstream source;
		source << input.rdbuf();
		Check(input.good() || input.eof(),
			"WorldLoaderHplMap.cpp can be read");
		return source.str();
	}

	void TestBlendClassification()
	{
		using namespace hpl;
		Check(VitaForwardDecalBlendBehaviorFromMaterialBlendMode(
			eMaterialBlendMode_None) ==
				eVitaForwardDecalBlendBehavior_Replace &&
			VitaForwardDecalBlendBehaviorFromMaterialBlendMode(
				eMaterialBlendMode_Add) ==
				eVitaForwardDecalBlendBehavior_Add &&
			VitaForwardDecalBlendBehaviorFromMaterialBlendMode(
				eMaterialBlendMode_Mul) ==
				eVitaForwardDecalBlendBehavior_Multiply &&
			VitaForwardDecalBlendBehaviorFromMaterialBlendMode(
				eMaterialBlendMode_MulX2) ==
				eVitaForwardDecalBlendBehavior_MultiplyX2 &&
			VitaForwardDecalBlendBehaviorFromMaterialBlendMode(
				eMaterialBlendMode_Alpha) ==
				eVitaForwardDecalBlendBehavior_Alpha &&
			VitaForwardDecalBlendBehaviorFromMaterialBlendMode(
				eMaterialBlendMode_PremulAlpha) ==
				eVitaForwardDecalBlendBehavior_PremultipliedAlpha &&
			VitaForwardDecalBlendBehaviorFromMaterialBlendMode(
				eMaterialBlendMode_LastEnum) ==
				eVitaForwardDecalBlendBehavior_Invalid,
			"engine blend modes map exhaustively onto decal behavior");
		Check(VitaForwardDecalUsesExplicitLighting(
			eVitaForwardDecalBlendBehavior_Replace),
			"opaque replacement decals receive forward lighting");
		Check(VitaForwardDecalUsesExplicitLighting(
			eVitaForwardDecalBlendBehavior_Add),
			"additive decals shade their source contribution");
		Check(VitaForwardDecalUsesExplicitLighting(
			eVitaForwardDecalBlendBehavior_Alpha),
			"alpha decals shade RGB while preserving authored alpha");
		Check(VitaForwardDecalUsesExplicitLighting(
			eVitaForwardDecalBlendBehavior_PremultipliedAlpha),
			"premultiplied-alpha decals shade their source contribution");
		Check(!VitaForwardDecalUsesExplicitLighting(
			eVitaForwardDecalBlendBehavior_Multiply) &&
			!VitaForwardDecalUsesExplicitLighting(
				eVitaForwardDecalBlendBehavior_MultiplyX2),
			"multiplicative decals inherit destination lighting exactly once");
		Check(!VitaForwardDecalUsesExplicitLighting(
			eVitaForwardDecalBlendBehavior_Invalid),
			"invalid blend modes fail closed onto the unlit blend path");
		Check(VitaForwardDecalCanShareLightingBatch(
				eVitaForwardDecalBlendBehavior_Multiply) &&
			VitaForwardDecalCanShareLightingBatch(
				eVitaForwardDecalBlendBehavior_MultiplyX2),
			"multiplicative decals can share a static batch");
		Check(!VitaForwardDecalCanShareLightingBatch(
				eVitaForwardDecalBlendBehavior_Replace) &&
			!VitaForwardDecalCanShareLightingBatch(
				eVitaForwardDecalBlendBehavior_Add) &&
			!VitaForwardDecalCanShareLightingBatch(
				eVitaForwardDecalBlendBehavior_Alpha) &&
			!VitaForwardDecalCanShareLightingBatch(
				eVitaForwardDecalBlendBehavior_PremultipliedAlpha) &&
			!VitaForwardDecalCanShareLightingBatch(
				eVitaForwardDecalBlendBehavior_Invalid),
			"source-contributing decals keep independent lighting bounds");
		Check(VitaForwardStaticSubMeshCanShareBatch(false, false) &&
			!VitaForwardStaticSubMeshCanShareBatch(true, false) &&
			!VitaForwardStaticSubMeshCanShareBatch(false, true) &&
			!VitaForwardStaticSubMeshCanShareBatch(true, true),
			"world reflections and decal material types independently block static batching");
	}

	void TestSpatialLightingBatchPolicy()
	{
		using namespace hpl;
		cVitaForwardDecalBatchCell origin;
		cVitaForwardDecalBatchCell positive;
		cVitaForwardDecalBatchCell negative;
		Check(VitaForwardDecalBuildBatchCell(0.0f, 0.49f, 0.5f,
			origin) && origin.mlX == 0 && origin.mlY == 0 && origin.mlZ == 1,
			"positive coordinates use half-open 0.5 metre cells");
		Check(VitaForwardDecalBuildBatchCell(0.5f, 1.0f, 1.5f,
			positive) && positive.mlX == 1 && positive.mlY == 2 &&
			positive.mlZ == 3,
			"positive cell boundaries quantize exactly");
		Check(VitaForwardDecalBuildBatchCell(-0.01f, -0.5f, -0.51f,
			negative) && negative.mlX == -1 && negative.mlY == -1 &&
			negative.mlZ == -2,
			"negative coordinates use floor rather than truncation");
		Check(!VitaForwardDecalBuildBatchCell(
			std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f, origin) &&
			!VitaForwardDecalBuildBatchCell(
				std::numeric_limits<float>::infinity(), 0.0f, 0.0f, origin),
			"non-finite coordinates fail closed instead of producing a batch key");
		Check(VitaForwardDecalBatchCellsMatch(
				cVitaForwardDecalBatchCell(1, 2, 3),
				cVitaForwardDecalBatchCell(1, 2, 3)) &&
			!VitaForwardDecalBatchCellsMatch(
				cVitaForwardDecalBatchCell(1, 2, 3),
				cVitaForwardDecalBatchCell(1, 2, 4)),
			"spatial batch keys match only in all three dimensions");
		Check(VitaForwardDecalBatchCellLess(
				cVitaForwardDecalBatchCell(-1, 9, 9),
				cVitaForwardDecalBatchCell(0, 0, 0)) &&
			VitaForwardDecalBatchCellLess(
				cVitaForwardDecalBatchCell(0, 1, 9),
				cVitaForwardDecalBatchCell(0, 2, 0)) &&
			!VitaForwardDecalBatchCellLess(
				cVitaForwardDecalBatchCell(0, 2, 0),
				cVitaForwardDecalBatchCell(0, 2, 0)),
			"batch keys provide a strict lexicographic ordering");
		Check(VitaForwardDecalCanShareSpatialLightingBatch(
				eVitaForwardDecalBlendBehavior_Alpha) &&
			!VitaForwardDecalCanShareSpatialLightingBatch(
				eVitaForwardDecalBlendBehavior_Add) &&
			!VitaForwardDecalCanShareSpatialLightingBatch(
				eVitaForwardDecalBlendBehavior_Replace) &&
			!VitaForwardDecalCanShareSpatialLightingBatch(
				eVitaForwardDecalBlendBehavior_PremultipliedAlpha) &&
			!VitaForwardDecalCanShareSpatialLightingBatch(
				eVitaForwardDecalBlendBehavior_Multiply) &&
			!VitaForwardDecalCanShareSpatialLightingBatch(
				eVitaForwardDecalBlendBehavior_Invalid),
			"only authored alpha decals use the first bounded spatial lighting batch policy");
	}

	void TestDedicatedShaderContract()
	{
		using namespace hpl;
		const eVitaGxmForwardProgram ordinaryPrograms[] = {
			eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardProgram_SolidShadow,
			eVitaGxmForwardProgram_SolidShadowGobo
		};
		for(size_t i = 0;
			i < sizeof(ordinaryPrograms) / sizeof(ordinaryPrograms[0]); ++i)
		{
			cVitaGxmForwardShaderSourceView view;
			Check(VitaGxmGetForwardShaderSource(ordinaryPrograms[i],
				eVitaGxmForwardStage_Fragment, view),
				"every ordinary solid permutation exposes its fragment shader");
			if(view.mpSource == NULL) continue;
			const std::string source(view.mpSource, view.mlSourceSize);
			Check(source.find("uniform float uAlphaLimit;") ==
					std::string::npos &&
				source.find("if(diffuseSample.a<0.01)discard;") ==
						std::string::npos,
				"decal alpha policy leaves ordinary solid sources byte-for-byte independent");
		}

		const eVitaGxmForwardProgram decalPrograms[] = {
			eVitaGxmForwardProgram_LitDecal,
			eVitaGxmForwardProgram_LitDecalShadow,
			eVitaGxmForwardProgram_LitDecalShadowGobo
		};
		for(size_t i = 0;
			i < sizeof(decalPrograms) / sizeof(decalPrograms[0]); ++i)
		{
			cVitaGxmForwardShaderSourceView view;
			Check(VitaGxmGetForwardShaderSource(decalPrograms[i],
				eVitaGxmForwardStage_Fragment, view),
				"every dedicated lit-decal permutation exposes its fragment shader");
			if(view.mpSource == NULL) continue;
			const std::string source(view.mpSource, view.mlSourceSize);
			const std::string::size_type cutoff =
				source.find("if(diffuseSample.a<0.01)discard;");
			const std::string::size_type fog =
				source.find("float fog=FogAmount();", cutoff);
			const bool fixedBase = decalPrograms[i] ==
				eVitaGxmForwardProgram_LitDecal;
			const std::string::size_type lighting = source.find(fixedBase
				? "vec3 surfaceDiffuse=diffuseSample.rgb;"
				: "vec3 normal=normalize(vViewNormal);", cutoff);
			Check(cutoff != std::string::npos &&
				fog != std::string::npos && cutoff < fog &&
				lighting != std::string::npos && cutoff < lighting &&
				source.find("uAlphaLimit") == std::string::npos,
				"fixed decal cutoff runs before fog and lighting without a dynamic uniform");
			Check(source.find(
					"vec3 litColor= vglMul(surfaceDiffuse,uBoxAmbient);") !=
						std::string::npos &&
				(fixedBase
					? source.find("litColor+=light0;") != std::string::npos
					: source.find("light0+light1+light2+light3") !=
						std::string::npos) &&
				source.find(
					"gl_FragColor=vec4(litColor,diffuseSample.a);") !=
						std::string::npos,
				"dedicated decal shaders retain ambient, compiled lights and authored alpha");
		}

		cVitaGxmForwardShaderSourceView transView;
		Check(VitaGxmGetForwardShaderSource(
			eVitaGxmForwardProgram_Translucent,
			eVitaGxmForwardStage_Fragment, transView),
			"multiplicative decals expose the translucent fragment shader");
		if(transView.mpSource != NULL)
		{
			const std::string transSource(transView.mpSource,
				transView.mlSourceSize);
			Check(transSource.find("uniform float uAlphaLimit;") ==
					std::string::npos &&
				transSource.find("if(color.a<uAlphaLimit)discard;") ==
					std::string::npos &&
				transSource.find("if(uFogEnabled>0.5)") != std::string::npos &&
				transSource.find(
					"color.rgb+= vglMul((vec3(1.0)-color.rgb),(1.0-finalAlpha));") !=
						std::string::npos &&
				transSource.find(
					"vec3(0.5),(1.0-finalAlpha));") != std::string::npos,
				"multiplicative decals avoid the regressing dynamic cutoff and fade through fog to their neutral blend values");
		}
	}

	void TestRendererIntegration()
	{
		const std::string source = ReadRendererSource();
		Check(source.find("VitaForwardDecalUsesExplicitLighting") !=
				std::string::npos &&
			source.find(
				"VitaForwardDecalBlendBehaviorFromMaterialBlendMode(") !=
				std::string::npos &&
			source.find("RenderLitDecal(pObject, pMaterial,") !=
				std::string::npos,
			"decal iteration selects the explicit-lighting policy");
		const std::string::size_type begin =
			source.find("void cRendererVitaForward::RenderLitDecal");
		const std::string::size_type end =
			source.find("void cRendererVitaForward::RenderDecals", begin);
		const std::string litBody =
			begin != std::string::npos && end != std::string::npos
				? source.substr(begin, end - begin) : std::string();
		Check(begin != std::string::npos && end != std::string::npos &&
			litBody.find("SelectLightsForObject") !=
				std::string::npos &&
			litBody.find("UploadObjectLights") !=
				std::string::npos &&
			litBody.find("SetupForwardFog") !=
				std::string::npos &&
			litBody.find(
				"eVitaForwardDecalBlendBehavior_Add") != std::string::npos &&
			litBody.find("mlAlphaLimit") ==
				std::string::npos,
			"lit decals retain bounded lights and blend-correct fog without dynamic cutoff state");
		Check(litBody.find("pProgram = mpLitDecalProgram") !=
				std::string::npos &&
			litBody.find("pProgram = mpLitDecalShadowProgram") !=
				std::string::npos &&
			litBody.find("pProgram = mpLitDecalShadowGoboProgram") !=
				std::string::npos &&
			litBody.find("pProgram = mpForwardProgram") == std::string::npos &&
			source.find("CreateInlineProgram(\"VitaForwardLitDecal\"") !=
				std::string::npos &&
			source.find("\"VitaForwardLitDecalShadow\"") !=
				std::string::npos &&
			source.find("\"VitaForwardLitDecalShadowGobo\"") !=
				std::string::npos,
			"lit decal rendering selects only its dedicated base, shadow and gobo programs");

		const std::string::size_type decalsBegin = end;
		const std::string::size_type decalsEnd =
			source.find("void cRendererVitaForward::RenderTranslucent", decalsBegin);
		const std::string decalLoop =
			decalsBegin != std::string::npos && decalsEnd != std::string::npos
				? source.substr(decalsBegin, decalsEnd - decalsBegin)
				: std::string();
		const std::string::size_type litDraw =
			decalLoop.find("RenderLitDecal(pObject, pMaterial,");
		const std::string::size_type legacyProgram =
			decalLoop.find("SetProgram(mpTransProgram)", litDraw);
		const std::string::size_type legacyDraw =
			decalLoop.find("DrawCurrent()", legacyProgram);
		Check(litDraw != std::string::npos &&
			legacyProgram != std::string::npos &&
			legacyDraw != std::string::npos && legacyProgram < legacyDraw,
			"a lit decal cannot leak its program into a following multiply decal");
		Check(decalLoop.find("mpLitDecalProgram != NULL") !=
				std::string::npos &&
			decalLoop.find("mlAlphaLimit") == std::string::npos &&
			decalLoop.find("SetupTransFog(mpTransProgram, mTransVars);") !=
				std::string::npos &&
			decalLoop.find("SetFloat(mTransVars.mlFogEnabled, 0.0f)") ==
				std::string::npos,
			"multiplicative decals retain blend-aware fog without reintroducing the dynamic cutoff");

		const std::string worldLoader = ReadWorldLoaderSource();
		const std::string::size_type createStaticObject =
			worldLoader.find("void cWorldLoaderHplMap::CreateStaticObjectEntity");
		const std::string::size_type createPrimitive =
			worldLoader.find("void cWorldLoaderHplMap::CreatePrimitive",
				createStaticObject);
		const std::string::size_type createDecal =
			worldLoader.find("void cWorldLoaderHplMap::CreateDecal",
				createPrimitive);
		const std::string::size_type nextFunction =
			worldLoader.find("static cMeshEntity* GetAndRemoveMeshEntity",
				createDecal);
		const std::string createDecalBody =
			createDecal != std::string::npos && nextFunction != std::string::npos
				? worldLoader.substr(createDecal, nextFunction - createDecal)
				: std::string();
		Check(createDecalBody.find(
				"VitaForwardDecalCanShareLightingBatch(blendBehavior)") !=
				std::string::npos &&
			createDecalBody.find(
				"VitaForwardDecalBlendBehaviorFromMaterialBlendMode(") !=
					std::string::npos &&
			createDecalBody.find(
				"VitaForwardDecalCanShareSpatialLightingBatch(blendBehavior)") !=
					std::string::npos &&
			createDecalBody.find("VitaForwardDecalBuildBatchCell(") !=
				std::string::npos &&
			createDecalBody.find("pUserData->mbCombine = true") !=
				std::string::npos,
			"map loading spatially bounds source-lit Vita decals while deferred renderers retain their original batching");
		Check(worldLoader.find("VitaStaticLightingBatchExtentFits(") !=
				std::string::npos &&
			worldLoader.find("VitaStaticLightingBatchCellsMatch(") !=
				std::string::npos &&
			worldLoader.find("pCurrentObjectUserData->mbCombine == false") !=
				std::string::npos,
			"the combination pass caps actual batch extent and isolates both sides of non-combinable runs");

		const std::string staticObjectBody =
			createStaticObject != std::string::npos &&
			createPrimitive != std::string::npos
				? worldLoader.substr(createStaticObject,
					createPrimitive - createStaticObject) : std::string();
		const std::string primitiveBody =
			createPrimitive != std::string::npos && createDecal != std::string::npos
				? worldLoader.substr(createPrimitive,
					createDecal - createPrimitive) : std::string();
		Check(worldLoader.find("apMaterial->GetType()->IsDecal()") !=
				std::string::npos &&
			worldLoader.find("VitaForwardStaticSubMeshCanShareBatch(") !=
				std::string::npos,
			"the Vita loader helper recognizes decal material types");
		Check(staticObjectBody.find(
				"VitaMapStaticSubMeshCanShareBatch(pSubMesh, pMaterial)") !=
					std::string::npos &&
			primitiveBody.find(
				"VitaMapStaticSubMeshCanShareBatch(pSubMesh, pMaterial)") !=
					std::string::npos,
			"static objects and primitives both reject decal-material batching");
	}
}

int main()
{
	TestBlendClassification();
	TestSpatialLightingBatchPolicy();
	TestDedicatedShaderContract();
	TestRendererIntegration();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita forward decal policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita forward decal policy tests passed\n";
	return EXIT_SUCCESS;
}
