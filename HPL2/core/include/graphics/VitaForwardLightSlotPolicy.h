/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_VITA_FORWARD_LIGHT_SLOT_POLICY_H
#define HPL_VITA_FORWARD_LIGHT_SLOT_POLICY_H

#include <cstddef>
#include <functional>

namespace hpl {

	/**
	 * Keeps a bounded set of forward-light slots stable across frames.
	 *
	 * IDs are opaque and are only compared for identity and deterministic tie
	 * breaking. The owner must call Reset when their lifetime domain (normally a
	 * world) changes. Select also purges retained IDs absent from its candidate
	 * set, while Purge supports eager removal when an object is destroyed. Select
	 * uses only fixed-size slot storage: it does not allocate or sort the complete
	 * candidate set.
	 */
	class cVitaForwardLightSlotPolicy
	{
	public:
		enum { kMaxSlots = 4 };

		struct cCandidate
		{
			cCandidate()
				: mpStableId(NULL), mlGameplayPriority(0), mfScore(0.0f),
				  mlStableOrder(0)
			{
			}

			cCandidate(const void *apStableId, int alGameplayPriority,
				float afScore, unsigned int alStableOrder)
				: mpStableId(apStableId),
				  mlGameplayPriority(alGameplayPriority), mfScore(afScore),
				  mlStableOrder(alStableOrder)
			{
			}

			const void *mpStableId;
			int mlGameplayPriority;
			float mfScore;
			unsigned int mlStableOrder;
		};

		explicit cVitaForwardLightSlotPolicy(unsigned int alSlotLimit = kMaxSlots)
			: mlSlotLimit(ClampSlotLimit(alSlotLimit))
		{
			Reset();
		}

		void Reset()
		{
			for(unsigned int i = 0; i < kMaxSlots; ++i)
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
			// The retail Vita policy owns exactly one direct-light slot. Resolve
			// that case in one candidate pass while preserving the same duplicate
			// normalization, priority ordering and 25-percent retention threshold
			// as the general four-slot algorithm below.
			if(mlSlotLimit == 1)
				return SelectOneSlot(apCandidates, alCandidateCount, apOutput);

			bool vRetained[kMaxSlots] = { false, false, false, false };
			for(unsigned int slot = 0; slot < mlSlotLimit; ++slot)
			{
				if(!mbOccupied[slot]) continue;
				cCandidate candidate;
				if(!FindStrongestCandidateForId(apCandidates,
					alCandidateCount, mvSlots[slot].mpStableId, candidate))
				{
					mvSlots[slot] = cCandidate();
					mbOccupied[slot] = false;
					continue;
				}
				mvSlots[slot] = candidate;
				vRetained[slot] = true;
			}

			const void *vConsumedIds[kMaxSlots] = { NULL, NULL, NULL, NULL };
			unsigned int lConsumedCount = 0;
			while(lConsumedCount < mlSlotLimit)
			{
				cCandidate candidate;
				if(!FindStrongestAvailableCandidate(apCandidates,
					alCandidateCount, vRetained, vConsumedIds,
					lConsumedCount, candidate))
					break;
				int lSlot = FindEmptySlot();
				if(lSlot < 0)
					lSlot = FindReplacementSlot(candidate, vRetained);
				if(lSlot < 0)
				{
					// Candidates are visited in the complete cStronger order.
					// Replacement eligibility only depends on its leading priority
					// and score fields, so once the strongest remaining candidate
					// cannot replace a retained slot, no weaker one can either.
					break;
				}
				mvSlots[(unsigned int)lSlot] = candidate;
				mbOccupied[(unsigned int)lSlot] = true;
				// A slot may change at most once per selection. This makes a fresh
				// selection choose the strongest N candidates and prevents a chain of
				// challengers from repeatedly evicting one retained light in one frame.
				vRetained[(unsigned int)lSlot] = false;
				vConsumedIds[lConsumedCount++] = candidate.mpStableId;
			}

			unsigned int lOutputCount = 0;
			for(unsigned int slot = 0; slot < mlSlotLimit; ++slot)
			{
				if(!mbOccupied[slot]) continue;
				if(apOutput != NULL) apOutput[lOutputCount] = mvSlots[slot];
				++lOutputCount;
			}
			return lOutputCount;
		}

		unsigned int GetSlotLimit() const { return mlSlotLimit; }
		void SetSlotLimit(unsigned int alSlotLimit)
		{
			const unsigned int lClamped = ClampSlotLimit(alSlotLimit);
			if(lClamped == mlSlotLimit) return;
			mlSlotLimit = lClamped;
			Reset();
		}
		bool IsSlotOccupied(unsigned int alSlot) const
		{
			return alSlot < mlSlotLimit && mbOccupied[alSlot];
		}
		const cCandidate& GetSlot(unsigned int alSlot) const
		{
			return mvSlots[alSlot];
		}

	private:
		struct cStronger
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

		static unsigned int ClampSlotLimit(unsigned int alSlotLimit)
		{
			if(alSlotLimit == 0) return 1;
			return alSlotLimit > (unsigned int)kMaxSlots ?
				(unsigned int)kMaxSlots : alSlotLimit;
		}

