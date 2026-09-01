/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_VITA_PHYSICS_RAY_CLIP_POLICY_H
#define HPL_VITA_PHYSICS_RAY_CLIP_POLICY_H

namespace hpl
{
	/*
	 * Newton treats the ray-filter return value as the maximum fraction for
	 * later hits.  Only callbacks which explicitly promise closest-hit
	 * semantics may return the accepted hit fraction here.
	 */
	inline float ResolveVitaPhysicsRayFilterResult(bool abContinueRay,
		bool abAllowClosestHitClipping, float afIntersectionParam)
	{
		if(abContinueRay == false) return 0.0f;
		if(abAllowClosestHitClipping && afIntersectionParam >= 0.0f &&
			afIntersectionParam <= 1.0f)
		{
			return afIntersectionParam;
		}
		return 1.0f;
	}
}

#endif // HPL_VITA_PHYSICS_RAY_CLIP_POLICY_H
