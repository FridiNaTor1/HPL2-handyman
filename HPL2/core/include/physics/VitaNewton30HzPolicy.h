/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_VITA_NEWTON_30HZ_POLICY_H
#define HPL_VITA_NEWTON_30HZ_POLICY_H

namespace hpl {

	struct cVitaNewton30HzStepDecision
	{
		cVitaNewton30HzStepDecision(bool abSolveDue = true,
			unsigned int alForceSampleCount = 1u, float afTimeStep = 0.0f)
			: mbSolveDue(abSolveDue),
			  mlForceSampleCount(alForceSampleCount), mfTimeStep(afTimeStep)
		{
		}

		bool mbSolveDue;
		unsigned int mlForceSampleCount;
		float mfTimeStep;
	};

	/*
	 * Diagnostics-only cadence state. The engine still advances gameplay,
	 * input, cameras, characters, controllers and force producers at 60 Hz.
	 * This policy only combines pairs of those samples into one Newton solve.
	 */
	class cVitaNewton30HzCadence
	{
	public:
		cVitaNewton30HzCadence()
			: mbEnabled(false), mbSolveNextTick(false),
			  mlPendingForceSamples(0u)
		{
		}

		void SetEnabled(bool abEnabled)
		{
			if(mbEnabled == abEnabled) return;
			mbEnabled = abEnabled;
			Reset();
		}

		bool IsEnabled() const { return mbEnabled; }

		void Reset()
		{
			// Starting with a skipped tick guarantees that the first 30 Hz solve
			// owns two complete 60 Hz force/controller samples.
			mbSolveNextTick = false;
			mlPendingForceSamples = 0u;
		}

		cVitaNewton30HzStepDecision BeginTick(float afFixedTimeStep)
		{
			if(!mbEnabled)
				return cVitaNewton30HzStepDecision(true, 1u, afFixedTimeStep);

			if(mlPendingForceSamples < 2u) ++mlPendingForceSamples;
			mbSolveNextTick = !mbSolveNextTick;
			return cVitaNewton30HzStepDecision(mbSolveNextTick == false,
				mlPendingForceSamples, afFixedTimeStep * 2.0f);
		}

		void CompleteTick(const cVitaNewton30HzStepDecision& aDecision,
			bool abSolved, bool abHadNewtonWork)
		{
			if(!mbEnabled) return;
			// No-work cadence slots must not leave a stale divisor behind. Work
			// that arrives on the following skipped tick begins a fresh pair.
			if(abSolved || (aDecision.mbSolveDue && !abHadNewtonWork))
				mlPendingForceSamples = 0u;
		}

		static float ExternalForceScale(unsigned int alSampleCount)
		{
			return alSampleCount > 0u
				? 1.0f / static_cast<float>(alSampleCount) : 1.0f;
		}

	private:
		bool mbEnabled;
		bool mbSolveNextTick;
		unsigned int mlPendingForceSamples;
	};
}

#endif
