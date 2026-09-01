/*
 * Copyright © 2026 HPL2-handyman contributors
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef HPL_VITA_GXM_RETIREMENT_BATCH_POLICY_H
#define HPL_VITA_GXM_RETIREMENT_BATCH_POLICY_H

#include <limits.h>

namespace hpl {

	/**
	 * Portable state machine for a scoped native-resource retirement batch.
	 *
	 * The GXM owner performs the actual queue finish. This policy only records
	 * whether that finish still proves that submitted resource reads are idle.
	 * Nesting lets a broad map-transition scope contain narrower world/resource
	 * scopes without adding another finish. Any newly submitted frame invalidates
	 * the proof; the next immediate retirement must synchronize normally and may
	 * then establish a fresh proof for the remainder of the active scopes.
	 */
	class cVitaGxmRetirementBatchPolicy
	{
	public:
		cVitaGxmRetirementBatchPolicy()
			: mlScopeDepth(0), mbIdleGuaranteed(false)
		{
		}

		bool BeginScope(bool& abNeedsInitialIdle)
		{
			abNeedsInitialIdle = false;
			if(mlScopeDepth == UINT_MAX) return false;
			abNeedsInitialIdle = mlScopeDepth == 0;
			++mlScopeDepth;
			if(abNeedsInitialIdle) mbIdleGuaranteed = false;
			return true;
		}

		bool EndScope()
		{
			if(mlScopeDepth == 0) return false;
			--mlScopeDepth;
			if(mlScopeDepth == 0) mbIdleGuaranteed = false;
			return true;
		}

		void MarkIdle()
		{
			if(mlScopeDepth != 0) mbIdleGuaranteed = true;
		}

		void InvalidateIdle()
		{
			mbIdleGuaranteed = false;
		}

		bool CanRetireWithoutIdleWait() const
		{
			return mlScopeDepth != 0 && mbIdleGuaranteed;
		}

		bool IsScopeActive() const { return mlScopeDepth != 0; }
		unsigned int GetScopeDepthForTest() const { return mlScopeDepth; }

	private:
		unsigned int mlScopeDepth;
		bool mbIdleGuaranteed;
	};
}

#endif // HPL_VITA_GXM_RETIREMENT_BATCH_POLICY_H
