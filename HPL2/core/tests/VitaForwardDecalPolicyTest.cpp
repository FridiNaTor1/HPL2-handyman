/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "graphics/VitaForwardDecalPolicy.h"
#include "impl/VitaGxmForwardShaderSources.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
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
		Check(VitaForwardDecalAlphaCutoff() == 0.01f,
			"forward decals match the deferred 0.01 alpha cutoff");
		Check(VitaForwardStaticSubMeshCanShareBatch(false, false) &&
			!VitaForwardStaticSubMeshCanShareBatch(true, false) &&
			!VitaForwardStaticSubMeshCanShareBatch(false, true) &&
			!VitaForwardStaticSubMeshCanShareBatch(true, true),
			"world reflections and decal material types independently block static batching");
	}

	void TestReusedShaderContract()
	{
		using namespace hpl;
		const eVitaGxmForwardProgram litPrograms[] = {
			eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardProgram_SolidShadow,
			eVitaGxmForwardProgram_SolidCube,
			eVitaGxmForwardProgram_SolidShadowCube,
			eVitaGxmForwardProgram_SolidShadowGobo
		};
		std::string source;
		for(size_t i = 0;
			i < sizeof(litPrograms) / sizeof(litPrograms[0]); ++i)
		{
			cVitaGxmForwardShaderSourceView view;
			Check(VitaGxmGetForwardShaderSource(litPrograms[i],
				eVitaGxmForwardStage_Fragment, view),
				"every lit decal permutation exposes its fragment shader");
			if(view.mpSource == NULL) continue;
			const std::string litSource(view.mpSource, view.mlSourceSize);
			Check(litSource.find("uniform float uAlphaLimit;") !=
					std::string::npos &&
				litSource.find(
					"if(diffuseSample.a<uAlphaLimit)discard;") !=
						std::string::npos,
				"every lit decal permutation applies the shader alpha cutoff");
			if(litPrograms[i] == eVitaGxmForwardProgram_Solid)
				source = litSource;
		}
		Check(!source.empty(),
			"the lit decal path reuses the pinned solid fragment shader");
		if(source.empty()) return;
		Check(source.find("vec3 litColor= vglMul(surfaceDiffuse,uBoxAmbient);") !=
			std::string::npos &&
			source.find("light0+light1+light2+light3") != std::string::npos,
			"reused shader combines box ambient and four local lights");
		Check(source.find(
			"gl_FragColor=vec4(litColor,diffuseSample.a);") !=
				std::string::npos,
			"lit decal RGB retains diffuse alpha for hardware composition");

		cVitaGxmForwardShaderSourceView transView;
		Check(VitaGxmGetForwardShaderSource(
			eVitaGxmForwardProgram_Translucent,
			eVitaGxmForwardStage_Fragment, transView),
			"multiplicative decals expose the translucent fragment shader");
		if(transView.mpSource != NULL)
		{
			const std::string transSource(transView.mpSource,
				transView.mlSourceSize);
			Check(transSource.find("uniform float uAlphaLimit;") !=
					std::string::npos &&
				transSource.find("if(color.a<uAlphaLimit)discard;") !=
					std::string::npos &&
				transSource.find("if(uFogEnabled>0.5)") != std::string::npos &&
				transSource.find(
					"color.rgb+= vglMul((vec3(1.0)-color.rgb),(1.0-finalAlpha));") !=
						std::string::npos &&
				transSource.find(
					"vec3(0.5),(1.0-finalAlpha));") != std::string::npos,
				"multiplicative decals apply the alpha cutoff and fade through fog to their neutral blend values");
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
			source.find("RenderLitDecal(pObject, pMaterial)") !=
				std::string::npos,
			"decal iteration selects the explicit-lighting policy");
		const std::string::size_type begin =
			source.find("void cRendererVitaForward::RenderLitDecal");
		const std::string::size_type end =
			source.find("void cRendererVitaForward::RenderDecals", begin);
		Check(begin != std::string::npos && end != std::string::npos &&
			source.substr(begin, end - begin).find("SelectLightsForObject") !=
				std::string::npos &&
			source.substr(begin, end - begin).find("UploadObjectLights") !=
				std::string::npos &&
			source.substr(begin, end - begin).find("SetupForwardFog") !=
				std::string::npos &&
			source.substr(begin, end - begin).find(
				"eVitaForwardDecalBlendBehavior_Add") != std::string::npos &&
			source.substr(begin, end - begin).find(
				"SetFloat(pVars->mlAlphaLimit") != std::string::npos &&
			source.substr(begin, end - begin).find(
				"VitaForwardDecalAlphaCutoff()") != std::string::npos,
			"lit decals share bounded lights, blend-correct fog and the desktop alpha cutoff");

		const std::string::size_type decalsBegin = end;
		const std::string::size_type decalsEnd =
			source.find("void cRendererVitaForward::RenderTranslucent", decalsBegin);
		const std::string decalLoop =
			decalsBegin != std::string::npos && decalsEnd != std::string::npos
				? source.substr(decalsBegin, decalsEnd - decalsBegin)
				: std::string();
		const std::string::size_type litDraw =
			decalLoop.find("RenderLitDecal(pObject, pMaterial)");
		const std::string::size_type legacyProgram =
			decalLoop.find("SetProgram(mpTransProgram)", litDraw);
		const std::string::size_type legacyDraw =
			decalLoop.find("DrawCurrent()", legacyProgram);
		Check(litDraw != std::string::npos &&
			legacyProgram != std::string::npos &&
			legacyDraw != std::string::npos && legacyProgram < legacyDraw,
			"a lit decal cannot leak its program into a following multiply decal");
		Check(decalLoop.find("SetFloat(mTransVars.mlAlphaLimit") !=
				std::string::npos &&
			decalLoop.find("VitaForwardDecalAlphaCutoff()") !=
				std::string::npos &&
			decalLoop.find("SetupTransFog();") != std::string::npos &&
			decalLoop.find("SetFloat(mTransVars.mlFogEnabled, 0.0f)") ==
				std::string::npos,
			"multiplicative decals retain blend-aware fog and the desktop alpha cutoff");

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
				"pUserData->mbCombine = VitaForwardDecalCanShareLightingBatch(") !=
				std::string::npos &&
			createDecalBody.find(
				"VitaForwardDecalBlendBehaviorFromMaterialBlendMode(") !=
					std::string::npos &&
			createDecalBody.find("pUserData->mbCombine = true") !=
				std::string::npos,
			"map loading batches only policy-approved Vita decals while deferred renderers retain their original batching");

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
	TestReusedShaderContract();
	TestRendererIntegration();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita forward decal policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita forward decal policy tests passed\n";
	return EXIT_SUCCESS;
}
