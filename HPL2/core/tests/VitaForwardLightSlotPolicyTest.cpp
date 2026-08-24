/*
 * Host-runnable regressions for stable bounded Vita forward-light slots.
 */

#include "graphics/VitaForwardLightSlotPolicy.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <new>
#include <string>
#include <vector>

namespace
{
	std::size_t gAllocationCount = 0;
}

void *operator new(std::size_t alSize) throw(std::bad_alloc)
{
	++gAllocationCount;
	void *pMemory = std::malloc(alSize == 0 ? 1 : alSize);
	if(pMemory == NULL) throw std::bad_alloc();
	return pMemory;
}

void *operator new[](std::size_t alSize) throw(std::bad_alloc)
{
	++gAllocationCount;
	void *pMemory = std::malloc(alSize == 0 ? 1 : alSize);
	if(pMemory == NULL) throw std::bad_alloc();
	return pMemory;
}

void operator delete(void *apMemory) throw()
{
	std::free(apMemory);
}

void operator delete[](void *apMemory) throw()
{
	std::free(apMemory);
}

namespace
{
	int gFailures = 0;
	int gIds[64];

	void Check(bool abCondition, const std::string& asMessage)
	{
		if(abCondition) return;
		std::cerr << "FAIL: " << asMessage << "\n";
		++gFailures;
	}

	typedef hpl::cVitaForwardLightSlotPolicy cPolicy;
	typedef cPolicy::cCandidate cCandidate;

	struct cReferenceStronger
	{
		bool operator()(const cCandidate& aA, const cCandidate& aB) const
		{
			if(aA.mlGameplayPriority != aB.mlGameplayPriority)
				return aA.mlGameplayPriority > aB.mlGameplayPriority;
			if(aA.mfScore != aB.mfScore) return aA.mfScore > aB.mfScore;
			if(aA.mlStableOrder != aB.mlStableOrder)
				return aA.mlStableOrder < aB.mlStableOrder;
			return std::less<const void *>()(aA.mpStableId, aB.mpStableId);
		}
	};

	class cReferencePolicy
	{
	public:
		explicit cReferencePolicy(unsigned int alSlotLimit)
			: mlSlotLimit(alSlotLimit == 0 ? 1 :
				(alSlotLimit > (unsigned int)cPolicy::kMaxSlots ?
				(unsigned int)cPolicy::kMaxSlots : alSlotLimit))
		{
			Reset();
		}

		void Reset()
		{
			for(unsigned int i = 0; i < cPolicy::kMaxSlots; ++i)
			{
				mvSlots[i] = cCandidate();
				mbOccupied[i] = false;
			}
		}

		bool Purge(const void *apStableId)
		{
			if(apStableId == NULL) return false;
			bool bPurged = false;
			for(unsigned int i = 0; i < mlSlotLimit; ++i)
			{
				if(mbOccupied[i] && mvSlots[i].mpStableId == apStableId)
				{
					mvSlots[i] = cCandidate();
					mbOccupied[i] = false;
					bPurged = true;
				}
			}
			return bPurged;
		}

		unsigned int Select(const cCandidate *apCandidates,
			unsigned int alCandidateCount, cCandidate *apOutput)
		{
			std::vector<cCandidate> candidates;
			NormalizeCandidates(apCandidates, alCandidateCount, candidates);
			std::sort(candidates.begin(), candidates.end(),
				cReferenceStronger());

			std::vector<bool> consumed(candidates.size(), false);
			bool retained[cPolicy::kMaxSlots] =
				{ false, false, false, false };
			for(unsigned int slot = 0; slot < mlSlotLimit; ++slot)
			{
				if(!mbOccupied[slot]) continue;
				const int candidate = FindCandidate(candidates,
					mvSlots[slot].mpStableId);
				if(candidate < 0)
				{
					mvSlots[slot] = cCandidate();
					mbOccupied[slot] = false;
					continue;
				}
				mvSlots[slot] = candidates[(std::size_t)candidate];
				consumed[(std::size_t)candidate] = true;
				retained[slot] = true;
			}

			for(std::size_t candidate = 0; candidate < candidates.size();
				++candidate)
			{
				if(consumed[candidate]) continue;
				int slot = FindEmptySlot();
				if(slot < 0)
					slot = FindReplacementSlot(candidates[candidate], retained);
				if(slot < 0) continue;
				mvSlots[(unsigned int)slot] = candidates[candidate];
				mbOccupied[(unsigned int)slot] = true;
				retained[(unsigned int)slot] = false;
			}

			unsigned int outputCount = 0;
			for(unsigned int slot = 0; slot < mlSlotLimit; ++slot)
			{
				if(!mbOccupied[slot]) continue;
				if(apOutput != NULL) apOutput[outputCount] = mvSlots[slot];
				++outputCount;
			}
			return outputCount;
		}

