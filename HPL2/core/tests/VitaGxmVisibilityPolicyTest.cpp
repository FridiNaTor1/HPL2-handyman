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

#include "impl/VitaGxmVisibilityPolicy.h"

#include <cstdlib>
#include <iostream>

namespace {
	int gFailures = 0;

	void Check(bool abCondition, const char* apMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << apMessage << '\n';
		++gFailures;
	}

	void RecordOneQuery(hpl::cVitaGxmVisibilityBatchPolicy& aPolicy,
		const hpl::cVitaGxmVisibilityBatchHandle& aHandle,
		unsigned int alExpectedQuery, unsigned int alExpectedBank)
	{
		unsigned int query = 999;
		unsigned int bank = 999;
		Check(aPolicy.BeginQuery(aHandle, query, bank) ==
			hpl::eVitaGxmVisibilityQueryBegin_Success,
			"a valid query begins");
		Check(query == alExpectedQuery && bank == alExpectedBank,
			"query and native bank indices match the slot layout");
		Check(aPolicy.EndQuery(aHandle), "a valid query ends");
	}

	void TestLayout()
	{
		using namespace hpl;
		Check(kVitaGxmVisibilityCoreCount == 4,
			"GXM exposes four visibility lanes");
		Check(kVitaGxmVisibilitySlotCount == 3,
			"three asynchronous banks are reserved");
		Check(kVitaGxmVisibilityQueriesPerSlot == 64,
			"each bank exposes 64 queries");
		Check(kVitaGxmVisibilityEntriesPerCore == 192,
			"each core receives all three banks");
		Check(kVitaGxmVisibilityStrideBytes == 768,
			"sceGxmSetVisibilityBuffer receives a 768-byte core stride");
		Check(kVitaGxmVisibilityBufferBytes == 3072,
			"the logical visibility allocation is exactly 3072 bytes");
		Check(VitaGxmVisibilityBankIndex(2, 63) == 191,
			"the last query occupies the last entry of one core lane");
		Check(VitaGxmVisibilityLaneIndex(0, 0, 0) == 0 &&
			VitaGxmVisibilityLaneIndex(1, 0, 0) == 192 &&
			VitaGxmVisibilityLaneIndex(3, 2, 63) == 767,
			"lane addressing spans four contiguous 192-entry strides");
		uint32_t entries[kVitaGxmVisibilityCoreCount *
			kVitaGxmVisibilityEntriesPerCore] = { 0 };
		entries[VitaGxmVisibilityLaneIndex(0, 1, 9)] = 1;
		entries[VitaGxmVisibilityLaneIndex(1, 1, 9)] = 2;
		entries[VitaGxmVisibilityLaneIndex(2, 1, 9)] = 4;
		entries[VitaGxmVisibilityLaneIndex(3, 1, 9)] = 8;
		Check(VitaGxmVisibilitySumLanes(entries, 1, 9) == 15,
			"poll result policy sums all four GXM lanes");
		Check(VitaGxmVisibilitySumLanes(entries, 3, 0) == 0,
			"invalid lane requests are rejected without reading storage");
	}

	void TestBankingAndGeneration()
	{
		using namespace hpl;
		cVitaGxmVisibilityBatchPolicy policy;
		cVitaGxmVisibilityBatchHandle handles[4];
		uint32_t tokens[3] = { 0, 0, 0 };
		for(unsigned int slot = 0; slot < 3; ++slot)
		{
			Check(policy.BeginBatch(handles[slot]) ==
				eVitaGxmVisibilityBatchBegin_Success,
				"a free bank begins without waiting");
			Check(handles[slot].mlSlot == slot,
				"free banks rotate in submission order");
			RecordOneQuery(policy, handles[slot], 0, slot * 64);
			cVitaGxmVisibilityBatchHandle submitted;
			Check(policy.EndScene(submitted, tokens[slot]) ==
				eVitaGxmVisibilitySceneEnd_Submitted,
				"a non-empty scene submits its batch");
			Check(submitted.mlSlot == handles[slot].mlSlot &&
				submitted.mlGeneration == handles[slot].mlGeneration,
				"scene submission preserves the generation-safe handle");
			Check(tokens[slot] == slot + 1,
				"fragment completion tokens increase monotonically");
		}
		Check(policy.BeginBatch(handles[3]) ==
			eVitaGxmVisibilityBatchBegin_Busy,
			"a fourth batch skips three busy banks without stalling");

		unsigned int queryCount = 0;
		Check(policy.Poll(handles[1], tokens[0], queryCount) ==
			eVitaGxmVisibilityPoll_Pending && queryCount == 0,
			"polling a later batch is nonblocking while fragments are pending");
		Check(policy.Poll(handles[0], tokens[2], queryCount) ==
			eVitaGxmVisibilityPoll_Ready && queryCount == 1,
			"a newer completed token also proves an older batch ready");
		const uint32_t firstGeneration = handles[0].mlGeneration;
		Check(policy.Release(handles[0]), "a ready bank can be released");
		Check(policy.BeginBatch(handles[3]) ==
			eVitaGxmVisibilityBatchBegin_Success &&
			handles[3].mlSlot == 0 &&
			handles[3].mlGeneration != firstGeneration,
			"reusing a bank advances its generation");
		Check(policy.Poll(handles[0], tokens[2], queryCount) ==
			eVitaGxmVisibilityPoll_Invalid,
			"a stale handle cannot observe a reused bank");
		policy.AbortActive();
	}

