/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_FORWARD_LIGHT_BROAD_PHASE_POLICY_H
#define HPL_VITA_FORWARD_LIGHT_BROAD_PHASE_POLICY_H

#include <cstddef>

namespace hpl {

	/*
	 * The cache map is addressed by iRenderable*. This separate identity proves
	 * that the object at that address is still the same C++ lifetime. Authored
	 * IDs, render type and vertex buffer remain defensive signature fields, but
	 * none of them is unique for transient particles, billboards or instances.
	 */
	struct cVitaForwardRenderableCacheIdentity
	{
		cVitaForwardRenderableCacheIdentity()
			: mlLifetimeId(0), mlUniqueId(-1), mlRenderType(-1),
			  mpVertexBuffer(NULL)
		{
		}

		unsigned int mlLifetimeId;
		int mlUniqueId;
		int mlRenderType;
		const void *mpVertexBuffer;
	};

	inline bool VitaForwardRenderableCacheIdentityMatches(
		const cVitaForwardRenderableCacheIdentity& aLeft,
		const cVitaForwardRenderableCacheIdentity& aRight)
	{
		return aLeft.mlLifetimeId == aRight.mlLifetimeId &&
			aLeft.mlUniqueId == aRight.mlUniqueId &&
			aLeft.mlRenderType == aRight.mlRenderType &&
			aLeft.mpVertexBuffer == aRight.mpVertexBuffer;
	}

	/*
	 * Exact, portable snapshots used to advance the persistent static-light
	 * influence revision.  Keep this independent from renderer/scene types so
	 * the lifetime and equality rules can be tested on the host.  Derived values
	 * are intentional: if an authored flicker changes its live colour/radius but
	 * retains the same selection envelope, its cached influence remains exact.
	 */
	struct cVitaForwardStaticLightState
	{
		cVitaForwardStaticLightState()
			: mpStableId(NULL), mlUniqueId(-1), mlType(-1),
			  mlAuthoredOrder(0), mlGameplayPriority(0), mlFalloffMode(0),
			  mlBoxPriority(0), mlSpotUsesExpandedEnvelope(0),
			  mfSelectionRadius(0.0f),
			  mfSelectionIntensity(0.0f), mfPotentialRadius(0.0f),
			  mfPotentialIntensity(0.0f), mfSpotFov(0.0f),
			  mfSpotAspect(0.0f), mfSpotNear(0.0f)
		{
			for(unsigned int i = 0; i < 3; ++i)
			{
				mvPosition[i] = 0.0f;
				mvBoxSize[i] = 0.0f;
			}
			for(unsigned int i = 0; i < 16; ++i) mvWorldMatrix[i] = 0.0f;
		}

		const void *mpStableId;
		int mlUniqueId;
		int mlType;
		unsigned int mlAuthoredOrder;
		int mlGameplayPriority;
		int mlFalloffMode;
		int mlBoxPriority;
		int mlSpotUsesExpandedEnvelope;
		float mfSelectionRadius;
		float mfSelectionIntensity;
		float mfPotentialRadius;
		float mfPotentialIntensity;
		float mvPosition[3];
		float mvWorldMatrix[16];
		float mfSpotFov;
		float mfSpotAspect;
		float mfSpotNear;
		float mvBoxSize[3];
	};

