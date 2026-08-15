/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxJournalTouchPolicy.h"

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
	if(!Expect(LuxJournalTouchIdleAlpha() > 0.0f,
		"the touch journal button must remain visible while idle")) return 1;
	if(!Expect(LuxJournalTouchNotificationStartAlpha(0.0f) ==
		LuxJournalTouchIdleAlpha() &&
		LuxJournalTouchNotificationStartAlpha(0.9f) == 0.9f,
		"starting a notification must never hide or dim the touch button"))
	{
		return 1;
	}
	if(!Expect(!LuxJournalTouchShouldNotify(false) &&
		LuxJournalTouchShouldNotify(true),
		"only an unread entry may start the touch notification")) return 1;
	if(!Expect(!LuxJournalTouchShouldGlow(false),
		"a read journal must not blink or use additive glow")) return 1;
	if(!Expect(LuxJournalTouchShouldGlow(true),
		"an unread entry must enable the attention glow")) return 1;

	if(!Expect(LuxJournalTouchButtonIsInteractive(true, true),
		"the visible journal button must remain tappable without unread state"))
	{
		return 1;
	}
	if(!Expect(!LuxJournalTouchButtonIsInteractive(false, true) &&
		!LuxJournalTouchButtonIsInteractive(true, false),
		"the touch hit target requires both its icon and journal owner"))
	{
		return 1;
	}

	if(!Expect(LuxJournalTouchOpenTarget(false) ==
		eLuxJournalTouchOpenTarget_Main,
		"a read journal button must open the normal journal view")) return 1;
	if(!Expect(LuxJournalTouchOpenTarget(true) ==
		eLuxJournalTouchOpenTarget_LatestUnread,
		"an unread journal button must open the exact latest entry")) return 1;

	std::cout << "Journal touch policy tests passed\n";
	return 0;
}
