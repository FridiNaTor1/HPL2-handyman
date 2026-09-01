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

#ifndef HPL_VITA_GXM_VISIBILITY_POLICY_H
#define HPL_VITA_GXM_VISIBILITY_POLICY_H

#include <stdint.h>

namespace hpl {

	/**
	 * Portable layout and ownership policy for GXM's four-lane visibility
	 * buffer. Three banks let the CPU submit a later batch without waiting for
	 * either of the two preceding fragment workloads. The native context remains
	 * responsible for mapped storage, test state and completion notifications.
	 */
	static const unsigned int kVitaGxmVisibilityCoreCount = 4;
	static const unsigned int kVitaGxmVisibilitySlotCount = 3;
	static const unsigned int kVitaGxmVisibilityQueriesPerSlot = 64;
	static const unsigned int kVitaGxmVisibilityEntriesPerCore =
		kVitaGxmVisibilitySlotCount * kVitaGxmVisibilityQueriesPerSlot;
	static const unsigned int kVitaGxmVisibilityStrideBytes =
		kVitaGxmVisibilityEntriesPerCore * sizeof(uint32_t);
	static const unsigned int kVitaGxmVisibilityBufferBytes =
		kVitaGxmVisibilityCoreCount * kVitaGxmVisibilityStrideBytes;

	struct cVitaGxmVisibilityBatchHandle
	{
		cVitaGxmVisibilityBatchHandle()
			: mlSlot(kVitaGxmVisibilitySlotCount), mlGeneration(0)
		{
		}

		bool IsValid() const
		{
			return mlSlot < kVitaGxmVisibilitySlotCount && mlGeneration != 0;
		}

		void Invalidate()
		{
			mlSlot = kVitaGxmVisibilitySlotCount;
			mlGeneration = 0;
		}

		unsigned int mlSlot;
		uint32_t mlGeneration;
	};

	struct cVitaGxmVisibilityBatchResults
	{
		cVitaGxmVisibilityBatchResults() : mlQueryCount(0) {}

		uint32_t mvSamples[kVitaGxmVisibilityQueriesPerSlot];
		unsigned int mlQueryCount;
	};

	enum eVitaGxmVisibilityBatchBeginResult
	{
		eVitaGxmVisibilityBatchBegin_Success,
		eVitaGxmVisibilityBatchBegin_Busy,
		eVitaGxmVisibilityBatchBegin_Misuse
	};

	enum eVitaGxmVisibilityQueryBeginResult
	{
		eVitaGxmVisibilityQueryBegin_Success,
		eVitaGxmVisibilityQueryBegin_Full,
		eVitaGxmVisibilityQueryBegin_Misuse
	};

	enum eVitaGxmVisibilitySceneEndResult
	{
		eVitaGxmVisibilitySceneEnd_None,
		eVitaGxmVisibilitySceneEnd_Submitted,
		eVitaGxmVisibilitySceneEnd_Aborted
	};

	enum eVitaGxmVisibilityPollResult
	{
		eVitaGxmVisibilityPoll_Invalid,
		eVitaGxmVisibilityPoll_Pending,
		eVitaGxmVisibilityPoll_Ready
	};

	inline bool VitaGxmVisibilityTokenReached(uint32_t alCompletedToken,
		uint32_t alRequiredToken)
	{
		return alRequiredToken != 0 &&
			static_cast<int32_t>(alCompletedToken - alRequiredToken) >= 0;
	}

	inline unsigned int VitaGxmVisibilityBankIndex(unsigned int alSlot,
		unsigned int alQuery)
	{
		return alSlot * kVitaGxmVisibilityQueriesPerSlot + alQuery;
	}

	inline unsigned int VitaGxmVisibilityLaneIndex(unsigned int alCore,
		unsigned int alSlot, unsigned int alQuery)
	{
		return alCore * kVitaGxmVisibilityEntriesPerCore +
			VitaGxmVisibilityBankIndex(alSlot, alQuery);
	}

