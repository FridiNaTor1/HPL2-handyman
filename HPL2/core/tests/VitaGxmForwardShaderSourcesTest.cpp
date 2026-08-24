/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "impl/VitaGxmForwardShaderSources.h"

#include <cstring>
#include <iostream>
#include <sstream>
#include <string>

namespace
{
	int gFailures = 0;

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
		++gFailures;
	}

	struct cExpectedIdentity
	{
		size_t mlSize;
		uint64_t mlFnv;
	};

	const cExpectedIdentity gvExpected
		[hpl::eVitaGxmForwardProgram_Count][2] = {
		{ { 9408u, UINT64_C(0x5a1254b86658551c) },
		  { 13959u, UINT64_C(0xe81abacb10a4bc1d) } },
		{ { 9529u, UINT64_C(0xf2a140f1bddcc767) },
		  { 15892u, UINT64_C(0xa487eb9673c9d093) } },
		{ { 8798u, UINT64_C(0x533657a0f4aadf1f) },
		  { 9098u, UINT64_C(0xf21244a9f276da4c) } },
		{ { 9408u, UINT64_C(0x5a1254b86658551c) },
		  { 14683u, UINT64_C(0xa747d7df19f1ac48) } },
		{ { 9529u, UINT64_C(0xf2a140f1bddcc767) },
		  { 15971u, UINT64_C(0xdcfc346f13faae0a) } },
		{ { 8950u, UINT64_C(0x8a141fc03593ffe8) },
		  { 9893u, UINT64_C(0x774fed4fe63874f0) } },
		{ { 280u, UINT64_C(0x42eb10507178fca0) },
		  { 368u, UINT64_C(0x535512771fea8c99) } },
		{ { 273u, UINT64_C(0x02e45c8f700c7e56) },
		  { 477u, UINT64_C(0xb33be309f521ec1c) } },
		{ { 273u, UINT64_C(0x02e45c8f700c7e56) },
		  { 441u, UINT64_C(0x704c30eed36980b0) } },
		{ { 273u, UINT64_C(0x02e45c8f700c7e56) },
		  { 307u, UINT64_C(0x23154877718dbd8d) } },
		{ { 9529u, UINT64_C(0xf2a140f1bddcc767) },
		  { 16142u, UINT64_C(0x3c17f9925346ee16) } },
		{ { 273u, UINT64_C(0x02e45c8f700c7e56) },
		  { 2578u, UINT64_C(0xd350036d8056c985) } },
		{ { 273u, UINT64_C(0x02e45c8f700c7e56) },
		  { 1156u, UINT64_C(0x2fa60e0aa3e34ddb) } }
	};

	bool StartsWith(const hpl::cVitaGxmForwardShaderSourceView& aView,
		const char *apPrefix)
	{
		const size_t prefixSize = std::strlen(apPrefix);
		return aView.mlSourceSize >= prefixSize &&
			std::memcmp(aView.mpSource, apPrefix, prefixSize) == 0;
	}

	size_t CountOccurrences(const std::string& asText,
		const std::string& asNeedle)
	{
		size_t count = 0;
		std::string::size_type position = 0;
		while((position = asText.find(asNeedle, position)) !=
			std::string::npos)
		{
			++count;
			position += asNeedle.size();
		}
		return count;
	}

	std::string ExplicitTextureUnitSemantic(
		const hpl::cVitaGxmForwardSamplerContract& aSampler)
	{
		std::ostringstream semantic;
		semantic << aSampler.mpName << " : TEXUNIT" << aSampler.mlTextureUnit;
		return semantic.str();
	}

	void TestCatalog()
	{
		using namespace hpl;
		for(int programIndex = 0;
			programIndex < eVitaGxmForwardProgram_Count; ++programIndex)
		{
			const eVitaGxmForwardProgram program =
				static_cast<eVitaGxmForwardProgram>(programIndex);
			const cVitaGxmForwardProgramContract *pProgram =
				VitaGxmGetForwardProgramContract(program);
			Check(pProgram != NULL, "every source has a program contract");
			if(pProgram == NULL) continue;

			for(int stageIndex = 0; stageIndex < 2; ++stageIndex)
			{
				const eVitaGxmForwardStage stage = stageIndex == 0
					? eVitaGxmForwardStage_Vertex
					: eVitaGxmForwardStage_Fragment;
				cVitaGxmForwardShaderSourceView view;
				Check(VitaGxmGetForwardShaderSource(program, stage, view),
					"all twenty-six program stages reconstruct successfully");
				if(view.mpSource == NULL) continue;

				const cExpectedIdentity& expected =
					gvExpected[programIndex][stageIndex];
				const cVitaGxmForwardShaderSourceIdentity *pIdentity =
					VitaGxmGetForwardShaderSourceIdentity(program, stage);
				const bool identityMatches = pIdentity != NULL &&
					pIdentity->mlSourceSize == expected.mlSize &&
					pIdentity->mlFnv1a64 == expected.mlFnv;
				if(!identityMatches)
				{
					std::cerr << "identity mismatch program=" << programIndex
						<< " stage=" << stageIndex << " actual_size="
						<< (pIdentity ? pIdentity->mlSourceSize : 0)
						<< " actual_fnv=0x" << std::hex
						<< (pIdentity ? pIdentity->mlFnv1a64 : 0) << std::dec
						<< "\n";
				}
				Check(identityMatches,
					"catalog size and FNV identities remain exact");
				Check(view.mlSourceSize == expected.mlSize &&
					view.mlExpectedFnv1a64 == expected.mlFnv,
					"source view reports its independent catalog identity");
				Check(view.mpSource[view.mlSourceSize] == '\0' &&
					std::strlen(view.mpSource) == view.mlSourceSize,
					"each complete compiler input is textual and NUL-terminated");
				Check(VitaGxmForwardShaderSourceFnv1a64(view.mpSource,
					view.mlSourceSize) == expected.mlFnv,
					"reconstructed compiler input matches pinned FNV-1a");

				const bool directlyAuthored =
					program == eVitaGxmForwardProgram_SkyBox ||
					program == eVitaGxmForwardProgram_BloomThreshold ||
					program == eVitaGxmForwardProgram_BloomBlur ||
					program == eVitaGxmForwardProgram_SceneComposite ||
					program == eVitaGxmForwardProgram_SceneEffectsComposite ||
					program == eVitaGxmForwardProgram_ImageTrailAccum;
				if(directlyAuthored)
				{
					const char *pDirectPrefix = stageIndex == 0
						? "void main(\n"
						: (program == eVitaGxmForwardProgram_SkyBox
							? "float4 main(\n" : "uniform ");
					Check(StartsWith(view, pDirectPrefix),
						"skybox/post stage is directly authored Cg");
					Check(std::string(view.mpSource, view.mlSourceSize).find(
						"#define VITAGL") == std::string::npos,
						"direct native Cg does not inherit the migration prefix");
				}
				else
				{
					const char *pLeader = stageIndex == 0
						? "#define VGL_IS_VERTEX_SHADER\n#define GL_ES 1\n"
						: (program == eVitaGxmForwardProgram_SolidShadowGobo
							? "varying in float4 gl_FragCoord : WPOS;\n"
							  "#define HPL_VITA_FORWARD_STATIC_GOBO 1\n"
							  "#define GL_ES 1\n"
							: "varying in float4 gl_FragCoord : WPOS;\n"
							  "#define GL_ES 1\n");
					Check(StartsWith(view, pLeader),
						"stage leader precedes the shared compatibility prefix");
				}
				Check(std::string(view.mpSource, view.mlSourceSize).find(
					"main(") != std::string::npos,
					"each catalog entry contains a complete shader body");
			}
		}
	}

	void TestDeduplicationAndInvalidInputs()
	{
		using namespace hpl;
		cVitaGxmForwardShaderSourceView solidVertex;
		cVitaGxmForwardShaderSourceView cubeVertex;
		cVitaGxmForwardShaderSourceView shadowVertex;
		cVitaGxmForwardShaderSourceView shadowCubeVertex;
		cVitaGxmForwardShaderSourceView shadowGoboVertex;
		Check(VitaGxmGetForwardShaderSource(eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardStage_Vertex, solidVertex) &&
			VitaGxmGetForwardShaderSource(eVitaGxmForwardProgram_SolidCube,
				eVitaGxmForwardStage_Vertex, cubeVertex) &&
			solidVertex.mpSource == cubeVertex.mpSource,
			"identical solid and cubemap vertex captures share one source");
		Check(VitaGxmGetForwardShaderSource(
			eVitaGxmForwardProgram_SolidShadow,
			eVitaGxmForwardStage_Vertex, shadowVertex) &&
			VitaGxmGetForwardShaderSource(
				eVitaGxmForwardProgram_SolidShadowCube,
				eVitaGxmForwardStage_Vertex, shadowCubeVertex) &&
			VitaGxmGetForwardShaderSource(
				eVitaGxmForwardProgram_SolidShadowGobo,
				eVitaGxmForwardStage_Vertex, shadowGoboVertex) &&
			shadowVertex.mpSource == shadowCubeVertex.mpSource &&
			shadowVertex.mpSource == shadowGoboVertex.mpSource,
			"shadow, cubemap and gobo receivers share the exact projection vertex source");

		cVitaGxmForwardShaderSourceView thresholdVertex;
		cVitaGxmForwardShaderSourceView blurVertex;
		cVitaGxmForwardShaderSourceView compositeVertex;
		cVitaGxmForwardShaderSourceView effectsCompositeVertex;
		Check(VitaGxmGetForwardShaderSource(
			eVitaGxmForwardProgram_BloomThreshold,
			eVitaGxmForwardStage_Vertex, thresholdVertex) &&
			VitaGxmGetForwardShaderSource(eVitaGxmForwardProgram_BloomBlur,
				eVitaGxmForwardStage_Vertex, blurVertex) &&
			VitaGxmGetForwardShaderSource(
				eVitaGxmForwardProgram_SceneComposite,
				eVitaGxmForwardStage_Vertex, compositeVertex) &&
			VitaGxmGetForwardShaderSource(
				eVitaGxmForwardProgram_SceneEffectsComposite,
				eVitaGxmForwardStage_Vertex, effectsCompositeVertex) &&
			thresholdVertex.mpSource == blurVertex.mpSource &&
			thresholdVertex.mpSource == compositeVertex.mpSource &&
			thresholdVertex.mpSource == effectsCompositeVertex.mpSource,
			"all renderer-owned post passes share one exact vertex source");

		cVitaGxmForwardShaderSourceView invalid;
		invalid.mpSource = "sentinel";
		invalid.mlSourceSize = 123;
		invalid.mlExpectedFnv1a64 = 456;
		Check(!VitaGxmGetForwardShaderSource(
			static_cast<eVitaGxmForwardProgram>(
				eVitaGxmForwardProgram_Count),
			eVitaGxmForwardStage_Vertex, invalid) &&
			invalid.mpSource == NULL && invalid.mlSourceSize == 0 &&
			invalid.mlExpectedFnv1a64 == 0,
			"invalid program fails closed and clears the output view");
		Check(!VitaGxmGetForwardShaderSource(eVitaGxmForwardProgram_Solid,
			static_cast<eVitaGxmForwardStage>(99), invalid) &&
			VitaGxmGetForwardShaderSourceIdentity(
				eVitaGxmForwardProgram_Solid,
				static_cast<eVitaGxmForwardStage>(99)) == NULL,
			"invalid stage fails closed for source and identity lookups");
		Check(VitaGxmForwardShaderSourceFnv1a64(NULL, 1) == 0 &&
			VitaGxmForwardShaderSourceFnv1a64(NULL, 0) ==
				UINT64_C(14695981039346656037),
			"FNV helper handles invalid and empty inputs deterministically");
	}

	void TestPinnedSamplerBindings()
	{
		using namespace hpl;
		for(int programIndex = 0;
			programIndex < eVitaGxmForwardProgram_Count; ++programIndex)
		{
			const eVitaGxmForwardProgram program =
				static_cast<eVitaGxmForwardProgram>(programIndex);
			cVitaGxmForwardShaderSourceView fragment;
			Check(VitaGxmGetForwardShaderSource(program,
				eVitaGxmForwardStage_Fragment, fragment),
				"fragment source is available for sampler binding checks");
			if(fragment.mpSource == NULL) continue;

			const std::string source(fragment.mpSource, fragment.mlSourceSize);
			const uint32_t samplerCount = VitaGxmGetForwardSamplerCount(program);
			for(uint32_t i = 0; i < samplerCount; ++i)
			{
				const cVitaGxmForwardSamplerContract *pSampler =
					VitaGxmGetForwardSampler(program, i);
				Check(source.find(pSampler->mpName) != std::string::npos,
					"every sampler contract is declared in its fragment source");
				if(pSampler->mlTextureUnit < kVitaForwardShadowTextureUnit)
					continue;
				Check(source.find(ExplicitTextureUnitSemantic(*pSampler)) !=
					std::string::npos,
					"non-dense GXM sampler resource indices are explicitly pinned");
			}
		}
	}

	void TestShadowFiltering()
	{
		using namespace hpl;
		const eVitaGxmForwardProgram programs[] = {
			eVitaGxmForwardProgram_SolidShadow,
			eVitaGxmForwardProgram_SolidShadowCube,
			eVitaGxmForwardProgram_SolidShadowGobo
		};
		for(size_t i = 0; i < sizeof(programs) / sizeof(programs[0]); ++i)
		{
			cVitaGxmForwardShaderSourceView fragment;
			Check(VitaGxmGetForwardShaderSource(programs[i],
				eVitaGxmForwardStage_Fragment, fragment),
				"shadow receiver fragment source is available");
			if(fragment.mpSource == NULL) continue;
			const std::string source(fragment.mpSource, fragment.mlSourceSize);
			Check(source.find("float CompareShadowDepth") != std::string::npos,
				"shadow receiver has a reusable depth comparison helper");
			Check(CountOccurrences(source,
				"visibility+=CompareShadowDepth(projected.xy+") == 4 &&
				source.find("visibility*=0.25") != std::string::npos,
				"shadow receiver averages a bounded four-tap PCF kernel");
			Check(source.find("0.001953125") != std::string::npos,
				"PCF offsets are pinned to half a 256x256 shadow texel");
			Check(source.find(
				"return 1.0- vglMul(uShadowActive,1.0-visibility);") !=
				std::string::npos,
				"shadow selection transitions fade from unshadowed visibility");
		}
	}

	void TestAuthoredFalloffCurves()
	{
		using namespace hpl;
		const eVitaGxmForwardProgram programs[] = {
			eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardProgram_SolidShadow,
			eVitaGxmForwardProgram_SolidCube,
			eVitaGxmForwardProgram_SolidShadowCube,
			eVitaGxmForwardProgram_SolidShadowGobo
		};
		for(size_t i = 0; i < sizeof(programs) / sizeof(programs[0]); ++i)
		{
			cVitaGxmForwardShaderSourceView fragment;
			Check(VitaGxmGetForwardShaderSource(programs[i],
				eVitaGxmForwardStage_Fragment, fragment),
				"solid fragment source is available for falloff checks");
			if(fragment.mpSource == NULL) continue;
			const std::string source(fragment.mpSource, fragment.mlSourceSize);
			Check(CountOccurrences(source,
				"uniform vec4 uLightFalloffModes;") == 1 &&
				CountOccurrences(source,
					"uniform float uActiveLightCount;") == 1 &&
				CountOccurrences(source, "float EvaluateFalloff(") == 1,
				"every solid permutation declares the bounded light ABI and evaluator");
			Check(source.find("start=0.0549019608") != std::string::npos &&
				source.find("start=0.7568627451") != std::string::npos &&
				source.find("start=0.9607843137") != std::string::npos &&
				source.find("scale=0.9882352941") != std::string::npos,
				"core, short and instant retail ramp windows remain pinned");
			Check(source.find(
				"EvaluateFalloff(dot(scaledDelta,scaledDelta),radialMode)") !=
					std::string::npos &&
				source.find("EvaluateFalloff(1.0-cone,spotMode)") !=
					std::string::npos,
				"radial and cone coordinates match the desktop deferred shader");
			Check(source.find("floor(packedFalloffMode/3.0)") !=
					std::string::npos &&
				CountOccurrences(source, "uLightFalloffModes.") == 4,
				"each of four light slots decodes its exact packed radial/spot modes");
			Check(source.find("sampler1D") == std::string::npos &&
				source.find("texture1D") == std::string::npos,
				"authored falloff preservation adds no 1D sampler overhead");
		}
	}

	void TestStaticSpotGobo()
	{
		using namespace hpl;
		cVitaGxmForwardShaderSourceView baseShadow;
		cVitaGxmForwardShaderSourceView gobo;
		cVitaGxmForwardShaderSourceView shadowCube;
		Check(VitaGxmGetForwardShaderSource(
			eVitaGxmForwardProgram_SolidShadow,
			eVitaGxmForwardStage_Fragment, baseShadow) &&
			VitaGxmGetForwardShaderSource(
				eVitaGxmForwardProgram_SolidShadowGobo,
				eVitaGxmForwardStage_Fragment, gobo) &&
			VitaGxmGetForwardShaderSource(
				eVitaGxmForwardProgram_SolidShadowCube,
				eVitaGxmForwardStage_Fragment, shadowCube),
			"base, gobo and cubemap shadow fragments are available");
		if(baseShadow.mpSource == NULL || gobo.mpSource == NULL ||
			shadowCube.mpSource == NULL)
			return;

		const std::string baseSource(baseShadow.mpSource,
			baseShadow.mlSourceSize);
		const std::string goboSource(gobo.mpSource, gobo.mlSourceSize);
		const std::string cubeSource(shadowCube.mpSource,
			shadowCube.mlSourceSize);
		Check(baseSource.find(
			"#define HPL_VITA_FORWARD_STATIC_GOBO 1") == std::string::npos &&
			goboSource.find(
				"#define HPL_VITA_FORWARD_STATIC_GOBO 1") != std::string::npos,
			"only the static spotlight-gobo permutation enables the feature");
		Check(goboSource.find("uGoboMap : TEXUNIT7") != std::string::npos &&
			goboSource.find(
				"texture2DProj(uGoboMap,vShadowCoord).rgb") !=
				std::string::npos,
			"gobo projection reuses the selected spotlight shadow coordinate on unit seven");
		Check(goboSource.find(
			"selectedLightModulation*=GoboProjectionColor();") !=
				std::string::npos &&
			CountOccurrences(goboSource,
				"*=selectedLightModulation;") == 4,
			"projected gobo RGB modulates only the selected light contribution");
		Check(baseSource.find("skipCone") == std::string::npos &&
			cubeSource.find("skipCone") == std::string::npos &&
			goboSource.find("float skipCone") != std::string::npos &&
			goboSource.find(
				"if(directionCone.w>=0.0&&skipCone<0.5)") !=
					std::string::npos,
			"only the static gobo permutation can bypass analytic cone attenuation");
		Check(goboSource.find(
			"float attenuation=EvaluateFalloff(dot(scaledDelta,scaledDelta),radialMode);") !=
				std::string::npos,
			"the selected gobo light retains its authored radial attenuation");
		Check(CountOccurrences(goboSource, "?1.0:0.0);") == 4 &&
			goboSource.find("(uShadowLightIndex<0.5)?1.0:0.0);") !=
				std::string::npos &&
			goboSource.find(
				"(uShadowLightIndex>=0.5&&uShadowLightIndex<1.5)?1.0:0.0);") !=
					std::string::npos &&
			goboSource.find(
				"(uShadowLightIndex>=1.5&&uShadowLightIndex<2.5)?1.0:0.0);") !=
					std::string::npos &&
			goboSource.find("(uShadowLightIndex>=2.5)?1.0:0.0);") !=
				std::string::npos,
			"only the selected gobo light skips cone attenuation while the other slots retain it");
		Check(cubeSource.find("uGoboMap") == std::string::npos,
			"combined shadow/cubemap source deliberately omits gobos for now");
	}

	void TestSceneGammaFastPath()
	{
		using namespace hpl;
		const eVitaGxmForwardProgram scenePrograms[] = {
			eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardProgram_SolidShadow,
			eVitaGxmForwardProgram_SolidCube,
			eVitaGxmForwardProgram_SolidShadowCube,
			eVitaGxmForwardProgram_SolidShadowGobo,
			eVitaGxmForwardProgram_Translucent,
			eVitaGxmForwardProgram_SkyBox
		};
		for(size_t i = 0; i < sizeof(scenePrograms) /
			sizeof(scenePrograms[0]); ++i)
		{
			cVitaGxmForwardShaderSourceView fragment;
			Check(VitaGxmGetForwardShaderSource(scenePrograms[i],
				eVitaGxmForwardStage_Fragment, fragment),
				"scene fragment is available for identity-gamma checks");
			if(fragment.mpSource == NULL) continue;

			const std::string source(fragment.mpSource, fragment.mlSourceSize);
			const bool skyBox = scenePrograms[i] ==
				eVitaGxmForwardProgram_SkyBox;
			const bool translucent = scenePrograms[i] ==
				eVitaGxmForwardProgram_Translucent;
			const std::string guard = skyBox
				? "if(abs(uInverseGamma-1.0f)>0.0001f)"
				: "if(abs(uInverseGamma-1.0)>0.0001)";
			const std::string gammaTransfer = skyBox
				? "color.rgb=pow(color.rgb,float3(uInverseGamma));"
				: (translucent
					? "color.rgb=pow(color.rgb,vec3(uInverseGamma));"
					: "litColor=pow(litColor,vec3(uInverseGamma));");
			const std::string::size_type guardPosition = source.find(guard);
			const std::string::size_type transferPosition =
				source.find(gammaTransfer);
			Check(guardPosition != std::string::npos &&
				transferPosition != std::string::npos &&
				guardPosition < transferPosition,
				"scene gamma pow is guarded by the renderer-owned identity transfer");
		}
	}

	void TestRendererOwnedPostSources()
	{
		using namespace hpl;
		cVitaGxmForwardShaderSourceView threshold;
		cVitaGxmForwardShaderSourceView blur;
		cVitaGxmForwardShaderSourceView composite;
		cVitaGxmForwardShaderSourceView effectsComposite;
		cVitaGxmForwardShaderSourceView imageTrailAccum;
		Check(VitaGxmGetForwardShaderSource(
			eVitaGxmForwardProgram_BloomThreshold,
			eVitaGxmForwardStage_Fragment, threshold) &&
			VitaGxmGetForwardShaderSource(eVitaGxmForwardProgram_BloomBlur,
				eVitaGxmForwardStage_Fragment, blur) &&
			VitaGxmGetForwardShaderSource(
				eVitaGxmForwardProgram_SceneComposite,
				eVitaGxmForwardStage_Fragment, composite) &&
			VitaGxmGetForwardShaderSource(
				eVitaGxmForwardProgram_SceneEffectsComposite,
				eVitaGxmForwardStage_Fragment, effectsComposite) &&
			VitaGxmGetForwardShaderSource(
				eVitaGxmForwardProgram_ImageTrailAccum,
				eVitaGxmForwardStage_Fragment, imageTrailAccum),
			"all five renderer-owned post fragments are available");
		if(threshold.mpSource == NULL || blur.mpSource == NULL ||
			composite.mpSource == NULL || effectsComposite.mpSource == NULL ||
			imageTrailAccum.mpSource == NULL)
			return;
		const std::string thresholdSource(threshold.mpSource,
			threshold.mlSourceSize);
		const std::string blurSource(blur.mpSource, blur.mlSourceSize);
		const std::string compositeSource(composite.mpSource,
			composite.mlSourceSize);
		const std::string effectsSource(effectsComposite.mpSource,
			effectsComposite.mlSourceSize);
		const std::string imageTrailSource(imageTrailAccum.mpSource,
			imageTrailAccum.mlSourceSize);
		Check(CountOccurrences(thresholdSource, "tex2D(uSceneMap") == 4 &&
			thresholdSource.find("uSceneMap : TEXUNIT0") !=
				std::string::npos &&
			thresholdSource.find("uSourceTexel") != std::string::npos &&
			thresholdSource.find("sampleOffset=uSourceTexel") !=
				std::string::npos &&
			thresholdSource.find("uThreshold") == std::string::npos &&
			thresholdSource.find("peak") == std::string::npos,
			"bloom pins unit zero and performs an unthresholded four-tap quarter-resolution downsample");
		Check(CountOccurrences(blurSource, "tex2D(uBlurMap") == 5 &&
			blurSource.find("uBlurMap : TEXUNIT0") != std::string::npos &&
			blurSource.find("uTexelStep*2.5f") != std::string::npos &&
			blurSource.find("uTexelStep*0.75f") != std::string::npos &&
			CountOccurrences(blurSource, ".rgb*0.25f") == 2 &&
			CountOccurrences(blurSource, ".rgb*0.3f") == 2 &&
			CountOccurrences(blurSource, ".rgb*0.5f") == 1 &&
			blurSource.find("color/1.6f") != std::string::npos,
			"blur pins unit zero and reproduces the normalized retail separable five-tap kernel");
		Check(compositeSource.find("uSceneMap : TEXUNIT0") !=
				std::string::npos &&
			compositeSource.find("uBloomMap") == std::string::npos &&
			CountOccurrences(compositeSource, "tex2D(") == 1 &&
			compositeSource.find("uInverseGamma-1.0") == std::string::npos &&
			compositeSource.find("pow(linearColor,float3(uInverseGamma))") !=
				std::string::npos,
			"performance composite samples scene exactly once and retains the final gamma transfer");
		Check(effectsSource.find("uAmpMap0 : TEXUNIT1") !=
				std::string::npos &&
			effectsSource.find("uAmpMap1 : TEXUNIT2") !=
				std::string::npos &&
			effectsSource.find("uZoomMap : TEXUNIT3") !=
				std::string::npos &&
			effectsSource.find("uSepiaMap : TEXUNIT4") !=
				std::string::npos &&
			CountOccurrences(effectsSource, "SampleScene(") == 7 &&
			effectsSource.find("uDistortionAlpha") != std::string::npos &&
			effectsSource.find("if(uDistortionAlpha.x>0.0001f||") !=
				std::string::npos &&
			effectsSource.find("uRadialBlur") != std::string::npos &&
			effectsSource.find("if(uRadialBlur.x>0.0001f)") !=
				std::string::npos &&
			CountOccurrences(effectsSource, "ResolveSceneUv(") == 7 &&
			effectsSource.find(
				"ResolveSceneUv(vTexCoord-blurStep,") !=
					std::string::npos &&
			effectsSource.find(
				"ResolveSceneUv(vTexCoord,safeMin,safeMax)") !=
					std::string::npos &&
			effectsSource.find("uSepiaAmount") != std::string::npos &&
			effectsSource.find("if(uSepiaAmount>0.0001f)") !=
				std::string::npos &&
			CountOccurrences(effectsSource, "tex2D(uSepiaMap") == 3 &&
			effectsSource.find("uBloomMap") == std::string::npos &&
			effectsSource.find("uInverseGamma-1.0") == std::string::npos &&
			effectsSource.find("float3(uInverseGamma)") != std::string::npos,
			"fused composite evaluates authored distortion independently at every radial tap, retains sepia/gamma and omits disabled bloom work");
		Check(imageTrailSource.find("uSceneMap : TEXUNIT0") !=
				std::string::npos &&
			imageTrailSource.find("uBloomMap") == std::string::npos &&
			imageTrailSource.find("uAmpMap0 : TEXUNIT1") !=
				std::string::npos &&
			imageTrailSource.find("uAmpMap1 : TEXUNIT2") !=
				std::string::npos &&
			imageTrailSource.find("uZoomMap : TEXUNIT3") !=
				std::string::npos &&
			imageTrailSource.find("uSourceAlpha") != std::string::npos &&
			imageTrailSource.find("saturate(uSourceAlpha)") !=
				std::string::npos &&
			imageTrailSource.find("uInverseGamma") == std::string::npos &&
			imageTrailSource.find("uRadialBlur") == std::string::npos &&
			imageTrailSource.find("uSepiaMap") == std::string::npos,
			"image-trail accumulation stores distortion in linear history before radial, sepia and gamma without disabled bloom work");
	}
}

int main()
{
	TestCatalog();
	TestDeduplicationAndInvalidInputs();
	TestPinnedSamplerBindings();
	TestShadowFiltering();
	TestAuthoredFalloffCurves();
	TestStaticSpotGobo();
	TestSceneGammaFastPath();
	TestRendererOwnedPostSources();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita GXM forward shader source test(s) failed\n";
		return 1;
	}
	std::cout << "Vita GXM forward shader source tests passed\n";
	return 0;
}
