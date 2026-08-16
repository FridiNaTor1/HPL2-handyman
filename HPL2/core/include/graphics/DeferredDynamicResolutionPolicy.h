/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_DEFERRED_DYNAMIC_RESOLUTION_POLICY_H
#define HPL_DEFERRED_DYNAMIC_RESOLUTION_POLICY_H

#include "graphics/DeferredRenderScalePolicy.h"

#include <cmath>

namespace hpl {

	struct cDeferredDynamicResolutionSettings
	{
		cDeferredDynamicResolutionSettings()
			: mbEnabled(true), mfTargetFramesPerSecond(60.0f),
			  mfMinimumScale(0.5f), mfMaximumScale(1.0f),
			  mfDecreaseStep(0.05f), mfIncreaseStep(0.025f),
			  mfSevereFrameSeconds(0.25f), mfSevereDecreaseStep(0.10f),
			  mlDecreaseFrames(18), mlIncreaseFrames(300),
			  mlDecreaseCooldownFrames(90), mlIncreaseCooldownFrames(180),
			  mlSevereDecreaseFrames(2)
		{
		}

		bool mbEnabled;
		float mfTargetFramesPerSecond;
		float mfMinimumScale;
		float mfMaximumScale;
		float mfDecreaseStep;
		float mfIncreaseStep;
		float mfSevereFrameSeconds;
		float mfSevereDecreaseStep;
		int mlDecreaseFrames;
		int mlIncreaseFrames;
		int mlDecreaseCooldownFrames;
		int mlIncreaseCooldownFrames;
		int mlSevereDecreaseFrames;
	};

	inline cDeferredDynamicResolutionSettings
	NormalizeDeferredDynamicResolutionSettings(
		const cDeferredDynamicResolutionSettings& aSettings)
	{
		cDeferredDynamicResolutionSettings settings = aSettings;
		if(!std::isfinite(settings.mfTargetFramesPerSecond))
			settings.mfTargetFramesPerSecond = 60.0f;
		if(settings.mfTargetFramesPerSecond < 30.0f)
			settings.mfTargetFramesPerSecond = 30.0f;
		if(settings.mfTargetFramesPerSecond > 120.0f)
			settings.mfTargetFramesPerSecond = 120.0f;

		settings.mfMinimumScale = ClampDeferredRenderScale(
			settings.mfMinimumScale, 0.5f);
		settings.mfMaximumScale = ClampDeferredRenderScale(
			settings.mfMaximumScale, 1.0f);
		if(settings.mfMinimumScale > settings.mfMaximumScale)
		{
			const float fOldMinimum = settings.mfMinimumScale;
			settings.mfMinimumScale = settings.mfMaximumScale;
			settings.mfMaximumScale = fOldMinimum;
		}

		if(!std::isfinite(settings.mfDecreaseStep) ||
			settings.mfDecreaseStep <= 0.0f)
			settings.mfDecreaseStep = 0.05f;
		if(!std::isfinite(settings.mfIncreaseStep) ||
			settings.mfIncreaseStep <= 0.0f)
			settings.mfIncreaseStep = 0.025f;
		if(!std::isfinite(settings.mfSevereFrameSeconds) ||
			settings.mfSevereFrameSeconds <= 0.0f)
			settings.mfSevereFrameSeconds = 0.25f;
		if(!std::isfinite(settings.mfSevereDecreaseStep) ||
			settings.mfSevereDecreaseStep <= 0.0f)
			settings.mfSevereDecreaseStep = 0.10f;
		if(settings.mlDecreaseFrames < 1) settings.mlDecreaseFrames = 1;
		if(settings.mlIncreaseFrames < 1) settings.mlIncreaseFrames = 1;
		if(settings.mlDecreaseCooldownFrames < 0)
			settings.mlDecreaseCooldownFrames = 0;
		if(settings.mlIncreaseCooldownFrames < 0)
			settings.mlIncreaseCooldownFrames = 0;
		// A single loading or lifecycle-sized frame must remain an outlier.
		if(settings.mlSevereDecreaseFrames < 2)
			settings.mlSevereDecreaseFrames = 2;
		return settings;
	}

	struct cDeferredDynamicResolutionState
	{
		explicit cDeferredDynamicResolutionState(float afInitialScale = 1.0f)
			: mfCurrentScale(ClampDeferredRenderScale(afInitialScale, 1.0f)),
			  mfFilteredFrameSeconds(0.0f), mlAboveBudgetFrames(0),
			  mlBelowBudgetFrames(0), mlCooldownFrames(0), mlSevereFrameStreak(0),
			  mbHasFilteredSample(false)
		{
		}

		void ResetObservations()
		{
			mfFilteredFrameSeconds = 0.0f;
			mlAboveBudgetFrames = 0;
			mlBelowBudgetFrames = 0;
			mlSevereFrameStreak = 0;
			mbHasFilteredSample = false;
		}

		float mfCurrentScale;
		float mfFilteredFrameSeconds;
		int mlAboveBudgetFrames;
		int mlBelowBudgetFrames;
		int mlCooldownFrames;
		int mlSevereFrameStreak;
		bool mbHasFilteredSample;
	};

	struct cDeferredDynamicResolutionDecision
	{
		cDeferredDynamicResolutionDecision()
			: mbScaleChangeRequested(false), mfRequestedScale(1.0f)
		{
		}

		bool mbScaleChangeRequested;
		float mfRequestedScale;
	};

