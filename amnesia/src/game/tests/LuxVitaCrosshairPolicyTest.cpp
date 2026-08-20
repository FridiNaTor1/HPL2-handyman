/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxVitaCrosshairPolicy.h"

#include <cmath>
#include <iostream>

namespace
{
	bool Near(float afA, float afB)
	{
		return std::fabs(afA - afB) < 0.0001f;
	}

	bool Expect(bool abCondition, const char* asMessage)
	{
		if(abCondition) return true;
		std::cerr << asMessage << '\n';
		return false;
	}
}

int main()
{
	const float fVitaScale = LuxVitaCrosshairScale(544.0f);
	if(!Expect(Near(fVitaScale, 600.0f / 544.0f),
		"544p must preserve the authored 600-line crosshair footprint"))
	{
		return 1;
	}
	if(!Expect(Near(20.0f * (544.0f / 600.0f) * fVitaScale, 20.0f),
		"the 20px default crosshair must not be minified on Vita"))
	{
		return 1;
	}
	if(!Expect(Near(48.0f * (544.0f / 600.0f) * fVitaScale, 48.0f),
		"contextual focus icons must retain their authored footprint"))
	{
		return 1;
	}
	if(!Expect(Near(LuxVitaCrosshairScale(600.0f), 1.0f) &&
		Near(LuxVitaCrosshairScale(720.0f), 1.0f),
		"600p and larger framebuffers must not enlarge the center HUD"))
	{
		return 1;
	}
	if(!Expect(Near(LuxVitaCrosshairScale(0.0f), 1.0f) &&
		Near(LuxVitaCrosshairScale(-1.0f), 1.0f),
		"invalid framebuffer heights must fail closed"))
	{
		return 1;
	}

	std::cout << "Vita crosshair policy tests passed\n";
	return 0;
}
