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
		// Static maps are invalidated by ShadowMapNeedsUpdate. A zero cadence
		// deliberately avoids periodically redrawing an unchanged static map.
		kVitaForwardShadowRefreshFrames = 0,
		// Moving, animated, dissolving and UV-animated casters must not visibly
		// trail their source light on a 60 Hz display.
		kVitaForwardDynamicShadowRefreshFrames = 1,
		kVitaForwardShadowTransitionFrames = 4,
		kVitaForwardShadowTextureUnit = 4,
		kVitaForwardShadowRequiredTextureUnits = 5,
		kVitaForwardCubeMapTextureUnit = 5,
		kVitaForwardCubeMapRequiredTextureUnits = 6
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
		if(alLastRenderFrame < 0 || alFrame < alLastRenderFrame) return true;
		if(alRefreshFrames <= 0) return false;
		return alRefreshFrames == 1 ||
			alFrame - alLastRenderFrame >= alRefreshFrames;
	}

	inline int VitaForwardSpotShadowRefreshCadence(
		bool abHasDynamicOrAnimatedCaster)
	{
		return abHasDynamicOrAnimatedCaster
			? kVitaForwardDynamicShadowRefreshFrames
			: kVitaForwardShadowRefreshFrames;
	}

	inline float VitaForwardSpotShadowTransitionStrength(int alFrame,
		int alTransitionStartFrame, int alTransitionFrames =
			kVitaForwardShadowTransitionFrames)
	{
		if(alTransitionStartFrame < 0 || alTransitionFrames <= 1)
			return 1.0f;
		const int lElapsed = alFrame < alTransitionStartFrame
			? 0 : alFrame - alTransitionStartFrame;
		if(lElapsed >= alTransitionFrames - 1) return 1.0f;
		return static_cast<float>(lElapsed + 1) /
			static_cast<float>(alTransitionFrames);
	}

}

#endif
