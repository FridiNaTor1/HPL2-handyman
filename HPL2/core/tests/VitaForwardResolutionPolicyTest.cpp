/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "graphics/VitaForwardPerformancePolicy.h"

#include <iostream>

#ifndef HPL2_VITA_FORWARD_EXPECTED_SCENE_WIDTH
#error HPL2_VITA_FORWARD_EXPECTED_SCENE_WIDTH must be supplied by the test target
#endif

#ifndef HPL2_VITA_FORWARD_EXPECTED_SCENE_HEIGHT
#error HPL2_VITA_FORWARD_EXPECTED_SCENE_HEIGHT must be supplied by the test target
#endif

namespace
{
	int gFailures = 0;

	void Check(bool abCondition, const char *apMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << apMessage << '\n';
		++gFailures;
	}
}

int main()
{
	using namespace hpl;
	const cVitaForwardPerformanceSettings settings =
		VitaForwardPerformanceSettings();

	Check(kVitaForwardSceneWidth ==
		HPL2_VITA_FORWARD_EXPECTED_SCENE_WIDTH &&
		kVitaForwardSceneHeight ==
		HPL2_VITA_FORWARD_EXPECTED_SCENE_HEIGHT,
		"the selected compile-time scene extent reaches the policy constants");
	Check(settings.mlSceneWidth ==
		HPL2_VITA_FORWARD_EXPECTED_SCENE_WIDTH &&
		settings.mlSceneHeight ==
		HPL2_VITA_FORWARD_EXPECTED_SCENE_HEIGHT,
		"the selected compile-time scene extent reaches renderer settings");
	Check(settings.mlBloomWidth == (settings.mlSceneWidth + 3) / 4 &&
		settings.mlBloomHeight == (settings.mlSceneHeight + 3) / 4 &&
		settings.mlBloomWidth * 4 >= settings.mlSceneWidth &&
		settings.mlBloomWidth * 4 - settings.mlSceneWidth <= 3 &&
		settings.mlBloomHeight * 4 >= settings.mlSceneHeight &&
		settings.mlBloomHeight * 4 - settings.mlSceneHeight <= 3,
		"bloom dimensions cover the quarter-resolution derivatives");
	const int aspectError = settings.mlSceneWidth * 17 -
		settings.mlSceneHeight * 30;
	Check(aspectError >= -15 && aspectError <= 15 &&
		settings.mlSceneWidth <= 960 && settings.mlSceneHeight <= 544,
		"the selected extent preserves the rounded Vita display aspect and bounds");

	if(gFailures == 0)
		std::cout << "Vita forward resolution policy tests passed\n";
	return gFailures == 0 ? 0 : 1;
}
