/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_SELECTIVE_LOD_POLICY_H
#define HPL_VITA_SELECTIVE_LOD_POLICY_H

#include <cmath>

namespace hpl
{
	/*
	 * This policy deliberately describes presentation only. A caller must not
	 * use its result to stop entity, script, light, or physics updates.
	 */
	enum eVitaSelectiveLodKind
	{
		eVitaSelectiveLodKind_Preserve = 0,
		eVitaSelectiveLodKind_Decal,
		eVitaSelectiveLodKind_Particle
	};

	struct cVitaSelectiveLodSettings
	{
		cVitaSelectiveLodSettings()
			: mfDecalCullPixels(1.0f), mfDecalFullOpacityPixels(4.0f),
			  mfDecalHysteresisPixels(0.75f),
			  mfLargeDecalRadius(1.5f),
			  mfParticleCullPixels(1.5f),
			  mfParticleFullOpacityPixels(6.0f),
			  mfParticleHysteresisPixels(1.0f),
			  mlSparseAlphaPointMaxParticles(6),
			  mfSparseAlphaPointMinHalfExtent(1.0f),
			  mfSparseAlphaPointCoverage(0.5f)
		{
		}

		float mfDecalCullPixels;
		float mfDecalFullOpacityPixels;
		float mfDecalHysteresisPixels;
		float mfLargeDecalRadius;
		float mfParticleCullPixels;
		float mfParticleFullOpacityPixels;
		float mfParticleHysteresisPixels;
		unsigned int mlSparseAlphaPointMaxParticles;
		float mfSparseAlphaPointMinHalfExtent;
		float mfSparseAlphaPointCoverage;
	};

	/*
	 * A separate diagnostics-only overdraw experiment for atmospheric emitters.
	 * It deliberately uses emitter presentation metadata rather than resource
	 * names: large, sparse alpha point quads describe area fog, while water
	 * ripples are axis emitters and splash/fire point emitters use denser pools.
	 */
	struct cVitaSparseParticleCoverageInput
	{
		cVitaSparseParticleCoverageInput()
			: mbDynamicPoint(false), mbAlphaBlend(false),
			  mlMaximumParticles(0), mfMaximumHalfExtent(0.0f)
		{
		}

		bool mbDynamicPoint;
		bool mbAlphaBlend;
		unsigned int mlMaximumParticles;
		float mfMaximumHalfExtent;
	};

	struct cVitaSelectiveLodInput
	{
		cVitaSelectiveLodInput()
			: mKind(eVitaSelectiveLodKind_Preserve), mfBoundingRadius(0.0f),
			  mfPositiveViewDepth(0.0f), mfVerticalFovRadians(0.0f),
			  mlViewportHeight(0), mbWasDrawnLastFrame(true),
			  mbHasAuthoredDistanceFade(false), mbHasPhysics(false),
			  mbIsInteractable(false)
		{
		}

		eVitaSelectiveLodKind mKind;
		float mfBoundingRadius;
		/* Positive camera-space depth of the bounding-sphere centre. */
		float mfPositiveViewDepth;
		float mfVerticalFovRadians;
		int mlViewportHeight;
		bool mbWasDrawnLastFrame;
		bool mbHasAuthoredDistanceFade;
		bool mbHasPhysics;
		bool mbIsInteractable;
	};

	struct cVitaSelectiveLodDecision
	{
		cVitaSelectiveLodDecision()
			: mbDraw(true), mbUseFallbackOpacity(false),
			  mbLargeDecalExempt(false), mfOpacityMultiplier(1.0f),
			  mfProjectedDiameterPixels(-1.0f)
		{
		}

		bool mbDraw;
		bool mbUseFallbackOpacity;
		bool mbLargeDecalExempt;
		float mfOpacityMultiplier;
		/* Negative means that projection data was invalid and culling failed open. */
		float mfProjectedDiameterPixels;
	};

	/*
	 * Renderer-owned history is paired with the Vita renderable lifetime ID.
	 * The pointer that indexes a renderer cache is deliberately not sufficient:
	 * scene allocators may reuse an address after a map transition.
	 */
	struct cVitaSelectiveLodHistory
	{
		cVitaSelectiveLodHistory()
			: mlLifetimeId(0), mlLastTouchedFrame(-1), mbWasDrawn(false)
		{
		}

