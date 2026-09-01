/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_DATA_OPTIMIZATION_UI_POLICY_H
#define LUX_VITA_DATA_OPTIMIZATION_UI_POLICY_H

#include "LuxVitaDataOptimizationPolicy.h"

#include <cstdint>

enum eLuxVitaOptimizationUiAction
{
	eLuxVitaOptimizationUiAction_None = 0,
	eLuxVitaOptimizationUiAction_Start,
	eLuxVitaOptimizationUiAction_Cancel,
	eLuxVitaOptimizationUiAction_Continue
};

enum eLuxVitaCompactionConfirmationStage
{
	eLuxVitaCompactionConfirmationStage_None = 0,
	eLuxVitaCompactionConfirmationStage_Previewing,
	eLuxVitaCompactionConfirmationStage_PlanReviewed,
	eLuxVitaCompactionConfirmationStage_FirstAccepted,
	eLuxVitaCompactionConfirmationStage_FinalAccepted
};

/** Exact target pages must all be exposed before either destructive consent. */
inline eLuxVitaCompactionConfirmationStage
LuxVitaCompleteCompactionPlanReview(
	eLuxVitaCompactionConfirmationStage aStage, bool abAllTargetsShown)
{
	if(aStage != eLuxVitaCompactionConfirmationStage_Previewing ||
		!abAllTargetsShown)
		return eLuxVitaCompactionConfirmationStage_None;
	return eLuxVitaCompactionConfirmationStage_PlanReviewed;
}

/** Fail-closed state machine for the destructive compaction UI. */
inline eLuxVitaCompactionConfirmationStage
LuxVitaAdvanceCompactionConfirmation(
	eLuxVitaCompactionConfirmationStage aStage, bool abAccepted)
{
	if(!abAccepted) return eLuxVitaCompactionConfirmationStage_None;
	if(aStage == eLuxVitaCompactionConfirmationStage_PlanReviewed)
		return eLuxVitaCompactionConfirmationStage_FirstAccepted;
	if(aStage == eLuxVitaCompactionConfirmationStage_FirstAccepted)
		return eLuxVitaCompactionConfirmationStage_FinalAccepted;
	return eLuxVitaCompactionConfirmationStage_None;
}

inline bool LuxVitaCompactionIsAuthorized(
	eLuxVitaCompactionConfirmationStage aStage)
{
	return aStage == eLuxVitaCompactionConfirmationStage_FinalAccepted;
}

/** Decide whether an incomplete cache should be presented before startup.
 *
 * Release builds respect the player's persistent "Play now" choice. DevLink
 * diagnostics may deliberately force the incomplete cache back into view so
 * unattended hardware sessions can finish or resume the optimizer.
 */
inline bool LuxVitaOptimizationShouldShow(bool abCompleted,
	bool abDismissed, bool abDeveloperAutoResume)
{
	return !abCompleted && (abDeveloperAutoResume || !abDismissed);
}

inline bool LuxVitaOptimizationShouldAutoResume(bool abCompleted,
	bool abRunning, bool abDeveloperAutoResume)
{
	return abDeveloperAutoResume && !abCompleted && !abRunning;
}

struct cLuxVitaOptimizationUiActions
{
	cLuxVitaOptimizationUiActions()
		: mPrimary(eLuxVitaOptimizationUiAction_None),
		  mSecondary(eLuxVitaOptimizationUiAction_None) {}

	eLuxVitaOptimizationUiAction mPrimary;
	eLuxVitaOptimizationUiAction mSecondary;
};

/** Resolve the two-button UI without depending on Vita or the GUI system. */
inline cLuxVitaOptimizationUiActions LuxVitaOptimizationUiActions(
	eLuxVitaOptimizationPhase aPhase, bool abRunning)
{
	cLuxVitaOptimizationUiActions actions;
	if(abRunning)
	{
		if(aPhase != eLuxVitaOptimizationPhase_Cancelling)
			actions.mSecondary = eLuxVitaOptimizationUiAction_Cancel;
		return actions;
	}

	switch(aPhase)
	{
	case eLuxVitaOptimizationPhase_Complete:
		actions.mPrimary = eLuxVitaOptimizationUiAction_Continue;
		break;
	case eLuxVitaOptimizationPhase_Failed:
	case eLuxVitaOptimizationPhase_NotStarted:
		actions.mPrimary = eLuxVitaOptimizationUiAction_Start;
		actions.mSecondary = eLuxVitaOptimizationUiAction_Continue;
		break;
	case eLuxVitaOptimizationPhase_Scanning:
	case eLuxVitaOptimizationPhase_Optimizing:
	case eLuxVitaOptimizationPhase_Cancelling:
		// A transitional snapshot with no running worker fails closed but still
		// lets the player continue instead of trapping the menu.
		actions.mSecondary = eLuxVitaOptimizationUiAction_Continue;
		break;
	}
	return actions;
}

inline unsigned int LuxVitaOptimizationProgressPercent(
	std::uint32_t alDone, std::uint32_t alTotal)
{
	if(alTotal == 0) return 0;
	if(alDone >= alTotal) return 100;
	return static_cast<unsigned int>(
		(static_cast<std::uint64_t>(alDone) * 100u) / alTotal);
}

#endif // LUX_VITA_DATA_OPTIMIZATION_UI_POLICY_H
