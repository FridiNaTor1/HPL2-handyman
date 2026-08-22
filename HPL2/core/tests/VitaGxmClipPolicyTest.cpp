/* Focused host tests for native Vita GXM GUI clipping policy. */

#include "impl/VitaGxmClipPolicy.h"

#include <cfloat>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>

namespace {
	int gFailures = 0;

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
		++gFailures;
	}

	bool RectEquals(const hpl::cVitaGxmClipRect& aRect,
		float afX, float afY, float afWidth, float afHeight)
	{
		return aRect.mfX == afX && aRect.mfY == afY &&
			aRect.mfWidth == afWidth && aRect.mfHeight == afHeight;
	}
}

int main()
{
	using namespace hpl;
	const cVitaGxmClipRect bounds = { 0.0f, 0.0f, 480.0f, 272.0f };
	cVitaGxmClipRect result;

	const cVitaGxmClipRect inside = { 58.5f, 164.5f, 109.5f, 78.5f };
	Check(VitaGxmIntersectClipRect(inside, bounds, result) ==
		eVitaGxmClipIntersection_Visible &&
		RectEquals(result, 58.5f, 164.5f, 109.5f, 78.5f),
		"non-tile-aligned coordinates survive an interior intersection exactly");

	const cVitaGxmClipRect partial = { -12.0f, 250.0f, 40.0f, 40.0f };
	Check(VitaGxmIntersectClipRect(partial, bounds, result) ==
		eVitaGxmClipIntersection_Visible &&
		RectEquals(result, 0.0f, 250.0f, 28.0f, 22.0f),
		"a partial request is clamped on every crossed bounds edge");

	const cVitaGxmClipRect outside = { 500.0f, 20.0f, 8.0f, 8.0f };
	Check(VitaGxmIntersectClipRect(outside, bounds, result) ==
		eVitaGxmClipIntersection_Empty && result.mfWidth == 0.0f &&
		result.mfHeight == 0.0f,
		"a disjoint request becomes a valid empty clip");

	const cVitaGxmClipRect touching = { 480.0f, 10.0f, 12.0f, 12.0f };
	Check(VitaGxmIntersectClipRect(touching, bounds, result) ==
		eVitaGxmClipIntersection_Empty,
		"edge contact has no drawable area");

	const cVitaGxmClipRect zeroArea = { 20.0f, 20.0f, 0.0f, 8.0f };
	Check(VitaGxmIntersectClipRect(zeroArea, bounds, result) ==
		eVitaGxmClipIntersection_Empty,
		"zero-area requests intentionally clip every fragment");

	const cVitaGxmClipRect negativeSize = { 20.0f, 20.0f, -1.0f, 8.0f };
	Check(VitaGxmIntersectClipRect(negativeSize, bounds, result) ==
		eVitaGxmClipIntersection_Invalid,
		"negative request dimensions are rejected");
	const cVitaGxmClipRect emptyBounds = { 0.0f, 0.0f, 0.0f, 272.0f };
	Check(VitaGxmIntersectClipRect(inside, emptyBounds, result) ==
		eVitaGxmClipIntersection_Invalid,
		"projection bounds must have positive area");

	const float infinity = std::numeric_limits<float>::infinity();
	const float nan = std::numeric_limits<float>::quiet_NaN();
	const cVitaGxmClipRect infiniteRect = { infinity, 0.0f, 1.0f, 1.0f };
	const cVitaGxmClipRect nanRect = { 0.0f, nan, 1.0f, 1.0f };
	Check(VitaGxmIntersectClipRect(infiniteRect, bounds, result) ==
		eVitaGxmClipIntersection_Invalid,
		"infinite coordinates are rejected");
	Check(VitaGxmIntersectClipRect(nanRect, bounds, result) ==
		eVitaGxmClipIntersection_Invalid,
		"NaN coordinates are rejected");
	const cVitaGxmClipRect overflowingEdge = {
		FLT_MAX, 0.0f, FLT_MAX, 1.0f
	};
	Check(VitaGxmIntersectClipRect(overflowingEdge, bounds, result) ==
		eVitaGxmClipIntersection_Invalid,
		"finite inputs whose edge overflows float coordinates are rejected");

	const cVitaGxmClipRect framebufferRect = {
		240.0f, 136.0f, 480.0f, 272.0f
	};
	const cVitaGxmClipRect framebufferViewport = {
		0.0f, 0.0f, 960.0f, 544.0f
	};
	const cVitaGxmClipRect offsetProjection = {
		-100.0f, -50.0f, 480.0f, 272.0f
	};
	Check(VitaGxmMapFramebufferRectToProjection(framebufferRect,
		framebufferViewport, offsetProjection, result) &&
		RectEquals(result, 20.0f, 18.0f, 240.0f, 136.0f),
		"framebuffer scissors map into offset virtual GUI coordinates");

	const cVitaGxmClipRect insetViewport = {
		100.0f, 50.0f, 800.0f, 400.0f
	};
	const cVitaGxmClipRect insetScissor = {
		300.0f, 150.0f, 400.0f, 200.0f
	};
	Check(VitaGxmMapFramebufferRectToProjection(insetScissor,
		insetViewport, bounds, result) &&
		RectEquals(result, 120.0f, 68.0f, 240.0f, 136.0f),
		"viewport offsets and scales are both applied");

	const cVitaGxmClipRect invalidViewport = {
		0.0f, 0.0f, 0.0f, 544.0f
	};
	Check(!VitaGxmMapFramebufferRectToProjection(framebufferRect,
		invalidViewport, bounds, result),
		"a degenerate framebuffer viewport is rejected");
	const cVitaGxmClipRect negativeScissor = {
		0.0f, 0.0f, -1.0f, 1.0f
	};
	Check(!VitaGxmMapFramebufferRectToProjection(negativeScissor,
		framebufferViewport, bounds, result),
		"negative framebuffer scissor dimensions are rejected");

	const float identity[16] = {
		1.0f, 0.0f, 0.0f, 0.0f,
		0.0f, 1.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0f, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	};
	Check(VitaGxmIsIdentityMatrix4x4(identity),
		"the exact identity model-view is accepted");
	Check(VitaGxmClassifyGuiCoordinateState(true, true, identity) ==
		eVitaGxmGuiCoordinateState_Ready,
		"an orthographic GUI with identity-model-view scissoring is ready");
	Check(VitaGxmClassifyGuiCoordinateState(false, false, identity) ==
		eVitaGxmGuiCoordinateState_UnknownProjection,
		"GUI draws reject unknown projection metadata even without clipping");

	float translated[16];
	for(unsigned int i = 0; i < 16; ++i) translated[i] = identity[i];
	translated[3] = 0.000001f;
	Check(!VitaGxmIsIdentityMatrix4x4(translated),
		"even a small model-view translation is not silently approximated");
	Check(VitaGxmClassifyGuiCoordinateState(true, true, translated) ==
		eVitaGxmGuiCoordinateState_ScissorNeedsIdentityModelView,
		"framebuffer scissoring rejects a transformed model-view");
	Check(VitaGxmClassifyGuiCoordinateState(true, false, translated) ==
		eVitaGxmGuiCoordinateState_Ready,
		"a transformed 2D model-view remains valid when scissoring is disabled");
	Check(VitaGxmClassifyGuiCoordinateState(true, true, NULL) ==
		eVitaGxmGuiCoordinateState_ScissorNeedsIdentityModelView,
		"framebuffer scissoring rejects missing model-view metadata");

	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita GXM clip policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita GXM clip policy tests passed\n";
	return EXIT_SUCCESS;
}
