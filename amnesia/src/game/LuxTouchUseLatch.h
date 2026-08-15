/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_TOUCH_USE_LATCH_H
#define LUX_TOUCH_USE_LATCH_H

// Keeps the touch-specific Use toggle independent from the engine input
// action. A first tap is only a candidate until gameplay confirms that the
// interaction entered an object-hold state. A second tap releases it.
class cLuxTouchUseLatch
{
public:
	cLuxTouchUseLatch()
		: mbLatched(false), mbAcquirePending(false)
	{
	}

	void Press()
	{
		if(mbLatched || mbAcquirePending)
		{
			mbLatched = false;
			mbAcquirePending = false;
		}
		else
		{
			mbAcquirePending = true;
		}
	}

	void ResolveAcquire(bool abHoldAcquired)
	{
		if(mbAcquirePending == false) return;

		mbLatched = abHoldAcquired;
		mbAcquirePending = false;
	}

	bool Cancel()
	{
		const bool bWasLatched = mbLatched;
		mbLatched = false;
		mbAcquirePending = false;
		return bWasLatched;
	}

	void Reset()
	{
		mbLatched = false;
		mbAcquirePending = false;
	}

	bool IsLatched() const { return mbLatched; }
	bool IsAcquirePending() const { return mbAcquirePending; }

private:
	bool mbLatched;
	bool mbAcquirePending;
};

#endif // LUX_TOUCH_USE_LATCH_H
