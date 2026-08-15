/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "graphics/DeferredRenderScalePolicy.h"

#include <iostream>
#include <limits>

namespace
{
	bool Expect(bool abCondition, const char* asMessage)
	{
		if(abCondition) return true;
		std::cerr << asMessage << '\n';
		return false;
	}
}

int main()
{
	using namespace hpl;

	if(!Expect(ClampDeferredRenderScale(0.75f, 1.0f) == 0.75f,
		"valid scales must be preserved")) return 1;
	if(!Expect(ClampDeferredRenderScale(0.1f, 1.0f) == 0.5f,
		"scales below the supported range must clamp to one half")) return 1;
	if(!Expect(ClampDeferredRenderScale(1.5f, 0.75f) == 1.0f,
		"scales above the supported range must clamp to one")) return 1;
	if(!Expect(ClampDeferredRenderScale(
		std::numeric_limits<float>::quiet_NaN(), 0.75f) == 0.75f,
		"invalid configuration must use the supplied fallback")) return 1;

	const cVector2l vPhoneSize = CalculateDeferredRenderSize(
		cVector2l(3120, 1440), 0.75f);
	if(!Expect(vPhoneSize == cVector2l(2340, 1080),
		"the Android default must render 3120x1440 at 2340x1080")) return 1;
	if(!Expect(CalculateDeferredRenderSize(cVector2l(1920, 1080), 1.0f) ==
		cVector2l(1920, 1080),
		"scale one must preserve the drawable size")) return 1;
	if(!Expect(CalculateDeferredRenderSize(cVector2l(1, 1), 0.5f) ==
		cVector2l(1, 1),
		"positive drawable dimensions must not collapse to zero")) return 1;
	if(!Expect(CalculateDeferredRenderSize(cVector2l(0, 0), 0.75f) ==
		cVector2l(0, 0),
		"unavailable drawable dimensions must remain unavailable")) return 1;

	std::cout << "Deferred render-scale policy tests passed\n";
	return 0;
}
