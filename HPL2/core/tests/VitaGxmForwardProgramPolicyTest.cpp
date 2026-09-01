/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "impl/VitaGxmForwardProgramPolicy.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#ifndef HPL2_VITA_FORWARD_SOURCE_PATH
#error HPL2_VITA_FORWARD_SOURCE_PATH must identify RendererVitaForward.cpp
#endif

namespace
{
	int gFailures = 0;

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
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

	hpl::cVitaGxmForwardReflectedParameter MakeParameter(
		const char *apName, hpl::eVitaGxmForwardStage aStage,
		hpl::eVitaGxmForwardParameterCategory aCategory,
		uint32_t alComponents, uint32_t alArraySize,
		uint32_t alResourceIndex = 0, bool abSamplerCube = false,
		hpl::eVitaGxmForwardVertexSemantic aSemantic =
			hpl::eVitaGxmForwardVertexSemantic_None,
		uint32_t alSemanticIndex = 0)
	{
		hpl::cVitaGxmForwardReflectedParameter parameter;
		parameter.mpName = apName;
		parameter.mStage = aStage;
		parameter.mCategory = aCategory;
		parameter.mScalarType = hpl::eVitaGxmForwardScalarType_F32;
		parameter.mlComponentCount = alComponents;
		parameter.mlArraySize = alArraySize;
		parameter.mlResourceIndex = alResourceIndex;
		parameter.mSemantic = aSemantic;
		parameter.mlSemanticIndex = alSemanticIndex;
		parameter.mbSamplerCube = abSamplerCube;
		return parameter;
	}

	std::vector<hpl::cVitaGxmForwardReflectedParameter> BuildReflection(
		hpl::eVitaGxmForwardProgram aProgram)
	{
		using namespace hpl;
		std::vector<cVitaGxmForwardReflectedParameter> parameters;
		const uint32_t attributeCount = VitaGxmGetForwardAttributeCount(aProgram);
		for(uint32_t i = 0; i < attributeCount; ++i)
		{
			const cVitaGxmForwardAttributeContract *pAttribute =
				VitaGxmGetForwardAttribute(aProgram, i);
			/* Captured VitaShaRK programs expose float3 inputs as float4 regs. */
			parameters.push_back(MakeParameter(pAttribute->mpName,
				eVitaGxmForwardStage_Vertex,
				eVitaGxmForwardParameterCategory_Attribute, 4, 1, i));
		}

		for(uint32_t stage = eVitaGxmForwardStage_Vertex;
			stage <= eVitaGxmForwardStage_Fragment; ++stage)
		{
			const eVitaGxmForwardStage shaderStage =
				static_cast<eVitaGxmForwardStage>(stage);
			const uint32_t uniformCount =
				VitaGxmGetForwardUniformCount(aProgram, shaderStage);
			for(uint32_t i = 0; i < uniformCount; ++i)
			{
				const cVitaGxmForwardUniformContract *pUniform =
					VitaGxmGetForwardUniform(aProgram, shaderStage, i);
				uint32_t components = 0;
				uint32_t arraySize = 0;
				Check(VitaGxmForwardShapeLayout(pUniform->mShape, components,
					arraySize), "every contract value shape has a GXM layout");
				parameters.push_back(MakeParameter(pUniform->mpName, shaderStage,
					eVitaGxmForwardParameterCategory_Uniform, components,
					arraySize));
			}
		}

		const uint32_t samplerCount = VitaGxmGetForwardSamplerCount(aProgram);
		for(uint32_t i = 0; i < samplerCount; ++i)
		{
			const cVitaGxmForwardSamplerContract *pSampler =
				VitaGxmGetForwardSampler(aProgram, i);
			parameters.push_back(MakeParameter(pSampler->mpName,
				eVitaGxmForwardStage_Fragment,
				eVitaGxmForwardParameterCategory_Sampler, 4, 1,
				pSampler->mlTextureUnit,
				pSampler->mDimension == eVitaGxmForwardSamplerDimension_Cube));
		}
		return parameters;
	}

	size_t FindParameter(
		const std::vector<hpl::cVitaGxmForwardReflectedParameter>& avParameters,
		const char *apName, hpl::eVitaGxmForwardStage aStage)
	{
		for(size_t i = 0; i < avParameters.size(); ++i)
		{
			if(avParameters[i].mStage == aStage &&
			hpl::VitaGxmForwardNameEquals(avParameters[i].mpName, apName))
				return i;
		}
		return avParameters.size();
	}

	void CheckUniform(hpl::eVitaGxmForwardProgram aProgram,
		hpl::eVitaGxmForwardStage aStage, const char *apName,
		hpl::eVitaGxmForwardValueShape aShape, const std::string& asMessage)
	{
		const hpl::cVitaGxmForwardUniformContract *pUniform = NULL;
		Check(hpl::VitaGxmFindForwardUniform(aProgram, aStage, apName,
			pUniform) && pUniform->mShape == aShape, asMessage);
	}

