/*
 * Focused host-runnable regressions for the engine's non-blocking render-rate
 * ceiling.  Logic scheduling is deliberately outside this pure policy.
 */

#include "engine/EngineRenderFramePolicy.h"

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

	void TestUncappedAndFirstFrame()
	{
		hpl::cEngineRenderFramePolicy policy;
		Check(policy.ShouldRender(0.0, 30),
			"the first capped frame is always admitted");
		policy.Reset();
		Check(policy.ShouldRender(0.0, 0) &&
			policy.ShouldRender(0.0, 0),
			"zero leaves rendering uncapped on every eligible tick");
		Check(policy.ShouldRender(0.0, -1),
			"negative input is treated as an uncapped policy");
	}

	void TestThirtyAndSixtyFPSCeilings()
	{
		hpl::cEngineRenderFramePolicy thirty;
		Check(thirty.ShouldRender(0.0, 30), "30 FPS admits its first frame");
		Check(!thirty.ShouldRender(33332.0, 30),
			"30 FPS rejects a frame just before one full interval");
		Check(thirty.ShouldRender(33334.0, 30),
			"30 FPS admits a frame after one full interval");

		hpl::cEngineRenderFramePolicy sixty;
		Check(sixty.ShouldRender(0.0, 60), "60 FPS admits its first frame");
		Check(!sixty.ShouldRender(16665.0, 60) &&
			sixty.ShouldRender(16667.0, 60),
			"60 FPS uses a precise sub-millisecond interval");
	}

	void TestSlowFramesAndReset()
	{
		hpl::cEngineRenderFramePolicy policy;
		Check(policy.ShouldRender(0.0, 30), "slow-frame test has a baseline");
		Check(policy.ShouldRender(100000.0, 30),
			"a frame already below the ceiling is never skipped");
		Check(!policy.ShouldRender(10000.0, 30),
			"a fresh timer interval remains gated after a slow frame");
		policy.Reset();
		Check(policy.ShouldRender(0.0, 30) &&
			!policy.ShouldRender(10000.0, 30) &&
			policy.ShouldRender(40000.0, 30),
			"reset admits a new first frame and starts a clean interval");
		Check(policy.ShouldRender(-1.0, 30),
			"a reset or invalid backwards timer fails open");
	}
}

int main()
{
	TestUncappedAndFirstFrame();
	TestThirtyAndSixtyFPSCeilings();
	TestSlowFramesAndReset();

	if(gFailures != 0)
	{
		std::cerr << gFailures << " engine render frame policy test(s) failed\n";
		return EXIT_FAILURE;
	}

	std::cout << "Engine render frame policy tests passed\n";
	return EXIT_SUCCESS;
}
