/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_VITA_SOUND_START_POLICY_H
#define HPL_VITA_SOUND_START_POLICY_H

namespace hpl
{
	// Vita's nonblocking OAL allocator reports a worker-owned source the same way
	// as genuine voice exhaustion. Retry a one-shot briefly, but bound the queue
	// so an overloaded scene cannot accumulate stale sounds and play them later.
	inline int VitaSoundStartMaximumRetryCount()
	{
		return 4;
	}

	inline bool VitaSoundStartShouldRetry(bool abIsMainSound, bool abLoop,
		bool abNotEnoughChannels, int alRetryCount)
	{
		return abIsMainSound && abLoop == false && abNotEnoughChannels &&
			alRetryCount >= 0 &&
			alRetryCount < VitaSoundStartMaximumRetryCount();
	}

	inline float VitaSoundStartRetryDelaySeconds()
	{
		return 0.05f;
	}
}

#endif
