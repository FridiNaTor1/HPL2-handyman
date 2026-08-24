/* Focused host tests for native Vita GXM shader-delivery and cache keys. */

#include "impl/VitaGxmPipelineKey.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {
	int gFailures = 0;

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
		++gFailures;
	}
}

int main()
{
	using namespace hpl;
	cVitaGxmGuiBlendPolicy blend;
	Check(VitaGxmTryGuiBlendPolicy(eVitaGxmGuiBlend_Replace, blend) &&
		!blend.mbEnabled &&
		blend.mColorSource == eVitaGxmGuiBlendFactor_One &&
		blend.mColorDestination == eVitaGxmGuiBlendFactor_Zero,
		"replace GUI material disables blending");
	Check(VitaGxmTryGuiBlendPolicy(eVitaGxmGuiBlend_Alpha, blend) &&
		blend.mbEnabled &&
		blend.mColorSource == eVitaGxmGuiBlendFactor_SourceAlpha &&
		blend.mColorDestination ==
			eVitaGxmGuiBlendFactor_OneMinusSourceAlpha &&
		blend.mAlphaSource == eVitaGxmGuiBlendFactor_SourceAlpha &&
		blend.mAlphaDestination ==
			eVitaGxmGuiBlendFactor_OneMinusSourceAlpha,
		"alpha GUI material mirrors HPL color and alpha factors");
	Check(VitaGxmTryGuiBlendPolicy(eVitaGxmGuiBlend_Add, blend) &&
		blend.mColorSource == eVitaGxmGuiBlendFactor_One &&
		blend.mColorDestination == eVitaGxmGuiBlendFactor_One &&
		blend.mAlphaSource == eVitaGxmGuiBlendFactor_One &&
		blend.mAlphaDestination == eVitaGxmGuiBlendFactor_One,
		"additive GUI material uses One/One for both channels");
	Check(VitaGxmTryGuiBlendPolicy(eVitaGxmGuiBlend_Modulate, blend) &&
		blend.mColorSource == eVitaGxmGuiBlendFactor_DestinationColor &&
		blend.mColorDestination == eVitaGxmGuiBlendFactor_Zero &&
		blend.mAlphaSource == eVitaGxmGuiBlendFactor_DestinationColor &&
		blend.mAlphaDestination == eVitaGxmGuiBlendFactor_Zero,
		"modulative GUI material uses DestinationColor/Zero");
	Check(VitaGxmTryGuiBlendPolicy(
		eVitaGxmGuiBlend_PremultipliedAlpha, blend) &&
		blend.mColorSource == eVitaGxmGuiBlendFactor_One &&
		blend.mColorDestination ==
			eVitaGxmGuiBlendFactor_OneMinusSourceAlpha,
		"premultiplied GUI material uses One/OneMinusSourceAlpha");
	Check(!VitaGxmTryGuiBlendPolicy(eVitaGxmGuiBlend_Count, blend),
		"invalid GUI blend mode is rejected");

	Check(!VitaGxmNeedsRuntimeShaderCompiler(
		eVitaGxmShaderDelivery_EmbeddedGxp),
		"embedded GXP has no runtime compiler dependency");
	Check(VitaGxmNeedsRuntimeShaderCompiler(
		eVitaGxmShaderDelivery_RuntimeSource),
		"runtime source compilation requires the shader compiler");

	cVitaGxmVertexProgramKey vertexA = { 7, 0x12345678u };
	cVitaGxmVertexProgramKey vertexB = vertexA;
	Check(vertexA == vertexB, "identical vertex program keys are reusable");
	vertexB.mlLayoutHash ^= 1;
	Check(!(vertexA == vertexB),
		"a different vertex layout requires another patched program");

	cVitaGxmFragmentProgramKey fragmentA = {
		11, 7, 2, 0, 15, 1, 2, 3, 1, 4, 5
	};
	cVitaGxmFragmentProgramKey fragmentB = fragmentA;
	Check(fragmentA == fragmentB,
		"identical fragment program keys are reusable");
	fragmentB.mlVertexShaderId++;
	Check(!(fragmentA == fragmentB),
		"a different linked vertex GXP requires another fragment program");
	fragmentB = fragmentA;
	fragmentB.mlColorDestinationFactor++;
	Check(!(fragmentA == fragmentB),
		"a different blend state requires another fragment program");
	fragmentB = fragmentA;
	fragmentB.mlOutputFormat++;
	Check(!(fragmentA == fragmentB),
		"a different output format requires another fragment program");

	cVitaGxmForwardRasterStateKey defaultRasterA;
	cVitaGxmForwardRasterStateKey defaultRasterB;
	Check(defaultRasterA == defaultRasterB,
		"default raster keys initialize every compared field deterministically");
	cVitaGxmForwardRasterStateKey rasterA;
	rasterA.mbDepthTestActive = true;
	rasterA.mbDepthWriteActive = true;
	rasterA.mlDepthTestFunc = 3;
	rasterA.mbCullActive = true;
	rasterA.mlCullMode = 2;
	rasterA.mlViewportWidth = 960;
	rasterA.mlViewportHeight = 544;
	rasterA.mFrontStencil.mlReadMask = 0xFF;
	rasterA.mBackStencil.mlReadMask = 0xFF;
	cVitaGxmForwardRasterStateKey rasterB = rasterA;
	Check(rasterA == rasterB,
		"identical forward raster state has one native identity");
	rasterB.mBackStencil.mlDepthPassOp++;
	Check(!(rasterA == rasterB),
		"a back-face stencil change invalidates forward raster state");
	rasterB = rasterA;
	rasterB.mlScissorWidth = 480;
	Check(!(rasterA == rasterB),
		"a clip rectangle change invalidates forward raster state");

	cVitaGxmForwardDrawStateCache drawCache;
	int vertexProgramA = 0;
	int vertexProgramB = 0;
	int fragmentProgramA = 0;
	int fragmentProgramB = 0;
	Check(drawCache.NeedsRasterStateApply(rasterA) &&
		drawCache.NeedsVertexProgramBind(&vertexProgramA) &&
		drawCache.NeedsFragmentProgramBind(&fragmentProgramA),
		"a fresh scene cache requires all native forward state");
	drawCache.CommitRasterState(rasterA);
	Check(drawCache.CommitVertexProgram(&vertexProgramA) &&
		drawCache.CommitFragmentProgram(&fragmentProgramA),
		"non-null native program identities can be committed");
	Check(!drawCache.NeedsRasterStateApply(rasterA) &&
		!drawCache.NeedsVertexProgramBind(&vertexProgramA) &&
		!drawCache.NeedsFragmentProgramBind(&fragmentProgramA),
		"an unchanged consecutive draw emits no redundant state binds");

	Check(drawCache.NeedsRasterStateApply(rasterB) &&
		drawCache.NeedsVertexProgramBind(&vertexProgramB) &&
		drawCache.NeedsFragmentProgramBind(&fragmentProgramB),
		"changed state and programs require native updates");
	Check(!drawCache.NeedsRasterStateApply(rasterA) &&
		!drawCache.NeedsVertexProgramBind(&vertexProgramA) &&
		!drawCache.NeedsFragmentProgramBind(&fragmentProgramA),
		"cache probes are transactional and do not commit failed draws");

	drawCache.InvalidateRasterState();
	Check(drawCache.NeedsRasterStateApply(rasterA) &&
		!drawCache.NeedsVertexProgramBind(&vertexProgramA) &&
		!drawCache.NeedsFragmentProgramBind(&fragmentProgramA),
		"a partial raster invalidation preserves known program bindings");
	drawCache.Invalidate();
	Check(drawCache.NeedsRasterStateApply(rasterA) &&
		drawCache.NeedsVertexProgramBind(&vertexProgramA) &&
		drawCache.NeedsFragmentProgramBind(&fragmentProgramA),
		"a scene boundary invalidates raster and both program stages");
	Check(!drawCache.CommitVertexProgram(NULL) &&
		!drawCache.CommitFragmentProgram(NULL) &&
		drawCache.NeedsVertexProgramBind(NULL) &&
		drawCache.NeedsFragmentProgramBind(NULL),
		"null native programs can never become valid cache entries");

	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita GXM pipeline-key test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita GXM pipeline-key tests passed\n";
	return EXIT_SUCCESS;
}