	void TestProgramInventory()
	{
		using namespace hpl;
		Check(!VitaGxmForwardSharedDiffuseAlphaEnabled(),
			"retail GXM keeps the hardware-corrupt shared diffuse/alpha program quarantined");
		Check(!VitaGxmForwardTranslucentAddEnabled(),
			"new translucent permutations remain quarantined until a retail-GXM image A/B");
		const char *expectedNames[] = {
			"VitaForwardSolid",
			"VitaForwardSolidShadow",
			"VitaForwardShadowCaster",
			"VitaForwardSolidCube",
			"VitaForwardSolidShadowCube",
			"VitaForwardTranslucent",
			"VitaForwardSkyBox",
			"VitaForwardBloomThreshold",
			"VitaForwardBloomBlur",
			"VitaForwardSceneComposite",
			"VitaForwardSolidShadowGobo",
			"VitaForwardSceneEffectsComposite",
			"VitaForwardImageTrailAccum",
			"VitaForwardLitDecal",
			"VitaForwardLitDecalShadow",
			"VitaForwardLitDecalShadowGobo",
			"VitaForwardSolidSharedDiffuseAlpha",
			"VitaForwardTranslucentAdd",
			"VitaForwardSolidFastLightMath"
		};
		const uint32_t expectedAttributeCounts[] =
			{ 4, 5, 2, 5, 5, 3, 2, 2, 2, 2, 5, 2, 2, 4, 5, 5, 4, 3, 4 };
		const uint32_t expectedVertexUniformCounts[] =
			{ 4, 5, 2, 4, 5, 2, 1, 1, 1, 1, 5, 1, 1, 4, 5, 5, 4, 2, 4 };
		const uint32_t expectedFragmentUniformCounts[] =
			{ 16, 29, 2, 31, 33, 9, 2, 1, 1, 1, 29, 6, 4, 16, 29, 29,
			  13, 8, 16 };
		const uint32_t expectedSamplerCounts[] =
			{ 2, 5, 1, 5, 6, 1, 1, 1, 1, 1, 6, 5, 4, 2, 5, 6, 1, 1, 2 };
		const uint32_t expectedVertexParameterCounts[] =
			{ 8, 10, 4, 9, 10, 5, 3, 3, 3, 3, 10, 3, 3, 8, 10, 10, 8, 5, 8 };
		const uint32_t expectedFragmentParameterCounts[] =
			{ 18, 34, 3, 36, 39, 10, 3, 2, 2, 2, 35, 11, 8, 18, 34, 35,
			  14, 9, 18 };
		Check(sizeof(expectedNames) / sizeof(expectedNames[0]) ==
			static_cast<size_t>(eVitaGxmForwardProgram_Count) &&
			sizeof(expectedAttributeCounts) /
				sizeof(expectedAttributeCounts[0]) ==
				static_cast<size_t>(eVitaGxmForwardProgram_Count) &&
			sizeof(expectedVertexUniformCounts) /
				sizeof(expectedVertexUniformCounts[0]) ==
				static_cast<size_t>(eVitaGxmForwardProgram_Count) &&
			sizeof(expectedFragmentUniformCounts) /
				sizeof(expectedFragmentUniformCounts[0]) ==
				static_cast<size_t>(eVitaGxmForwardProgram_Count) &&
			sizeof(expectedSamplerCounts) / sizeof(expectedSamplerCounts[0]) ==
				static_cast<size_t>(eVitaGxmForwardProgram_Count) &&
			sizeof(expectedVertexParameterCounts) /
				sizeof(expectedVertexParameterCounts[0]) ==
					static_cast<size_t>(eVitaGxmForwardProgram_Count) &&
			sizeof(expectedFragmentParameterCounts) /
				sizeof(expectedFragmentParameterCounts[0]) ==
				static_cast<size_t>(eVitaGxmForwardProgram_Count),
			"all exact inventory tables cover every program");
		for(uint32_t i = 0; i < eVitaGxmForwardProgram_Count; ++i)
		{
			const eVitaGxmForwardProgram program =
				static_cast<eVitaGxmForwardProgram>(i);
			const cVitaGxmForwardProgramContract *pByIndex =
				VitaGxmGetForwardProgramContract(program);
			const cVitaGxmForwardProgramContract *pByName =
				VitaGxmFindForwardProgramContract(expectedNames[i]);
			Check(pByIndex != NULL && pByName == pByIndex &&
				VitaGxmForwardNameEquals(pByIndex->mpName, expectedNames[i]),
				"program name lookup is a stable complete mapping");
			Check(VitaGxmGetForwardAttributeCount(program) ==
				expectedAttributeCounts[i],
				"program exposes its exact required vertex attribute count");
			Check(VitaGxmGetForwardUniformCount(program,
				eVitaGxmForwardStage_Vertex) == expectedVertexUniformCounts[i],
				"program exposes its exact vertex uniform count");
			Check(VitaGxmGetForwardUniformCount(program,
				eVitaGxmForwardStage_Fragment) ==
				expectedFragmentUniformCounts[i],
				"program exposes its exact fragment uniform count");
			Check(VitaGxmGetForwardSamplerCount(program) ==
				expectedSamplerCounts[i],
				"program exposes its exact fragment sampler count");
			Check(VitaGxmGetForwardReflectedParameterCount(program,
				eVitaGxmForwardStage_Vertex) ==
					expectedVertexParameterCounts[i] &&
				VitaGxmGetForwardReflectedParameterCount(program,
					eVitaGxmForwardStage_Fragment) ==
						expectedFragmentParameterCounts[i],
				"native linker expects the exact reflected parameter count for both stages");
			Check(VitaGxmValidateForwardProgramContract(program),
				"program contract is internally coherent and within GXM limits");
		}
		Check(VitaGxmFindForwardProgramContract(NULL) == NULL &&
			VitaGxmFindForwardProgramContract("VitaForwardUnknown") == NULL &&
			VitaGxmGetForwardProgramContract(
				static_cast<eVitaGxmForwardProgram>(
					eVitaGxmForwardProgram_Count)) == NULL,
			"unknown and invalid program identifiers fail closed");
		Check(VitaGxmGetForwardReflectedParameterCount(
			eVitaGxmForwardProgram_Solid,
			static_cast<eVitaGxmForwardStage>(99)) == 0,
			"invalid reflected stages fail closed");
		const cVitaGxmForwardUniformContract *pBlendMode = NULL;
		Check(!VitaGxmFindForwardUniform(
			eVitaGxmForwardProgram_TranslucentAdd,
			eVitaGxmForwardStage_Fragment, "uBlendMode", pBlendMode) &&
			VitaGxmFindForwardUniform(eVitaGxmForwardProgram_Translucent,
				eVitaGxmForwardStage_Fragment, "uBlendMode", pBlendMode),
			"only the generic translucent interface exposes the dynamic blend selector");
		const cVitaGxmForwardProgramContract *pGobo =
			VitaGxmGetForwardProgramContract(
				eVitaGxmForwardProgram_SolidShadowGobo);
		const cVitaGxmForwardProgramContract *pShadowCube =
			VitaGxmGetForwardProgramContract(
				eVitaGxmForwardProgram_SolidShadowCube);
		const cVitaGxmForwardProgramContract *pDecalGobo =
			VitaGxmGetForwardProgramContract(
				eVitaGxmForwardProgram_LitDecalShadowGobo);
		Check(pGobo != NULL && pGobo->mbSpotShadow &&
			!pGobo->mbCubeReflection && pDecalGobo != NULL &&
			pDecalGobo->mbSpotShadow && !pDecalGobo->mbCubeReflection &&
			pShadowCube != NULL &&
			pShadowCube->mbSpotShadow && pShadowCube->mbCubeReflection,
			"solid and decal gobos stay shadow-only while shadow/cube stays distinct");
	}

