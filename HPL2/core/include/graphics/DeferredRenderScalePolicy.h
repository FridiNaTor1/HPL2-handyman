/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_DEFERRED_RENDER_SCALE_POLICY_H
#define HPL_DEFERRED_RENDER_SCALE_POLICY_H

#include "math/MathTypes.h"

#include <cmath>

namespace hpl {

	inline float ClampDeferredRenderScale(float afScale,
		float afInvalidFallback)
	{
		const float fMinScale = 0.5f;
		const float fMaxScale = 1.0f;

		if(!std::isfinite(afInvalidFallback)) afInvalidFallback = fMaxScale;
		if(afInvalidFallback < fMinScale) afInvalidFallback = fMinScale;
		if(afInvalidFallback > fMaxScale) afInvalidFallback = fMaxScale;

		if(!std::isfinite(afScale)) afScale = afInvalidFallback;
		if(afScale < fMinScale) return fMinScale;
		if(afScale > fMaxScale) return fMaxScale;
		return afScale;
	}

	inline cVector2l CalculateDeferredRenderSize(const cVector2l& avDrawableSize,
		float afScale)
	{
		const float fScale = ClampDeferredRenderScale(afScale, 1.0f);
		if(avDrawableSize.x <= 0 || avDrawableSize.y <= 0)
			return avDrawableSize;

		int lWidth = (int)((float)avDrawableSize.x * fScale + 0.5f);
		int lHeight = (int)((float)avDrawableSize.y * fScale + 0.5f);
		if(lWidth < 1) lWidth = 1;
		if(lHeight < 1) lHeight = 1;
		return cVector2l(lWidth, lHeight);
	}
}

#endif // HPL_DEFERRED_RENDER_SCALE_POLICY_H
