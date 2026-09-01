#include "LuxVitaDataOptimizationUiPolicy.h"

#include <cstdio>

namespace {
	int gFailures = 0;
	void Check(bool condition, const char* message)
	{
		if(condition) return;
		std::fprintf(stderr, "FAIL: %s\n", message);
		++gFailures;
	}
}

int main()
{
	Check(LuxVitaOptimizationShouldShow(false, false, false) &&
		!LuxVitaOptimizationShouldShow(false, true, false) &&
		LuxVitaOptimizationShouldShow(false, true, true) &&
		!LuxVitaOptimizationShouldShow(true, false, true),
		"release deferral and diagnostics-only forced presentation should remain distinct");
	Check(LuxVitaOptimizationShouldAutoResume(false, false, true) &&
		!LuxVitaOptimizationShouldAutoResume(false, true, true) &&
		!LuxVitaOptimizationShouldAutoResume(true, false, true) &&
		!LuxVitaOptimizationShouldAutoResume(false, false, false),
		"only an idle incomplete diagnostics cache should auto-resume");

	cLuxVitaOptimizationUiActions actions = LuxVitaOptimizationUiActions(
		eLuxVitaOptimizationPhase_NotStarted, false);
	Check(actions.mPrimary == eLuxVitaOptimizationUiAction_Start &&
		actions.mSecondary == eLuxVitaOptimizationUiAction_Continue,
		"an optional optimization should offer start and play-now actions");

	actions = LuxVitaOptimizationUiActions(
		eLuxVitaOptimizationPhase_Optimizing, true);
	Check(actions.mPrimary == eLuxVitaOptimizationUiAction_None &&
		actions.mSecondary == eLuxVitaOptimizationUiAction_Cancel,
		"a running optimization should expose only safe cancellation");

	actions = LuxVitaOptimizationUiActions(
		eLuxVitaOptimizationPhase_Cancelling, true);
	Check(actions.mPrimary == eLuxVitaOptimizationUiAction_None &&
		actions.mSecondary == eLuxVitaOptimizationUiAction_None,
		"cancellation should not be submitted twice");

	actions = LuxVitaOptimizationUiActions(
		eLuxVitaOptimizationPhase_Failed, false);
	Check(actions.mPrimary == eLuxVitaOptimizationUiAction_Start &&
		actions.mSecondary == eLuxVitaOptimizationUiAction_Continue,
		"failure should provide retry and continuation");

	actions = LuxVitaOptimizationUiActions(
		eLuxVitaOptimizationPhase_Complete, false);
	Check(actions.mPrimary == eLuxVitaOptimizationUiAction_Continue &&
		actions.mSecondary == eLuxVitaOptimizationUiAction_None,
		"completion should have one unambiguous continuation");

	Check(LuxVitaOptimizationProgressPercent(0, 0) == 0 &&
		LuxVitaOptimizationProgressPercent(1, 3) == 33 &&
		LuxVitaOptimizationProgressPercent(3, 3) == 100 &&
		LuxVitaOptimizationProgressPercent(4, 3) == 100,
		"progress percentages should be bounded and deterministic");

	eLuxVitaCompactionConfirmationStage confirmation =
		eLuxVitaCompactionConfirmationStage_Previewing;
	Check(!LuxVitaCompactionIsAuthorized(confirmation) &&
		LuxVitaAdvanceCompactionConfirmation(confirmation, true) ==
			eLuxVitaCompactionConfirmationStage_None &&
		LuxVitaCompleteCompactionPlanReview(confirmation, false) ==
			eLuxVitaCompactionConfirmationStage_None,
		"an incomplete exact-target preview must not reach consent");
	confirmation = LuxVitaCompleteCompactionPlanReview(confirmation, true);
	Check(!LuxVitaCompactionIsAuthorized(confirmation),
		"reviewing every exact target alone must not authorize deletion");
	confirmation = LuxVitaAdvanceCompactionConfirmation(confirmation, true);
	Check(confirmation ==
			eLuxVitaCompactionConfirmationStage_FirstAccepted &&
		!LuxVitaCompactionIsAuthorized(confirmation),
		"the first affirmative choice must still not authorize deletion");
	confirmation = LuxVitaAdvanceCompactionConfirmation(confirmation, true);
	Check(LuxVitaCompactionIsAuthorized(confirmation),
		"only the second affirmative choice authorizes the reviewed plan");
	Check(LuxVitaAdvanceCompactionConfirmation(
			eLuxVitaCompactionConfirmationStage_FirstAccepted, false) ==
			eLuxVitaCompactionConfirmationStage_None &&
		LuxVitaAdvanceCompactionConfirmation(
			eLuxVitaCompactionConfirmationStage_None, true) ==
			eLuxVitaCompactionConfirmationStage_None,
		"cancellation and out-of-order callbacks fail closed");

	if(gFailures)
	{
		std::fprintf(stderr,
			"LuxVitaDataOptimizationUiPolicyTest: %d failure(s)\n",
			gFailures);
		return 1;
	}
	std::puts("LuxVitaDataOptimizationUiPolicyTest: passed");
	return 0;
}