	void TestAttributeAndSamplerMappings()
	{
		using namespace hpl;
		const cVitaGxmForwardAttributeContract *pAttribute = NULL;
		Check(VitaGxmFindForwardAttribute(eVitaGxmForwardProgram_Solid,
			"aNormal", pAttribute) && pAttribute->mlStreamComponentCount == 3 &&
			pAttribute->mSemantic == eVitaGxmForwardVertexSemantic_Normal,
			"solid normals retain their authored float3 stream width and semantic");
		Check(!VitaGxmFindForwardAttribute(eVitaGxmForwardProgram_Solid,
			"aTangent", pAttribute) &&
			!VitaGxmFindForwardAttribute(
				eVitaGxmForwardProgram_SolidSharedDiffuseAlpha,
				"aTangent", pAttribute) &&
			VitaGxmFindForwardAttribute(
				eVitaGxmForwardProgram_SolidShadow, "aTangent", pAttribute),
			"fixed base solids drop tangent fetch while full permutations retain it");
		Check(!VitaGxmFindForwardAttribute(
			eVitaGxmForwardProgram_ShadowCaster, "aNormal", pAttribute),
			"shadow caster does not require an unused normal stream");
		Check(VitaGxmFindForwardAttribute(eVitaGxmForwardProgram_Translucent,
			"aColor", pAttribute) && pAttribute->mlStreamComponentCount == 4,
			"translucent vertex color remains a required float4 input");

		const cVitaGxmForwardSamplerContract *pSampler = NULL;
		Check(VitaGxmFindForwardSampler(eVitaGxmForwardProgram_Solid,
			"uDiffuseMap", pSampler) && pSampler->mlTextureUnit == 0 &&
			pSampler->mDimension == eVitaGxmForwardSamplerDimension_2D,
			"solid diffuse texture maps to fragment unit zero");
		Check(!VitaGxmFindForwardSampler(eVitaGxmForwardProgram_Solid,
			"uNormalMap", pSampler) &&
			!VitaGxmFindForwardSampler(eVitaGxmForwardProgram_Solid,
				"uSpecularMap", pSampler) &&
			VitaGxmFindForwardSampler(eVitaGxmForwardProgram_SolidShadow,
				"uNormalMap", pSampler),
			"fixed base solid omits disabled material samplers only");
		Check(VitaGxmFindForwardSampler(
				eVitaGxmForwardProgram_SolidSharedDiffuseAlpha,
				"uDiffuseMap", pSampler) && pSampler->mlTextureUnit == 0 &&
			!VitaGxmFindForwardSampler(
				eVitaGxmForwardProgram_SolidSharedDiffuseAlpha,
				"uAuxMap", pSampler) &&
			VitaGxmGetForwardSamplerCount(
				eVitaGxmForwardProgram_SolidSharedDiffuseAlpha) == 1,
			"shared diffuse-alpha solid exposes exactly one fragment sampler");
		Check(VitaGxmFindForwardSampler(eVitaGxmForwardProgram_SolidShadow,
			"uShadowMap", pSampler) &&
			pSampler->mlTextureUnit == kVitaForwardShadowTextureUnit,
			"shadow receiver maps its depth-color texture to unit four");
		Check(VitaGxmFindForwardSampler(eVitaGxmForwardProgram_SolidCube,
			"uCubeMap", pSampler) &&
			pSampler->mlTextureUnit == kVitaForwardCubeMapTextureUnit &&
			pSampler->mDimension == eVitaGxmForwardSamplerDimension_Cube,
			"reflection variant maps its cube sampler to unit five");
		Check(!VitaGxmFindForwardSampler(
			eVitaGxmForwardProgram_SolidShadowCube, "uCubeMapAlpha", pSampler) &&
			VitaGxmFindForwardSampler(eVitaGxmForwardProgram_SolidShadowCube,
				"uAuxMap", pSampler) && pSampler->mlTextureUnit == 3,
			"combined variant shares cube alpha with mutually-exclusive aux unit three");
		Check(VitaGxmFindForwardSampler(eVitaGxmForwardProgram_ShadowCaster,
			"uAlphaMap", pSampler) && pSampler->mlTextureUnit == 0,
			"shadow caster alpha test uses fragment unit zero");
		Check(!VitaGxmFindForwardSampler(eVitaGxmForwardProgram_Translucent,
			"uNormalMap", pSampler),
			"translucent program does not claim solid-only samplers");
		Check(VitaGxmFindForwardSampler(eVitaGxmForwardProgram_SkyBox,
			"uSkyBoxMap", pSampler) && pSampler->mlTextureUnit == 0 &&
			pSampler->mDimension == eVitaGxmForwardSamplerDimension_Cube,
			"skybox maps its cube sampler to fragment unit zero");
		Check(!VitaGxmFindForwardAttribute(eVitaGxmForwardProgram_SkyBox,
			"aNormal", pAttribute) &&
			!VitaGxmFindForwardAttribute(eVitaGxmForwardProgram_SkyBox,
				"aColor", pAttribute),
			"skybox requires no material normal or vertex-color stream");
		Check(VitaGxmFindForwardSampler(
			eVitaGxmForwardProgram_BloomThreshold, "uSceneMap", pSampler) &&
			pSampler->mlTextureUnit == 0 &&
			VitaGxmFindForwardSampler(eVitaGxmForwardProgram_BloomBlur,
				"uBlurMap", pSampler) && pSampler->mlTextureUnit == 0,
			"threshold and blur each use only fragment unit zero");
		Check(VitaGxmFindForwardSampler(
			eVitaGxmForwardProgram_SceneComposite, "uSceneMap", pSampler) &&
			pSampler->mlTextureUnit == 0 &&
			VitaGxmGetForwardSamplerCount(
				eVitaGxmForwardProgram_SceneComposite) == 1,
			"performance composite samples only scene unit zero");
		Check(VitaGxmFindForwardSampler(
			eVitaGxmForwardProgram_SceneEffectsComposite, "uSepiaMap", pSampler) &&
			pSampler->mlTextureUnit == 4 &&
			VitaGxmGetForwardSamplerCount(
				eVitaGxmForwardProgram_SceneEffectsComposite) == 5,
			"fused effects composite pins scene and all authored effect maps");
		Check(VitaGxmFindForwardSampler(
			eVitaGxmForwardProgram_ImageTrailAccum, "uZoomMap", pSampler) &&
			pSampler->mlTextureUnit == 3 &&
			VitaGxmGetForwardSamplerCount(
				eVitaGxmForwardProgram_ImageTrailAccum) == 4,
			"image-trail accumulation pins scene and three distortion maps");
		Check(VitaGxmFindForwardSampler(
			eVitaGxmForwardProgram_SolidShadowGobo, "uGoboMap", pSampler) &&
			pSampler->mlTextureUnit == kVitaForwardGoboTextureUnit &&
			pSampler->mDimension == eVitaGxmForwardSamplerDimension_2D,
			"bounded spotlight gobo maps to 2D fragment unit seven");
		Check(VitaGxmFindForwardSampler(
			eVitaGxmForwardProgram_LitDecal, "uDiffuseMap", pSampler) &&
			pSampler->mlTextureUnit == 0 &&
			!VitaGxmFindForwardSampler(eVitaGxmForwardProgram_LitDecal,
				"uShadowMap", pSampler) &&
			VitaGxmFindForwardSampler(
				eVitaGxmForwardProgram_LitDecalShadow,
				"uShadowMap", pSampler) &&
			pSampler->mlTextureUnit == kVitaForwardShadowTextureUnit &&
			VitaGxmFindForwardSampler(
				eVitaGxmForwardProgram_LitDecalShadowGobo,
				"uGoboMap", pSampler) &&
			pSampler->mlTextureUnit == kVitaForwardGoboTextureUnit,
			"dedicated decal programs expose the matching base, shadow and gobo samplers");
		Check(!VitaGxmFindForwardSampler(
			eVitaGxmForwardProgram_SolidShadowCube, "uGoboMap", pSampler) &&
			VitaGxmGetForwardSamplerCount(
				eVitaGxmForwardProgram_SolidShadowCube) == 6,
			"shadow/cubemap materials deliberately omit the first gobo slice");
		Check(!VitaGxmFindForwardAttribute(
			eVitaGxmForwardProgram_BloomThreshold, "aNormal", pAttribute) &&
			VitaGxmFindForwardAttribute(
				eVitaGxmForwardProgram_SceneComposite, "aTexCoord0", pAttribute),
			"post passes consume only the packed position and UV streams");
	}

