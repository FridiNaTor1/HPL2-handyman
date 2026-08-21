/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_VITA_FORWARD_SHADOW_POLICY_H
#define HPL_VITA_FORWARD_SHADOW_POLICY_H

namespace hpl {

	enum
	{
		kVitaForwardShadowMapSize = 256,
		kVitaForwardShadowRefreshFrames = 30,
		kVitaForwardDynamicShadowRefreshFrames = 8,
		kVitaForwardShadowTextureUnit = 4,
		kVitaForwardShadowRequiredTextureUnits = 5,
		kVitaForwardCubeMapTextureUnit = 5,
		kVitaForwardCubeMapAlphaTextureUnit = 6,
		kVitaForwardCubeMapRequiredTextureUnits = 7
	};

	inline bool VitaForwardSpotShadowSupported(int alFragmentTextureUnits)
	{
		return alFragmentTextureUnits >=
			kVitaForwardShadowRequiredTextureUnits;
	}

	inline bool VitaForwardCubeMapSupported(int alFragmentTextureUnits)
	{
		return alFragmentTextureUnits >=
			kVitaForwardCubeMapRequiredTextureUnits;
	}

	inline bool VitaForwardSpotShadowRefreshDue(int alFrame,
		int alLastRenderFrame, int alRefreshFrames =
			kVitaForwardShadowRefreshFrames)
	{
		return alLastRenderFrame < 0 || alFrame < alLastRenderFrame ||
			alRefreshFrames <= 1 ||
			alFrame - alLastRenderFrame >= alRefreshFrames;
	}

}

#endif