		unsigned int mlLifetimeId;
		int mlLastTouchedFrame;
		bool mbWasDrawn;
	};

	inline bool VitaSelectiveLodHistoryWasDrawnLastFrame(
		const cVitaSelectiveLodHistory& aHistory, unsigned int alLifetimeId,
		int alRenderFrame)
	{
		if(alLifetimeId == 0 || aHistory.mlLifetimeId != alLifetimeId ||
			alRenderFrame < 0 || aHistory.mlLastTouchedFrame < 0)
			return false;
		// A renderable can be encountered twice in one engine frame by a diagnostic
		// or auxiliary view. Keep the first decision stable for that frame.
		return aHistory.mbWasDrawn &&
			(aHistory.mlLastTouchedFrame == alRenderFrame ||
				(alRenderFrame > 0 &&
					aHistory.mlLastTouchedFrame == alRenderFrame - 1));
	}

	inline void VitaSelectiveLodCommitHistory(cVitaSelectiveLodHistory& aHistory,
		unsigned int alLifetimeId, int alRenderFrame, bool abWasDrawn)
	{
		aHistory.mlLifetimeId = alLifetimeId;
		aHistory.mlLastTouchedFrame = alRenderFrame;
		aHistory.mbWasDrawn = abWasDrawn;
	}

	inline bool VitaSelectiveLodHistoryExpired(
		const cVitaSelectiveLodHistory& aHistory, int alRenderFrame,
		int alMaximumUntouchedFrames)
	{
		if(alRenderFrame < 0 || alMaximumUntouchedFrames <= 0 ||
			aHistory.mlLastTouchedFrame < 0)
			return true;
		// A rewound renderer timeline must not inherit visibility from its future.
		if(aHistory.mlLastTouchedFrame > alRenderFrame) return true;
		return alRenderFrame - aHistory.mlLastTouchedFrame >=
			alMaximumUntouchedFrames;
	}

	inline bool VitaSelectiveLodFinite(float afValue)
	{
		return afValue == afValue &&
			afValue > -3.402823466e+38F && afValue < 3.402823466e+38F;
	}

	/*
	 * Projects a bounding sphere into internal-render-target pixels. Using the
	 * sphere's nearest possible depth instead of its centre depth intentionally
	 * overestimates its footprint. That makes this a safe rejection metric near
	 * the camera and near the edges of a bound.
	 */
	inline float VitaSelectiveLodProjectedDiameterPixels(float afRadius,
		float afPositiveViewDepth, float afVerticalFovRadians,
		int alViewportHeight)
	{
		if(!VitaSelectiveLodFinite(afRadius) || afRadius <= 0.0f ||
			!VitaSelectiveLodFinite(afPositiveViewDepth) ||
			afPositiveViewDepth <= 0.0f ||
			!VitaSelectiveLodFinite(afVerticalFovRadians) ||
			afVerticalFovRadians <= 0.0f ||
			afVerticalFovRadians >= 3.141592654f || alViewportHeight <= 0)
			return -1.0f;

		const float fNearestDepth = afPositiveViewDepth - afRadius;
		if(fNearestDepth <= 0.0f)
			return static_cast<float>(alViewportHeight) * 2.0f;
		const float fTanHalfFov =
			static_cast<float>(std::tan(afVerticalFovRadians * 0.5f));
		if(!VitaSelectiveLodFinite(fTanHalfFov) || fTanHalfFov <= 0.0f)
			return -1.0f;

		const float fPixels = afRadius * static_cast<float>(alViewportHeight) /
			(fNearestDepth * fTanHalfFov);
		return VitaSelectiveLodFinite(fPixels) && fPixels >= 0.0f
			? fPixels : -1.0f;
	}

	inline float VitaSelectiveLodSmoothStep(float afStart, float afEnd,
		float afValue)
	{
		if(afValue <= afStart) return 0.0f;
		if(afValue >= afEnd) return 1.0f;
		const float fPosition = (afValue - afStart) / (afEnd - afStart);
		return fPosition * fPosition * (3.0f - 2.0f * fPosition);
	}

	inline bool VitaSelectiveLodThresholdsValid(float afCullPixels,
		float afFullOpacityPixels, float afHysteresisPixels)
	{
		return VitaSelectiveLodFinite(afCullPixels) && afCullPixels >= 0.0f &&
			VitaSelectiveLodFinite(afFullOpacityPixels) &&
			afFullOpacityPixels > afCullPixels &&
			VitaSelectiveLodFinite(afHysteresisPixels) &&
			afHysteresisPixels >= 0.0f;
	}