	inline cDeferredDynamicResolutionDecision
	UpdateDeferredDynamicResolution(
		cDeferredDynamicResolutionState& aState,
		const cDeferredDynamicResolutionSettings& aRawSettings,
		float afFrameSeconds)
	{
		cDeferredDynamicResolutionDecision decision;
		const cDeferredDynamicResolutionSettings settings =
			NormalizeDeferredDynamicResolutionSettings(aRawSettings);
		decision.mfRequestedScale = aState.mfCurrentScale;

		if(!settings.mbEnabled) return decision;

		if(!std::isfinite(afFrameSeconds) || afFrameSeconds <= 0.0f)
		{
			aState.ResetObservations();
			return decision;
		}

		// Ignore one lifecycle/loading-sized outlier, but treat consecutive severe
		// frames as real sustained load. This path intentionally bypasses the normal
		// cooldown: the caller already ignores two complete frames after applying a
		// scale change, while a 0.8-second renderer would otherwise take over a minute
		// to escape a normal 90-frame cooldown.
		if(afFrameSeconds > settings.mfSevereFrameSeconds)
		{
			aState.mfFilteredFrameSeconds = 0.0f;
			aState.mlAboveBudgetFrames = 0;
			aState.mlBelowBudgetFrames = 0;
			aState.mbHasFilteredSample = false;
			if(aState.mlSevereFrameStreak < settings.mlSevereDecreaseFrames)
				++aState.mlSevereFrameStreak;
			if(aState.mlSevereFrameStreak < settings.mlSevereDecreaseFrames)
				return decision;

			aState.mlSevereFrameStreak = 0;
			float fRequestedScale = aState.mfCurrentScale -
				settings.mfSevereDecreaseStep;
			if(fRequestedScale < settings.mfMinimumScale)
				fRequestedScale = settings.mfMinimumScale;
			if(std::fabs(fRequestedScale - aState.mfCurrentScale) <= 0.0001f)
				return decision;

			aState.mfCurrentScale = fRequestedScale;
			aState.mlCooldownFrames = 0;
			decision.mbScaleChangeRequested = true;
			decision.mfRequestedScale = fRequestedScale;
			return decision;
		}

		// A regular cadence sample breaks a severe-frame sequence.
		aState.mlSevereFrameStreak = 0;

		const float fFilterAlpha = 0.1f;
		if(!aState.mbHasFilteredSample)
		{
			aState.mfFilteredFrameSeconds = afFrameSeconds;
			aState.mbHasFilteredSample = true;
		}
		else
		{
			aState.mfFilteredFrameSeconds +=
				(afFrameSeconds - aState.mfFilteredFrameSeconds) * fFilterAlpha;
		}

		if(aState.mlCooldownFrames > 0)
		{
			--aState.mlCooldownFrames;
			aState.mlAboveBudgetFrames = 0;
			aState.mlBelowBudgetFrames = 0;
			return decision;
		}

		const float fTargetSeconds = 1.0f /
			settings.mfTargetFramesPerSecond;
		const float fDecreaseThreshold = fTargetSeconds * 1.10f;
		const float fIncreaseThreshold = fTargetSeconds * 1.02f;

		if(aState.mfFilteredFrameSeconds > fDecreaseThreshold)
		{
			++aState.mlAboveBudgetFrames;
			aState.mlBelowBudgetFrames = 0;
		}
		else if(aState.mfFilteredFrameSeconds < fIncreaseThreshold)
		{
			++aState.mlBelowBudgetFrames;
			aState.mlAboveBudgetFrames = 0;
		}
		else
		{
			aState.mlAboveBudgetFrames = 0;
			aState.mlBelowBudgetFrames = 0;
		}

		float fRequestedScale = aState.mfCurrentScale;
		int lCooldownFrames = 0;
		if(aState.mlAboveBudgetFrames >= settings.mlDecreaseFrames)
		{
			fRequestedScale -= settings.mfDecreaseStep;
			if(fRequestedScale < settings.mfMinimumScale)
				fRequestedScale = settings.mfMinimumScale;
			lCooldownFrames = settings.mlDecreaseCooldownFrames;
		}
		else if(aState.mlBelowBudgetFrames >= settings.mlIncreaseFrames)
		{
			fRequestedScale += settings.mfIncreaseStep;
			if(fRequestedScale > settings.mfMaximumScale)
				fRequestedScale = settings.mfMaximumScale;
			lCooldownFrames = settings.mlIncreaseCooldownFrames;
		}

		if(std::fabs(fRequestedScale - aState.mfCurrentScale) <= 0.0001f)
		{
			// A controller held at either configured limit must not let its
			// sustained-frame counter grow without bound.
			if(aState.mlAboveBudgetFrames >= settings.mlDecreaseFrames ||
				aState.mlBelowBudgetFrames >= settings.mlIncreaseFrames)
			{
				aState.mlAboveBudgetFrames = 0;
				aState.mlBelowBudgetFrames = 0;
			}
			return decision;
		}

		aState.mfCurrentScale = fRequestedScale;
		aState.mlAboveBudgetFrames = 0;
		aState.mlBelowBudgetFrames = 0;
		aState.mlCooldownFrames = lCooldownFrames;
		decision.mbScaleChangeRequested = true;
		decision.mfRequestedScale = fRequestedScale;
		return decision;
	}

}

#endif // HPL_DEFERRED_DYNAMIC_RESOLUTION_POLICY_H