		unsigned int GetSlotLimit() const { return mlSlotLimit; }
		bool IsSlotOccupied(unsigned int alSlot) const
		{
			return alSlot < mlSlotLimit && mbOccupied[alSlot];
		}
		const cCandidate& GetSlot(unsigned int alSlot) const
		{
			return mvSlots[alSlot];
		}

	private:
		static float NormalizeScore(float afScore)
		{
			return afScore >= 0.0f ? afScore : 0.0f;
		}

		static int FindCandidate(const std::vector<cCandidate>& avCandidates,
			const void *apStableId)
		{
			for(std::size_t i = 0; i < avCandidates.size(); ++i)
				if(avCandidates[i].mpStableId == apStableId) return (int)i;
			return -1;
		}

		static void NormalizeCandidates(const cCandidate *apCandidates,
			unsigned int alCandidateCount,
			std::vector<cCandidate>& avOutput)
		{
			if(apCandidates == NULL) return;
			for(unsigned int i = 0; i < alCandidateCount; ++i)
			{
				if(apCandidates[i].mpStableId == NULL) continue;
				cCandidate candidate = apCandidates[i];
				candidate.mfScore = NormalizeScore(candidate.mfScore);
				const int existing = FindCandidate(avOutput,
					candidate.mpStableId);
				if(existing < 0)
					avOutput.push_back(candidate);
				else if(cReferenceStronger()(candidate,
					avOutput[(std::size_t)existing]))
					avOutput[(std::size_t)existing] = candidate;
			}
		}

		int FindEmptySlot() const
		{
			for(unsigned int i = 0; i < mlSlotLimit; ++i)
				if(!mbOccupied[i]) return (int)i;
			return -1;
		}

		static bool CanReplace(const cCandidate& aChallenger,
			const cCandidate& aRetained)
		{
			if(aChallenger.mlGameplayPriority !=
				aRetained.mlGameplayPriority)
			{
				return aChallenger.mlGameplayPriority >
					aRetained.mlGameplayPriority;
			}
			return aChallenger.mfScore > aRetained.mfScore * 1.25f;
		}

		int FindReplacementSlot(const cCandidate& aChallenger,
			const bool *apRetained) const
		{
			int weakest = -1;
			cReferenceStronger stronger;
			for(unsigned int i = 0; i < mlSlotLimit; ++i)
			{
				if(!apRetained[i] || !mbOccupied[i] ||
					!CanReplace(aChallenger, mvSlots[i]))
					continue;
				if(weakest < 0 || stronger(mvSlots[(unsigned int)weakest],
					mvSlots[i]))
					weakest = (int)i;
			}
			return weakest;
		}

		unsigned int mlSlotLimit;
		cCandidate mvSlots[cPolicy::kMaxSlots];
		bool mbOccupied[cPolicy::kMaxSlots];
	};

	bool CandidateEquals(const cCandidate& aA, const cCandidate& aB)
	{
		return aA.mpStableId == aB.mpStableId &&
			aA.mlGameplayPriority == aB.mlGameplayPriority &&
			aA.mfScore == aB.mfScore &&
			aA.mlStableOrder == aB.mlStableOrder;
	}

