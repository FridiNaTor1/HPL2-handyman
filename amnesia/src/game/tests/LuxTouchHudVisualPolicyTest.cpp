/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxTouchHudVisualPolicy.h"

#include <cmath>
#include <iostream>

namespace
{
	bool Expect(bool abCondition, const char* asMessage)
	{
		if(abCondition) return true;
		std::cerr << asMessage << '\n';
		return false;
	}

	bool NearlyEqual(float afA, float afB)
	{
		return std::fabs(afA - afB) < 0.0001f;
	}
}

int main()
{
	const int lSize = LuxTouchControlBackingResolution();
	if(!Expect(lSize == 256,
		"the generated touch backing must remain high resolution")) return 1;
	if(!Expect(NearlyEqual(LuxTouchControlBackingAlpha(
		lSize / 2, lSize / 2, lSize), 1.0f),
		"the generated touch backing must be opaque at its center")) return 1;
	if(!Expect(NearlyEqual(LuxTouchControlBackingAlpha(0, 0, lSize), 0.0f),
		"the generated touch backing must have transparent corners")) return 1;
	if(!Expect(LuxTouchControlBackingAlpha(1, lSize / 2, lSize) > 0.0f &&
		LuxTouchControlBackingAlpha(1, lSize / 2, lSize) < 1.0f,
		"the generated touch backing must retain an anti-aliased edge")) return 1;
	if(!Expect(NearlyEqual(
		LuxTouchControlBackingAlpha(1, lSize / 2, lSize),
		LuxTouchControlBackingAlpha(lSize - 2, lSize / 2, lSize)),
		"the generated touch backing must be horizontally symmetric")) return 1;
	if(!Expect(NearlyEqual(LuxTouchIconVisualDiameter(100.0f), 72.0f),
		"touch icons must retain consistent padding inside their controls")) return 1;
	if(!Expect(NearlyEqual(LuxTouchIconVisualDiameter(-1.0f), 0.0f),
		"invalid button diameters must not produce negative icon sizes")) return 1;

	std::cout << "Touch HUD visual policy tests passed\n";
	return 0;
}
