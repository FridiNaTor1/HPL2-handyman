/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_IMAGE_TRAIL_POLICY_H
#define LUX_IMAGE_TRAIL_POLICY_H

#include <cmath>

inline float LuxClampImageTrailAmountScale(float afScale,
	float afInvalidFallback)
{
	if(!std::isfinite(afScale)) afScale = afInvalidFallback;
	if(!std::isfinite(afScale) || afScale <= 0.0f) return 0.0f;
	if(afScale >= 1.0f) return 1.0f;
	return afScale;
}

inline float LuxScaledImageTrailAmount(float afAuthoredAmount,
	float afScale)
{
	if(!std::isfinite(afAuthoredAmount) ||
		afAuthoredAmount <= 0.0f)
	{
		return 0.0f;
	}

	return afAuthoredAmount *
		LuxClampImageTrailAmountScale(afScale, 0.0f);
}

#endif // LUX_IMAGE_TRAIL_POLICY_H