	void TestUniformShapes()
	{
		using namespace hpl;
		const eVitaGxmForwardProgram restoredPrograms[] = {
			eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardProgram_SolidShadow,
			eVitaGxmForwardProgram_SolidShadowGobo,
			eVitaGxmForwardProgram_SolidCube,
			eVitaGxmForwardProgram_SolidShadowCube,
			eVitaGxmForwardProgram_Translucent
		};
		const cVitaGxmForwardUniformContract *pRestoredUniform = NULL;
		for(size_t i = 0; i < sizeof(restoredPrograms) /
			sizeof(restoredPrograms[0]); ++i)
		{
			Check(!VitaGxmFindForwardUniform(restoredPrograms[i],
				eVitaGxmForwardStage_Fragment, "uAlphaLimit",
				pRestoredUniform),
				"ordinary forward programs exclude the regressing alpha-cutoff ABI");
		}
		CheckUniform(eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardStage_Vertex, "gl_ModelViewProjectionMatrix",
			eVitaGxmForwardValueShape_Float4x4,
			"solid MVP is an F32 4x4 vertex uniform");
		CheckUniform(eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardStage_Vertex, "gl_NormalMatrix",
			eVitaGxmForwardValueShape_Float3x3,
			"solid normal transform is an F32 3x3 vertex uniform");
		CheckUniform(eVitaGxmForwardProgram_SolidShadow,
			eVitaGxmForwardStage_Vertex, "uShadowViewProjection",
			eVitaGxmForwardValueShape_Float4x4,
			"shadow receiver has an F32 4x4 light transform");
		CheckUniform(eVitaGxmForwardProgram_SolidShadowGobo,
			eVitaGxmForwardStage_Vertex, "uShadowViewProjection",
			eVitaGxmForwardValueShape_Float4x4,
			"gobo receiver reuses the selected spotlight projection transform");
		CheckUniform(eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardStage_Fragment, "uBoxAmbient",
			eVitaGxmForwardValueShape_Float3,
			"solid ambient term is an F32 vec3");
		CheckUniform(eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardStage_Fragment, "uLightDirectionCone0",
			eVitaGxmForwardValueShape_Float4,
			"fixed solid direct-light cone is an F32 vec4");
		const cVitaGxmForwardUniformContract *pFixedUniform = NULL;
		Check(!VitaGxmFindForwardUniform(eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardStage_Fragment, "uLightDirectionCone1",
			pFixedUniform) &&
			!VitaGxmFindForwardUniform(eVitaGxmForwardProgram_Solid,
				eVitaGxmForwardStage_Fragment, "uHasNormal", pFixedUniform) &&
			!VitaGxmFindForwardUniform(eVitaGxmForwardProgram_LitDecal,
				eVitaGxmForwardStage_Fragment, "uHasSpecular", pFixedUniform) &&
			!VitaGxmFindForwardUniform(
				eVitaGxmForwardProgram_SolidSharedDiffuseAlpha,
				eVitaGxmForwardStage_Fragment, "uAuxMode", pFixedUniform) &&
			!VitaGxmFindForwardUniform(
				eVitaGxmForwardProgram_SolidSharedDiffuseAlpha,
				eVitaGxmForwardStage_Fragment, "uIlluminationAmount",
				pFixedUniform) &&
			!VitaGxmFindForwardUniform(
				eVitaGxmForwardProgram_SolidSharedDiffuseAlpha,
				eVitaGxmForwardStage_Fragment, "uEmissionOnly", pFixedUniform) &&
			VitaGxmFindForwardUniform(eVitaGxmForwardProgram_SolidShadow,
				eVitaGxmForwardStage_Fragment, "uLightDirectionCone3",
				pFixedUniform),
			"fixed hot programs omit dead map controls and light slots one through three");
		CheckUniform(eVitaGxmForwardProgram_SolidShadowGobo,
			eVitaGxmForwardStage_Fragment, "uLightFalloffModes",
			eVitaGxmForwardValueShape_Float4,
			"all solid permutations expose four packed radial/spot mode scalars");
		CheckUniform(eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardStage_Fragment, "uActiveLightCount",
			eVitaGxmForwardValueShape_Float,
			"solid lighting exposes the bounded active-light count as a scalar");
		CheckUniform(eVitaGxmForwardProgram_SolidCube,
			eVitaGxmForwardStage_Fragment, "uFresnelBiasPower",
			eVitaGxmForwardValueShape_Float2,
			"cubemap Fresnel controls are an F32 vec2");
		CheckUniform(eVitaGxmForwardProgram_SolidShadowCube,
			eVitaGxmForwardStage_Fragment, "uInverseViewRotation",
			eVitaGxmForwardValueShape_Float4x4,
			"cubemap inverse view rotation is an F32 4x4 matrix");
		CheckUniform(eVitaGxmForwardProgram_ShadowCaster,
			eVitaGxmForwardStage_Fragment, "uHasAlpha",
			eVitaGxmForwardValueShape_Float,
			"shadow caster alpha flag is an F32 scalar");
		CheckUniform(eVitaGxmForwardProgram_Translucent,
			eVitaGxmForwardStage_Fragment, "uBlendMode",
			eVitaGxmForwardValueShape_Float,
			"translucent blend selector is an F32 scalar");
		CheckUniform(eVitaGxmForwardProgram_SkyBox,
			eVitaGxmForwardStage_Vertex, "gl_ModelViewProjectionMatrix",
			eVitaGxmForwardValueShape_Float4x4,
			"skybox has only its F32 4x4 clip transform");
		CheckUniform(eVitaGxmForwardProgram_SkyBox,
			eVitaGxmForwardStage_Fragment, "uSkyBoxColor",
			eVitaGxmForwardValueShape_Float4,
			"skybox authored tint is an F32 vec4");
		CheckUniform(eVitaGxmForwardProgram_SkyBox,
			eVitaGxmForwardStage_Fragment, "uInverseGamma",
			eVitaGxmForwardValueShape_Float,
			"skybox inverse gamma is an F32 scalar");
		CheckUniform(eVitaGxmForwardProgram_BloomThreshold,
			eVitaGxmForwardStage_Fragment, "uSourceTexel",
			eVitaGxmForwardValueShape_Float2,
			"bloom downsample receives the full-resolution texel size");
		const cVitaGxmForwardUniformContract *pBloomUniform = NULL;
		Check(!VitaGxmFindForwardUniform(
			eVitaGxmForwardProgram_BloomThreshold,
			eVitaGxmForwardStage_Fragment, "uThreshold", pBloomUniform),
			"bloom downsample ABI excludes the removed high-pass threshold");
		CheckUniform(eVitaGxmForwardProgram_BloomBlur,
			eVitaGxmForwardStage_Fragment, "uTexelStep",
			eVitaGxmForwardValueShape_Float2,
			"one blur program receives its separable texel direction");
		CheckUniform(eVitaGxmForwardProgram_SceneComposite,
			eVitaGxmForwardStage_Fragment, "uInverseGamma",
			eVitaGxmForwardValueShape_Float,
			"final composite owns the scene gamma transfer");
		CheckUniform(eVitaGxmForwardProgram_SceneEffectsComposite,
			eVitaGxmForwardStage_Fragment, "uDistortionAlpha",
			eVitaGxmForwardValueShape_Float2,
			"fused composite packs the authored wave and zoom strengths");
		CheckUniform(eVitaGxmForwardProgram_SceneEffectsComposite,
			eVitaGxmForwardStage_Fragment, "uRadialBlur",
			eVitaGxmForwardValueShape_Float2,
			"fused composite packs radial size and start distance");
		CheckUniform(eVitaGxmForwardProgram_ImageTrailAccum,
			eVitaGxmForwardStage_Fragment, "uSourceAlpha",
			eVitaGxmForwardValueShape_Float,
			"image-trail recurrence receives a scalar source alpha");
		const cVitaGxmForwardUniformContract *pUniform = NULL;
		Check(!VitaGxmFindForwardUniform(eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardStage_Fragment, "uShadowActive", pUniform),
			"base solid program excludes shadow-only uniforms");
		Check(!VitaGxmFindForwardUniform(eVitaGxmForwardProgram_SkyBox,
			eVitaGxmForwardStage_Fragment, "uCoverage", pUniform),
			"skybox excludes material coverage state");
		Check(!VitaGxmFindForwardUniform(eVitaGxmForwardProgram_ShadowCaster,
			eVitaGxmForwardStage_Fragment, "uAlphaLimit", pUniform),
			"shadow caster excludes the scene-decal alpha cutoff ABI");
	}

