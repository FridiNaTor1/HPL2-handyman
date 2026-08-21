/*
 * Focused policy and source-shape regressions for the bounded Vita spotlight
 * shadow path. This test is host-runnable and does not need VitaSDK.
 */

#include "graphics/VitaForwardShadowPolicy.h"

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

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
		++gFailures;
	}

	std::string ReadSource()
	{
		std::ifstream input(HPL2_VITA_FORWARD_SOURCE_PATH,
			std::ios::in | std::ios::binary);
		std::ostringstream source;
		source << input.rdbuf();
		Check(input.good() || input.eof(),
			"RendererVitaForward.cpp can be read");
		return source.str();
	}

	std::string Extract(const std::string& asSource,
		const std::string& asBegin, const std::string& asEnd)
	{
		const std::string::size_type begin = asSource.find(asBegin);
		Check(begin != std::string::npos, "shader source begin marker exists");
		if(begin == std::string::npos) return std::string();
		const std::string::size_type end = asSource.find(asEnd,
			begin + asBegin.size());
		Check(end != std::string::npos, "shader source end marker exists");
		if(end == std::string::npos) return std::string();
		return asSource.substr(begin, end - begin);
	}

	int Count(const std::string& asText, const std::string& asNeedle)
	{
		int count = 0;
		std::string::size_type pos = 0;
		while((pos = asText.find(asNeedle, pos)) != std::string::npos)
		{
			++count;
			pos += asNeedle.size();
		}
		return count;
	}

	void TestPolicy()
	{
		Check(!hpl::VitaForwardSpotShadowSupported(4),
			"four fragment units reject the five-sampler path");
		Check(hpl::VitaForwardSpotShadowSupported(5),
			"five fragment units admit the bounded shadow path");
		Check(hpl::kVitaForwardShadowTextureUnit == 4,
			"shadow texture does not alias base material units zero to three");
		Check(!hpl::VitaForwardCubeMapSupported(6) &&
			hpl::VitaForwardCubeMapSupported(7),
			"authored cubemap variants require their seven declared samplers");
		Check(hpl::kVitaForwardCubeMapTextureUnit == 5 &&
			hpl::kVitaForwardCubeMapAlphaTextureUnit == 6,
			"cubemap textures do not alias base maps or the shadow map");
		Check(hpl::VitaForwardSpotShadowRefreshDue(0, -1),
			"an uninitialised map refreshes immediately");
		Check(!hpl::VitaForwardSpotShadowRefreshDue(29, 0),
			"cached static maps remain valid inside the bounded cadence");
		Check(hpl::VitaForwardSpotShadowRefreshDue(30, 0),
			"cached maps refresh at the bounded cadence");
		Check(!hpl::VitaForwardSpotShadowRefreshDue(7, 0,
			hpl::kVitaForwardDynamicShadowRefreshFrames) &&
			hpl::VitaForwardSpotShadowRefreshDue(8, 0,
			hpl::kVitaForwardDynamicShadowRefreshFrames),
			"stationary dynamic casters use the shorter safety cadence");
	}

	void TestShaderSourceShape()
	{
		const std::string source = ReadSource();
		const std::string transVertex = Extract(source,
			"const char *gVitaTransVertexShader",
			"const char *gVitaTransFragmentShader");
		Check(Count(transVertex, "attribute vec3 aTexCoord0;") == 1,
			"translucent vertex shader declares aTexCoord0 exactly once");

		const std::string forwardFragment = Extract(source,
			"const char *gVitaForwardFragmentShader",
			"const char *gVitaShadowVertexShader");
		Check(Count(forwardFragment, "uniform sampler2D uShadowMap;") == 1,
			"shadow receiver has one regular colour sampler");
		Check(forwardFragment.find("sampler2DShadow") == std::string::npos,
			"receiver does not require unsupported depth-compare sampling");
		Check(forwardFragment.find("DecodeShadowDepth") != std::string::npos,
			"receiver manually decodes colour-encoded depth");
		Check(Count(forwardFragment, "uniform samplerCube uCubeMap;") == 1 &&
			Count(forwardFragment,
				"uniform sampler2D uCubeMapAlpha;") == 1,
			"authored environment reflection uses distinct cube and alpha samplers");
		Check(forwardFragment.find(
			"envUv = (uInverseViewRotation * vec4(envUv, 1.0)).xyz;") !=
			std::string::npos &&
			forwardFragment.find("surfaceDiffuse += reflectionColor * fresnel;") !=
			std::string::npos,
			"cubemap variant preserves the desktop inverse-view and Fresnel semantics");
		Check(forwardFragment.find("uniform sampler2D uSpecularMap;") !=
			std::string::npos,
			"optional graphics variants preserve the authored specular map");

		const std::string casterFragment = Extract(source,
			"const char *gVitaShadowFragmentShader",
			"const char *gVitaTransVertexShader");
		Check(casterFragment.find("EncodeShadowDepth") != std::string::npos,
			"caster writes colour-encoded depth");
		Check(source.find("!mpCurrentSettings->mbRenderShadows") !=
			std::string::npos,
			"runtime render settings can disable the bounded shadow path");
		Check(source.find("sSource.find(\"#version\")") !=
			std::string::npos,
			"feature defines are inserted after the GLSL version directive");
		Check(source.find("gVitaForwardVertexShader, true, true);") !=
			std::string::npos &&
			source.find("gVitaForwardFragmentShader, true, true);") !=
			std::string::npos,
			"combined cubemap and bounded-shadow shader variant is generated");
		Check(source.find("kVitaForwardCubeMapTextureUnit, pCubeMap") !=
			std::string::npos &&
			source.find("kVitaForwardCubeMapAlphaTextureUnit, pCubeMapAlpha") !=
			std::string::npos,
			"authored cubemap textures are bound to their dedicated units");
		Check(source.find("\"soliddiffuse\"") != std::string::npos,
			"SolidDiffuse variables are type-guarded before their authored values are read");
		Check(source.find("SSAO, planar world reflections") !=
			std::string::npos,
			"unsafe screen-space and recursive reflection paths remain explicit omissions");
		Check(source.find("GetViewProjMatrix(), mtxInverseView") !=
			std::string::npos,
			"receiver converts camera-view coordinates with the pre-biased light matrix");
	}
}

int main()
{
	TestPolicy();
	TestShaderSourceShape();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita forward shadow test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita forward shadow policy tests passed\n";
	return EXIT_SUCCESS;
}
