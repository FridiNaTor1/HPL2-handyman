/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxTouchGameplayPolicy.h"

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
	bool bRunning = false;
	bRunning = LuxTouchUpdateRunState(bRunning, true,
		-LuxTouchRunEnterForwardPull());
	if(!Expect(bRunning, "outer forward pull must enter Run")) return 1;

	bRunning = LuxTouchUpdateRunState(bRunning, true, -0.60f);
	if(!Expect(bRunning, "Run must survive movement inside the hysteresis band"))
		return 1;
	bRunning = LuxTouchUpdateRunState(bRunning, true,
		-LuxTouchRunExitForwardPull());
	if(!Expect(!bRunning, "Run must release at the exit threshold")) return 1;

	if(!Expect(!LuxTouchUpdateRunState(false, true, 1.0f),
		"full backward input must not run")) return 1;
	if(!Expect(!LuxTouchUpdateRunState(false, true, 0.0f),
		"full sideways input must not run")) return 1;
	if(!Expect(LuxTouchUpdateRunState(false, true, -0.707f),
		"full diagonal-forward input must run")) return 1;
	if(!Expect(!LuxTouchUpdateRunState(true, false, -1.0f),
		"finger release and lifecycle reset must stop Run")) return 1;

	if(!Expect(NearlyEqual(LuxTouchHeldRotationSensitivityMultiplier(
		true, true), 1.18f),
		"active touch object rotation must receive the small sensitivity boost"))
		return 1;
	if(!Expect(NearlyEqual(LuxTouchHeldRotationSensitivityMultiplier(
		false, true), 1.0f) &&
		NearlyEqual(LuxTouchHeldRotationSensitivityMultiplier(true, false), 1.0f),
		"ordinary touch look and non-grab gestures must retain their sensitivity"))
		return 1;

	const float fLandscapeAspect = 16.0f / 9.0f;
	for(int i = eLuxTouchHudControl_Interact;
		i <= eLuxTouchHudControl_Exit; ++i)
	{
		const cLuxTouchHudLayout layout = LuxTouchGetHudLayout(
			static_cast<eLuxTouchHudControl>(i));
		const float fHitRadiusX = layout.mfHitRadius / fLandscapeAspect;
		if(!Expect(layout.mfX - fHitRadiusX >= 0.0f &&
			layout.mfX + fHitRadiusX <= 1.0f &&
			layout.mfY - layout.mfHitRadius >= 0.0f &&
			layout.mfY + layout.mfHitRadius <= 1.0f,
			"every touch target must remain inside the 16:9 safe layout")) return 1;
		if(!Expect(layout.mfVisualRadius <= layout.mfHitRadius,
			"visual controls must not exceed their accessible hit targets")) return 1;
	}

	std::cout << "Touch gameplay policy tests passed\n";
	return 0;
}
