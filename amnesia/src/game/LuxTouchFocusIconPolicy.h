/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_TOUCH_FOCUS_ICON_POLICY_H
#define LUX_TOUCH_FOCUS_ICON_POLICY_H

inline bool LuxTouchRoutesFocusIcon(bool abTouchGameplay,
	bool abHasFocusIcon)
{
	return abTouchGameplay && abHasFocusIcon;
}

#endif // LUX_TOUCH_FOCUS_ICON_POLICY_H
