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
	/* Scene/bloom use 0-1, insanity maps 2-4, and the sepia LUT uses 5. */
	static const int kVitaForwardPostMaximumTextureUnit = 5;
	static const int kVitaForwardPostMaximumScenesPerFrame = 8;

	/*
	 * The retail combine has no separate bloom strength: it adds the blurred
	 * colour squared and scaled by its authored RGB luminance. Keep a scalar so
	 * recovery/history composites can still disable bloom with zero, but use the
	 * retail unit scale for the normal path.
	 */
	static const float kVitaForwardBloomIntensity = 1.0f;
	/* Retail scripts author radial-blur sizes through 1.0. */
	static const float kVitaForwardMaximumRadialBlurSize = 1.0f;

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
	 * The initial display scene counts as one. Scene color, downsample, two blur
	 * directions and the final composite add five. Image-trail accumulation adds
	 * one persistent-history scene. A shadow refresh adds the shadow scene plus
	 * the scene-color restore. When both are requested, the scheduler refreshes
	 * the shadow and presents the previous trail history without accumulating on
	 * that one frame, keeping the hard total at 8 without freezing shadows for the
	 * whole effect interval.
	 */
	inline int VitaForwardPostRequiredSceneCount(bool abShadowRefresh,
		bool abImageTrail = false)
	{
		return 6 + (abShadowRefresh ? 2 : 0) +
			(abImageTrail && !abShadowRefresh ? 1 : 0);
	}

	inline bool VitaForwardPostSceneBudgetFits(bool abShadowRefresh,
		bool abImageTrail = false)
	{
		return VitaForwardPostRequiredSceneCount(abShadowRefresh,
			abImageTrail) <=
			kVitaForwardPostMaximumScenesPerFrame;
	}

	inline bool VitaForwardImageTrailAccumulationAllowed(
		bool abShadowRefresh)
	{
		return !abShadowRefresh;
	}

	inline bool VitaForwardShadowRefreshWinsTrailFrame(
		bool abShadowRefreshWonPreviousTrailFrame)
	{
		// Even a continuously animated caster must leave the following frame to
		// the trail recurrence. This bounds either effect's worst-case latency to
		// one frame while preserving the eight-scene cap.
		return !abShadowRefreshWonPreviousTrailFrame;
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
		bool abShadowRefresh, bool abImageTrail = false)
	{
		return VitaForwardPostRequiredSceneCount(abShadowRefresh,
			abImageTrail) +
			VitaForwardPresentedCaptureSceneCount();
	}

	inline bool VitaForwardPostAndPresentedCaptureBudgetFits(
		bool abShadowRefresh, bool abImageTrail = false)
	{
		return VitaForwardPostAndPresentedCaptureSceneCount(abShadowRefresh,
			abImageTrail) <=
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

	/*
	 * Renderer-owned effects retain disabled legacy composite objects on Vita.
	 * Publish against their gameplay-active bit only, so deactivation/reset
	 * cannot leave a nonzero fused uniform behind.
	 */
	inline float VitaForwardPublishedEffectAmount(bool abGameplayActive,
		float afAmount)
	{
		return abGameplayActive ? afAmount : 0.0f;
	}
}

#endif // HPL_VITA_FORWARD_POST_POLICY_H