	inline uint32_t VitaGxmVisibilitySumLanes(
		const volatile uint32_t* apEntries, unsigned int alSlot,
		unsigned int alQuery)
	{
		if(apEntries == 0 || alSlot >= kVitaGxmVisibilitySlotCount ||
			alQuery >= kVitaGxmVisibilityQueriesPerSlot)
			return 0;
		uint32_t samples = 0;
		for(unsigned int core = 0; core < kVitaGxmVisibilityCoreCount;
			++core)
			samples += apEntries[VitaGxmVisibilityLaneIndex(core, alSlot,
				alQuery)];
		return samples;
	}

	class cVitaGxmVisibilityBatchPolicy
	{
	public:
		cVitaGxmVisibilityBatchPolicy()
			: mlActiveSlot(kVitaGxmVisibilitySlotCount),
			  mlNextSlot(0), mlNextToken(0), mbQueryActive(false)
		{
			for(unsigned int i = 0; i < kVitaGxmVisibilitySlotCount; ++i)
			{
				mvSlots[i].mState = eSlotState_Free;
				mvSlots[i].mlGeneration = 0;
				mvSlots[i].mlCompletionToken = 0;
				mvSlots[i].mlQueryCount = 0;
			}
		}

		/** Invalidates every outstanding handle without reusing a generation. */
		void Reset()
		{
			for(unsigned int i = 0; i < kVitaGxmVisibilitySlotCount; ++i)
			{
				mvSlots[i].mlGeneration = NextNonZero(
					mvSlots[i].mlGeneration);
				mvSlots[i].mState = eSlotState_Free;
				mvSlots[i].mlCompletionToken = 0;
				mvSlots[i].mlQueryCount = 0;
			}
			mlActiveSlot = kVitaGxmVisibilitySlotCount;
			mlNextSlot = 0;
			mlNextToken = 0;
			mbQueryActive = false;
		}

		eVitaGxmVisibilityBatchBeginResult BeginBatch(
			cVitaGxmVisibilityBatchHandle& aHandle)
		{
			aHandle.Invalidate();
			if(mlActiveSlot < kVitaGxmVisibilitySlotCount)
				return eVitaGxmVisibilityBatchBegin_Misuse;

			for(unsigned int offset = 0;
				offset < kVitaGxmVisibilitySlotCount; ++offset)
			{
				const unsigned int slot =
					(mlNextSlot + offset) % kVitaGxmVisibilitySlotCount;
				cSlot& state = mvSlots[slot];
				if(state.mState != eSlotState_Free) continue;
				state.mlGeneration = NextNonZero(state.mlGeneration);
				state.mlCompletionToken = 0;
				state.mlQueryCount = 0;
				state.mState = eSlotState_Recording;
				mlActiveSlot = slot;
				mlNextSlot = (slot + 1u) % kVitaGxmVisibilitySlotCount;
				mbQueryActive = false;
				aHandle.mlSlot = slot;
				aHandle.mlGeneration = state.mlGeneration;
				return eVitaGxmVisibilityBatchBegin_Success;
			}
			return eVitaGxmVisibilityBatchBegin_Busy;
		}

		eVitaGxmVisibilityQueryBeginResult BeginQuery(
			const cVitaGxmVisibilityBatchHandle& aHandle,
			unsigned int& alQueryIndex, unsigned int& alBankIndex)
		{
			alQueryIndex = 0;
			alBankIndex = 0;
			if(!IsActiveHandle(aHandle) || mbQueryActive)
				return eVitaGxmVisibilityQueryBegin_Misuse;
			cSlot& slot = mvSlots[aHandle.mlSlot];
			if(slot.mlQueryCount >= kVitaGxmVisibilityQueriesPerSlot)
				return eVitaGxmVisibilityQueryBegin_Full;
			alQueryIndex = slot.mlQueryCount;
			alBankIndex = VitaGxmVisibilityBankIndex(aHandle.mlSlot,
				alQueryIndex);
			mbQueryActive = true;
			return eVitaGxmVisibilityQueryBegin_Success;
		}

		bool EndQuery(const cVitaGxmVisibilityBatchHandle& aHandle)
		{
			if(!IsActiveHandle(aHandle) || !mbQueryActive) return false;
			mbQueryActive = false;
			++mvSlots[aHandle.mlSlot].mlQueryCount;
			return true;
		}

