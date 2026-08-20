/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_LEAN_MODE_H
#define LUX_VITA_LEAN_MODE_H

// Values are persisted in the user's Input section. Keep Rear Touch at zero
// so old and missing configs retain the Vita's default control scheme.
enum eLuxVitaLeanMode
{
	eLuxVitaLeanMode_RearTouch = 0,
	eLuxVitaLeanMode_Motion = 1
};

inline eLuxVitaLeanMode LuxVitaLeanModeFromInt(int alValue)
{
	return alValue == eLuxVitaLeanMode_Motion ?
		eLuxVitaLeanMode_Motion : eLuxVitaLeanMode_RearTouch;
}

inline int LuxVitaLeanModeToInt(eLuxVitaLeanMode aMode)
{
	return aMode == eLuxVitaLeanMode_Motion ? 1 : 0;
}

#endif // LUX_VITA_LEAN_MODE_H