		static float NormalizeScore(float afScore)
		{
			return afScore >= 0.0f ? afScore : 0.0f;
		}

		static bool FindStrongestCandidateForId(
			const cCandidate *apCandidates, unsigned int alCandidateCount,
			const void *apStableId, cCandidate& aOutput)
		{
			if(apCandidates == NULL || apStableId == NULL) return false;
			bool bFound = false;
			cStronger stronger;
			for(unsigned int i = 0; i < alCandidateCount; ++i)
			{
				if(apCandidates[i].mpStableId != apStableId) continue;
				cCandidate candidate = apCandidates[i];
				candidate.mfScore = NormalizeScore(candidate.mfScore);
				if(!bFound || stronger(candidate, aOutput))
				{
					aOutput = candidate;
					bFound = true;
				}
			}
			return bFound;
		}

		static bool ContainsId(const void *const *apIds,
			unsigned int alIdCount, const void *apStableId)
		{
			for(unsigned int i = 0; i < alIdCount; ++i)
				if(apIds[i] == apStableId) return true;
			return false;
		}

		bool IsRetainedId(const bool *apRetained,
			const void *apStableId) const
		{
			for(unsigned int i = 0; i < mlSlotLimit; ++i)
				if(apRetained[i] && mbOccupied[i] &&
					mvSlots[i].mpStableId == apStableId)
					return true;
			return false;
		}

		bool FindStrongestAvailableCandidate(
			const cCandidate *apCandidates, unsigned int alCandidateCount,
			const bool *apRetained, const void *const *apConsumedIds,
			unsigned int alConsumedCount, cCandidate& aOutput) const
		{
			if(apCandidates == NULL) return false;
			bool bFound = false;
			cStronger stronger;
			for(unsigned int i = 0; i < alCandidateCount; ++i)
			{
				if(apCandidates[i].mpStableId == NULL ||
					IsRetainedId(apRetained, apCandidates[i].mpStableId) ||
					ContainsId(apConsumedIds, alConsumedCount,
						apCandidates[i].mpStableId))
					continue;
				cCandidate candidate = apCandidates[i];
				candidate.mfScore = NormalizeScore(candidate.mfScore);
				if(!bFound || stronger(candidate, aOutput))
				{
					aOutput = candidate;
					bFound = true;
				}
			}
			return bFound;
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
			// Gameplay lights are deliberately tiered (lantern, hand light,
			// darkness ambient). A lower tier must never evict a higher tier on
			// score alone: otherwise the higher tier immediately wins back the slot
			// on the next frame and the two lights visibly alternate.
			if(aChallenger.mlGameplayPriority !=
				aRetained.mlGameplayPriority)
			{
				return aChallenger.mlGameplayPriority >
					aRetained.mlGameplayPriority;
			}
			return aChallenger.mfScore > aRetained.mfScore * 1.25f;
		}

		unsigned int SelectOneSlot(const cCandidate *apCandidates,
			unsigned int alCandidateCount, cCandidate *apOutput)
		{
			const bool bHadRetained = mbOccupied[0];
			const void *pRetainedId = bHadRetained
				? mvSlots[0].mpStableId : NULL;
			bool bFoundRetained = false;
			bool bFoundChallenger = false;
			cCandidate retained;
			cCandidate challenger;
			cStronger stronger;

			if(apCandidates != NULL)
			{
				for(unsigned int i = 0; i < alCandidateCount; ++i)
				{
					if(apCandidates[i].mpStableId == NULL) continue;
					cCandidate candidate = apCandidates[i];
					candidate.mfScore = NormalizeScore(candidate.mfScore);
					if(bHadRetained && candidate.mpStableId == pRetainedId)
					{
						if(!bFoundRetained || stronger(candidate, retained))
							retained = candidate;
						bFoundRetained = true;
					}
					else
					{
						if(!bFoundChallenger || stronger(candidate, challenger))
							challenger = candidate;
						bFoundChallenger = true;
					}
				}
			}

			if(bFoundRetained)
			{
				mvSlots[0] = retained;
				mbOccupied[0] = true;
				if(bFoundChallenger && CanReplace(challenger, retained))
					mvSlots[0] = challenger;
			}
			else if(bFoundChallenger)
			{
				mvSlots[0] = challenger;
				mbOccupied[0] = true;
			}
			else
			{
				mvSlots[0] = cCandidate();
				mbOccupied[0] = false;
			}

			if(!mbOccupied[0]) return 0;
			if(apOutput != NULL) apOutput[0] = mvSlots[0];
			return 1;
		}

		int FindReplacementSlot(const cCandidate& aChallenger,
			const bool *apRetained) const
		{
			int lWeakest = -1;
			cStronger stronger;
			for(unsigned int i = 0; i < mlSlotLimit; ++i)
			{
				if(!apRetained[i] || !mbOccupied[i] ||
					!CanReplace(aChallenger, mvSlots[i]))
					continue;
				if(lWeakest < 0 || stronger(mvSlots[(unsigned int)lWeakest],
					mvSlots[i]))
					lWeakest = (int)i;
			}
			return lWeakest;
		}

		unsigned int mlSlotLimit;
		cCandidate mvSlots[kMaxSlots];
		bool mbOccupied[kMaxSlots];
	};

}

#endif
