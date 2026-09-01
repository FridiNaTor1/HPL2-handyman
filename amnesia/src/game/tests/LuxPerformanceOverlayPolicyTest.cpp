/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxPerformanceOverlayPolicy.h"

#include <cmath>
#include <limits>

#define CHECK(aCondition) do { if(!(aCondition)) return __LINE__; } while(false)

namespace
{

bool NearlyEqual(float afA, float afB, float afTolerance = 0.06f)
{
	return std::fabs(afA - afB) <= afTolerance;
}

void AddFrames(cLuxPerformanceOverlayPolicy& aPolicy, int alCount,
	float afFrameSeconds)
{
	for(int i = 0; i < alCount; ++i)
		aPolicy.AddFrame(afFrameSeconds);
}

} // namespace

int main()
{
	cLuxPerformanceOverlayPolicy policy;
	CHECK(!policy.GetMetrics().mbValid);

	AddFrames(policy, 60, 1.0f / 60.0f);
	const cLuxPerformanceOverlayMetrics sixty = policy.GetMetrics();
	CHECK(sixty.mbValid);
	CHECK(NearlyEqual(sixty.mfFPS, 60.0f));
	CHECK(NearlyEqual(sixty.mfCurrentFPS, 60.0f));
	CHECK(NearlyEqual(sixty.mfCurrentFrameMs, 1000.0f / 60.0f));
	CHECK(NearlyEqual(sixty.mfAverageFPS, 60.0f));
	CHECK(NearlyEqual(sixty.mfOnePercentLowFPS, 60.0f));
	CHECK(NearlyEqual(sixty.mfAverageFrameMs, 1000.0f / 60.0f));
	CHECK(NearlyEqual(sixty.mfMaximumFrameMs, 1000.0f / 60.0f));
	CHECK(LuxFormatPerformanceOverlay(sixty) ==
		"FPS 60.0 | 16.7 ms | avg 60.0 | 1% low 60.0 | max 16.7 ms");

	policy.Reset();
	AddFrames(policy, 20, 0.025f);
	AddFrames(policy, 10, 0.030f);
	const cLuxPerformanceOverlayMetrics mixed = policy.GetMetrics();
	CHECK(mixed.mbValid);
	// The ninth 30 ms frame crosses the 750 ms publication boundary.
	CHECK(NearlyEqual(mixed.mfFPS, 29.0f / 0.77f));
	CHECK(NearlyEqual(mixed.mfAverageFPS, mixed.mfFPS));
	CHECK(NearlyEqual(mixed.mfCurrentFPS, 1.0f / 0.030f));
	CHECK(NearlyEqual(mixed.mfCurrentFrameMs, 30.0f));
	CHECK(NearlyEqual(mixed.mfOnePercentLowFPS, 1.0f / 0.030f));
	CHECK(NearlyEqual(mixed.mfAverageFrameMs, 770.0f / 29.0f));
	CHECK(NearlyEqual(mixed.mfMaximumFrameMs, 30.0f));

	// 1% low is the mean FPS-equivalent of the slowest one frame out of 100,
	// then the slowest two out of 200. The rolling percentile therefore does not
	// collapse permanently to a single historical maximum frame time.
	policy.Reset();
	AddFrames(policy, 99, 0.0071f);
	CHECK(policy.AddFrame(0.050f));
	CHECK(NearlyEqual(policy.GetMetrics().mfOnePercentLowFPS, 20.0f));
	AddFrames(policy, 98, 0.0071f);
	CHECK(!policy.AddFrame(0.040f));
	CHECK(policy.AddFrame(0.060f));
	CHECK(NearlyEqual(policy.GetMetrics().mfOnePercentLowFPS,
		2.0f / 0.110f));
	CHECK(NearlyEqual(policy.GetMetrics().mfCurrentFPS, 1.0f / 0.060f));
	CHECK(NearlyEqual(policy.GetMetrics().mfCurrentFrameMs, 60.0f));

	policy.Reset();
	AddFrames(policy, 20, 1.0f / 60.0f);
	CHECK(!policy.AddFrame(0.5f));
	CHECK(!policy.GetMetrics().mbValid);
	AddFrames(policy, 60, 1.0f / 60.0f);
	CHECK(policy.GetMetrics().mbValid);
	CHECK(NearlyEqual(policy.GetMetrics().mfMaximumFrameMs,
		1000.0f / 60.0f));
	CHECK(NearlyEqual(policy.GetMetrics().mfOnePercentLowFPS, 60.0f));

	policy.Reset();
	CHECK(!policy.AddFrame(0.0f));
	CHECK(!policy.AddFrame(-0.01f));
	CHECK(!policy.AddFrame(std::numeric_limits<float>::infinity()));
	CHECK(!policy.AddFrame(std::numeric_limits<float>::quiet_NaN()));
	CHECK(!policy.AddFrame(0.0000001f));
	CHECK(!policy.GetMetrics().mbValid);

	// Even a broken but finite high-resolution timer cannot grow a publication
	// window or history without bound.
	AddFrames(policy, 600, 0.000001f);
	CHECK(policy.GetMetrics().mbValid);
	CHECK(std::isfinite(policy.GetMetrics().mfCurrentFPS));
	CHECK(std::isfinite(policy.GetMetrics().mfAverageFPS));
	CHECK(std::isfinite(policy.GetMetrics().mfOnePercentLowFPS));

	return 0;
}
