/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "graphics/VitaSelectiveLodPolicy.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace
{
	int gFailures = 0;
	const float kVitaTestFov = 1.221730476f; /* 70 degrees. */

	void Check(bool abCondition, const char *apMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << apMessage << '\n';
		++gFailures;
	}

	bool Nearly(float afA, float afB, float afTolerance)
	{
		return std::fabs(afA - afB) <= afTolerance;
	}

	float DepthForProjectedPixels(float afRadius, float afPixels)
	{
		return afRadius + afRadius * 435.0f /
			(afPixels * static_cast<float>(std::tan(kVitaTestFov * 0.5f)));
	}

	hpl::cVitaSelectiveLodInput MakeInput(hpl::eVitaSelectiveLodKind aKind,
		float afRadius, float afProjectedPixels, bool abWasDrawn)
	{
		hpl::cVitaSelectiveLodInput input;
		input.mKind = aKind;
		input.mfBoundingRadius = afRadius;
		input.mfPositiveViewDepth =
			DepthForProjectedPixels(afRadius, afProjectedPixels);
		input.mfVerticalFovRadians = kVitaTestFov;
		input.mlViewportHeight = 435;
		input.mbWasDrawnLastFrame = abWasDrawn;
		return input;
	}

	void TestConservativeDefaults()
	{
		const hpl::cVitaSelectiveLodSettings settings;
		Check(settings.mfDecalCullPixels == 1.0f &&
			settings.mfDecalFullOpacityPixels == 4.0f &&
			settings.mfDecalHysteresisPixels == 0.75f &&
			settings.mfLargeDecalRadius == 1.5f &&
			settings.mfParticleCullPixels == 1.5f &&
			settings.mfParticleFullOpacityPixels == 6.0f &&
			settings.mfParticleHysteresisPixels == 1.0f &&
			settings.mlSparseAlphaPointMaxParticles == 6 &&
			settings.mfSparseAlphaPointMinHalfExtent == 1.0f &&
			settings.mfSparseAlphaPointCoverage == 0.5f,
			"the diagnostics experiment keeps its reviewed conservative thresholds");
	}

	void TestSparseAtmosphericParticleCoverage()
	{
		using namespace hpl;
		cVitaSparseParticleCoverageInput input;
		input.mbDynamicPoint = true;
		input.mbAlphaBlend = true;
		input.mlMaximumParticles = 6;
		input.mfMaximumHalfExtent = 3.0f;
		Check(VitaSelectiveLodSparseParticleCoverage(input) == 0.5f,
			"large sparse alpha point fog receives diagnostics-only dither coverage");

		input.mbDynamicPoint = false;
		Check(VitaSelectiveLodSparseParticleCoverage(input) == 1.0f,
			"axis water ripples retain full coverage");
		input.mbDynamicPoint = true;
		input.mbAlphaBlend = false;
		Check(VitaSelectiveLodSparseParticleCoverage(input) == 1.0f,
			"non-alpha fire and additive effects retain full coverage");
		input.mbAlphaBlend = true;
		input.mlMaximumParticles = 20;
		Check(VitaSelectiveLodSparseParticleCoverage(input) == 1.0f,
			"dense splash point emitters retain full coverage");
		input.mlMaximumParticles = 4;
		input.mfMaximumHalfExtent = 0.9f;
		Check(VitaSelectiveLodSparseParticleCoverage(input) == 1.0f,
			"small point effects retain full coverage");
		input.mfMaximumHalfExtent = 2.0f;
		input.mlMaximumParticles = 0;
		Check(VitaSelectiveLodSparseParticleCoverage(input) == 1.0f,
			"unknown particle capacity fails open");
		input.mlMaximumParticles = 4;
		input.mfMaximumHalfExtent =
			std::numeric_limits<float>::quiet_NaN();
		Check(VitaSelectiveLodSparseParticleCoverage(input) == 1.0f,
			"invalid particle bounds fail open");
	}

	void TestConservativeProjection()
	{
		using namespace hpl;
		const float projected = VitaSelectiveLodProjectedDiameterPixels(
			0.5f, 10.0f, kVitaTestFov, 435);
		Check(projected > 32.0f && projected < 33.0f,
			"projection uses radius, FOV, internal height, and nearest sphere depth");
		Check(VitaSelectiveLodProjectedDiameterPixels(2.0f, 1.0f,
			kVitaTestFov, 435) == 870.0f,
			"a sphere crossing the camera fails open as larger than the viewport");
		Check(VitaSelectiveLodProjectedDiameterPixels(0.0f, 10.0f,
			kVitaTestFov, 435) < 0.0f &&
			VitaSelectiveLodProjectedDiameterPixels(1.0f, 10.0f,
				0.0f, 435) < 0.0f &&
			VitaSelectiveLodProjectedDiameterPixels(1.0f, 10.0f,
				kVitaTestFov, 0) < 0.0f,
			"unknown bounds, projection, or viewport never become false culls");
	}

	void TestFadeAndHysteresis()
	{
		using namespace hpl;
		cVitaSelectiveLodSettings settings;
		cVitaSelectiveLodInput input = MakeInput(
			eVitaSelectiveLodKind_Decal, 0.1f, 2.5f, true);
		cVitaSelectiveLodDecision decision =
			VitaSelectiveLodEvaluate(input, settings);
		Check(decision.mbDraw && decision.mbUseFallbackOpacity &&
			decision.mfOpacityMultiplier > 0.0f &&
			decision.mfOpacityMultiplier < 1.0f,
			"a tiny decal fades smoothly through its projected-size transition");
		Check(Nearly(decision.mfProjectedDiameterPixels, 2.5f, 0.001f),
			"evaluation reports the projected diameter used by the decision");

		input = MakeInput(eVitaSelectiveLodKind_Decal, 0.1f, 1.5f, true);
		decision = VitaSelectiveLodEvaluate(input, settings);
		Check(decision.mbDraw,
			"a previously drawn decal remains visible above the base cutoff");
		input.mbWasDrawnLastFrame = false;
		decision = VitaSelectiveLodEvaluate(input, settings);
		Check(!decision.mbDraw && decision.mfOpacityMultiplier == 0.0f,
			"a culled decal must clear a hysteresis band before reappearing");

		input = MakeInput(eVitaSelectiveLodKind_Decal, 0.1f, 4.1f, false);
		decision = VitaSelectiveLodEvaluate(input, settings);
		Check(decision.mbDraw && decision.mfOpacityMultiplier == 1.0f,
			"a clearly visible decal bypasses both fade and hysteresis");
	}

	void TestDecalExemptions()
	{
		using namespace hpl;
		cVitaSelectiveLodSettings settings;
		cVitaSelectiveLodInput large = MakeInput(
			eVitaSelectiveLodKind_Decal, 2.0f, 0.1f, false);
		cVitaSelectiveLodDecision decision =
			VitaSelectiveLodEvaluate(large, settings);
		Check(decision.mbDraw && decision.mbLargeDecalExempt &&
			!decision.mbUseFallbackOpacity &&
			decision.mfOpacityMultiplier == 1.0f,
			"large authored decals are exempt even at a tiny projected size");

		cVitaSelectiveLodInput small = MakeInput(
			eVitaSelectiveLodKind_Decal, 0.25f, 0.5f, true);
		decision = VitaSelectiveLodEvaluate(small, settings);
		Check(!decision.mbDraw && !decision.mbLargeDecalExempt,
			"small sub-pixel decals remain eligible for conservative rejection");
	}

	void TestParticleAuthorship()
	{
		using namespace hpl;
		cVitaSelectiveLodSettings settings;
		cVitaSelectiveLodInput particle = MakeInput(
			eVitaSelectiveLodKind_Particle, 0.2f, 0.5f, true);
		particle.mbHasAuthoredDistanceFade = true;
		cVitaSelectiveLodDecision decision =
			VitaSelectiveLodEvaluate(particle, settings);
		Check(decision.mbDraw && !decision.mbUseFallbackOpacity &&
			decision.mfOpacityMultiplier == 1.0f,
			"an authored particle fade is never compounded or replaced");

		particle.mbHasAuthoredDistanceFade = false;
		decision = VitaSelectiveLodEvaluate(particle, settings);
		Check(!decision.mbDraw && decision.mbUseFallbackOpacity,
			"only a particle without an authored fade receives the fallback policy");
		particle = MakeInput(eVitaSelectiveLodKind_Particle, 0.2f, 3.0f, true);
		decision = VitaSelectiveLodEvaluate(particle, settings);
		Check(decision.mbDraw && decision.mfOpacityMultiplier > 0.0f &&
			decision.mfOpacityMultiplier < 1.0f,
			"unauthored torch-like particles fade instead of popping");
	}

	void TestGameplayPreservationAndFailureMode()
	{
		using namespace hpl;
		cVitaSelectiveLodSettings settings;
		cVitaSelectiveLodInput object = MakeInput(
			eVitaSelectiveLodKind_Decal, 0.1f, 0.1f, false);
		object.mbHasPhysics = true;
		cVitaSelectiveLodDecision decision =
			VitaSelectiveLodEvaluate(object, settings);
		Check(decision.mbDraw && !decision.mbUseFallbackOpacity,
			"physics-bearing presentation is preserved regardless of distance");
		object.mbHasPhysics = false;
		object.mbIsInteractable = true;
		decision = VitaSelectiveLodEvaluate(object, settings);
		Check(decision.mbDraw && !decision.mbUseFallbackOpacity,
			"interactable presentation is preserved regardless of distance");

		object.mbIsInteractable = false;
		object.mKind = eVitaSelectiveLodKind_Preserve;
		decision = VitaSelectiveLodEvaluate(object, settings);
		Check(decision.mbDraw && !decision.mbUseFallbackOpacity,
			"unclassified renderables retain their original presentation");

		object.mKind = eVitaSelectiveLodKind_Decal;
		settings.mfDecalFullOpacityPixels = settings.mfDecalCullPixels;
		decision = VitaSelectiveLodEvaluate(object, settings);
		Check(decision.mbDraw && !decision.mbUseFallbackOpacity,
			"invalid tuning fails open instead of erasing content");
	}

	void TestLifetimeSafeHistory()
	{
		using namespace hpl;
		cVitaSelectiveLodHistory history;
		Check(!VitaSelectiveLodHistoryWasDrawnLastFrame(history, 17u, 10),
			"empty history never claims that a renderable was drawn");
		VitaSelectiveLodCommitHistory(history, 17u, 10, true);
		Check(VitaSelectiveLodHistoryWasDrawnLastFrame(history, 17u, 10) &&
			VitaSelectiveLodHistoryWasDrawnLastFrame(history, 17u, 11),
			"one lifetime retains a stable same-frame and previous-frame decision");
		Check(!VitaSelectiveLodHistoryWasDrawnLastFrame(history, 18u, 11),
			"an allocator-reused address cannot inherit another lifetime's state");
		Check(!VitaSelectiveLodHistoryWasDrawnLastFrame(history, 17u, 12),
			"history older than the preceding frame does not bypass hysteresis");
		Check(!VitaSelectiveLodHistoryExpired(history, 129, 120) &&
			VitaSelectiveLodHistoryExpired(history, 130, 120),
			"untouched history expires at the bounded cache age");
		Check(VitaSelectiveLodHistoryExpired(history, 9, 120),
			"a rewound render timeline expires future history");
		VitaSelectiveLodCommitHistory(history, 17u, 11, false);
		Check(!VitaSelectiveLodHistoryWasDrawnLastFrame(history, 17u, 12),
			"a committed culled state remains culled through hysteresis");
	}
}

int main()
{
	TestConservativeDefaults();
	TestSparseAtmosphericParticleCoverage();
	TestConservativeProjection();
	TestFadeAndHysteresis();
	TestDecalExemptions();
	TestParticleAuthorship();
	TestGameplayPreservationAndFailureMode();
	TestLifetimeSafeHistory();

	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita selective LOD policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita selective LOD policy tests passed\n";
	return EXIT_SUCCESS;
}
