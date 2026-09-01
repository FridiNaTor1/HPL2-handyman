/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_ENGINE_RENDER_FRAME_POLICY_H
#define HPL_ENGINE_RENDER_FRAME_POLICY_H

#include <limits>

namespace hpl {

	/**
	 * A non-blocking render-start rate gate driven by the high-resolution timer
	 * that the engine resets immediately before each admitted frame.
	 *
	 * This policy never sleeps and never advances more than one interval after
	 * a late frame.  The engine can therefore keep its fixed-rate logic loop
	 * independent from a lower presentation rate without issuing catch-up
	 * renders. A microsecond interval avoids millisecond quantization turning an
	 * intended 30 FPS cadence into 20 FPS, while an already-slow 7-10 FPS frame
	 * is always admitted instead of being skipped by a logic-tick divider.
	 */
	class cEngineRenderFramePolicy
	{
	public:
		enum
		{
			/** Leave the final part of a capped Vita frame to the engine loop.
			 * This avoids putting the main thread back on the scheduler close to
			 * its deadline while still yielding for almost all of a light frame. */
			kFinalSpinMicroseconds = 2000
		};

		cEngineRenderFramePolicy()
			: mbHasRendered(false)
		{
		}

		void Reset()
		{
			mbHasRendered = false;
		}

		bool ShouldRender(double afElapsedSinceLastRenderMicroseconds,
			int alMaxRenderFPS)
		{
			if(alMaxRenderFPS <= 0) return true;

			if(mbHasRendered == false)
			{
				mbHasRendered = true;
				return true;
			}

			if(!(afElapsedSinceLastRenderMicroseconds >= 0.0)) return true;
			return afElapsedSinceLastRenderMicroseconds *
				static_cast<double>(alMaxRenderFPS) >= 1000000.0;
		}

		/**
		 * Return one deadline-aware coarse delay for a frame which is not due.
		 * The caller rechecks the timer after waking and busy-polls only inside
		 * the short final window. Truncating the request is intentional: the
		 * coarse delay must never request time at or beyond the deadline.
		 */
		static unsigned int GetCoarseSleepMicroseconds(
			double afElapsedSinceLastRenderMicroseconds,
			int alMaxRenderFPS)
		{
			if(alMaxRenderFPS <= 0 ||
				!(afElapsedSinceLastRenderMicroseconds >= 0.0))
			{
				return 0;
			}

			const double fIntervalMicroseconds =
				1000000.0 / static_cast<double>(alMaxRenderFPS);
			const double fCoarseSleepMicroseconds =
				fIntervalMicroseconds -
				afElapsedSinceLastRenderMicroseconds -
				static_cast<double>(kFinalSpinMicroseconds);
			if(fCoarseSleepMicroseconds < 1.0) return 0;

			// One frame interval is the upper bound. Saturating also keeps an
			// invalid non-finite input from reaching the platform delay API.
			if(fCoarseSleepMicroseconds > 1000000.0) return 1000000u;
			return static_cast<unsigned int>(fCoarseSleepMicroseconds);
		}

		/**
		 * Conservatively estimate how long the millisecond logic clock can stay
		 * below its next strict-greater-than deadline. The current SDL tick may
		 * already be almost one millisecond old, so one whole tick is excluded.
		 */
		static double GetLogicIdleLowerBoundMicroseconds(
			double afNextLogicUpdateMilliseconds,
			unsigned int alApplicationTimeMilliseconds)
		{
			if(!(afNextLogicUpdateMilliseconds >= 0.0) ||
				afNextLogicUpdateMilliseconds > 4294967294.0 ||
				alApplicationTimeMilliseconds >= 4294967294u)
			{
				return 0.0;
			}

			const unsigned int lNextObservableTick =
				static_cast<unsigned int>(
					afNextLogicUpdateMilliseconds) + 1u;
			if(lNextObservableTick <= alApplicationTimeMilliseconds + 1u)
				return 0.0;
			return static_cast<double>(lNextObservableTick -
				alApplicationTimeMilliseconds - 1u) * 1000.0;
		}

		/**
		 * Return a Vita idle delay which cannot intentionally cross either the
		 * next fixed-logic deadline or the next render deadline. Scheduler
		 * oversleep remains possible, so the same final-spin guard is retained.
		 */
		static unsigned int GetIdleCoarseSleepMicroseconds(
			double afElapsedSinceLastRenderMicroseconds,
			int alMaxRenderFPS,
			double afNextLogicUpdateMilliseconds,
			unsigned int alApplicationTimeMilliseconds)
		{
			if(alMaxRenderFPS <= 0 ||
				!(afElapsedSinceLastRenderMicroseconds >= 0.0) ||
				!(afElapsedSinceLastRenderMicroseconds <=
					std::numeric_limits<double>::max()))
			{
				return 0;
			}

			const double fRenderRemainingMicroseconds =
				1000000.0 / static_cast<double>(alMaxRenderFPS) -
				afElapsedSinceLastRenderMicroseconds;
			const double fLogicRemainingMicroseconds =
				GetLogicIdleLowerBoundMicroseconds(
					afNextLogicUpdateMilliseconds,
					alApplicationTimeMilliseconds);
			if(fLogicRemainingMicroseconds <= 0.0)
			{
				return 0;
			}

			// A render which is already due is still unreachable while the legacy
			// fixed-update gate is closed. In that state the logic deadline is the
			// only useful wake-up point; spinning until it wastes an entire Vita core.
			const double fEarliestDeadlineMicroseconds =
				fRenderRemainingMicroseconds > 0.0 &&
				fRenderRemainingMicroseconds < fLogicRemainingMicroseconds
					? fRenderRemainingMicroseconds : fLogicRemainingMicroseconds;
			const double fCoarseSleepMicroseconds =
				fEarliestDeadlineMicroseconds -
				static_cast<double>(kFinalSpinMicroseconds);
			if(fCoarseSleepMicroseconds < 1.0) return 0;
			if(fCoarseSleepMicroseconds > 1000000.0) return 1000000u;
			return static_cast<unsigned int>(fCoarseSleepMicroseconds);
		}

	private:
		bool mbHasRendered;
	};

}

#endif
