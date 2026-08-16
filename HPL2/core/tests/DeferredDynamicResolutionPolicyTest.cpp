/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "graphics/DeferredDynamicResolutionPolicy.h"

#include <cmath>
#include <iostream>
#include <limits>

namespace
{
	bool Expect(bool abCondition, const char* apMessage)
	{
		if(abCondition) return true;
		std::cerr << apMessage << '\n';
		return false;
	}

	bool NearlyEqual(float afA, float afB)
	{
		return std::fabs(afA - afB) <= 0.0001f;
	}
}

int main()
{
	using namespace hpl;

	cDeferredDynamicResolutionSettings invalidSettings;
	invalidSettings.mfTargetFramesPerSecond =
		std::numeric_limits<float>::quiet_NaN();
	invalidSettings.mfMinimumScale = 0.9f;
	invalidSettings.mfMaximumScale = 0.6f;
	invalidSettings.mfSevereFrameSeconds =
		std::numeric_limits<float>::quiet_NaN();
	invalidSettings.mfSevereDecreaseStep = -1.0f;
	invalidSettings.mlSevereDecreaseFrames = 1;
	const cDeferredDynamicResolutionSettings normalized =
		NormalizeDeferredDynamicResolutionSettings(invalidSettings);
	if(!Expect(normalized.mfTargetFramesPerSecond == 60.0f,
		"invalid target rate must use 60 FPS")) return 1;
	if(!Expect(normalized.mfMinimumScale == 0.6f &&
		normalized.mfMaximumScale == 0.9f,
		"reversed scale limits must be ordered")) return 1;
	if(!Expect(NearlyEqual(normalized.mfSevereFrameSeconds, 0.25f) &&
		NearlyEqual(normalized.mfSevereDecreaseStep, 0.10f) &&
		normalized.mlSevereDecreaseFrames == 2,
		"invalid severe-frame settings must use safe defaults")) return 1;

	const cVector2l vOddMinimum = CalculateDeferredRenderSize(
		cVector2l(3121, 1441), normalized.mfMinimumScale);
	const cVector2l vOddMaximum = CalculateDeferredRenderSize(
		cVector2l(3121, 1441), normalized.mfMaximumScale);
	if(!Expect(vOddMinimum.x > 0 && vOddMinimum.y > 0 &&
		vOddMinimum.x <= vOddMaximum.x &&
		vOddMinimum.y <= vOddMaximum.y &&
		vOddMaximum.x <= 3121 && vOddMaximum.y <= 1441,
		"odd drawable extents must stay positive and inside max allocation"))
		return 1;

	cDeferredDynamicResolutionSettings settings;
	cDeferredDynamicResolutionState state(0.75f);
	cDeferredDynamicResolutionDecision decision;
	for(int i = 0; i < settings.mlDecreaseFrames - 1; ++i)
	{
		decision = UpdateDeferredDynamicResolution(state, settings, 1.0f / 40.0f);
		if(!Expect(!decision.mbScaleChangeRequested,
			"a short slowdown must not lower resolution")) return 1;
	}
	decision = UpdateDeferredDynamicResolution(state, settings, 1.0f / 40.0f);
	if(!Expect(decision.mbScaleChangeRequested &&
		NearlyEqual(decision.mfRequestedScale, 0.70f),
		"a sustained miss must lower scale by one conservative step")) return 1;

	for(int i = 0; i < settings.mlDecreaseCooldownFrames; ++i)
	{
		decision = UpdateDeferredDynamicResolution(state, settings, 1.0f / 30.0f);
		if(!Expect(!decision.mbScaleChangeRequested,
			"the cooldown must suppress repeated scale changes")) return 1;
	}

	state.mlCooldownFrames = 0;
	state.ResetObservations();
	for(int i = 0; i < settings.mlIncreaseFrames - 1; ++i)
	{
		decision = UpdateDeferredDynamicResolution(state, settings, 1.0f / 60.0f);
		if(!Expect(!decision.mbScaleChangeRequested,
			"recovery must be deliberately slow")) return 1;
	}
	decision = UpdateDeferredDynamicResolution(state, settings, 1.0f / 60.0f);
	if(!Expect(decision.mbScaleChangeRequested &&
		NearlyEqual(decision.mfRequestedScale, 0.725f),
		"stable target cadence must recover by a smaller step")) return 1;

	cDeferredDynamicResolutionState boundaryState(0.75f);
	for(int i = 0; i < 4000; ++i)
		UpdateDeferredDynamicResolution(boundaryState, settings, 1.0f / 20.0f);
	if(!Expect(NearlyEqual(boundaryState.mfCurrentScale,
		settings.mfMinimumScale),
		"sustained load must stop exactly at the configured minimum")) return 1;
	for(int i = 0; i < 20000; ++i)
		UpdateDeferredDynamicResolution(boundaryState, settings,
			1.0f / 120.0f);
	if(!Expect(NearlyEqual(boundaryState.mfCurrentScale,
		settings.mfMaximumScale),
		"sustained recovery must stop exactly at the configured maximum")) return 1;

	cDeferredDynamicResolutionState severeState(0.75f);
	decision = UpdateDeferredDynamicResolution(severeState, settings, 0.8f);
	if(!Expect(!decision.mbScaleChangeRequested &&
		severeState.mlSevereFrameStreak == 1,
		"one severe lifecycle-sized frame must only arm the controller")) return 1;
	decision = UpdateDeferredDynamicResolution(severeState, settings, 1.0f / 60.0f);
	if(!Expect(!decision.mbScaleChangeRequested &&
		severeState.mlSevereFrameStreak == 0 &&
		NearlyEqual(severeState.mfCurrentScale, 0.75f),
		"one severe outlier followed by normal cadence must be ignored")) return 1;

	for(int i = 0; i < 6; ++i)
	{
		decision = UpdateDeferredDynamicResolution(severeState, settings, 0.8f);
		if((i % 2) == 0)
		{
			if(!Expect(!decision.mbScaleChangeRequested,
				"the first severe frame in each pair must be ignored")) return 1;
		}
	}
	if(!Expect(NearlyEqual(severeState.mfCurrentScale,
		settings.mfMinimumScale),
		"repeated severe frames must rapidly reach the configured minimum"))
		return 1;
	decision = UpdateDeferredDynamicResolution(severeState, settings, 0.8f);
	decision = UpdateDeferredDynamicResolution(severeState, settings, 0.8f);
	if(!Expect(!decision.mbScaleChangeRequested &&
		severeState.mlSevereFrameStreak == 0 &&
		NearlyEqual(severeState.mfCurrentScale, settings.mfMinimumScale),
		"severe frames at the minimum must not underflow or grow counters"))
		return 1;

	cDeferredDynamicResolutionState interruptedSevereState(0.75f);
	UpdateDeferredDynamicResolution(interruptedSevereState, settings, 0.8f);
	UpdateDeferredDynamicResolution(interruptedSevereState, settings, 0.1f);
	decision = UpdateDeferredDynamicResolution(
		interruptedSevereState, settings, 0.8f);
	if(!Expect(!decision.mbScaleChangeRequested &&
		interruptedSevereState.mlSevereFrameStreak == 1,
		"a regular frame must break a severe-frame sequence")) return 1;

	cDeferredDynamicResolutionState invalidSevereState(0.75f);
	UpdateDeferredDynamicResolution(invalidSevereState, settings, 0.8f);
	UpdateDeferredDynamicResolution(invalidSevereState, settings,
		std::numeric_limits<float>::quiet_NaN());
	decision = UpdateDeferredDynamicResolution(invalidSevereState, settings, 0.8f);
	if(!Expect(!decision.mbScaleChangeRequested &&
		invalidSevereState.mlSevereFrameStreak == 1,
		"invalid cadence must reset a pending severe-frame sequence")) return 1;
	UpdateDeferredDynamicResolution(invalidSevereState, settings, 0.0f);
	UpdateDeferredDynamicResolution(invalidSevereState, settings, -1.0f);
	if(!Expect(invalidSevereState.mlSevereFrameStreak == 0,
		"non-positive cadence must clear severe-frame history")) return 1;

	cDeferredDynamicResolutionState severeCooldownState(0.75f);
	severeCooldownState.mlCooldownFrames = 90;
	UpdateDeferredDynamicResolution(severeCooldownState, settings, 0.8f);
	decision = UpdateDeferredDynamicResolution(severeCooldownState, settings, 0.8f);
	if(!Expect(decision.mbScaleChangeRequested &&
		NearlyEqual(decision.mfRequestedScale, 0.65f) &&
		severeCooldownState.mlCooldownFrames == 0,
		"repeated severe frames must bypass the normal cooldown")) return 1;

	cDeferredDynamicResolutionState thresholdState(0.75f);
	for(int i = 0; i < settings.mlDecreaseFrames; ++i)
		decision = UpdateDeferredDynamicResolution(
			thresholdState, settings, 0.25f);
	if(!Expect(decision.mbScaleChangeRequested &&
		NearlyEqual(decision.mfRequestedScale, 0.70f),
		"the severe threshold itself must remain a regular cadence sample"))
		return 1;

	cDeferredDynamicResolutionState resetSevereState(0.75f);
	UpdateDeferredDynamicResolution(resetSevereState, settings, 0.8f);
	resetSevereState.ResetObservations();
	if(!Expect(resetSevereState.mlSevereFrameStreak == 0,
		"ResetObservations must clear severe-frame history")) return 1;

	state.mlCooldownFrames = 0;
	state.ResetObservations();
	for(int i = 0; i < settings.mlDecreaseFrames - 1; ++i)
		UpdateDeferredDynamicResolution(state, settings, 1.0f / 40.0f);
	decision = UpdateDeferredDynamicResolution(state, settings, 1.0f);
	if(!Expect(!decision.mbScaleChangeRequested &&
		!state.mbHasFilteredSample,
		"lifecycle-sized stalls must be rejected and clear pending history"))
		return 1;
	for(int i = 0; i < settings.mlDecreaseFrames - 1; ++i)
	{
		decision = UpdateDeferredDynamicResolution(state, settings,
			1.0f / 40.0f);
		if(!Expect(!decision.mbScaleChangeRequested,
			"a rejected lifecycle stall must restart the sustained-load window"))
			return 1;
	}

	settings.mbEnabled = false;
	for(int i = 0; i < 100; ++i)
		decision = UpdateDeferredDynamicResolution(state, settings, 1.0f / 20.0f);
	if(!Expect(!decision.mbScaleChangeRequested &&
		NearlyEqual(state.mfCurrentScale, 0.725f),
		"disabled dynamic resolution must preserve the current scale")) return 1;

	std::cout << "Deferred dynamic-resolution policy tests passed\n";
	return 0;
}
