/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_FORWARD_DECAL_POLICY_H
#define HPL_VITA_FORWARD_DECAL_POLICY_H

#include "graphics/GraphicsTypes.h"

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

	/* Match cRendererDeferred::RenderDecals' fixed-function alpha test. */
	inline float VitaForwardDecalAlphaCutoff()
	{
		return 0.01f;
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