		eVitaGxmVisibilitySceneEndResult EndScene(
			cVitaGxmVisibilityBatchHandle& aSubmittedHandle,
			uint32_t& alCompletionToken)
		{
			aSubmittedHandle.Invalidate();
			alCompletionToken = 0;
			if(mlActiveSlot >= kVitaGxmVisibilitySlotCount)
				return eVitaGxmVisibilitySceneEnd_None;
			if(mbQueryActive)
			{
				AbortActive();
				return eVitaGxmVisibilitySceneEnd_Aborted;
			}

			cSlot& slot = mvSlots[mlActiveSlot];
			if(slot.mlQueryCount == 0)
			{
				slot.mState = eSlotState_Free;
				mlActiveSlot = kVitaGxmVisibilitySlotCount;
				return eVitaGxmVisibilitySceneEnd_None;
			}

			mlNextToken = NextNonZero(mlNextToken);
			slot.mlCompletionToken = mlNextToken;
			slot.mState = eSlotState_Submitted;
			aSubmittedHandle.mlSlot = mlActiveSlot;
			aSubmittedHandle.mlGeneration = slot.mlGeneration;
			alCompletionToken = slot.mlCompletionToken;
			mlActiveSlot = kVitaGxmVisibilitySlotCount;
			return eVitaGxmVisibilitySceneEnd_Submitted;
		}

		void AbortActive()
		{
			if(mlActiveSlot < kVitaGxmVisibilitySlotCount)
			{
				cSlot& slot = mvSlots[mlActiveSlot];
				slot.mState = eSlotState_Free;
				slot.mlCompletionToken = 0;
				slot.mlQueryCount = 0;
			}
			mlActiveSlot = kVitaGxmVisibilitySlotCount;
			mbQueryActive = false;
		}

		eVitaGxmVisibilityPollResult Poll(
			const cVitaGxmVisibilityBatchHandle& aHandle,
			uint32_t alCompletedToken, unsigned int& alQueryCount) const
		{
			alQueryCount = 0;
			if(!IsSubmittedHandle(aHandle))
				return eVitaGxmVisibilityPoll_Invalid;
			const cSlot& slot = mvSlots[aHandle.mlSlot];
			if(!VitaGxmVisibilityTokenReached(alCompletedToken,
				slot.mlCompletionToken))
				return eVitaGxmVisibilityPoll_Pending;
			alQueryCount = slot.mlQueryCount;
			return eVitaGxmVisibilityPoll_Ready;
		}

		bool Release(const cVitaGxmVisibilityBatchHandle& aHandle)
		{
			if(!IsSubmittedHandle(aHandle)) return false;
			cSlot& slot = mvSlots[aHandle.mlSlot];
			slot.mState = eSlotState_Free;
			slot.mlCompletionToken = 0;
			slot.mlQueryCount = 0;
			return true;
		}

		bool HasActiveBatchForTest() const
		{
			return mlActiveSlot < kVitaGxmVisibilitySlotCount;
		}

	private:
		enum eSlotState
		{
			eSlotState_Free,
			eSlotState_Recording,
			eSlotState_Submitted
		};

		struct cSlot
		{
			eSlotState mState;
			uint32_t mlGeneration;
			uint32_t mlCompletionToken;
			unsigned int mlQueryCount;
		};

		static uint32_t NextNonZero(uint32_t alValue)
		{
			++alValue;
			if(alValue == 0) alValue = 1;
			return alValue;
		}

		bool IsActiveHandle(
			const cVitaGxmVisibilityBatchHandle& aHandle) const
		{
			return aHandle.IsValid() && aHandle.mlSlot == mlActiveSlot &&
				mvSlots[aHandle.mlSlot].mState == eSlotState_Recording &&
				mvSlots[aHandle.mlSlot].mlGeneration == aHandle.mlGeneration;
		}

		bool IsSubmittedHandle(
			const cVitaGxmVisibilityBatchHandle& aHandle) const
		{
			return aHandle.IsValid() &&
				mvSlots[aHandle.mlSlot].mState == eSlotState_Submitted &&
				mvSlots[aHandle.mlSlot].mlGeneration == aHandle.mlGeneration;
		}

		cSlot mvSlots[kVitaGxmVisibilitySlotCount];
		unsigned int mlActiveSlot;
		unsigned int mlNextSlot;
		uint32_t mlNextToken;
		bool mbQueryActive;
	};
}

#endif // HPL_VITA_GXM_VISIBILITY_POLICY_H
