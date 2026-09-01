#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#ifndef HPL2_VITA_GXM_CONTEXT_SOURCE_PATH
#error HPL2_VITA_GXM_CONTEXT_SOURCE_PATH is required
#endif
#ifndef HPL2_VITA_GXM_CONTEXT_HEADER_PATH
#error HPL2_VITA_GXM_CONTEXT_HEADER_PATH is required
#endif
#ifndef HPL2_VITA_GXM_DEPTH_SOURCE_PATH
#error HPL2_VITA_GXM_DEPTH_SOURCE_PATH is required
#endif
#ifndef HPL2_VITA_GXM_TEXTURE_SOURCE_PATH
#error HPL2_VITA_GXM_TEXTURE_SOURCE_PATH is required
#endif
#ifndef HPL2_GRAPHICS_SOURCE_PATH
#error HPL2_GRAPHICS_SOURCE_PATH is required
#endif
#ifndef HPL2_VITA_FORWARD_RENDERER_SOURCE_PATH
#error HPL2_VITA_FORWARD_RENDERER_SOURCE_PATH is required
#endif

namespace {
	std::string Read(const char* apPath)
	{
		std::ifstream stream(apPath, std::ios::in | std::ios::binary);
		if(!stream)
		{
			std::cerr << "FAIL: could not read " << apPath << '\n';
			std::exit(1);
		}
		std::ostringstream contents;
		contents << stream.rdbuf();
		return contents.str();
	}

	void Contains(const std::string& aText, const char* apNeedle,
		const char* apMessage)
	{
		if(aText.find(apNeedle) != std::string::npos) return;
		std::cerr << "FAIL: " << apMessage << '\n';
		std::exit(1);
	}

	void NotContains(const std::string& aText, const char* apNeedle,
		const char* apMessage)
	{
		if(aText.find(apNeedle) == std::string::npos) return;
		std::cerr << "FAIL: " << apMessage << '\n';
		std::exit(1);
	}

	std::size_t CountOccurrences(const std::string& aText,
		const char* apNeedle)
	{
		const std::string needle(apNeedle);
		std::size_t count = 0;
		std::string::size_type position = 0;
		while((position = aText.find(needle, position)) != std::string::npos)
		{
			++count;
			position += needle.size();
		}
		return count;
	}

	void Before(const std::string& aText, const char* apFirst,
		const char* apSecond, const char* apMessage)
	{
		const std::string::size_type first = aText.find(apFirst);
		const std::string::size_type second = aText.find(apSecond);
		if(first != std::string::npos && second != std::string::npos &&
			first < second) return;
		std::cerr << "FAIL: " << apMessage << '\n';
		std::exit(1);
	}
}

int main()
{
	const std::string context = Read(HPL2_VITA_GXM_CONTEXT_SOURCE_PATH);
	const std::string header = Read(HPL2_VITA_GXM_CONTEXT_HEADER_PATH);
	const std::string depth = Read(HPL2_VITA_GXM_DEPTH_SOURCE_PATH);
	const std::string texture = Read(HPL2_VITA_GXM_TEXTURE_SOURCE_PATH);
	const std::string graphics = Read(HPL2_GRAPHICS_SOURCE_PATH);
	const std::string renderer = Read(HPL2_VITA_FORWARD_RENDERER_SOURCE_PATH);

	Contains(header,
		"eVitaGxmMemoryDomain_MainArena);",
		"ordinary texture creation must default to the main arena");
	Contains(context,
		"SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, allocationSize",
		"dedicated texture storage must use a CDRAM memblock");
	Contains(context,
		"apRecord->mMemoryDomain == eVitaGxmMemoryDomain_MainArena",
		"arena release must be explicitly domain-gated");
	Contains(context,
		"sceKernelFreeMemBlock(apRecord->mDedicatedUid)",
		"dedicated texture storage must free its own memblock");
	Contains(context,
		"fallback=%u bytes=%u allocation=%u reason=0x%08X",
		"texture experiment must report request, result, and fallback");
	Contains(depth,
		"SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW",
		"depth experiment must use a CDRAM memblock");
	Contains(depth,
		"eVitaGxmMemoryDomain_MainArena, mDepthMemory",
		"depth experiment must retain a main-memory fallback");
	Contains(depth,
		"[vita-gxm-cdram] depth requested=%s actual=%s fallback=%u",
		"depth experiment must report request, result, and fallback");
	Contains(texture,
		"msName != \"VitaForwardSceneColor\"",
		"only the exact forward scene-color target may opt into CDRAM");
	Contains(graphics,
		"CreateVitaForwardSceneDepthInCdramForDiagnostics",
		"scene depth must use the narrow diagnostics ownership factory");
	Contains(graphics, "mlstDepthStencilBuffers.push_back(pBuffer);",
		"scene-depth factory must preserve graphics-list ownership");
	Contains(graphics, "pBuffer->IncUserCount();",
		"scene-depth factory must preserve reference ownership");
	Contains(renderer,
		"#if defined(HPL2_VITA) && defined(HPL2_VITA_DEBUG_DIAGNOSTICS) && \\",
		"renderer CDRAM integration must require Vita diagnostics");
	Contains(renderer,
		"defined(HPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT)",
		"renderer must expose an independently selectable scene-color path");
	Contains(renderer,
		"defined(HPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT)",
		"renderer must expose an independently selectable scene-depth path");
	Contains(renderer,
		"pVitaSceneColor->RequestDedicatedCdramForDiagnostics()",
		"renderer must opt only the scene-color target into dedicated CDRAM");
	Contains(renderer,
		"CreateVitaForwardSceneDepthInCdramForDiagnostics(",
		"renderer must use the dedicated scene-depth factory");
	Contains(renderer,
		"[vita-gxm-cdram] scene-color requested=%s actual=%s fallback=%u",
		"renderer must make the scene-color placement observable in the game log");
	Contains(renderer,
		"mpShadowDepthBuffer = mpGraphics->CreateDepthStencilBuffer(",
		"shadow depth must remain on the ordinary main-memory path");
	if(CountOccurrences(renderer,
		"pVitaSceneColor->RequestDedicatedCdramForDiagnostics()") != 1 ||
		CountOccurrences(renderer,
			"CreateVitaForwardSceneDepthInCdramForDiagnostics(") != 1)
	{
		std::cerr << "FAIL: CDRAM scene-color/depth hooks must each occur once\n";
		return 1;
	}
	Before(renderer,
		"pVitaSceneColor->RequestDedicatedCdramForDiagnostics()",
		"mpSceneColorTexture->CreateFromRawData(",
		"scene color must request CDRAM before native storage creation");
	Before(renderer,
		"CreateVitaForwardSceneDepthInCdramForDiagnostics(",
		"mpSceneFrameBuffer = mpGraphics->CreateFrameBuffer(",
		"scene depth must be allocated before framebuffer assembly");
	NotContains(renderer,
		"mpShadowDepthBuffer =\n\t\t\tmpGraphics->"
		"CreateVitaForwardSceneDepthInCdramForDiagnostics(",
		"shadow depth must never use the scene CDRAM factory");

	std::cout << "Vita GXM CDRAM source-contract tests passed\n";
	return 0;
}
