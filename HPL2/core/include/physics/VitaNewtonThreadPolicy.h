/*
 * Copyright © 2009-2020 Frictional Games
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef HPL_VITA_NEWTON_THREAD_POLICY_H
#define HPL_VITA_NEWTON_THREAD_POLICY_H

namespace hpl {

	// Newton 2.x splits even a sleeping world into many small jobs and waits at
	// every worker barrier. Real Vita measurements showed that its two-worker
	// path nearly doubled the per-step cost in representative campaign scenes.
	// Keep the original deterministic inline path; the game and character
	// controllers still update at the fixed 60 Hz Vita cadence.
	enum
	{
		kVitaNewtonApplicationCpuCores = 3,
		kVitaNewtonRequestedWorkerThreads = 1
	};

	inline int ResolveVitaNewtonWorkerThreads(int alAvailableCpuCores)
	{
		(void)alAvailableCpuCores;
		return kVitaNewtonRequestedWorkerThreads;
	}

}

#endif // HPL_VITA_NEWTON_THREAD_POLICY_H