	bool Contains(const cCandidate *apSlots, unsigned int alCount,
		const void *apId)
	{
		for(unsigned int i = 0; i < alCount; ++i)
			if(apSlots[i].mpStableId == apId) return true;
		return false;
	}

	void ComparePolicies(const cPolicy& aActual,
		const cReferencePolicy& aExpected, const cCandidate *apActualOutput,
		const cCandidate *apExpectedOutput, unsigned int alActualCount,
		unsigned int alExpectedCount, const std::string& asContext)
	{
		Check(alActualCount == alExpectedCount,
			asContext + ": output count matches reference");
		const unsigned int count = alActualCount < alExpectedCount ?
			alActualCount : alExpectedCount;
		for(unsigned int i = 0; i < count; ++i)
			Check(CandidateEquals(apActualOutput[i], apExpectedOutput[i]),
				asContext + ": ordered output matches reference");
		for(unsigned int i = 0; i < aActual.GetSlotLimit(); ++i)
		{
			Check(aActual.IsSlotOccupied(i) == aExpected.IsSlotOccupied(i),
				asContext + ": occupancy matches reference");
			if(aActual.IsSlotOccupied(i) && aExpected.IsSlotOccupied(i))
				Check(CandidateEquals(aActual.GetSlot(i),
					aExpected.GetSlot(i)),
					asContext + ": retained slot matches reference");
		}
	}

	void TestInitialSelectionAndDeterminism()
	{
		cPolicy policy;
		cCandidate input[] = {
			cCandidate(&gIds[4], 0, 4.0f, 4),
			cCandidate(&gIds[2], 1, 1.0f, 2),
			cCandidate(&gIds[0], 0, 8.0f, 0),
			cCandidate(&gIds[3], 0, 5.0f, 3),
			cCandidate(&gIds[1], 0, 8.0f, 1)
		};
		cCandidate slots[cPolicy::kMaxSlots];
		const unsigned int count = policy.Select(input, 5, slots);
		Check(count == 4, "selection is bounded to four slots");
		Check(slots[0].mpStableId == &gIds[2] &&
			slots[1].mpStableId == &gIds[0] &&
			slots[2].mpStableId == &gIds[1] &&
			slots[3].mpStableId == &gIds[3],
			"initial selection uses priority, score, then stable order");

		cPolicy reordered;
		cCandidate reverse[] = {
			input[1], input[4], input[3], input[2], input[0]
		};
		cCandidate other[cPolicy::kMaxSlots];
		reordered.Select(reverse, 5, other);
		for(unsigned int i = 0; i < count; ++i)
			Check(CandidateEquals(slots[i], other[i]),
				"fresh selection is independent of input order");
	}

	void TestDuplicatesAndNegativeScores()
	{
		cPolicy policy;
		cCandidate input[] = {
			cCandidate(&gIds[0], 0, -50.0f, 12),
			cCandidate(&gIds[0], 1, -4.0f, 8),
			cCandidate(&gIds[0], 1, 3.0f, 10),
			cCandidate(NULL, 9, 1000.0f, 0),
			cCandidate(&gIds[1], 0, -1.0f, 1),
			cCandidate(&gIds[2], 0, 0.0f, 2),
			cCandidate(&gIds[3], -1, 100.0f, 3),
			cCandidate(&gIds[4], 0, 0.0f, 4),
			cCandidate(&gIds[5], 0, 0.0f, 5)
		};
		cCandidate slots[cPolicy::kMaxSlots];
		const unsigned int count = policy.Select(input, 9, slots);
		Check(count == 4, "duplicates still produce four unique slots");
		Check(slots[0].mpStableId == &gIds[0] &&
			slots[0].mlGameplayPriority == 1 && slots[0].mfScore == 3.0f,
			"strongest duplicate representation wins");
		Check(slots[1].mpStableId == &gIds[1] &&
			slots[1].mfScore == 0.0f,
			"negative scores normalize to zero");
		Check(!Contains(slots, count, NULL), "null identities are ignored");
	}

