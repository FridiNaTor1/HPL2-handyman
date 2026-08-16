/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_TOUCH_HUD_VISUAL_POLICY_H
#define LUX_TOUCH_HUD_VISUAL_POLICY_H

#include <cmath>

inline int LuxTouchControlBackingResolution()
{
	return 256;
}

inline float LuxTouchControlBackingAlpha(int alX, int alY, int alSize)
{
	if(alSize <= 0 || alX < 0 || alY < 0 ||
		alX >= alSize || alY >= alSize) return 0.0f;

	const float fCenter = (float)alSize * 0.5f;
	const float fX = (float)alX + 0.5f - fCenter;
	const float fY = (float)alY + 0.5f - fCenter;
	const float fDistance = std::sqrt(fX * fX + fY * fY);
	const float fOuterRadius = fCenter - 0.5f;
	const float fFeatherWidth = 1.5f;
	const float fAlpha = (fOuterRadius - fDistance) / fFeatherWidth;

	if(fAlpha <= 0.0f) return 0.0f;
	if(fAlpha >= 1.0f) return 1.0f;
	return fAlpha;
}

inline float LuxTouchIconVisualDiameter(float afButtonDiameter)
{
	return afButtonDiameter > 0.0f ? afButtonDiameter * 0.72f : 0.0f;
}

#endif // LUX_TOUCH_HUD_VISUAL_POLICY_H
