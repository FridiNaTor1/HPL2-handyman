/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxVitaClock.h"

#if defined(HPL2_VITA)

#include "system/LowLevelSystem.h"

#include <psp2/power.h>

cLuxVitaClockApplyResult LuxVitaApplyFixedClocks()
{
	cLuxVitaClockApplyResult result;
	result.mRequested = LuxVitaFixedClockSettings();
	result.mlArmSetResult = scePowerSetArmClockFrequency(
		result.mRequested.mlArmMHz);
	result.mlBusSetResult = scePowerSetBusClockFrequency(
		result.mRequested.mlBusMHz);
	result.mlGpuSetResult = scePowerSetGpuClockFrequency(
		result.mRequested.mlGpuMHz);
	result.mlGpuXbarSetResult = scePowerSetGpuXbarClockFrequency(
		result.mRequested.mlGpuXbarMHz);
	result.mlArmReadbackMHz = scePowerGetArmClockFrequency();
	result.mlBusReadbackMHz = scePowerGetBusClockFrequency();
	result.mlGpuReadbackMHz = scePowerGetGpuClockFrequency();
	result.mlGpuXbarReadbackMHz = scePowerGetGpuXbarClockFrequency();
	return result;
}

void LuxVitaLogClockApplyResult(const char* apReason,
	const cLuxVitaClockApplyResult& aResult)
{
	const bool bSettersSucceeded = aResult.mlArmSetResult == 0 &&
		aResult.mlBusSetResult == 0 && aResult.mlGpuSetResult == 0 &&
		aResult.mlGpuXbarSetResult == 0;
	const bool bReadbackMatches =
		aResult.mlArmReadbackMHz == aResult.mRequested.mlArmMHz &&
		aResult.mlBusReadbackMHz == aResult.mRequested.mlBusMHz &&
		aResult.mlGpuReadbackMHz == aResult.mRequested.mlGpuMHz &&
		aResult.mlGpuXbarReadbackMHz == aResult.mRequested.mlGpuXbarMHz;

	hpl::Log(" Vita stock clocks (%s): requested=%d/%d/%d/%d MHz, "
		"set_rc=%d/%d/%d/%d, readback=%d/%d/%d/%d MHz, verified=%s.\n",
		apReason ? apReason : "unknown",
		aResult.mRequested.mlArmMHz, aResult.mRequested.mlBusMHz,
		aResult.mRequested.mlGpuMHz, aResult.mRequested.mlGpuXbarMHz,
		aResult.mlArmSetResult, aResult.mlBusSetResult,
		aResult.mlGpuSetResult, aResult.mlGpuXbarSetResult,
		aResult.mlArmReadbackMHz, aResult.mlBusReadbackMHz,
		aResult.mlGpuReadbackMHz, aResult.mlGpuXbarReadbackMHz,
		bSettersSucceeded && bReadbackMatches ? "yes" : "no");
}

#endif // HPL2_VITA
