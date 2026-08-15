/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_JOURNAL_TOUCH_POLICY_H
#define LUX_JOURNAL_TOUCH_POLICY_H

enum eLuxJournalTouchOpenTarget
{
	eLuxJournalTouchOpenTarget_Main,
	eLuxJournalTouchOpenTarget_LatestUnread
};

inline float LuxJournalTouchIdleAlpha()
{
	return 0.65f;
}

inline float LuxJournalTouchNotificationStartAlpha(float afCurrentAlpha)
{
	return afCurrentAlpha < LuxJournalTouchIdleAlpha() ?
		LuxJournalTouchIdleAlpha() : afCurrentAlpha;
}

inline bool LuxJournalTouchShouldNotify(bool abHasUnreadEntry)
{
	return abHasUnreadEntry;
}

inline bool LuxJournalTouchShouldGlow(bool abHasUnreadEntry)
{
	return abHasUnreadEntry;
}

inline bool LuxJournalTouchButtonIsInteractive(bool abHasIcon,
	bool abHasJournal)
{
	return abHasIcon && abHasJournal;
}

inline eLuxJournalTouchOpenTarget LuxJournalTouchOpenTarget(
	bool abHasUnreadEntry)
{
	return abHasUnreadEntry ? eLuxJournalTouchOpenTarget_LatestUnread :
		eLuxJournalTouchOpenTarget_Main;
}

#endif // LUX_JOURNAL_TOUCH_POLICY_H