	inline bool VitaForwardStaticLightStateMatches(
		const cVitaForwardStaticLightState& aLeft,
		const cVitaForwardStaticLightState& aRight)
	{
		if(aLeft.mpStableId != aRight.mpStableId ||
			aLeft.mlUniqueId != aRight.mlUniqueId ||
			aLeft.mlType != aRight.mlType ||
			aLeft.mlAuthoredOrder != aRight.mlAuthoredOrder ||
			aLeft.mlGameplayPriority != aRight.mlGameplayPriority ||
			aLeft.mlFalloffMode != aRight.mlFalloffMode ||
			aLeft.mlBoxPriority != aRight.mlBoxPriority ||
			aLeft.mlSpotUsesExpandedEnvelope !=
				aRight.mlSpotUsesExpandedEnvelope ||
			aLeft.mfSelectionRadius != aRight.mfSelectionRadius ||
			aLeft.mfSelectionIntensity != aRight.mfSelectionIntensity ||
			aLeft.mfPotentialRadius != aRight.mfPotentialRadius ||
			aLeft.mfPotentialIntensity != aRight.mfPotentialIntensity ||
			aLeft.mfSpotFov != aRight.mfSpotFov ||
			aLeft.mfSpotAspect != aRight.mfSpotAspect ||
			aLeft.mfSpotNear != aRight.mfSpotNear)
			return false;
		for(unsigned int i = 0; i < 3; ++i)
		{
			if(aLeft.mvPosition[i] != aRight.mvPosition[i] ||
				aLeft.mvBoxSize[i] != aRight.mvBoxSize[i])
				return false;
		}
		for(unsigned int i = 0; i < 16; ++i)
			if(aLeft.mvWorldMatrix[i] != aRight.mvWorldMatrix[i]) return false;
		return true;
	}

	inline bool VitaForwardStaticLightStateListsMatch(
		const cVitaForwardStaticLightState *apLeft, std::size_t alLeftCount,
		const cVitaForwardStaticLightState *apRight, std::size_t alRightCount)
	{
		if(alLeftCount != alRightCount) return false;
		for(std::size_t i = 0; i < alLeftCount; ++i)
		{
			if(!VitaForwardStaticLightStateMatches(apLeft[i], apRight[i]))
				return false;
		}
		return true;
	}

	inline unsigned int VitaForwardNextStaticLightRevision(
		unsigned int alRevision)
	{
		++alRevision;
		return alRevision == 0 ? 1 : alRevision;
	}

	inline bool VitaForwardCachedStaticCandidatePrecedesLive(
		bool abHasStatic, unsigned int alStaticOrder,
		bool abHasLive, unsigned int alLiveOrder)
	{
		return abHasStatic && (!abHasLive || alStaticOrder < alLiveOrder);
	}

	struct cVitaForwardObjectBoundsState
	{
		cVitaForwardObjectBoundsState()
			: mfMinX(0.0f), mfMaxX(0.0f), mfMinY(0.0f), mfMaxY(0.0f),
			  mfMinZ(0.0f), mfMaxZ(0.0f), mfCenterX(0.0f),
			  mfCenterY(0.0f), mfCenterZ(0.0f)
		{
		}

		float mfMinX;
		float mfMaxX;
		float mfMinY;
		float mfMaxY;
		float mfMinZ;
		float mfMaxZ;
		float mfCenterX;
		float mfCenterY;
		float mfCenterZ;
	};

	inline bool VitaForwardObjectBoundsStateMatches(
		const cVitaForwardObjectBoundsState& aLeft,
		const cVitaForwardObjectBoundsState& aRight)
	{
		return aLeft.mfMinX == aRight.mfMinX &&
			aLeft.mfMaxX == aRight.mfMaxX &&
			aLeft.mfMinY == aRight.mfMinY &&
			aLeft.mfMaxY == aRight.mfMaxY &&
			aLeft.mfMinZ == aRight.mfMinZ &&
			aLeft.mfMaxZ == aRight.mfMaxZ &&
			aLeft.mfCenterX == aRight.mfCenterX &&
			aLeft.mfCenterY == aRight.mfCenterY &&
			aLeft.mfCenterZ == aRight.mfCenterZ;
	}

	enum
	{
		/*
		 * At modest light counts, visiting the conservative bounds directly in
		 * authored order is cheaper than filling and sorting a candidate vector
		 * for every object. Larger custom maps retain the Min-X sweep.
		 */
		kVitaForwardLightBroadPhaseStableLinearLimit = 64
	};

	inline bool VitaForwardLightBroadPhaseUsesStableLinearScan(
		unsigned int alLightCount)
	{
		return alLightCount <=
			static_cast<unsigned int>(
				kVitaForwardLightBroadPhaseStableLinearLimit);
	}

