/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_FORWARD_SOLID_TIMING_POLICY_H
#define HPL_VITA_FORWARD_SOLID_TIMING_POLICY_H

#include <stdint.h>

namespace hpl
{
	/*
	 * Keep this policy independent of engine and VitaSDK headers. Diagnostics use
	 * one rotating residue class per frame, capped at roughly eight solid objects,
	 * then extrapolate the sampled phase totals to the full render list.
	 */
	struct cVitaForwardSolidTimingSamplePlan
	{
		cVitaForwardSolidTimingSamplePlan()
			: mlStride(0), mlLane(0)
		{
		}

		unsigned int mlStride;
		unsigned int mlLane;
	};

	struct cVitaForwardSolidTimingSamplePolicy
	{
		enum { kMaximumSamplesPerFrame = 8 };

		static cVitaForwardSolidTimingSamplePlan BuildPlan(
			unsigned int alObjectCount, unsigned int alRenderFrame)
		{
			cVitaForwardSolidTimingSamplePlan plan;
			if(alObjectCount == 0) return plan;

			const unsigned int lMaximumSamples =
				static_cast<unsigned int>(kMaximumSamplesPerFrame);
			// This is ceil(objectCount / maximumSamples) without count + 7,
			// which would overflow for the largest unsigned object count.
			plan.mlStride = 1u + (alObjectCount - 1u) / lMaximumSamples;
			plan.mlLane = alRenderFrame % plan.mlStride;
			return plan;
		}

		static bool ShouldSample(unsigned int alObjectIndex,
			const cVitaForwardSolidTimingSamplePlan& aPlan)
		{
			return aPlan.mlStride > 0 && aPlan.mlLane < aPlan.mlStride &&
				alObjectIndex % aPlan.mlStride == aPlan.mlLane;
		}

		static unsigned int NextSampleIndex(unsigned int alCurrentIndex,
			unsigned int alObjectCount,
			const cVitaForwardSolidTimingSamplePlan& aPlan)
		{
			if(aPlan.mlStride == 0 || alCurrentIndex >= alObjectCount)
				return alObjectCount;
			const unsigned int lRemaining = alObjectCount - alCurrentIndex;
			return aPlan.mlStride < lRemaining
				? alCurrentIndex + aPlan.mlStride : alObjectCount;
		}

		static unsigned int ScaleToObjectCount(uint64_t alSampledMicroseconds,
			unsigned int alObjectCount, unsigned int alSampledObjectCount)
		{
			if(alSampledMicroseconds == 0 || alObjectCount == 0 ||
				alSampledObjectCount == 0)
				return 0;

			const uint64_t lMaxResult = static_cast<uint64_t>(0xFFFFFFFFu);
			// Test against the saturated result before multiplying. The largest
			// possible right-hand product is UINT32_MAX squared, which fits U64.
			if(alSampledMicroseconds >
				(lMaxResult * alSampledObjectCount) / alObjectCount)
				return 0xFFFFFFFFu;

			return static_cast<unsigned int>(
				(alSampledMicroseconds * alObjectCount) /
				alSampledObjectCount);
		}
	};
}

#endif // HPL_VITA_FORWARD_SOLID_TIMING_POLICY_H
