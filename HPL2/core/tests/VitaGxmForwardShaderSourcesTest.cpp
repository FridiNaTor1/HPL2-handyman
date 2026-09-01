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
		{ { 9151u, UINT64_C(0xa6101d7ef247a1c1) },
		  { 12108u, UINT64_C(0x506ab9a2752d6f8a) } },
		{ { 9529u, UINT64_C(0xf2a140f1bddcc767) },
		  { 16128u, UINT64_C(0x0189d7acc864d24a) } },
		{ { 8798u, UINT64_C(0x533657a0f4aadf1f) },
		  { 9098u, UINT64_C(0xf21244a9f276da4c) } },
		{ { 9408u, UINT64_C(0x5a1254b86658551c) },
		  { 14919u, UINT64_C(0x90caa813b40e3a8d) } },
		{ { 9529u, UINT64_C(0xf2a140f1bddcc767) },
		  { 16207u, UINT64_C(0x75201d240340355b) } },
		{ { 8950u, UINT64_C(0x8a141fc03593ffe8) },
		  { 10129u, UINT64_C(0xd06b81036da55395) } },
		{ { 280u, UINT64_C(0x42eb10507178fca0) },
		  { 368u, UINT64_C(0x535512771fea8c99) } },
		{ { 273u, UINT64_C(0x02e45c8f700c7e56) },
		  { 477u, UINT64_C(0xb33be309f521ec1c) } },
		{ { 273u, UINT64_C(0x02e45c8f700c7e56) },
		  { 441u, UINT64_C(0x704c30eed36980b0) } },
		{ { 273u, UINT64_C(0x02e45c8f700c7e56) },
		  { 1004u, UINT64_C(0x53a2936876620a54) } },
		{ { 9529u, UINT64_C(0xf2a140f1bddcc767) },
		  { 16378u, UINT64_C(0xaa9012b598e1fc2d) } },
		{ { 273u, UINT64_C(0x02e45c8f700c7e56) },
		  { 3176u, UINT64_C(0x81d06619dc065403) } },
		{ { 273u, UINT64_C(0x02e45c8f700c7e56) },
		  { 1156u, UINT64_C(0x2fa60e0aa3e34ddb) } },
		{ { 9151u, UINT64_C(0xa6101d7ef247a1c1) },
		  { 12141u, UINT64_C(0x1a55f903ef5ff365) } },
		{ { 9529u, UINT64_C(0xf2a140f1bddcc767) },
		  { 16161u, UINT64_C(0xe8d4b2b3cb11c075) } },
		{ { 9529u, UINT64_C(0xf2a140f1bddcc767) },
		  { 16411u, UINT64_C(0xf701a28396fe21f8) } },
		{ { 9151u, UINT64_C(0xa6101d7ef247a1c1) },
		  { 11760u, UINT64_C(0x17465628e35555df) } },
		{ { 8950u, UINT64_C(0x8a141fc03593ffe8) },
		  { 9809u, UINT64_C(0xe2cba49a074ef2a6) } },
		{ { 9151u, UINT64_C(0xa6101d7ef247a1c1) },
		  { 12200u, UINT64_C(0xfe87ef940a3a3f0a) } }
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
					"all program stages reconstruct successfully");
				if(view.mpSource == NULL) continue;

				const cExpectedIdentity& expected =
					gvExpected[programIndex][stageIndex];
				const cVitaGxmForwardShaderSourceIdentity *pIdentity =
					VitaGxmGetForwardShaderSourceIdentity(program, stage);
				const bool identityMatches = pIdentity != NULL &&
					pIdentity->mlSourceSize == expected.mlSize &&
					pIdentity->mlFnv1a64 == expected.mlFnv;
				const uint64_t actualFnv =
					VitaGxmForwardShaderSourceFnv1a64(view.mpSource,
						view.mlSourceSize);
				if(!identityMatches || view.mlSourceSize != expected.mlSize ||
					actualFnv != expected.mlFnv)
				{
					std::cerr << "identity mismatch program=" << programIndex
						<< " stage=" << stageIndex << " actual_size="
						<< view.mlSourceSize
						<< " actual_fnv=0x" << std::hex
						<< actualFnv << std::dec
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
						: (program == eVitaGxmForwardProgram_SolidShadowGobo ||
							program == eVitaGxmForwardProgram_LitDecalShadowGobo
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
		cVitaGxmForwardShaderSourceView fastLightMathVertex;
		cVitaGxmForwardShaderSourceView sharedDiffuseAlphaVertex;
		cVitaGxmForwardShaderSourceView decalVertex;
		cVitaGxmForwardShaderSourceView cubeVertex;
		cVitaGxmForwardShaderSourceView shadowVertex;
		cVitaGxmForwardShaderSourceView shadowCubeVertex;
		cVitaGxmForwardShaderSourceView shadowGoboVertex;
		Check(VitaGxmGetForwardShaderSource(eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardStage_Vertex, solidVertex) &&
			VitaGxmGetForwardShaderSource(
				eVitaGxmForwardProgram_SolidFastLightMath,
				eVitaGxmForwardStage_Vertex, fastLightMathVertex) &&
			VitaGxmGetForwardShaderSource(
				eVitaGxmForwardProgram_SolidSharedDiffuseAlpha,
				eVitaGxmForwardStage_Vertex, sharedDiffuseAlphaVertex) &&
			VitaGxmGetForwardShaderSource(eVitaGxmForwardProgram_LitDecal,
				eVitaGxmForwardStage_Vertex, decalVertex) &&
			VitaGxmGetForwardShaderSource(eVitaGxmForwardProgram_SolidCube,
				eVitaGxmForwardStage_Vertex, cubeVertex) &&
			solidVertex.mpSource == decalVertex.mpSource &&
			solidVertex.mpSource == fastLightMathVertex.mpSource &&
			solidVertex.mpSource == sharedDiffuseAlphaVertex.mpSource &&
			solidVertex.mpSource != cubeVertex.mpSource,
			"fixed solid, fast-light-math, shared-alpha and decal programs share a lean vertex source distinct from the full cubemap source");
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

	void TestFixedOneLightSpecialization()
	{
		using namespace hpl;
		const eVitaGxmForwardProgram fixedPrograms[] = {
			eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardProgram_LitDecal,
			eVitaGxmForwardProgram_SolidFastLightMath
		};
		for(size_t i = 0; i < sizeof(fixedPrograms) /
			sizeof(fixedPrograms[0]); ++i)
		{
			cVitaGxmForwardShaderSourceView vertex;
			cVitaGxmForwardShaderSourceView fragment;
			Check(VitaGxmGetForwardShaderSource(fixedPrograms[i],
				eVitaGxmForwardStage_Vertex, vertex) &&
				VitaGxmGetForwardShaderSource(fixedPrograms[i],
					eVitaGxmForwardStage_Fragment, fragment),
				"fixed one-light program stages remain available");
			if(vertex.mpSource == NULL || fragment.mpSource == NULL) continue;

			const std::string vertexSource(vertex.mpSource, vertex.mlSourceSize);
			const std::string fragmentSource(fragment.mpSource,
				fragment.mlSourceSize);
			Check(vertexSource.find("aTangent") == std::string::npos &&
				vertexSource.find("vViewTangent") == std::string::npos &&
				vertexSource.find("vViewBinormal") == std::string::npos &&
				vertexSource.find("VOUT(vec4 vVertexColor,3);") !=
					std::string::npos,
				"fixed vertex omits tangent fetch/basis and packs four varyings");
			Check(fragmentSource.find("uNormalMap") == std::string::npos &&
				fragmentSource.find("uSpecularMap") == std::string::npos &&
				fragmentSource.find("uHasNormal") == std::string::npos &&
				fragmentSource.find("uHasSpecular") == std::string::npos &&
				fragmentSource.find("eyeDirection") == std::string::npos &&
				fragmentSource.find("specularAmount") == std::string::npos &&
				fragmentSource.find("halfDirection") == std::string::npos,
				"fixed fragment removes disabled map, eye-vector and specular work");
			Check(CountOccurrences(fragmentSource,
					"uniform vec4 uLightPositionRadius") == 1 &&
				CountOccurrences(fragmentSource,
					"uniform vec4 uLightColor") == 1 &&
				CountOccurrences(fragmentSource,
					"uniform vec4 uLightDirectionCone") == 1 &&
				CountOccurrences(fragmentSource,
					"if(uActiveLightCount>") == 1 &&
				fragmentSource.find("uLightPositionRadius1") ==
					std::string::npos &&
				fragmentSource.find("litColor+=light0;") != std::string::npos,
				"fixed fragment compiles exactly one optional direct-light slot");
			Check(fragmentSource.find(
					"vec3 lightingNormal=normalize(vViewNormal);") !=
						std::string::npos &&
				fragmentSource.find(
					"uniform sampler2D uAuxMap : TEXUNIT3;") !=
					std::string::npos &&
				fragmentSource.find("texture2D(uAuxMap,vUv).a<0.5") !=
					std::string::npos &&
				fragmentSource.find("emission=") != std::string::npos &&
				fragmentSource.find("float fog=FogAmount();") !=
					std::string::npos &&
				fragmentSource.find("if(uCoverage<0.999)") !=
					std::string::npos &&
				fragmentSource.find("uInverseGamma") != std::string::npos,
				"fixed fragment retains vertex-normal lighting and all visible material/post behavior");
		}

		cVitaGxmForwardShaderSourceView baselineFragment;
		cVitaGxmForwardShaderSourceView fastFragment;
		Check(VitaGxmGetForwardShaderSource(eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardStage_Fragment, baselineFragment) &&
			VitaGxmGetForwardShaderSource(
				eVitaGxmForwardProgram_SolidFastLightMath,
				eVitaGxmForwardStage_Fragment, fastFragment),
			"baseline and fast-light-math fragments remain available for A/B");
		if(baselineFragment.mpSource != NULL && fastFragment.mpSource != NULL)
		{
			const std::string baseline(baselineFragment.mpSource,
				baselineFragment.mlSourceSize);
			const std::string fast(fastFragment.mpSource,
				fastFragment.mlSourceSize);
			Check(baseline.find("float distanceToLight=length(delta);") !=
					std::string::npos &&
				baseline.find("dot(scaledDelta,scaledDelta)") !=
					std::string::npos &&
				fast.find("float distanceSquared=dot(delta,delta);") !=
					std::string::npos &&
				fast.find("inversesqrt(max(distanceSquared,0.00000001))") !=
					std::string::npos &&
				fast.find("dot(scaledDelta,scaledDelta)") == std::string::npos,
				"fast light math reuses one squared distance without changing other lighting policy");
		}

		cVitaGxmForwardShaderSourceView fullVertex;
		cVitaGxmForwardShaderSourceView fullFragment;
		Check(VitaGxmGetForwardShaderSource(
			eVitaGxmForwardProgram_SolidShadow,
			eVitaGxmForwardStage_Vertex, fullVertex) &&
			VitaGxmGetForwardShaderSource(
				eVitaGxmForwardProgram_SolidShadow,
				eVitaGxmForwardStage_Fragment, fullFragment) &&
			std::string(fullVertex.mpSource, fullVertex.mlSourceSize).find(
				"aTangent") != std::string::npos &&
			std::string(fullFragment.mpSource, fullFragment.mlSourceSize).find(
				"uLightPositionRadius3") != std::string::npos,
			"dormant full-feature permutations keep their captured tangent and four-light ABI");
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
				const bool fixedAux =
					(program == eVitaGxmForwardProgram_Solid ||
						program == eVitaGxmForwardProgram_LitDecal ||
						program ==
							eVitaGxmForwardProgram_SolidFastLightMath) &&
					pSampler->mlTextureUnit == 3;
				if(pSampler->mlTextureUnit < kVitaForwardShadowTextureUnit &&
					!fixedAux)
					continue;
				Check(source.find(ExplicitTextureUnitSemantic(*pSampler)) !=
					std::string::npos,
					"non-dense GXM sampler resource indices are explicitly pinned");
			}
		}
	}

	void TestSharedDiffuseAlphaSpecialization()
	{
		using namespace hpl;
		cVitaGxmForwardShaderSourceView fragment;
		Check(VitaGxmGetForwardShaderSource(
			eVitaGxmForwardProgram_SolidSharedDiffuseAlpha,
			eVitaGxmForwardStage_Fragment, fragment),
			"shared diffuse-alpha fragment remains identity-valid");
		if(fragment.mpSource == NULL) return;

		const std::string source(fragment.mpSource, fragment.mlSourceSize);
		Check(CountOccurrences(source, "texture2D(uDiffuseMap,vUv)") == 1 &&
			CountOccurrences(source, "texture2D(") == 1 &&
			source.find("uAuxMap") == std::string::npos &&
			source.find("uAuxMode") == std::string::npos &&
			source.find("uIlluminationAmount") == std::string::npos &&
			source.find("uEmissionOnly") == std::string::npos,
			"shared diffuse-alpha fragment has a statically provable single texture fetch");
		const std::string::size_type savedAlpha =
			source.find("float sharedAlpha=diffuseSample.a;");
		const std::string::size_type vertexModulation =
			source.find("diffuseSample*=vVertexColor;");
		const std::string::size_type alphaTest =
			source.find("if(sharedAlpha<0.5)discard;");
		Check(savedAlpha != std::string::npos &&
			vertexModulation != std::string::npos &&
			alphaTest != std::string::npos &&
			savedAlpha < vertexModulation && vertexModulation < alphaTest,
			"shared alpha preserves the raw texture value before vertex-color modulation");
		Check(source.find("if(uCoverage<0.999)") != std::string::npos &&
			source.find("float fog=FogAmount();") != std::string::npos &&
			source.find("litColor=mix(litColor,uFogColor.rgb,fog);") !=
				std::string::npos &&
			source.find("uInverseGamma") != std::string::npos,
			"shared specialization retains coverage, current fog and gamma output");
	}

	void TestTranslucentAddSpecialization()
	{
		using namespace hpl;
		cVitaGxmForwardShaderSourceView fragment;
		Check(VitaGxmGetForwardShaderSource(
			eVitaGxmForwardProgram_TranslucentAdd,
			eVitaGxmForwardStage_Fragment, fragment),
			"additive translucent fragment remains identity-valid");
		if(fragment.mpSource == NULL) return;

		const std::string source(fragment.mpSource, fragment.mlSourceSize);
		Check(source.find("uBlendMode") == std::string::npos &&
			source.find("else if(uBlendMode") == std::string::npos &&
			CountOccurrences(source, "color.rgb*=finalAlpha;") == 1,
			"additive translucent fragment statically retains only the exact additive path");
		Check(source.find("texture2D(uDiffuseMap,vUv)") != std::string::npos &&
			source.find("color*=vVertexColor;") != std::string::npos &&
			source.find("uInverseGamma") != std::string::npos &&
			source.find("if(uCoverage<0.999)") != std::string::npos &&
			source.find("float visibility=1.0;") != std::string::npos &&
			source.find("float finalAlpha= vglMul(uAlpha,visibility);") !=
				std::string::npos,
			"additive specialization retains texture, vertex color, gamma, coverage and fog math");
	}

	void TestLitDecalAlphaCutoff()
	{
		using namespace hpl;
		const eVitaGxmForwardProgram ordinaryPrograms[] = {
			eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardProgram_SolidShadow,
			eVitaGxmForwardProgram_SolidShadowGobo
		};
		for(size_t i = 0; i < sizeof(ordinaryPrograms) /
			sizeof(ordinaryPrograms[0]); ++i)
		{
			cVitaGxmForwardShaderSourceView fragment;
			Check(VitaGxmGetForwardShaderSource(ordinaryPrograms[i],
				eVitaGxmForwardStage_Fragment, fragment),
				"ordinary solid fragment remains available");
			if(fragment.mpSource == NULL) continue;
			const std::string source(fragment.mpSource, fragment.mlSourceSize);
			Check(source.find("if(diffuseSample.a<0.01)discard;") ==
					std::string::npos &&
				source.find("uAlphaLimit") == std::string::npos,
				"ordinary solid permutations remain free of decal alpha policy");
		}

		const eVitaGxmForwardProgram decalPrograms[] = {
			eVitaGxmForwardProgram_LitDecal,
			eVitaGxmForwardProgram_LitDecalShadow,
			eVitaGxmForwardProgram_LitDecalShadowGobo
		};
		for(size_t i = 0; i < sizeof(decalPrograms) /
			sizeof(decalPrograms[0]); ++i)
		{
			cVitaGxmForwardShaderSourceView fragment;
			Check(VitaGxmGetForwardShaderSource(decalPrograms[i],
				eVitaGxmForwardStage_Fragment, fragment),
				"dedicated lit-decal fragment is available");
			if(fragment.mpSource == NULL) continue;
			const std::string source(fragment.mpSource, fragment.mlSourceSize);
			const std::string cutoff =
				"if(diffuseSample.a<0.01)discard;";
			const std::string::size_type alpha =
				source.find("diffuseSample*=vVertexColor;");
			const std::string::size_type cutoffPosition = source.find(cutoff);
			const std::string::size_type fog =
				source.find("float fog=FogAmount();", cutoffPosition);
			const bool fixedBase = decalPrograms[i] ==
				eVitaGxmForwardProgram_LitDecal;
			const std::string::size_type lighting = source.find(fixedBase
				? "vec3 surfaceDiffuse=diffuseSample.rgb;"
				: "vec3 normal=normalize(vViewNormal);", cutoffPosition);
			Check(CountOccurrences(source, cutoff) == 1 &&
				alpha != std::string::npos &&
				cutoffPosition != std::string::npos && alpha < cutoffPosition &&
				fog != std::string::npos && cutoffPosition < fog &&
				lighting != std::string::npos && cutoffPosition < lighting,
				"fixed decal cutoff runs once after final alpha and before fog or lighting");
			Check(source.find("uAlphaLimit") == std::string::npos &&
				source.find(
					"vec3 litColor= vglMul(surfaceDiffuse,uBoxAmbient);") !=
						std::string::npos &&
				(fixedBase
					? source.find("litColor+=light0;") != std::string::npos
					: source.find("light0+light1+light2+light3") !=
						std::string::npos) &&
				source.find("litColor=mix(litColor,uFogColor.rgb,fog);") !=
					std::string::npos &&
				source.find(
					"gl_FragColor=vec4(litColor,diffuseSample.a);") !=
						std::string::npos,
				"decal specialization retains the complete lighting, fog and alpha output");
		}

		cVitaGxmForwardShaderSourceView shadow;
		cVitaGxmForwardShaderSourceView gobo;
		Check(VitaGxmGetForwardShaderSource(
			eVitaGxmForwardProgram_LitDecalShadow,
			eVitaGxmForwardStage_Fragment, shadow) &&
			VitaGxmGetForwardShaderSource(
				eVitaGxmForwardProgram_LitDecalShadowGobo,
				eVitaGxmForwardStage_Fragment, gobo) &&
			shadow.mpSource != NULL && gobo.mpSource != NULL &&
			std::string(shadow.mpSource, shadow.mlSourceSize).find(
				"float ShadowVisibility()") != std::string::npos &&
			std::string(gobo.mpSource, gobo.mlSourceSize).find(
				"#define HPL_VITA_FORWARD_STATIC_GOBO 1") !=
					std::string::npos &&
			std::string(gobo.mpSource, gobo.mlSourceSize).find(
				"selectedLightModulation*=GoboProjectionColor();") !=
					std::string::npos,
			"decal shadow and gobo permutations retain their projection paths");
	}

	void TestShadowFiltering()
	{
		using namespace hpl;
		const eVitaGxmForwardProgram programs[] = {
			eVitaGxmForwardProgram_SolidShadow,
			eVitaGxmForwardProgram_SolidShadowCube,
			eVitaGxmForwardProgram_SolidShadowGobo,
			eVitaGxmForwardProgram_LitDecalShadow,
			eVitaGxmForwardProgram_LitDecalShadowGobo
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
			const bool fixedOneLight = programs[i] ==
				eVitaGxmForwardProgram_Solid;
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
				CountOccurrences(source, "uLightFalloffModes.") ==
					(fixedOneLight ? 1u : 4u),
				"each compiled light slot decodes its exact packed radial/spot mode");
			Check(CountOccurrences(source,
					"if(uActiveLightCount>") == (fixedOneLight ? 1u : 4u) &&
				source.find("if(uActiveLightCount>0.5)light0=") !=
					std::string::npos &&
				(fixedOneLight
					? source.find("if(uActiveLightCount>1.5)") ==
						std::string::npos
					: source.find("if(uActiveLightCount>1.5)light1=") !=
							std::string::npos &&
						source.find("if(uActiveLightCount>2.5)light2=") !=
							std::string::npos &&
						source.find("if(uActiveLightCount>3.5)light3=") !=
							std::string::npos),
				"every solid permutation gates exactly its compiled uniform slots");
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

	void TestFogCurveFastPath()
	{
		using namespace hpl;
		const eVitaGxmForwardProgram fogPrograms[] = {
			eVitaGxmForwardProgram_Solid,
			eVitaGxmForwardProgram_SolidShadow,
			eVitaGxmForwardProgram_SolidCube,
			eVitaGxmForwardProgram_SolidShadowCube,
			eVitaGxmForwardProgram_Translucent,
			eVitaGxmForwardProgram_SolidShadowGobo,
			eVitaGxmForwardProgram_LitDecal,
			eVitaGxmForwardProgram_LitDecalShadow,
			eVitaGxmForwardProgram_LitDecalShadowGobo
		};
		for(size_t i = 0; i < sizeof(fogPrograms) /
			sizeof(fogPrograms[0]); ++i)
		{
			cVitaGxmForwardShaderSourceView fragment;
			Check(VitaGxmGetForwardShaderSource(fogPrograms[i],
				eVitaGxmForwardStage_Fragment, fragment),
				"fog fragment is available for curve fast-path checks");
			if(fragment.mpSource == NULL) continue;

			const std::string source(fragment.mpSource, fragment.mlSourceSize);
			Check(CountOccurrences(source,
					"float EvaluateFogCurve(float linearFog)") == 1 &&
				source.find(
					"if(linearFog<=0.0||linearFog>=1.0)return linearFog;") !=
						std::string::npos &&
				source.find(
					"if(abs(uFogFalloff-1.0)<0.0001)return linearFog;") !=
						std::string::npos &&
				source.find(
					"if(abs(uFogFalloff-0.5)<0.0001)return sqrt(linearFog);") !=
						std::string::npos &&
				CountOccurrences(source,
					"return pow(linearFog,max(uFogFalloff,0.0001));") == 1 &&
				CountOccurrences(source,
					"vglMul(EvaluateFogCurve(linearFog),") == 1 &&
				source.find("vglMul(pow(linearFog") == std::string::npos,
				"fog skips general exponentiation at endpoints and for authored linear or square-root curves");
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
			compositeSource.find("ApplyFastGamma(linearColor)") !=
				std::string::npos &&
			compositeSource.find("sqrt(linearColor)") != std::string::npos &&
			compositeSource.find("linearColor*linearColor") !=
				std::string::npos &&
			compositeSource.find(
				"clamp(uInverseGamma,0.5f,4.0f)") != std::string::npos &&
			compositeSource.find(
				"abs(exponent-1.0f)<=0.0001f") != std::string::npos &&
			compositeSource.find("if(exponent<=3.0f)") !=
				std::string::npos &&
			compositeSource.find("pow(") == std::string::npos,
			"performance composite samples scene exactly once and uses the bounded cheap final gamma transfer");
		Check(effectsSource.find("uAmpMap0 : TEXUNIT1") !=
				std::string::npos &&
			effectsSource.find("uAmpMap1 : TEXUNIT2") !=
				std::string::npos &&
			effectsSource.find("uZoomMap : TEXUNIT3") !=
				std::string::npos &&
			effectsSource.find("uSepiaMap : TEXUNIT4") !=
				std::string::npos &&
			CountOccurrences(effectsSource, "SampleScene(") == 5 &&
			effectsSource.find("uDistortionAlpha") != std::string::npos &&
			effectsSource.find("if(uDistortionAlpha.x>0.0001f||") !=
				std::string::npos &&
			effectsSource.find("uRadialBlur") != std::string::npos &&
			effectsSource.find("if(uRadialBlur.x>0.0001f)") !=
				std::string::npos &&
			CountOccurrences(effectsSource, "ResolveSceneUv(") == 2 &&
			effectsSource.find(
				"float2 centerUv=ResolveSceneUv(vTexCoord,safeMin,safeMax)") !=
					std::string::npos &&
			effectsSource.find("pairedStep=blurStep*0.6666666667f") !=
				std::string::npos &&
			CountOccurrences(effectsSource, "0.2727272727f") == 2 &&
			CountOccurrences(effectsSource, "0.4545454545f") == 1 &&
			effectsSource.find("uSepiaAmount") != std::string::npos &&
			effectsSource.find("if(uSepiaAmount>0.0001f)") !=
				std::string::npos &&
			CountOccurrences(effectsSource, "tex2D(uSepiaMap") == 3 &&
			effectsSource.find("uBloomMap") == std::string::npos &&
			effectsSource.find("uInverseGamma-1.0") == std::string::npos &&
			effectsSource.find("ApplyFastGamma(max(linearColor") !=
				std::string::npos &&
			effectsSource.find("sqrt(linearColor)") != std::string::npos &&
			effectsSource.find(
				"clamp(uInverseGamma,0.5f,4.0f)") != std::string::npos &&
			effectsSource.find(
				"abs(exponent-1.0f)<=0.0001f") != std::string::npos &&
			effectsSource.find("if(exponent<=3.0f)") !=
				std::string::npos &&
			effectsSource.find("pow(") == std::string::npos,
			"fused composite resolves authored distortion once, approximates the normalized radial kernel with three bilinear scene taps, retains sepia/gamma, and omits disabled bloom work");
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
	TestFixedOneLightSpecialization();
	TestSharedDiffuseAlphaSpecialization();
	TestTranslucentAddSpecialization();
	TestLitDecalAlphaCutoff();
	TestShadowFiltering();
	TestAuthoredFalloffCurves();
	TestStaticSpotGobo();
	TestSceneGammaFastPath();
	TestFogCurveFastPath();
	TestRendererOwnedPostSources();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita GXM forward shader source test(s) failed\n";
		return 1;
	}
	std::cout << "Vita GXM forward shader source tests passed\n";
	return 0;
}
