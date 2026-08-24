/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_ENGINE_RENDER_FRAME_POLICY_H
#define HPL_ENGINE_RENDER_FRAME_POLICY_H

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

			if(afElapsedSinceLastRenderMicroseconds < 0.0) return true;
			return afElapsedSinceLastRenderMicroseconds *
				static_cast<double>(alMaxRenderFPS) >= 1000000.0;
		}

	private:
		bool mbHasRendered;
	};

}

#endif
