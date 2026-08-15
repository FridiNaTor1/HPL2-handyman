/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxTouchUseLatch.h"

#include <iostream>

namespace
{
	bool Expect(bool abCondition, const char* asMessage)
	{
		if(abCondition) return true;
		std::cerr << asMessage << '\n';
		return false;
	}
}

int main()
{
	cLuxTouchUseLatch latch;
	if(!Expect(!latch.IsLatched() && !latch.IsAcquirePending(),
		"new latch must be idle")) return 1;

	// Empty-space and one-shot interactions never remain held.
	latch.Press();
	if(!Expect(latch.IsAcquirePending() && !latch.IsLatched(),
		"first tap must wait for gameplay confirmation")) return 1;
	latch.ResolveAcquire(false);
	if(!Expect(!latch.IsLatched() && !latch.IsAcquirePending(),
		"a miss must not latch Use")) return 1;

	// A confirmed object interaction remains held until the next tap.
	latch.Press();
	latch.ResolveAcquire(true);
	if(!Expect(latch.IsLatched() && !latch.IsAcquirePending(),
		"a confirmed hold must latch Use")) return 1;
	latch.Press();
	if(!Expect(!latch.IsLatched() && !latch.IsAcquirePending(),
		"a second tap must release Use")) return 1;

	// Lifecycle/state cancellation reports whether a live hold was released.
	latch.Press();
	latch.ResolveAcquire(true);
	if(!Expect(latch.Cancel(), "cancel must report a released latch")) return 1;
	if(!Expect(!latch.Cancel(), "cancel must emit at most one release")) return 1;

	latch.Press();
	if(!Expect(!latch.Cancel(),
		"canceling an unresolved tap must not report a held release")) return 1;

	latch.Press();
	latch.ResolveAcquire(true);
	latch.Reset();
	if(!Expect(!latch.IsLatched() && !latch.IsAcquirePending(),
		"reset must clear all touch Use state")) return 1;

	std::cout << "Touch Use latch tests passed\n";
	return 0;
}
