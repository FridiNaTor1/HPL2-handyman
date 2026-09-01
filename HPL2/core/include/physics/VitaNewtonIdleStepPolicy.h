/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_NEWTON_IDLE_STEP_POLICY_H
#define HPL_VITA_NEWTON_IDLE_STEP_POLICY_H

namespace hpl
{
	/*
	 * Character collision queries run independently of NewtonUpdate.  When every
	 * dynamic rigid body is asleep, a full Newton solve therefore only performs
	 * maintenance over the static world.  Keep a low-rate maintenance solve so
	 * an unusual external mutation that does not explicitly wake a body is still
	 * observed, while awake/grabbed/thrown bodies continue at the full 60 Hz.
	 */
	enum
	{
		kVitaNewtonIdleMaintenanceIntervalTicks = 15,
		kVitaNewtonIdleMaintenanceResetTicks =
			kVitaNewtonIdleMaintenanceIntervalTicks - 1
	};

	inline bool VitaNewtonBodyRequiresStep(bool abNewtonReportsAwake,
		bool abWakeOrWorkPending)
	{
		// Newton does not clear its sleeping bit until a solve consumes an
		// unfreeze/force request, so HPL's explicit pending bit is authoritative.
		return abNewtonReportsAwake || abWakeOrWorkPending;
	}

	inline bool VitaNewtonIdleStepDue(bool abHasAwakeDynamicBody,
		int alTicksUntilMaintenance)
	{
		return abHasAwakeDynamicBody || alTicksUntilMaintenance <= 0;
	}

	inline int VitaNewtonNextIdleMaintenanceCountdown(
		bool abNewtonStepped, int alTicksUntilMaintenance)
	{
		if(abNewtonStepped) return kVitaNewtonIdleMaintenanceResetTicks;
		return alTicksUntilMaintenance > 0
			? alTicksUntilMaintenance - 1 : 0;
	}
}

#endif // HPL_VITA_NEWTON_IDLE_STEP_POLICY_H