	void TestReflectionValidation()
	{
		using namespace hpl;
		for(uint32_t i = 0; i < eVitaGxmForwardProgram_Count; ++i)
		{
			const eVitaGxmForwardProgram program =
				static_cast<eVitaGxmForwardProgram>(i);
			std::vector<cVitaGxmForwardReflectedParameter> parameters =
				BuildReflection(program);
			cVitaGxmForwardInterfaceValidation validation;
			Check(VitaGxmValidateForwardProgramInterface(program,
				&parameters[0], static_cast<uint32_t>(parameters.size()),
				validation) &&
				validation.mError == eVitaGxmForwardInterfaceError_None,
				"complete VitaShaRK-style reflection validates for every variant");
		}

		std::vector<cVitaGxmForwardReflectedParameter> parameters =
			BuildReflection(eVitaGxmForwardProgram_SolidShadowCube);
		cVitaGxmForwardInterfaceValidation validation;
		size_t index = FindParameter(parameters, "uShadowActive",
			eVitaGxmForwardStage_Fragment);
		parameters.erase(parameters.begin() + index);
		Check(!VitaGxmValidateForwardProgramInterface(
			eVitaGxmForwardProgram_SolidShadowCube, &parameters[0],
			static_cast<uint32_t>(parameters.size()), validation) &&
			validation.mError == eVitaGxmForwardInterfaceError_MissingParameter &&
			VitaGxmForwardNameEquals(validation.mpParameterName, "uShadowActive"),
			"missing required uniform is reported by name");

		parameters = BuildReflection(eVitaGxmForwardProgram_Solid);
		index = FindParameter(parameters, "uLightFalloffModes",
			eVitaGxmForwardStage_Fragment);
		parameters.erase(parameters.begin() + index);
		Check(!VitaGxmValidateForwardProgramInterface(
			eVitaGxmForwardProgram_Solid, &parameters[0],
			static_cast<uint32_t>(parameters.size()), validation) &&
			validation.mError == eVitaGxmForwardInterfaceError_MissingParameter &&
			VitaGxmForwardNameEquals(validation.mpParameterName,
				"uLightFalloffModes"),
			"missing packed falloff-mode ABI is rejected by reflection validation");

		parameters = BuildReflection(eVitaGxmForwardProgram_Solid);
		index = FindParameter(parameters, "uActiveLightCount",
			eVitaGxmForwardStage_Fragment);
		parameters.erase(parameters.begin() + index);
		Check(!VitaGxmValidateForwardProgramInterface(
			eVitaGxmForwardProgram_Solid, &parameters[0],
			static_cast<uint32_t>(parameters.size()), validation) &&
			validation.mError == eVitaGxmForwardInterfaceError_MissingParameter &&
			VitaGxmForwardNameEquals(validation.mpParameterName,
				"uActiveLightCount"),
			"missing active-light-count ABI is rejected by reflection validation");

		parameters = BuildReflection(eVitaGxmForwardProgram_Solid);
		index = FindParameter(parameters, "uBoxAmbient",
			eVitaGxmForwardStage_Fragment);
		parameters[index].mlComponentCount = 4;
		Check(!VitaGxmValidateForwardProgramInterface(
			eVitaGxmForwardProgram_Solid, &parameters[0],
			static_cast<uint32_t>(parameters.size()), validation) &&
			validation.mError == eVitaGxmForwardInterfaceError_ShapeMismatch,
			"wrong uniform vector width is rejected");

		parameters = BuildReflection(eVitaGxmForwardProgram_Solid);
		index = FindParameter(parameters, "aNormal", eVitaGxmForwardStage_Vertex);
		parameters[index].mlComponentCount = 2;
		Check(!VitaGxmValidateForwardProgramInterface(
			eVitaGxmForwardProgram_Solid, &parameters[0],
			static_cast<uint32_t>(parameters.size()), validation) &&
			validation.mError == eVitaGxmForwardInterfaceError_ShapeMismatch,
			"vertex input narrower than its packed stream is rejected");
		parameters[index].mlComponentCount = 3;
		Check(VitaGxmValidateForwardProgramInterface(
			eVitaGxmForwardProgram_Solid, &parameters[0],
			static_cast<uint32_t>(parameters.size()), validation),
			"direct float3 and VitaShaRK-promoted float4 normal metadata are accepted");

		parameters = BuildReflection(eVitaGxmForwardProgram_SolidCube);
		index = FindParameter(parameters, "uCubeMap",
			eVitaGxmForwardStage_Fragment);
		parameters[index].mlResourceIndex = 4;
		Check(!VitaGxmValidateForwardProgramInterface(
			eVitaGxmForwardProgram_SolidCube, &parameters[0],
			static_cast<uint32_t>(parameters.size()), validation) &&
			validation.mError ==
				eVitaGxmForwardInterfaceError_SamplerUnitMismatch &&
			VitaGxmForwardNameEquals(validation.mpParameterName, "uCubeMap"),
			"implicit compiler-order cube unit four is rejected");
		parameters[index].mlResourceIndex = kVitaForwardCubeMapTextureUnit;
		parameters[index].mbSamplerCube = false;
		Check(!VitaGxmValidateForwardProgramInterface(
			eVitaGxmForwardProgram_SolidCube, &parameters[0],
			static_cast<uint32_t>(parameters.size()), validation) &&
			validation.mError ==
				eVitaGxmForwardInterfaceError_SamplerDimensionMismatch,
			"cube sampler cannot be linked as a 2D sampler");

		parameters = BuildReflection(eVitaGxmForwardProgram_SolidShadowCube);
		index = FindParameter(parameters, "uShadowMap",
			eVitaGxmForwardStage_Fragment);
		parameters[index].mlResourceIndex = 5;
		index = FindParameter(parameters, "uCubeMap",
			eVitaGxmForwardStage_Fragment);
		parameters[index].mlResourceIndex = 4;
		Check(!VitaGxmValidateForwardProgramInterface(
			eVitaGxmForwardProgram_SolidShadowCube, &parameters[0],
			static_cast<uint32_t>(parameters.size()), validation) &&
			validation.mError ==
				eVitaGxmForwardInterfaceError_SamplerUnitMismatch &&
			VitaGxmForwardNameEquals(validation.mpParameterName, "uShadowMap"),
			"swapping the combined shadow and cube sampler units is rejected");

		parameters = BuildReflection(eVitaGxmForwardProgram_Translucent);
		index = FindParameter(parameters, "aPosition",
			eVitaGxmForwardStage_Vertex);
		parameters[index].mSemantic = eVitaGxmForwardVertexSemantic_Normal;
		Check(!VitaGxmValidateForwardProgramInterface(
			eVitaGxmForwardProgram_Translucent, &parameters[0],
			static_cast<uint32_t>(parameters.size()), validation) &&
			validation.mError == eVitaGxmForwardInterfaceError_SemanticMismatch,
			"conflicting explicit vertex semantic is rejected");

		parameters = BuildReflection(eVitaGxmForwardProgram_ShadowCaster);
		parameters.push_back(parameters[0]);
		Check(!VitaGxmValidateForwardProgramInterface(
			eVitaGxmForwardProgram_ShadowCaster, &parameters[0],
			static_cast<uint32_t>(parameters.size()), validation) &&
			validation.mError == eVitaGxmForwardInterfaceError_DuplicateParameter,
			"duplicate stage-local parameter name is rejected");

		parameters = BuildReflection(eVitaGxmForwardProgram_Translucent);
		parameters.push_back(MakeParameter("compilerInternalValue",
			eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardParameterCategory_Uniform, 4, 1));
		Check(VitaGxmValidateForwardProgramInterface(
			eVitaGxmForwardProgram_Translucent, &parameters[0],
			static_cast<uint32_t>(parameters.size()), validation),
			"unrelated compiler metadata does not invalidate required interface");

		Check(!VitaGxmValidateForwardProgramInterface(
			static_cast<eVitaGxmForwardProgram>(eVitaGxmForwardProgram_Count),
			NULL, 0, validation) &&
			validation.mError == eVitaGxmForwardInterfaceError_InvalidArgument,
			"invalid program identifier fails closed");
	}

