/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxVitaUseRotatePolicy.h"

#include <iostream>

namespace
{
	bool Expect(bool abCondition, const char* apMessage)
	{
		if(abCondition) return true;
		std::cerr << apMessage << '\n';
		return false;
	}

	bool AcquireAndReleaseButton(cLuxVitaUseRotatePolicy& aPolicy)
	{
		aPolicy.ButtonDown();
		aPolicy.ResolveAcquire(true);
		aPolicy.ButtonUp();
		return aPolicy.IsInteractLatched() && aPolicy.IsInteractActive() &&
			!aPolicy.IsRotating();
	}
}

int main()
{
	const bool expectedContinuous[] =
	{
		false, true, true, true, true, true, true
	};
	const bool expectedRotate[] =
	{
		false, true, false, false, false, false, false
	};
	for(int i = eLuxVitaInteractionClass_None;
		i < eLuxVitaInteractionClass_LastEnum; ++i)
	{
		const eLuxVitaInteractionClass interactionClass =
			static_cast<eLuxVitaInteractionClass>(i);
		if(!Expect(LuxVitaInteractionIsContinuous(interactionClass) ==
			expectedContinuous[i],
			"continuous-Use interaction matrix is incorrect")) return 1;
		if(!Expect(LuxVitaInteractionCanRotate(interactionClass) ==
			expectedRotate[i],
			"Rotate eligibility interaction matrix is incorrect")) return 1;

		cLuxVitaUseRotatePolicy matrixPolicy;
		matrixPolicy.ButtonDown();
		matrixPolicy.ResolveAcquire(expectedContinuous[i]);
		matrixPolicy.SetRotateEligibility(expectedRotate[i]);
		matrixPolicy.Update(matrixPolicy.GetRotateHoldSeconds(),
			expectedRotate[i]);
		if(!Expect(matrixPolicy.IsInteractLatched() ==
			expectedContinuous[i],
			"only continuous interactions may latch Use")) return 1;
		if(!Expect(matrixPolicy.IsRotating() == expectedRotate[i],
			"only Grab may enter Rotate after a hold")) return 1;
	}
	if(!Expect(!LuxVitaInteractionIsContinuous(
			eLuxVitaInteractionClass_LastEnum) &&
		!LuxVitaInteractionCanRotate(eLuxVitaInteractionClass_LastEnum),
		"unknown interaction classes must fail closed")) return 1;

	cLuxVitaUseRotatePolicy policy;
	if(!Expect(!policy.IsButtonDown() && !policy.IsAcquirePending() &&
		!policy.IsInteractLatched() && !policy.IsInteractActive() &&
		!policy.IsRotating(), "new R policy must be idle")) return 1;

	policy.ButtonDown();
	if(!Expect(policy.IsButtonDown() && policy.IsAcquirePending() &&
		policy.IsInteractActive(),
		"first R-down must issue an immediate Use acquisition pulse")) return 1;
	policy.ResolveAcquire(false);
	if(!Expect(!policy.IsAcquirePending() && !policy.IsInteractLatched() &&
		!policy.IsInteractActive(),
		"a miss or one-shot interaction must not latch Use")) return 1;
	policy.ButtonUp();
	if(!Expect(!policy.IsButtonDown(), "R-up after a miss must return idle"))
		return 1;

	if(!Expect(AcquireAndReleaseButton(policy),
		"a quick first tap must leave a confirmed grabbed object latched")) return 1;
	policy.ButtonDown();
	if(!Expect(policy.IsReleaseCandidate() && policy.IsInteractActive(),
		"second R-down must defer release until tap-versus-hold is known")) return 1;
	policy.Update(policy.GetRotateHoldSeconds() * 0.5f, true);
	if(!Expect(!policy.IsRotating(),
		"a short second press must remain a release candidate")) return 1;
	policy.ButtonUp();
	if(!Expect(!policy.IsInteractLatched() && !policy.IsInteractActive(),
		"a quick second tap must release the grabbed object")) return 1;

	if(!Expect(AcquireAndReleaseButton(policy),
		"object must be reacquirable after a toggle release")) return 1;
	policy.ButtonDown();
	const float fThreshold = policy.GetRotateHoldSeconds();
	policy.Update(fThreshold - 0.001f, true);
	if(!Expect(!policy.IsRotating() && policy.IsReleaseCandidate(),
		"rotation must not begin before the hold threshold")) return 1;
	policy.Update(0.001f, true);
	if(!Expect(policy.IsRotating() && !policy.IsReleaseCandidate() &&
		policy.IsInteractActive(),
		"rotation must begin exactly at the hold threshold without dropping Use"))
		return 1;
	policy.ButtonUp();
	if(!Expect(policy.IsInteractLatched() && policy.IsInteractActive() &&
		!policy.IsRotating(),
		"R-up after rotation must keep the object latched")) return 1;

	policy.Cancel();
	policy.ButtonDown();
	policy.ResolveAcquire(true);
	policy.Update(fThreshold, true);
	if(!Expect(policy.IsRotating(),
		"holding the original acquisition press may immediately continue into rotation"))
		return 1;
	policy.ButtonUp();
	if(!Expect(policy.IsInteractLatched(),
		"releasing the original rotation hold must preserve acquisition")) return 1;

	policy.ButtonDown();
	policy.Update(fThreshold * 2.0f, false);
	if(!Expect(!policy.IsRotating() && policy.IsReleaseCandidate(),
		"non-grab interaction states must never enter object rotation")) return 1;
	policy.ButtonUp();
	if(!Expect(!policy.IsInteractActive(),
		"a non-rotatable second press must still complete toggle release")) return 1;

	policy.Reset();
	policy.ButtonDown();
	policy.ResolveAcquire(true);
	policy.SetRotateEligibility(false);
	policy.Update(fThreshold * 2.0f, false);
	if(!Expect(policy.IsInteractLatched() && !policy.IsRotating(),
		"a hold-acquired non-Grab interaction must latch Use without Rotate"))
		return 1;

	policy.Reset();
	if(!Expect(AcquireAndReleaseButton(policy),
		"Grab must be acquired before stale-rotation test")) return 1;
	policy.ButtonDown();
	policy.Update(fThreshold, true);
	if(!Expect(policy.IsRotating(),
		"stale-rotation test must begin while Grab is eligible")) return 1;
	policy.SetRotateEligibility(false);
	if(!Expect(!policy.IsRotating() && policy.IsInteractLatched(),
		"losing Grab eligibility must clear Rotate synchronously without "
		"dropping continuous Use")) return 1;
	policy.ButtonUp();

	policy.Reset();
	if(!Expect(AcquireAndReleaseButton(policy),
		"policy must acquire before lifecycle cancellation test")) return 1;
	policy.ButtonDown();
	policy.Update(fThreshold, true);
	if(!Expect(policy.Cancel(),
		"cancel must report that a live interaction needs one release edge")) return 1;
	if(!Expect(!policy.Cancel(),
		"repeated cancellation must not emit duplicate release edges")) return 1;
	if(!Expect(!policy.IsButtonDown() && !policy.IsInteractActive() &&
		!policy.IsRotating(),
		"focus/suspend/state cancellation must clear every synthetic action"))
		return 1;

	policy.ButtonDown();
	policy.ButtonDown();
	if(!Expect(policy.IsAcquirePending() && policy.GetButtonHeldSeconds() == 0.0f,
		"repeated button-down events must be idempotent")) return 1;
	if(!Expect(policy.Cancel(),
		"canceling an active acquisition pulse must request its release")) return 1;

	std::cout << "Vita R Use/rotate policy tests passed\n";
	return 0;
}
