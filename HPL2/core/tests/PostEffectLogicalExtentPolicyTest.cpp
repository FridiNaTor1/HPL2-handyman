#include "graphics/PostEffectLogicalExtentPolicy.h"

#include <cmath>
#include <iostream>

namespace {

bool Expect(bool abCondition, const char* apMessage)
{
	if(abCondition) return true;
	std::cerr << apMessage << '\n';
	return false;
}

bool NearlyEqual(float afA, float afB)
{
	return std::fabs(afA - afB) < 0.0001f;
}

}

int main()
{
	using namespace hpl;

	cPostEffectLogicalExtentInputs inputs;
	inputs.mbMobile = true;
	inputs.mbFullDrawableTarget = true;
	inputs.mbAllEffectsCompatible = true;
	inputs.mbTextureOriginTop = true;
	inputs.mvActiveInputSize = cVector2l(1560, 720);
	inputs.mvInputAllocationSize = cVector2l(2340, 1080);
	inputs.mvDrawableSize = cVector2l(3120, 1440);
	if(!Expect(PostEffectShouldUseLogicalExtent(inputs),
		"A compatible scaled mobile chain should stay at logical extent"))
		return 1;

	inputs.mbMobile = false;
	if(!Expect(!PostEffectShouldUseLogicalExtent(inputs),
		"Desktop must retain the existing post-effect route")) return 1;
	inputs.mbMobile = true;
	inputs.mbTextureOriginTop = false;
	if(!Expect(!PostEffectShouldUseLogicalExtent(inputs),
		"Bottom-origin targets must retain the established mapping")) return 1;
	inputs.mbTextureOriginTop = true;
	inputs.mbFullDrawableTarget = false;
	if(!Expect(!PostEffectShouldUseLogicalExtent(inputs),
		"Sub-viewports must retain the existing coordinate mapping")) return 1;
	inputs.mbFullDrawableTarget = true;
	inputs.mbAllEffectsCompatible = false;
	if(!Expect(!PostEffectShouldUseLogicalExtent(inputs),
		"An incompatible active effect must force the native route")) return 1;
	inputs.mbAllEffectsCompatible = true;
	inputs.mvActiveInputSize = inputs.mvDrawableSize;
	inputs.mvInputAllocationSize = inputs.mvDrawableSize;
	if(!Expect(!PostEffectShouldUseLogicalExtent(inputs),
		"Native-size input must keep the unchanged route")) return 1;
	inputs.mvActiveInputSize = cVector2l(2341, 1080);
	inputs.mvInputAllocationSize = cVector2l(2340, 1080);
	if(!Expect(!PostEffectShouldUseLogicalExtent(inputs),
		"An active extent cannot exceed its allocation")) return 1;
	inputs.mvActiveInputSize = cVector2l(3200, 1400);
	inputs.mvInputAllocationSize = cVector2l(3200, 1400);
	if(!Expect(!PostEffectShouldUseLogicalExtent(inputs),
		"A supersampled input must retain the established resolve route")) return 1;

	if(!Expect(PostEffectDownsampledExtent(cVector2l(1561, 721), 4) ==
		cVector2l(390, 180), "Odd bloom extents must use stable integer division"))
		return 1;
	if(!Expect(PostEffectDownsampledExtent(cVector2l(3, 2), 4) ==
		cVector2l(1, 1), "Tiny positive extents must not collapse to zero"))
		return 1;
	if(!Expect(NearlyEqual(PostEffectLogicalToNativeScale(1560, 3120),
		0.5f), "Bloom radius scale must follow the logical/native ratio"))
		return 1;
	if(!Expect(NearlyEqual(PostEffectLogicalToNativeScale(0, 3120),
		1.0f), "Invalid Bloom radius extents must keep a safe fallback"))
		return 1;

	if(!Expect(PostEffectScaledExtent(cVector2l(1560, 720),
		cVector2l(2340, 1080), cVector2l(585, 270)) ==
		cVector2l(390, 180),
		"Bloom viewport must retain the full logical scale ratio")) return 1;
	if(!Expect(PostEffectScaledExtent(cVector2l(1561, 721),
		cVector2l(2341, 1081), cVector2l(585, 270)) ==
		cVector2l(390, 180),
		"Odd fixed allocations must preserve the nearest logical scale")) return 1;
	if(!Expect(PostEffectScaledExtent(cVector2l(1, 1),
		cVector2l(7, 7), cVector2l(1, 1)) == cVector2l(1, 1),
		"Tiny scaled extents must not collapse to zero")) return 1;
	if(!Expect(PostEffectScaledExtent(cVector2l(8, 8),
		cVector2l(7, 7), cVector2l(2, 2)) == cVector2l(0, 0),
		"Invalid active/allocation pairs must be rejected")) return 1;

	const cPostEffectSourceRect top = PostEffectActiveSourceRect(
		cVector2l(1561, 721), cVector2l(2341, 1081), true);
	if(!Expect(NearlyEqual(top.mvMin.x, 0.0f) &&
		NearlyEqual(top.mvMin.y, 0.0f) &&
		NearlyEqual(top.mvMax.x, 1561.0f) &&
		NearlyEqual(top.mvMax.y, 721.0f),
		"Top-origin active source rectangle is incorrect")) return 1;

	const cPostEffectSourceRect bottom = PostEffectActiveSourceRect(
		cVector2l(1561, 721), cVector2l(2341, 1081), false);
	if(!Expect(NearlyEqual(bottom.mvMin.x, 0.0f) &&
		NearlyEqual(bottom.mvMin.y, 360.0f) &&
		NearlyEqual(bottom.mvMax.x, 1561.0f) &&
		NearlyEqual(bottom.mvMax.y, 1081.0f),
		"Bottom-origin active source rectangle is incorrect")) return 1;

	const cPostEffectSourceRect clamped = PostEffectActiveSourceRectClamped(
		cVector2l(1561, 721), cVector2l(2341, 1081), true);
	if(!Expect(NearlyEqual(clamped.mvMin.x, 0.5f) &&
		NearlyEqual(clamped.mvMin.y, 0.5f) &&
		NearlyEqual(clamped.mvMax.x, 1560.5f) &&
		NearlyEqual(clamped.mvMax.y, 720.5f),
		"Final upscale must stay on active texel centers")) return 1;
	const cPostEffectSourceRect single = PostEffectActiveSourceRectClamped(
		cVector2l(1, 1), cVector2l(4, 4), true);
	if(!Expect(NearlyEqual(single.mvMin.x, 0.5f) &&
		NearlyEqual(single.mvMin.y, 0.5f) &&
		NearlyEqual(single.mvMax.x, 0.5f) &&
		NearlyEqual(single.mvMax.y, 0.5f),
		"A one-texel extent must sample its only texel center")) return 1;

	return 0;
}
