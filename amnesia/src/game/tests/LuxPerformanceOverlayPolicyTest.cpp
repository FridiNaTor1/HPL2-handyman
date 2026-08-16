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
	CHECK(NearlyEqual(sixty.mfAverageFrameMs, 1000.0f / 60.0f));
	CHECK(NearlyEqual(sixty.mfMaximumFrameMs, 1000.0f / 60.0f));
	CHECK(LuxFormatPerformanceOverlay(sixty) ==
		"FPS 60.0 | avg 16.7 ms | max 16.7 ms");

	policy.Reset();
	AddFrames(policy, 20, 0.025f);
	AddFrames(policy, 10, 0.030f);
	const cLuxPerformanceOverlayMetrics mixed = policy.GetMetrics();
	CHECK(mixed.mbValid);
	// The ninth 30 ms frame crosses the 750 ms publication boundary.
	CHECK(NearlyEqual(mixed.mfFPS, 29.0f / 0.77f));
	CHECK(NearlyEqual(mixed.mfAverageFrameMs, 770.0f / 29.0f));
	CHECK(NearlyEqual(mixed.mfMaximumFrameMs, 30.0f));

	policy.Reset();
	AddFrames(policy, 20, 1.0f / 60.0f);
	CHECK(!policy.AddFrame(0.5f));
	CHECK(!policy.GetMetrics().mbValid);
	AddFrames(policy, 60, 1.0f / 60.0f);
	CHECK(policy.GetMetrics().mbValid);
	CHECK(NearlyEqual(policy.GetMetrics().mfMaximumFrameMs,
		1000.0f / 60.0f));

	policy.Reset();
	CHECK(!policy.AddFrame(0.0f));
	CHECK(!policy.AddFrame(-0.01f));
	CHECK(!policy.AddFrame(std::numeric_limits<float>::infinity()));
	CHECK(!policy.AddFrame(std::numeric_limits<float>::quiet_NaN()));
	CHECK(!policy.GetMetrics().mbValid);

	return 0;
}
