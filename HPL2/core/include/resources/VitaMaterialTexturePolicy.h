/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_MATERIAL_TEXTURE_POLICY_H
#define HPL_VITA_MATERIAL_TEXTURE_POLICY_H

#include "graphics/GraphicsTypes.h"
#include "graphics/VitaForwardPerformancePolicy.h"

namespace hpl
{
	/*
	 * This policy is intentionally expressed in material semantics, not asset
	 * names. It therefore applies equally to retail data and Custom Stories.
	 * Directly-created GUI, particle and post-effect textures never pass through
	 * this policy.
	 */
	struct cVitaMaterialTextureSamplingPolicy
	{
		cVitaMaterialTextureSamplingPolicy(bool abNormalMaps,
			bool abSpecularMaps, bool abParallaxMaps, bool abCubeMaps)
			: mbNormalMaps(abNormalMaps), mbSpecularMaps(abSpecularMaps),
			  mbParallaxMaps(abParallaxMaps), mbCubeMaps(abCubeMaps)
		{
		}

		bool mbNormalMaps;
		bool mbSpecularMaps;
		bool mbParallaxMaps;
		bool mbCubeMaps;
	};

	inline bool VitaMaterialTextureShouldLoad(eMaterialTexture aType,
		const cVitaMaterialTextureSamplingPolicy& aPolicy)
	{
		switch(aType)
		{
		case eMaterialTexture_NMap:
			return aPolicy.mbNormalMaps;
		case eMaterialTexture_Specular:
			return aPolicy.mbSpecularMaps;
		case eMaterialTexture_Height:
			return aPolicy.mbParallaxMaps;
		case eMaterialTexture_CubeMap:
		case eMaterialTexture_CubeMapAlpha:
			return aPolicy.mbCubeMaps;
		case eMaterialTexture_Diffuse:
		case eMaterialTexture_Alpha:
		case eMaterialTexture_Illumination:
		case eMaterialTexture_DissolveAlpha:
		case eMaterialTexture_Special:
			return true;
		case eMaterialTexture_LastEnum:
			return false;
		}

		// Preserve a future authored semantic until its renderer contract exists.
		return true;
	}

	inline cVitaMaterialTextureSamplingPolicy
	VitaActiveMaterialTextureSamplingPolicy()
	{
		const cVitaForwardPerformanceSettings settings =
			VitaForwardPerformanceSettings();
		bool bCubeMaps = false;
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
		/* A build that deliberately restores the compiled cubemap program family
		 * must retain its authored inputs. The fixed retail build leaves that
		 * family out entirely. */
		bCubeMaps = true;
#endif
		return cVitaMaterialTextureSamplingPolicy(settings.mbNormalMaps,
			settings.mbSpecularMaps, false, bCubeMaps);
	}

	inline bool VitaMaterialTextureShouldLoad(eMaterialTexture aType)
	{
		return VitaMaterialTextureShouldLoad(aType,
			VitaActiveMaterialTextureSamplingPolicy());
	}
}

#endif // HPL_VITA_MATERIAL_TEXTURE_POLICY_H