	void TestMisuseAndCapacity()
	{
		using namespace hpl;
		cVitaGxmVisibilityBatchPolicy policy;
		cVitaGxmVisibilityBatchHandle handle;
		Check(policy.BeginBatch(handle) ==
			eVitaGxmVisibilityBatchBegin_Success,
			"test batch begins");
		cVitaGxmVisibilityBatchHandle nested;
		Check(policy.BeginBatch(nested) ==
			eVitaGxmVisibilityBatchBegin_Misuse,
			"nested batches are rejected as misuse");
		policy.AbortActive();
		Check(!policy.HasActiveBatchForTest(),
			"misuse can be aborted fail-open");

		Check(policy.BeginBatch(handle) ==
			eVitaGxmVisibilityBatchBegin_Success,
			"a bank is reusable after an abort");
		for(unsigned int query = 0;
			query < kVitaGxmVisibilityQueriesPerSlot; ++query)
			RecordOneQuery(policy, handle, query,
				VitaGxmVisibilityBankIndex(handle.mlSlot, query));
		unsigned int query = 999;
		unsigned int bank = 999;
		Check(policy.BeginQuery(handle, query, bank) ==
			eVitaGxmVisibilityQueryBegin_Full,
			"a full bank fails without corrupting its completed queries");
		cVitaGxmVisibilityBatchHandle submitted;
		uint32_t token = 0;
		Check(policy.EndScene(submitted, token) ==
			eVitaGxmVisibilitySceneEnd_Submitted,
			"a completely filled bank remains submittable");
		unsigned int queryCount = 0;
		Check(policy.Poll(submitted, token, queryCount) ==
			eVitaGxmVisibilityPoll_Ready &&
			queryCount == kVitaGxmVisibilityQueriesPerSlot,
			"the full query count survives submission");
		Check(policy.Release(submitted), "the full bank releases");

		Check(policy.BeginBatch(handle) ==
			eVitaGxmVisibilityBatchBegin_Success,
			"unterminated-query test batch begins");
		Check(policy.BeginQuery(handle, query, bank) ==
			eVitaGxmVisibilityQueryBegin_Success,
			"unterminated query begins");
		Check(policy.EndScene(submitted, token) ==
			eVitaGxmVisibilitySceneEnd_Aborted &&
			!policy.HasActiveBatchForTest(),
			"scene end aborts an unterminated query fail-open");
	}

	void TestTokenAndResetSafety()
	{
		using namespace hpl;
		Check(!VitaGxmVisibilityTokenReached(0, 1),
			"zero does not satisfy the first token");
		Check(VitaGxmVisibilityTokenReached(7, 7) &&
			VitaGxmVisibilityTokenReached(8, 7),
			"equal and newer tokens satisfy completion");
		Check(!VitaGxmVisibilityTokenReached(6, 7),
			"an older token remains pending");
		Check(VitaGxmVisibilityTokenReached(1, UINT32_MAX),
			"completion comparison remains valid across wrap");

		cVitaGxmVisibilityBatchPolicy policy;
		cVitaGxmVisibilityBatchHandle handle;
		Check(policy.BeginBatch(handle) ==
			eVitaGxmVisibilityBatchBegin_Success,
			"reset test batch begins");
		RecordOneQuery(policy, handle, 0, 0);
		cVitaGxmVisibilityBatchHandle submitted;
		uint32_t token = 0;
		Check(policy.EndScene(submitted, token) ==
			eVitaGxmVisibilitySceneEnd_Submitted,
			"reset test batch submits");
		policy.Reset();
		unsigned int queryCount = 0;
		Check(policy.Poll(submitted, token, queryCount) ==
			eVitaGxmVisibilityPoll_Invalid,
			"reset invalidates every outstanding generation");
	}
}

int main()
{
	TestLayout();
	TestBankingAndGeneration();
	TestMisuseAndCapacity();
	TestTokenAndResetSafety();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita GXM visibility policy test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita GXM visibility policy tests passed\n";
	return EXIT_SUCCESS;
}
