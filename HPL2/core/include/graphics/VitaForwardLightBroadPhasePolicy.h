/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_FORWARD_LIGHT_BROAD_PHASE_POLICY_H
#define HPL_VITA_FORWARD_LIGHT_BROAD_PHASE_POLICY_H

namespace hpl {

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
