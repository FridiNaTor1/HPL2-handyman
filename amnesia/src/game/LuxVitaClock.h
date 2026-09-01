/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_CLOCK_H
#define LUX_VITA_CLOCK_H

#if defined(HPL2_VITA)

#include "LuxVitaGraphicsPolicy.h"

struct cLuxVitaClockApplyResult
{
	cLuxVitaClockSettings mRequested;
	int mlArmSetResult;
	int mlBusSetResult;
	int mlGpuSetResult;
	int mlGpuXbarSetResult;
	int mlArmReadbackMHz;
	int mlBusReadbackMHz;
	int mlGpuReadbackMHz;
	int mlGpuXbarReadbackMHz;
};

// The public ScePower calls below request only the stock retail clock steps in
// LuxVitaFixedClockSettings(). The result captures every setter return and an
// immediate readback so real-hardware logs can prove what the firmware applied.
// Do not poll this from the frame loop. The linked SDL Vita backend does not
// publish suspend/resume app events; existing one-second DevLink readback can
// first establish whether a dedicated power/AppMgr callback is actually needed.
cLuxVitaClockApplyResult LuxVitaApplyFixedClocks();
void LuxVitaLogClockApplyResult(const char* apReason,
	const cLuxVitaClockApplyResult& aResult);

#endif // HPL2_VITA

#endif // LUX_VITA_CLOCK_H
