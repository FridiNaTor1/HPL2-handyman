/*
 * Focused host-runnable regressions for the engine's non-blocking render-rate
 * ceiling.  Logic scheduling is deliberately outside this pure policy.
 */

#include "engine/EngineRenderFramePolicy.h"

#include <cstdlib>
#include <iostream>
#include <limits>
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
		Check(policy.ShouldRender(
				std::numeric_limits<double>::quiet_NaN(), 30),
			"an invalid non-finite timer sample fails open");
	}

	void TestDeadlineAwareCoarseSleep()
	{
		typedef hpl::cEngineRenderFramePolicy Policy;
		Check(Policy::GetCoarseSleepMicroseconds(0.0, 30) == 31333u,
			"a fresh 30 FPS interval yields until two milliseconds before its deadline");
		Check(Policy::GetCoarseSleepMicroseconds(30000.0, 30) == 1333u,
			"the coarse delay is derived from the remaining 30 FPS interval");
		Check(Policy::GetCoarseSleepMicroseconds(31000.0, 30) == 333u,
			"fractional interval time is truncated before the final spin window");

		const double thirtyInterval = 1000000.0 / 30.0;
		Check(Policy::GetCoarseSleepMicroseconds(
				thirtyInterval - Policy::kFinalSpinMicroseconds, 30) == 0u &&
			Policy::GetCoarseSleepMicroseconds(33332.0, 30) == 0u,
			"the final two milliseconds never issue another scheduler delay");
		Check(Policy::GetCoarseSleepMicroseconds(33334.0, 30) == 0u &&
			Policy::GetCoarseSleepMicroseconds(100000.0, 30) == 0u,
			"due and already-slow frames are never delayed");
		Check(Policy::GetCoarseSleepMicroseconds(0.0, 0) == 0u &&
			Policy::GetCoarseSleepMicroseconds(0.0, -1) == 0u &&
			Policy::GetCoarseSleepMicroseconds(-1.0, 30) == 0u &&
			Policy::GetCoarseSleepMicroseconds(
				std::numeric_limits<double>::quiet_NaN(), 30) == 0u,
			"uncapped and backwards timers never request a delay");
		Check(Policy::GetCoarseSleepMicroseconds(0.0, 60) == 14666u,
			"the helper remains precise for a sub-millisecond 60 FPS interval");
	}

	void TestIdleSleepHonorsLogicAndRenderDeadlines()
	{
		typedef hpl::cEngineRenderFramePolicy Policy;
		Check(Policy::GetLogicIdleLowerBoundMicroseconds(33.333, 0) ==
				33000.0,
			"the logic lower bound excludes the unknown fraction of the current millisecond");
		Check(Policy::GetLogicIdleLowerBoundMicroseconds(33.333, 32) ==
				1000.0 &&
			Policy::GetLogicIdleLowerBoundMicroseconds(33.333, 33) == 0.0,
			"logic pacing stops before the first tick which can satisfy its strict deadline");

		Check(Policy::GetIdleCoarseSleepMicroseconds(
				0.0, 30, 33.333, 0) == 31000u,
			"a fresh Vita frame yields to the earlier conservative logic deadline");
		Check(Policy::GetIdleCoarseSleepMicroseconds(
				0.0, 30, 20.5, 0) == 18000u,
			"an earlier logic deadline shortens the idle sleep");
		Check(Policy::GetIdleCoarseSleepMicroseconds(
				10000.0, 30, 33.333, 20) == 11000u,
			"after one 60 Hz tick, pacing wakes for the second tick instead of sleeping to the 30 FPS render deadline");
		Check(Policy::GetIdleCoarseSleepMicroseconds(
				0.0, 30, 100.0, 0) == 31333u,
			"the render deadline wins when the next logic update is later");
		Check(Policy::GetIdleCoarseSleepMicroseconds(
				32000.0, 30, 100.0, 0) == 0u,
			"the final render guard does not issue another scheduler delay");
		Check(Policy::GetIdleCoarseSleepMicroseconds(
				40000.0, 30, 50.0, 40) == 8000u,
			"a passed render deadline still yields toward unreachable logic work");
		Check(Policy::GetIdleCoarseSleepMicroseconds(
				0.0, 30, 33.333, 33) == 0u,
			"logic work which is due is never delayed");
		Check(Policy::GetIdleCoarseSleepMicroseconds(
				0.0, 0, 33.333, 0) == 0u &&
			Policy::GetIdleCoarseSleepMicroseconds(
				std::numeric_limits<double>::quiet_NaN(), 30,
				33.333, 0) == 0u &&
			Policy::GetIdleCoarseSleepMicroseconds(
				std::numeric_limits<double>::infinity(), 30,
				33.333, 0) == 0u &&
			Policy::GetIdleCoarseSleepMicroseconds(
				0.0, 30, std::numeric_limits<double>::quiet_NaN(), 0) == 0u,
			"uncapped and invalid idle timing fails open");
	}
}

int main()
{
	TestUncappedAndFirstFrame();
	TestThirtyAndSixtyFPSCeilings();
	TestSlowFramesAndReset();
	TestDeadlineAwareCoarseSleep();
	TestIdleSleepHonorsLogicAndRenderDeadlines();

	if(gFailures != 0)
	{
		std::cerr << gFailures << " engine render frame policy test(s) failed\n";
		return EXIT_FAILURE;
	}

	std::cout << "Engine render frame policy tests passed\n";
	return EXIT_SUCCESS;
}