	void TestRendererSourceDrift()
	{
		using namespace hpl;
		const std::string source = ReadRendererSource();
		for(uint32_t i = 0; i < eVitaGxmForwardProgram_Count; ++i)
		{
			const cVitaGxmForwardProgramContract *pProgram =
				VitaGxmGetForwardProgramContract(
					static_cast<eVitaGxmForwardProgram>(i));
			Check(source.find(pProgram->mpName) != std::string::npos,
				"each contract program name remains in RendererVitaForward.cpp");
		}
		for(uint32_t i = 0; i < sizeof(gvVitaGxmForwardSamplerContracts) /
			sizeof(gvVitaGxmForwardSamplerContracts[0]); ++i)
		{
			Check(source.find(gvVitaGxmForwardSamplerContracts[i].mpName) !=
				std::string::npos,
				"each expected sampler remains in renderer source");
		}
		Check(source.find("VitaGxmFindForwardProgramContract") !=
			std::string::npos &&
			source.find("VitaGxmGetForwardShaderSource") != std::string::npos &&
			source.find("CreateFromString(vertexSource.mpSource") !=
				std::string::npos &&
			source.find("CreateFromString(fragmentSource.mpSource") !=
				std::string::npos,
			"renderer resolves and compiles both stages from the native Cg catalog");
		Check(source.find("#version 120") == std::string::npos &&
			source.find("attribute vec") == std::string::npos &&
			source.find("uniform samplerCube") == std::string::npos,
			"renderer no longer embeds a duplicate legacy GLSL shader catalog");
		Check(source.find("SetSamplerToUnit(\"uDiffuseMap\", 0)") !=
			std::string::npos &&
			source.find("SetSamplerToUnit(\"uNormalMap\", 1)") !=
			std::string::npos &&
			source.find("SetSamplerToUnit(\"uSpecularMap\", 2)") !=
			std::string::npos &&
			source.find("SetSamplerToUnit(\"uAuxMap\", 3)") !=
			std::string::npos,
			"base material sampler bindings remain units zero through three");
		Check(source.find("pAlpha == pDiffuse") != std::string::npos &&
			source.find("VitaGxmForwardSharedDiffuseAlphaEnabled()") !=
				std::string::npos &&
			source.find("pSolidProgram == mpForwardProgram") !=
				std::string::npos &&
			source.find("mpForwardSharedDiffuseAlphaProgram != NULL") !=
				std::string::npos &&
			source.find("bSharedDiffuseAlpha ? 1 : 4") !=
				std::string::npos,
			"renderer keeps the hardware-quarantined one-sampler path behind its exact alias guard");
		Check(source.find("VitaGxmForwardTranslucentAddEnabled()") !=
				std::string::npos &&
			source.find("pMaterial->GetBlendMode() == eMaterialBlendMode_Add") !=
				std::string::npos &&
			source.find("mpTransAddProgram != NULL") != std::string::npos &&
			source.find("if(!bUseAddProgram)") != std::string::npos,
			"renderer keeps the static additive program behind its real-hardware quarantine, strict blend check and fallback uploads");
		Check(source.find("SetSamplerToUnit(\"uSkyBoxMap\", 0)") !=
			std::string::npos &&
			source.find("RenderBasicSkyBox()") == std::string::npos,
			"skybox uses its native cube binding without the base fixed path");
		Check(source.find("SetSamplerToUnit(\"uSceneMap\", 0)") !=
				std::string::npos &&
			source.find("SetSamplerToUnit(\"uBloomMap\"") ==
				std::string::npos &&
			source.find("SetSamplerToUnit(\"uAmpMap0\", 1)") !=
				std::string::npos &&
			source.find("SetSamplerToUnit(\"uAmpMap1\", 2)") !=
				std::string::npos &&
			source.find("SetSamplerToUnit(\"uZoomMap\", 3)") !=
				std::string::npos &&
			source.find("SetSamplerToUnit(\"uSepiaMap\", 4)") !=
				std::string::npos &&
			source.find("SetSamplerToUnit(\"uBlurMap\", 0)") !=
				std::string::npos,
			"renderer pins bloom-free post samplers within units zero through four");
		Check(source.find("SetSamplerToUnit(\"uGoboMap\"") !=
				std::string::npos &&
			source.find("kVitaForwardGoboTextureUnit") != std::string::npos &&
			source.find("VitaForwardSpotGoboEligible") !=
				std::string::npos &&
			source.find("VitaForwardChooseSpotGoboIndex") !=
				std::string::npos &&
			source.find("if(!bWantsCubeMap)") != std::string::npos,
			"renderer binds one eligible static or animated gobo at unit seven only when cubemap visuals are absent");
		Check(source.find("pLight->IsVisible()") != std::string::npos &&
			source.find("pNativeGobo->IsValidForPreview()") !=
				std::string::npos &&
			source.find("bUseShadow ? lShadowLightIndex : -1") !=
				std::string::npos &&
			source.find("!pGobo->HasAnimation()") == std::string::npos &&
			source.find("VitaForwardGoboSupported(lFragmentTextureUnits)") !=
				std::string::npos,
			"renderer supplies visible native-frame and sampler-budget evidence while preserving the one-projection shadow conflict rule");
	}
}

int main()
{
	TestProgramInventory();
	TestAttributeAndSamplerMappings();
	TestUniformShapes();
	TestReflectionValidation();
	TestRendererSourceDrift();
	if(gFailures != 0)
	{
		std::cerr << gFailures <<
			" Vita GXM forward program policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita GXM forward program policy tests passed\n";
	return EXIT_SUCCESS;
}
