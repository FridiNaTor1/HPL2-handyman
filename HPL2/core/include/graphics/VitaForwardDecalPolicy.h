/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_FORWARD_DECAL_POLICY_H
#define HPL_VITA_FORWARD_DECAL_POLICY_H

#include "graphics/GraphicsTypes.h"

#include <climits>
#include <cmath>

namespace hpl {
	enum eVitaForwardDecalBlendBehavior
	{
		eVitaForwardDecalBlendBehavior_Replace,
		eVitaForwardDecalBlendBehavior_Add,
		eVitaForwardDecalBlendBehavior_Multiply,
		eVitaForwardDecalBlendBehavior_MultiplyX2,
		eVitaForwardDecalBlendBehavior_Alpha,
		eVitaForwardDecalBlendBehavior_PremultipliedAlpha,
		eVitaForwardDecalBlendBehavior_Invalid
	};

	inline eVitaForwardDecalBlendBehavior
	VitaForwardDecalBlendBehaviorFromMaterialBlendMode(
		eMaterialBlendMode aBlendMode)
	{
		switch(aBlendMode)
		{
		case eMaterialBlendMode_None:
			return eVitaForwardDecalBlendBehavior_Replace;
		case eMaterialBlendMode_Add:
			return eVitaForwardDecalBlendBehavior_Add;
		case eMaterialBlendMode_Mul:
			return eVitaForwardDecalBlendBehavior_Multiply;
		case eMaterialBlendMode_MulX2:
			return eVitaForwardDecalBlendBehavior_MultiplyX2;
		case eMaterialBlendMode_Alpha:
			return eVitaForwardDecalBlendBehavior_Alpha;
		case eMaterialBlendMode_PremulAlpha:
			return eVitaForwardDecalBlendBehavior_PremultipliedAlpha;
		case eMaterialBlendMode_LastEnum:
			return eVitaForwardDecalBlendBehavior_Invalid;
		}
		return eVitaForwardDecalBlendBehavior_Invalid;
	}

	/*
	 * Deferred decals modify albedo before lighting. In a forward renderer,
	 * source-contributing blends therefore need their decal colour shaded before
	 * it is composed over the scene. Multiplicative blends are the exception:
	 * destination * decal already preserves every light and shadow present in the
	 * destination, and shading the decal too would incorrectly apply lighting a
	 * second time.
	 */
	inline bool VitaForwardDecalUsesExplicitLighting(
		eVitaForwardDecalBlendBehavior aBlendBehavior)
	{
		switch(aBlendBehavior)
		{
		case eVitaForwardDecalBlendBehavior_Replace:
		case eVitaForwardDecalBlendBehavior_Add:
		case eVitaForwardDecalBlendBehavior_Alpha:
		case eVitaForwardDecalBlendBehavior_PremultipliedAlpha:
			return true;
		case eVitaForwardDecalBlendBehavior_Multiply:
		case eVitaForwardDecalBlendBehavior_MultiplyX2:
		case eVitaForwardDecalBlendBehavior_Invalid:
			return false;
		}
		return false;
	}

	/*
	 * Forward lighting is selected per renderable. Source-contributing decals must
	 * therefore retain independent bounds, box ambient, and bounded local-light
	 * sets. Multiplicative decals are different: they inherit the destination's
	 * already-computed lighting and do not use any decal light selection, so the
	 * original static batching remains both correct and substantially cheaper.
	 */
	inline bool VitaForwardDecalCanShareLightingBatch(
		eVitaForwardDecalBlendBehavior aBlendBehavior)
	{
		return aBlendBehavior == eVitaForwardDecalBlendBehavior_Multiply ||
			 aBlendBehavior == eVitaForwardDecalBlendBehavior_MultiplyX2;
	}

	/*
	 * Explicitly lit decals normally need independent bounds because the Vita
	 * forward path selects local lights per renderable. Authored decals within a
	 * small spatial cell may share one conservative batch: the combined mesh still
	 * derives its actual AABB from every transformed source vertex, while the cell
	 * cap prevents a material run from acquiring room-sized lighting bounds.
	 */
	static const float kVitaForwardLitDecalBatchCellSize = 0.5f;

	struct cVitaForwardDecalBatchCell
	{
		cVitaForwardDecalBatchCell() : mlX(0), mlY(0), mlZ(0) {}
		cVitaForwardDecalBatchCell(int alX, int alY, int alZ)
			: mlX(alX), mlY(alY), mlZ(alZ) {}

		int mlX;
		int mlY;
		int mlZ;
	};

	inline bool VitaForwardDecalQuantizeBatchCoordinate(float afCoordinate,
		int& alCell)
	{
		const double scaled = static_cast<double>(afCoordinate) /
			static_cast<double>(kVitaForwardLitDecalBatchCellSize);
		// The ordered comparisons reject NaN as well as infinities and values that
		// cannot be represented by the portable integer cell key.
		if(!(scaled >= static_cast<double>(INT_MIN) &&
			scaled <= static_cast<double>(INT_MAX)))
			return false;
		alCell = static_cast<int>(std::floor(scaled));
		return true;
	}

	inline bool VitaForwardDecalBuildBatchCell(float afX, float afY,
		float afZ, cVitaForwardDecalBatchCell& aCell)
	{
		return VitaForwardDecalQuantizeBatchCoordinate(afX, aCell.mlX) &&
			VitaForwardDecalQuantizeBatchCoordinate(afY, aCell.mlY) &&
			VitaForwardDecalQuantizeBatchCoordinate(afZ, aCell.mlZ);
	}

	inline bool VitaForwardDecalBatchCellsMatch(
		const cVitaForwardDecalBatchCell& aA,
		const cVitaForwardDecalBatchCell& aB)
	{
		return aA.mlX == aB.mlX && aA.mlY == aB.mlY && aA.mlZ == aB.mlZ;
	}

	inline bool VitaForwardDecalBatchCellLess(
		const cVitaForwardDecalBatchCell& aA,
		const cVitaForwardDecalBatchCell& aB)
	{
		if(aA.mlX != aB.mlX) return aA.mlX < aB.mlX;
		if(aA.mlY != aB.mlY) return aA.mlY < aB.mlY;
		return aA.mlZ < aB.mlZ;
	}

	inline bool VitaForwardDecalCanShareSpatialLightingBatch(
		eVitaForwardDecalBlendBehavior aBlendBehavior)
	{
		// Start with authored alpha decals only. Replacement, additive, and
		// premultiplied blends have stronger ordering/overlap hazards and are not
		// required for the measured Old Archives bottleneck.
		return aBlendBehavior == eVitaForwardDecalBlendBehavior_Alpha;
	}

	/*
	 * Primitive and static-object meshes can use decal material types too. They
	 * enter the decal render list just like authored <Decal> objects, so never
	 * merge them into a static batch with shared bounds or ordering.
	 */
	inline bool VitaForwardStaticSubMeshCanShareBatch(
		bool abOneSidedWorldReflection, bool abIsDecalMaterial)
	{
		return !abOneSidedWorldReflection && !abIsDecalMaterial;
	}

}

#endif // HPL_VITA_FORWARD_DECAL_POLICY_H