	void TestHysteresisAndPriority()
	{
		cPolicy policy(2);
		cCandidate slots[cPolicy::kMaxSlots];
		cCandidate initial[] = {
			cCandidate(&gIds[0], 0, 100.0f, 0),
			cCandidate(&gIds[1], 0, 80.0f, 1)
		};
		policy.Select(initial, 2, slots);

		cCandidate boundary[] = {
			initial[0], initial[1], cCandidate(&gIds[2], 0, 100.0f, 2)
		};
		policy.Select(boundary, 3, slots);
		Check(!Contains(slots, 2, &gIds[2]),
			"exactly 25 percent does not replace a retained slot");

		boundary[2].mfScore = 100.01f;
		policy.Select(boundary, 3, slots);
		Check(Contains(slots, 2, &gIds[2]) &&
			!Contains(slots, 2, &gIds[1]),
			"more than 25 percent replaces the weakest retained slot");

		cCandidate priority[] = {
			boundary[0], boundary[2], cCandidate(&gIds[3], 1, 0.0f, 3)
		};
		policy.Select(priority, 3, slots);
		Check(Contains(slots, 2, &gIds[3]),
			"higher gameplay priority replaces regardless of score");
	}

	void TestLowerPriorityCannotPingPong()
	{
		cPolicy policy(1);
		cCandidate slots[cPolicy::kMaxSlots];
		cCandidate frame[] = {
			cCandidate(&gIds[0], 2, 1.0f, 0),
			cCandidate(&gIds[1], 0, 1000.0f, 1)
		};
		for(unsigned int i = 0; i < 3; ++i)
		{
			const unsigned int count = policy.Select(frame, 2, slots);
			Check(count == 1 && slots[0].mpStableId == &gIds[0],
				"lower-priority high-score light cannot evict and ping-pong");
		}
	}

	void TestPurgeAndReset()
	{
		cPolicy policy(9);
		Check(policy.GetSlotLimit() == cPolicy::kMaxSlots,
			"slot limit clamps to four");
		cCandidate slots[cPolicy::kMaxSlots];
		cCandidate input[] = {
			cCandidate(&gIds[0], 0, 4.0f, 0),
			cCandidate(&gIds[1], 0, 3.0f, 1),
			cCandidate(&gIds[2], 0, 2.0f, 2)
		};
		policy.Select(input, 3, slots);
		Check(policy.Purge(&gIds[1]) && !policy.Purge(&gIds[1]),
			"explicit purge reports whether a retained ID was removed");
		Check(policy.Select(input, 1, slots) == 1 &&
			slots[0].mpStableId == &gIds[0],
			"selection purges IDs absent from the current candidate set");
		policy.Reset();
		for(unsigned int i = 0; i < policy.GetSlotLimit(); ++i)
			Check(!policy.IsSlotOccupied(i),
				"reset clears every retained slot");
		Check(policy.Select(NULL, 0, NULL) == 0,
			"empty selection remains valid after reset");
	}

	unsigned int NextRandom(unsigned int& alState)
	{
		alState = alState * 1664525u + 1013904223u;
		return alState;
	}

