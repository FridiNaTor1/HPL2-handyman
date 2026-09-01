/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_FORWARD_POST_POLICY_H
#define HPL_VITA_FORWARD_POST_POLICY_H

#include "graphics/VitaForwardPerformancePolicy.h"

namespace hpl
{
	/*
	 * Keep this contract independent of engine and VitaSDK headers. It is used
	 * both by the renderer and by strict host tests for the native scene budget.
	 */
	static const int kVitaForwardDisplayWidth = 960;
	static const int kVitaForwardDisplayHeight = 544;
	/* Scene uses 0, insanity maps 1-3, and the sepia LUT uses 4. */
	static const int kVitaForwardPostMaximumTextureUnit = 4;
	static const int kVitaForwardPostMaximumScenesPerFrame = 8;
	static const int kVitaForwardImageTrailHistoryScaleDivisor = 2;
	static const int kVitaForwardRadialBlurSampleCount = 3;
	static const float kVitaForwardRadialBlurCenterWeight = 5.0f / 11.0f;
	static const float kVitaForwardRadialBlurSideWeight = 3.0f / 11.0f;
	static const float kVitaForwardRadialBlurSideOffset = 2.0f / 3.0f;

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
			  mlBloomWidth(0), mlBloomHeight(0), mbNativeBloom(false)
		{
		}

		bool mbEnabled;
		int mlSceneWidth;
		int mlSceneHeight;
		int mlBloomWidth;
		int mlBloomHeight;
		bool mbNativeBloom;
	};

	inline bool VitaForwardBuildPostPlan(
		const cVitaForwardPostInputs& aInputs,
		const cVitaForwardPerformanceSettings& aPerformance,
		cVitaForwardPostPlan& aPlan)
	{
		aPlan = cVitaForwardPostPlan();
		if(!aInputs.mbRequestedTargetIsDisplay || aInputs.mbReflectionView ||
			aInputs.mbStandardPostChainActive || aInputs.mlTargetX != 0 ||
			aInputs.mlTargetY != 0 ||
			aInputs.mlTargetWidth != kVitaForwardDisplayWidth ||
			aInputs.mlTargetHeight != kVitaForwardDisplayHeight ||
			aInputs.mlMaximumTextureUnits <=
				kVitaForwardPostMaximumTextureUnit)
			return false;
		if(aPerformance.mlSceneWidth <= 0 ||
			aPerformance.mlSceneHeight <= 0 ||
			aPerformance.mlSceneWidth > kVitaForwardDisplayWidth ||
			aPerformance.mlSceneHeight > kVitaForwardDisplayHeight ||
			aPerformance.mlBloomWidth <= 0 ||
			aPerformance.mlBloomHeight <= 0)
			return false;

		aPlan.mbEnabled = true;
		aPlan.mlSceneWidth = aPerformance.mlSceneWidth;
		aPlan.mlSceneHeight = aPerformance.mlSceneHeight;
		aPlan.mlBloomWidth = aPerformance.mlBloomWidth;
		aPlan.mlBloomHeight = aPerformance.mlBloomHeight;
		aPlan.mbNativeBloom = aPerformance.mbNativeBloom;
		return true;
	}

	inline bool VitaForwardBuildPostPlan(
		const cVitaForwardPostInputs& aInputs,
		cVitaForwardPostPlan& aPlan)
	{
		return VitaForwardBuildPostPlan(aInputs,
			VitaForwardPerformanceSettings(), aPlan);
	}

	/*
	 * Scene color and the final display composite cost two. The first useful
	 * scene starts directly offscreen, so no empty native display scene is spent.
	 * The dormant legacy bloom path would add downsample plus two blur scenes.
	 * Image-trail accumulation adds
	 * one persistent-history scene. Visible gameplay effects add one bounded
	 * internal-resolution resolve before the cheap display upscale. A shadow
	 * refresh adds the shadow scene plus
	 * the scene-color restore. When both are requested, the scheduler refreshes
	 * the shadow and presents the previous trail history without accumulating on
	 * that one frame, keeping the hard total at 8 without freezing shadows for the
	 * whole effect interval.
	 */
	inline int VitaForwardPostRequiredSceneCount(bool abShadowRefresh,
		bool abImageTrail = false, bool abNativeBloom = false,
		bool abInternalEffectsResolve = false)
	{
		return 2 + (abNativeBloom ? 3 : 0) +
			(abShadowRefresh ? 2 : 0) +
			(abImageTrail && !abShadowRefresh ? 1 : 0) +
			(abInternalEffectsResolve ? 1 : 0);
	}

	inline bool VitaForwardPostSceneBudgetFits(bool abShadowRefresh,
		bool abImageTrail = false, bool abNativeBloom = false,
		bool abInternalEffectsResolve = false)
	{
		return VitaForwardPostRequiredSceneCount(abShadowRefresh,
			abImageTrail, abNativeBloom, abInternalEffectsResolve) <=
			kVitaForwardPostMaximumScenesPerFrame;
	}

	inline bool VitaForwardImageTrailAccumulationAllowed(
		bool abShadowRefresh)
	{
		return !abShadowRefresh;
	}

	inline int VitaForwardImageTrailHistoryDimension(int alSceneDimension)
	{
		if(alSceneDimension <= 0) return 0;
		return (alSceneDimension +
			kVitaForwardImageTrailHistoryScaleDivisor - 1) /
			kVitaForwardImageTrailHistoryScaleDivisor;
	}

	inline int VitaForwardInternalEffectsResolveDimension(
		int alSceneDimension)
	{
		// Effects operate on the already-resolved 3D scene. Keeping the same
		// extent avoids another quality reduction before the display upscale.
		return alSceneDimension > 0 ? alSceneDimension : 0;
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
		bool abShadowRefresh, bool abImageTrail = false,
		bool abNativeBloom = false,
		bool abInternalEffectsResolve = false)
	{
		return VitaForwardPostRequiredSceneCount(abShadowRefresh,
			abImageTrail, abNativeBloom, abInternalEffectsResolve) +
			VitaForwardPresentedCaptureSceneCount();
	}

	inline bool VitaForwardPostAndPresentedCaptureBudgetFits(
		bool abShadowRefresh, bool abImageTrail = false,
		bool abNativeBloom = false,
		bool abInternalEffectsResolve = false)
	{
		return VitaForwardPostAndPresentedCaptureSceneCount(abShadowRefresh,
			abImageTrail, abNativeBloom, abInternalEffectsResolve) <=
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

	inline float VitaForwardInternalEffectsInverseGamma()
	{
		// The following cheap display composite owns the sole gamma transfer.
		return 1.0f;
	}

	inline float VitaForwardCompositeAbInverseGamma(float afGamma,
		bool abGammaEnabled)
	{
		return abGammaEnabled ? VitaForwardCompositeInverseGamma(afGamma) :
			1.0f;
	}

	inline int VitaForwardCompositeProbeAdditionalSceneCount(bool abEnabled)
	{
		// One display-scene synchronization before the composite and one after it.
		return abEnabled ? 2 : 0;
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
