/*
 * Focused policy and source-shape regressions for the bounded Vita spotlight
 * shadow path. This test is host-runnable and does not need VitaSDK.
 */

#include "graphics/VitaForwardShadowPolicy.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace
{
	int gFailures = 0;

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
		++gFailures;
	}

	void TestPolicy()
	{
		Check(!hpl::VitaForwardSpotShadowSupported(4),
			"four fragment units reject the five-sampler path");
		Check(hpl::VitaForwardSpotShadowSupported(5),
			"five fragment units admit the bounded shadow path");
		Check(hpl::kVitaForwardShadowTextureUnit == 4,
			"shadow texture does not alias base material units zero to three");
		Check(!hpl::VitaForwardCubeMapSupported(5) &&
			hpl::VitaForwardCubeMapSupported(6),
			"authored cubemap variants require access through texture unit five");
		Check(hpl::kVitaForwardCubeMapTextureUnit == 5,
			"the cubemap does not alias base maps or the shadow map");
		Check(hpl::VitaForwardSpotShadowRefreshDue(0, -1),
			"an uninitialised map refreshes immediately");
		Check(!hpl::VitaForwardSpotShadowRefreshDue(10000, 0),
			"unchanged static maps remain cached indefinitely");
		Check(hpl::VitaForwardSpotShadowRefreshCadence(false) == 0 &&
			hpl::VitaForwardSpotShadowRefreshCadence(true) == 1,
			"dynamic cadence cannot inherit the static cache-only sentinel");
		Check(hpl::VitaForwardSpotShadowRefreshDue(1, 0,
			hpl::kVitaForwardDynamicShadowRefreshFrames),
			"dynamic and animated casters refresh on the next frame");
		Check(hpl::VitaForwardSpotShadowRefreshDue(2, 9),
			"a render-frame rewind invalidates the cached map");
		Check(hpl::VitaForwardSpotShadowTransitionStrength(10, 10) == 0.25f &&
			hpl::VitaForwardSpotShadowTransitionStrength(11, 10) == 0.5f &&
			hpl::VitaForwardSpotShadowTransitionStrength(12, 10) == 0.75f &&
			hpl::VitaForwardSpotShadowTransitionStrength(13, 10) == 1.0f,
			"a newly selected shadow fades in over four render frames");
		Check(hpl::VitaForwardSpotShadowTransitionStrength(2, 9) == 0.25f &&
			hpl::VitaForwardSpotShadowTransitionStrength(10, -1) == 1.0f,
			"transition rewind and inactive-state handling are deterministic");
	}

}

int main()
{
	TestPolicy();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita forward shadow test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita forward shadow policy tests passed\n";
	return EXIT_SUCCESS;
}