	inline float VitaSelectiveLodSparseParticleCoverage(
		const cVitaSparseParticleCoverageInput& aInput,
		const cVitaSelectiveLodSettings& aSettings =
			cVitaSelectiveLodSettings())
	{
		if(!aInput.mbDynamicPoint || !aInput.mbAlphaBlend ||
			aInput.mlMaximumParticles == 0 ||
			aInput.mlMaximumParticles >
				aSettings.mlSparseAlphaPointMaxParticles ||
			!VitaSelectiveLodFinite(aInput.mfMaximumHalfExtent) ||
			!VitaSelectiveLodFinite(
				aSettings.mfSparseAlphaPointMinHalfExtent) ||
			aSettings.mfSparseAlphaPointMinHalfExtent <= 0.0f ||
			aInput.mfMaximumHalfExtent <
				aSettings.mfSparseAlphaPointMinHalfExtent ||
			!VitaSelectiveLodFinite(aSettings.mfSparseAlphaPointCoverage) ||
			aSettings.mfSparseAlphaPointCoverage <= 0.0f ||
			aSettings.mfSparseAlphaPointCoverage >= 1.0f)
		{
			return 1.0f;
		}

		return aSettings.mfSparseAlphaPointCoverage;
	}

	inline cVitaSelectiveLodDecision VitaSelectiveLodEvaluate(
		const cVitaSelectiveLodInput &aInput,
		const cVitaSelectiveLodSettings &aSettings =
			cVitaSelectiveLodSettings())
	{
		cVitaSelectiveLodDecision decision;

		/* Never make a render-distance decision alter gameplay readability. */
		if(aInput.mbHasPhysics || aInput.mbIsInteractable ||
			aInput.mKind == eVitaSelectiveLodKind_Preserve)
			return decision;

		if(aInput.mKind == eVitaSelectiveLodKind_Decal)
		{
			if(VitaSelectiveLodFinite(aSettings.mfLargeDecalRadius) &&
				aSettings.mfLargeDecalRadius > 0.0f &&
				VitaSelectiveLodFinite(aInput.mfBoundingRadius) &&
				aInput.mfBoundingRadius >= aSettings.mfLargeDecalRadius)
			{
				decision.mbLargeDecalExempt = true;
				return decision;
			}
		}
		else if(aInput.mKind == eVitaSelectiveLodKind_Particle)
		{
			/* Authored fades remain the sole authority for those emitters. */
			if(aInput.mbHasAuthoredDistanceFade) return decision;
		}
		else
		{
			return decision;
		}

		float fCullPixels = aSettings.mfDecalCullPixels;
		float fFullOpacityPixels = aSettings.mfDecalFullOpacityPixels;
		float fHysteresisPixels = aSettings.mfDecalHysteresisPixels;
		if(aInput.mKind == eVitaSelectiveLodKind_Particle)
		{
			fCullPixels = aSettings.mfParticleCullPixels;
			fFullOpacityPixels = aSettings.mfParticleFullOpacityPixels;
			fHysteresisPixels = aSettings.mfParticleHysteresisPixels;
		}
		if(!VitaSelectiveLodThresholdsValid(fCullPixels,
			fFullOpacityPixels, fHysteresisPixels))
			return decision;

		decision.mfProjectedDiameterPixels =
			VitaSelectiveLodProjectedDiameterPixels(aInput.mfBoundingRadius,
				aInput.mfPositiveViewDepth, aInput.mfVerticalFovRadians,
				aInput.mlViewportHeight);
		if(decision.mfProjectedDiameterPixels < 0.0f) return decision;

		decision.mbUseFallbackOpacity = true;
		const float fVisibilityThreshold = fCullPixels +
			(aInput.mbWasDrawnLastFrame ? 0.0f : fHysteresisPixels);
		decision.mbDraw =
			decision.mfProjectedDiameterPixels > fVisibilityThreshold;
		decision.mfOpacityMultiplier = decision.mbDraw
			? VitaSelectiveLodSmoothStep(fCullPixels, fFullOpacityPixels,
				decision.mfProjectedDiameterPixels)
			: 0.0f;
		return decision;
	}
}

#endif // HPL_VITA_SELECTIVE_LOD_POLICY_H
