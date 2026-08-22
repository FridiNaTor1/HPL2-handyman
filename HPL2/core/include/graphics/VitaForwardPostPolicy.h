/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_FORWARD_POST_POLICY_H
#define HPL_VITA_FORWARD_POST_POLICY_H

namespace hpl
{
	/*
	 * Keep this contract independent of engine and VitaSDK headers. It is used
	 * both by the renderer and by strict host tests for the native scene budget.
	 */
	static const int kVitaForwardSceneWidth = 960;
	static const int kVitaForwardSceneHeight = 544;
	static const int kVitaForwardBloomWidth = 240;
	static const int kVitaForwardBloomHeight = 136;
	static const int kVitaForwardPostMaximumTextureUnit = 1;
	static const int kVitaForwardPostMaximumScenesPerFrame = 8;

	static const float kVitaForwardBloomThreshold = 0.72f;
	static const float kVitaForwardBloomIntensity = 0.20f;

	struct cVitaForwardPostInputs
	{
		cVitaForwardPostInputs()
			: mlTargetX(0), mlTargetY(0), mlTargetWidth(0), mlTargetHeight(0),
			  mlMaximumTextureUnits(0), mbRequestedTargetIsDisplay(false),
			  mbReflectionView(false), mbStandardPostChainActive(false)
		{
		}

		int mlTargetX;
		int mlTargetY;
		int mlTargetWidth;
		int mlTargetHeight;
		int mlMaximumTextureUnits;
		bool mbRequestedTargetIsDisplay;
		bool mbReflectionView;
		bool mbStandardPostChainActive;
	};

	struct cVitaForwardPostPlan
	{
		cVitaForwardPostPlan()
			: mbEnabled(false), mlSceneWidth(0), mlSceneHeight(0),
			  mlBloomWidth(0), mlBloomHeight(0)
		{
		}

		bool mbEnabled;
		int mlSceneWidth;
		int mlSceneHeight;
		int mlBloomWidth;
		int mlBloomHeight;
	};

	inline bool VitaForwardBuildPostPlan(
		const cVitaForwardPostInputs& aInputs,
		cVitaForwardPostPlan& aPlan)
	{
		aPlan = cVitaForwardPostPlan();
		if(!aInputs.mbRequestedTargetIsDisplay || aInputs.mbReflectionView ||
			aInputs.mbStandardPostChainActive || aInputs.mlTargetX != 0 ||
			aInputs.mlTargetY != 0 ||
			aInputs.mlTargetWidth != kVitaForwardSceneWidth ||
			aInputs.mlTargetHeight != kVitaForwardSceneHeight ||
			aInputs.mlMaximumTextureUnits <=
				kVitaForwardPostMaximumTextureUnit)
			return false;

		aPlan.mbEnabled = true;
		aPlan.mlSceneWidth = kVitaForwardSceneWidth;
		aPlan.mlSceneHeight = kVitaForwardSceneHeight;
		aPlan.mlBloomWidth = kVitaForwardBloomWidth;
		aPlan.mlBloomHeight = kVitaForwardBloomHeight;
		return true;
	}

	/*
	 * The initial display scene counts as one. Scene color, threshold, two blur
	 * directions and the final composite add five. A shadow refresh adds the
	 * shadow scene plus the scene-color restore, reaching the hard total of 8.
	 */
	inline int VitaForwardPostRequiredSceneCount(bool abShadowRefresh)
	{
		return abShadowRefresh ? 8 : 6;
	}

	inline bool VitaForwardPostSceneBudgetFits(bool abShadowRefresh)
	{
		return VitaForwardPostRequiredSceneCount(abShadowRefresh) <=
			kVitaForwardPostMaximumScenesPerFrame;
	}

	/*
	 * Capturing the completed display surface between logical frames is a transfer
	 * operation, not a GXM scene. Keeping that distinction in the host-testable
	 * policy prevents menu screenshots from silently consuming a ninth scene on a
	 * shadow-refresh frame.
	 */
	inline int VitaForwardPresentedCaptureSceneCount()
	{
		return 0;
	}

	inline int VitaForwardPostAndPresentedCaptureSceneCount(
		bool abShadowRefresh)
	{
		return VitaForwardPostRequiredSceneCount(abShadowRefresh) +
			VitaForwardPresentedCaptureSceneCount();
	}

	inline bool VitaForwardPostAndPresentedCaptureBudgetFits(
		bool abShadowRefresh)
	{
		return VitaForwardPostAndPresentedCaptureSceneCount(abShadowRefresh) <=
			kVitaForwardPostMaximumScenesPerFrame;
	}

	inline float VitaForwardSafeGamma(float afGamma)
	{
		return afGamma > 0.01f ? afGamma : 0.01f;
	}

	inline float VitaForwardSceneInverseGamma(bool abSceneColorActive,
		float afGamma)
	{
		return abSceneColorActive ? 1.0f :
			1.0f / VitaForwardSafeGamma(afGamma);
	}

	inline float VitaForwardCompositeInverseGamma(float afGamma)
	{
		return 1.0f / VitaForwardSafeGamma(afGamma);
	}
}

#endif // HPL_VITA_FORWARD_POST_POLICY_H
