/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_POST_EFFECT_LOGICAL_EXTENT_POLICY_H
#define HPL_POST_EFFECT_LOGICAL_EXTENT_POLICY_H

#include "math/MathTypes.h"

namespace hpl {

	struct cPostEffectLogicalExtentInputs
	{
		cPostEffectLogicalExtentInputs()
			: mbMobile(false), mbFullDrawableTarget(false),
			  mbAllEffectsCompatible(false), mbTextureOriginTop(false),
			  mvActiveInputSize(0),
			  mvInputAllocationSize(0), mvDrawableSize(0)
		{
		}

		bool mbMobile;
		bool mbFullDrawableTarget;
		bool mbAllEffectsCompatible;
		bool mbTextureOriginTop;
		cVector2l mvActiveInputSize;
		cVector2l mvInputAllocationSize;
		cVector2l mvDrawableSize;
	};

	inline bool PostEffectShouldUseLogicalExtent(
		const cPostEffectLogicalExtentInputs& aInputs)
	{
		if(!aInputs.mbMobile || !aInputs.mbFullDrawableTarget ||
			!aInputs.mbAllEffectsCompatible || !aInputs.mbTextureOriginTop)
			return false;

		if(aInputs.mvActiveInputSize.x <= 0 ||
			aInputs.mvActiveInputSize.y <= 0 ||
			aInputs.mvInputAllocationSize.x <= 0 ||
			aInputs.mvInputAllocationSize.y <= 0 ||
			aInputs.mvDrawableSize.x <= 0 || aInputs.mvDrawableSize.y <= 0)
			return false;

		if(aInputs.mvActiveInputSize.x > aInputs.mvInputAllocationSize.x ||
			aInputs.mvActiveInputSize.y > aInputs.mvInputAllocationSize.y)
			return false;
		if(aInputs.mvActiveInputSize.x > aInputs.mvDrawableSize.x ||
			aInputs.mvActiveInputSize.y > aInputs.mvDrawableSize.y)
			return false;

		// There is no resolve to defer when the world already matches the native
		// drawable. Keeping that case on the legacy route also guarantees that
		// desktop and Android scale=1 output remain byte-for-byte unchanged.
		return aInputs.mvActiveInputSize != aInputs.mvDrawableSize;
	}

	inline cVector2l PostEffectDownsampledExtent(const cVector2l& avSize,
		int alDivisor)
	{
		if(alDivisor < 1) alDivisor = 1;
		return cVector2l(
			avSize.x > 0 ? (avSize.x / alDivisor > 0 ?
				avSize.x / alDivisor : 1) : 0,
			avSize.y > 0 ? (avSize.y / alDivisor > 0 ?
				avSize.y / alDivisor : 1) : 0);
	}

	inline float PostEffectLogicalToNativeScale(int alLogicalExtent,
		int alNativeExtent)
	{
		if(alLogicalExtent <= 0 || alNativeExtent <= 0) return 1.0f;
		return (float)alLogicalExtent / (float)alNativeExtent;
	}

	inline cVector2l PostEffectScaledExtent(const cVector2l& avActiveSize,
		const cVector2l& avAllocationSize,
		const cVector2l& avTargetAllocationSize)
	{
		if(avActiveSize.x <= 0 || avActiveSize.y <= 0 ||
			avAllocationSize.x < avActiveSize.x ||
			avAllocationSize.y < avActiveSize.y ||
			avTargetAllocationSize.x <= 0 ||
			avTargetAllocationSize.y <= 0)
			return cVector2l(0, 0);

		// Round to the nearest proportional size. Both the logical and maximum
		// deferred extents may already have been rounded from a display scale, so
		// rounding outward here could spuriously add a Bloom row or column.
		const long long lWidth =
			(long long)avActiveSize.x * avTargetAllocationSize.x;
		const long long lHeight =
			(long long)avActiveSize.y * avTargetAllocationSize.y;
		int lScaledWidth = (int)((lWidth + avAllocationSize.x / 2) /
			avAllocationSize.x);
		int lScaledHeight = (int)((lHeight + avAllocationSize.y / 2) /
			avAllocationSize.y);
		if(lScaledWidth < 1) lScaledWidth = 1;
		if(lScaledHeight < 1) lScaledHeight = 1;
		if(lScaledWidth > avTargetAllocationSize.x)
			lScaledWidth = avTargetAllocationSize.x;
		if(lScaledHeight > avTargetAllocationSize.y)
			lScaledHeight = avTargetAllocationSize.y;
		return cVector2l(lScaledWidth, lScaledHeight);
	}

	struct cPostEffectSourceRect
	{
		cPostEffectSourceRect() : mvMin(0), mvMax(0) {}
		cVector2f mvMin;
		cVector2f mvMax;
	};

	inline cPostEffectSourceRect PostEffectActiveSourceRect(
		const cVector2l& avActiveSize, const cVector2l& avAllocationSize,
		bool abTextureOriginTop)
	{
		cPostEffectSourceRect rect;
		if(avActiveSize.x <= 0 || avActiveSize.y <= 0 ||
			avAllocationSize.x < avActiveSize.x ||
			avAllocationSize.y < avActiveSize.y)
			return rect;

		rect.mvMax.x = (float)avActiveSize.x;
		if(abTextureOriginTop)
		{
			rect.mvMax.y = (float)avActiveSize.y;
		}
		else
		{
			rect.mvMin.y = (float)(avAllocationSize.y - avActiveSize.y);
			rect.mvMax.y = (float)avAllocationSize.y;
		}
		return rect;
	}

	inline cPostEffectSourceRect PostEffectActiveSourceRectClamped(
		const cVector2l& avActiveSize, const cVector2l& avAllocationSize,
		bool abTextureOriginTop)
	{
		cPostEffectSourceRect rect = PostEffectActiveSourceRect(avActiveSize,
			avAllocationSize, abTextureOriginTop);
		if(rect.mvMax.x <= rect.mvMin.x || rect.mvMax.y <= rect.mvMin.y)
			return rect;

		if(avActiveSize.x == 1)
		{
			rect.mvMin.x = 0.5f;
			rect.mvMax.x = 0.5f;
		}
		else if(avActiveSize.x > 1)
		{
			rect.mvMin.x += 0.5f;
			rect.mvMax.x -= 0.5f;
		}
		if(avActiveSize.y == 1)
		{
			rect.mvMin.y = abTextureOriginTop ? 0.5f
				: (float)avAllocationSize.y - 0.5f;
			rect.mvMax.y = rect.mvMin.y;
		}
		else if(avActiveSize.y > 1)
		{
			rect.mvMin.y += 0.5f;
			rect.mvMax.y -= 0.5f;
		}
		return rect;
	}

}

#endif // HPL_POST_EFFECT_LOGICAL_EXTENT_POLICY_H