	void TestRandomizedReferenceEquivalence()
	{
		for(unsigned int requestedLimit = 0; requestedLimit <= 6;
			++requestedLimit)
		{
			cPolicy actual(requestedLimit);
			cReferencePolicy expected(requestedLimit);
			unsigned int randomState = 0x83d2e51bu + requestedLimit * 97u;
			for(unsigned int frame = 0; frame < 1200; ++frame)
			{
				if(frame != 0 && (NextRandom(randomState) % 71u) == 0u)
				{
					actual.Reset();
					expected.Reset();
				}
				if((NextRandom(randomState) % 43u) == 0u)
				{
					const void *id = &gIds[NextRandom(randomState) % 32u];
					Check(actual.Purge(id) == expected.Purge(id),
						"randomized purge result matches reference");
				}

				const unsigned int candidateCount =
					NextRandom(randomState) % 29u;
				std::vector<cCandidate> candidates;
				candidates.reserve(candidateCount);
				for(unsigned int i = 0; i < candidateCount; ++i)
				{
					const unsigned int idRoll = NextRandom(randomState) % 37u;
					const void *id = idRoll >= 32u ? NULL : &gIds[idRoll];
					const int priority =
						(int)(NextRandom(randomState) % 7u) - 3;
					const int scoreStep =
						(int)(NextRandom(randomState) % 401u) - 100;
					const float score = (float)scoreStep * 0.125f;
					const unsigned int stableOrder =
						NextRandom(randomState) % 19u;
					candidates.push_back(cCandidate(id, priority, score,
						stableOrder));
				}
				for(unsigned int i = candidateCount; i > 1; --i)
				{
					const unsigned int other = NextRandom(randomState) % i;
					std::swap(candidates[i - 1], candidates[other]);
				}

				cCandidate actualOutput[cPolicy::kMaxSlots];
				cCandidate expectedOutput[cPolicy::kMaxSlots];
				const cCandidate *input = candidates.empty() ? NULL :
					&candidates[0];
				const unsigned int actualCount = actual.Select(input,
					candidateCount, actualOutput);
				const unsigned int expectedCount = expected.Select(input,
					candidateCount, expectedOutput);
				ComparePolicies(actual, expected, actualOutput, expectedOutput,
					actualCount, expectedCount, "randomized sequence");
			}
		}
	}

	void TestSelectDoesNotAllocate()
	{
		cPolicy policy;
		cCandidate candidates[20];
		for(unsigned int i = 0; i < 20; ++i)
		{
			candidates[i] = cCandidate(&gIds[i % 13],
				(int)(i % 4), (float)(i * 3), 20 - i);
		}
		cCandidate output[cPolicy::kMaxSlots];
		policy.Select(candidates, 20, output);
		const std::size_t before = gAllocationCount;
		policy.Select(candidates, 20, output);
		const std::size_t after = gAllocationCount;
		Check(after == before,
			"Select performs no dynamic allocations on a crowded update");

		policy.Reset();
		const std::size_t freshBefore = gAllocationCount;
		policy.Select(candidates, 20, output);
		const std::size_t freshAfter = gAllocationCount;
		Check(freshAfter == freshBefore,
			"Select performs no dynamic allocations on a fresh selection");
	}

	void TestRuntimeProfileLimitReset()
	{
		cPolicy policy(4);
		cCandidate candidates[] = {
			cCandidate(&gIds[0], 0, 4.0f, 0),
			cCandidate(&gIds[1], 0, 3.0f, 1),
			cCandidate(&gIds[2], 0, 2.0f, 2),
			cCandidate(&gIds[3], 0, 1.0f, 3)
		};
		cCandidate output[cPolicy::kMaxSlots];
		Check(policy.Select(candidates, 4, output) == 4,
			"quality selection initially owns four slots");
		policy.SetSlotLimit(2);
		Check(policy.GetSlotLimit() == 2 &&
			!policy.IsSlotOccupied(0) && !policy.IsSlotOccupied(1) &&
			policy.Select(candidates, 4, output) == 2 &&
			output[0].mpStableId == &gIds[0] &&
			output[1].mpStableId == &gIds[1],
			"changing hardware profile resets retention and selects its strongest bounded set");
		policy.SetSlotLimit(0);
		Check(policy.GetSlotLimit() == 1 &&
			policy.Select(candidates, 4, output) == 1,
			"runtime profile limits retain the one-slot safety clamp");
	}
}

int main()
{
	TestInitialSelectionAndDeterminism();
	TestDuplicatesAndNegativeScores();
	TestHysteresisAndPriority();
	TestLowerPriorityCannotPingPong();
	TestPurgeAndReset();
	TestRandomizedReferenceEquivalence();
	TestSelectDoesNotAllocate();
	TestRuntimeProfileLimitReset();
	if(gFailures != 0)
	{
		std::cerr << gFailures << " Vita forward light slot test(s) failed\n";
		return EXIT_FAILURE;
	}
	std::cout << "Vita forward light slot policy tests passed\n";
	return EXIT_SUCCESS;
}
