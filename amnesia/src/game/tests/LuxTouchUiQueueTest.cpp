/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxTouchUiQueue.h"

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
	cLuxTouchUiQueue queue;

	// A low-frame-rate tap must retain both edges in their original order.
	queue.BeginPoll();
	queue.FingerDown(7, 0.25f, 0.50f);
	queue.FingerUp(7, 0.25f, 0.50f);
	const std::vector<cLuxTouchUiEvent>& quickTap = queue.GetEvents();
	if(!Expect(quickTap.size() == 2, "same-poll tap must retain both events")) return 1;
	if(!Expect(quickTap[0].mType == eLuxTouchUiEvent_Down &&
		quickTap[1].mType == eLuxTouchUiEvent_Up,
		"same-poll tap order must be Down then Up")) return 1;
	if(!Expect(!queue.HasActiveFinger(), "finger must be released after quick tap")) return 1;

	// Only one finger owns GUI pointer input at a time.
	queue.BeginPoll();
	queue.FingerDown(11, 0.10f, 0.20f);
	queue.FingerDown(12, 0.80f, 0.90f);
	queue.FingerMotion(12, 0.70f, 0.80f);
	queue.FingerMotion(11, 0.20f, 0.30f);
	queue.FingerUp(12, 0.70f, 0.80f);
	queue.FingerUp(11, 0.20f, 0.30f);
	const std::vector<cLuxTouchUiEvent>& primary = queue.GetEvents();
	if(!Expect(primary.size() == 3, "secondary finger events must be ignored")) return 1;
	if(!Expect(primary[0].mType == eLuxTouchUiEvent_Down &&
		primary[1].mType == eLuxTouchUiEvent_Motion &&
		primary[2].mType == eLuxTouchUiEvent_Up,
		"primary finger event sequence is incorrect")) return 1;

	queue.Reset();
	if(!Expect(queue.GetEvents().empty() && !queue.HasActiveFinger(),
		"reset must clear queued UI input")) return 1;

	std::cout << "Touch UI queue tests passed\n";
	return 0;
}