	/*
	 * Selection radius is the authored flicker envelope. Potential radius can
	 * additionally contain a scripted fade destination, but is conservative
	 * broad-phase data only and must never widen the exact spotlight test.
	 */
	inline bool VitaForwardSpotSelectionNeedsExpandedFrustum(
		float afSelectionRadius, float afLiveRadius)
	{
		const float fDifference = afSelectionRadius - afLiveRadius;
		return !(fDifference >= -0.0001f && fDifference <= 0.0001f);
	}

	/*
	 * Conservative per-frame bounds for a point/spot light envelope. Spot cones
	 * are contained by the same radius sphere, so rejecting a disjoint sphere
	 * AABB can never reject a light accepted by the renderer's exact cone test.
	 */
	struct cVitaForwardLightBroadPhaseEntry
	{
		cVitaForwardLightBroadPhaseEntry()
			: mpStableId(0), mfMinX(0), mfMaxX(0), mfMinY(0), mfMaxY(0),
			  mfMinZ(0), mfMaxZ(0), mlStableOrder(0)
		{
		}

		void *mpStableId;
		float mfMinX;
		float mfMaxX;
		float mfMinY;
		float mfMaxY;
		float mfMinZ;
		float mfMaxZ;
		unsigned int mlStableOrder;
	};

	inline cVitaForwardLightBroadPhaseEntry
	VitaForwardMakeLightBroadPhaseEntry(void *apStableId,
		float afCenterX, float afCenterY, float afCenterZ, float afRadius,
		unsigned int alStableOrder)
	{
		if(afRadius < 0.0f) afRadius = 0.0f;
		cVitaForwardLightBroadPhaseEntry entry;
		entry.mpStableId = apStableId;
		entry.mfMinX = afCenterX - afRadius;
		entry.mfMaxX = afCenterX + afRadius;
		entry.mfMinY = afCenterY - afRadius;
		entry.mfMaxY = afCenterY + afRadius;
		entry.mfMinZ = afCenterZ - afRadius;
		entry.mfMaxZ = afCenterZ + afRadius;
		entry.mlStableOrder = alStableOrder;
		return entry;
	}

	struct cVitaForwardLightBroadPhaseMinXLess
	{
		bool operator()(const cVitaForwardLightBroadPhaseEntry& aLeft,
			const cVitaForwardLightBroadPhaseEntry& aRight) const
		{
			if(aLeft.mfMinX != aRight.mfMinX)
				return aLeft.mfMinX < aRight.mfMinX;
			return aLeft.mlStableOrder < aRight.mlStableOrder;
		}
	};

	struct cVitaForwardLightBroadPhaseStableOrderLess
	{
		bool operator()(const cVitaForwardLightBroadPhaseEntry *apLeft,
			const cVitaForwardLightBroadPhaseEntry *apRight) const
		{
			return apLeft->mlStableOrder < apRight->mlStableOrder;
		}
	};

	inline bool VitaForwardLightBroadPhaseStartsAfterObject(
		const cVitaForwardLightBroadPhaseEntry& aEntry, float afObjectMaxX)
	{
		return aEntry.mfMinX > afObjectMaxX;
	}

	inline bool VitaForwardLightBroadPhaseMayIntersectObject(
		const cVitaForwardLightBroadPhaseEntry& aEntry,
		float afObjectMinX, float afObjectMaxX,
		float afObjectMinY, float afObjectMaxY,
		float afObjectMinZ, float afObjectMaxZ)
	{
		return aEntry.mfMaxX >= afObjectMinX &&
			aEntry.mfMinX <= afObjectMaxX &&
			aEntry.mfMaxY >= afObjectMinY &&
			aEntry.mfMinY <= afObjectMaxY &&
			aEntry.mfMaxZ >= afObjectMinZ &&
			aEntry.mfMinZ <= afObjectMaxZ;
	}
}

#endif // HPL_VITA_FORWARD_LIGHT_BROAD_PHASE_POLICY_H
