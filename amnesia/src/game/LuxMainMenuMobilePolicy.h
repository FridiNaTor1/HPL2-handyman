/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_MAIN_MENU_MOBILE_POLICY_H
#define LUX_MAIN_MENU_MOBILE_POLICY_H

struct cLuxMainMenuMobileSize
{
	cLuxMainMenuMobileSize(float afWidth = 0.0f, float afHeight = 0.0f)
		: mfWidth(afWidth), mfHeight(afHeight) {}

	float mfWidth;
	float mfHeight;
};

inline float LuxMainMenuMobileCanvasHeight()
{
	return 600.0f;
}

inline cLuxMainMenuMobileSize LuxMainMenuMobileCanvasSize(float afWidth,
	float afHeight)
{
	if(afWidth <= 0.0f || afHeight <= 0.0f)
		return cLuxMainMenuMobileSize();

	const float fMaxHeight = LuxMainMenuMobileCanvasHeight();
	if(afHeight <= fMaxHeight)
		return cLuxMainMenuMobileSize(afWidth, afHeight);

	const float fScale = fMaxHeight / afHeight;
	return cLuxMainMenuMobileSize(afWidth * fScale, fMaxHeight);
}

inline float LuxMainMenuMobileTopButtonWidth(float afSafeWidth)
{
	if(afSafeWidth <= 32.0f) return 0.0f;

	float fWidth = afSafeWidth * 0.4f;
	if(fWidth < 320.0f) fWidth = 320.0f;
	if(fWidth > 430.0f) fWidth = 430.0f;

	const float fSafeWidth = afSafeWidth - 32.0f;
	return fWidth < fSafeWidth ? fWidth : fSafeWidth;
}

inline float LuxMainMenuMobileTopButtonHeight(float afFontHeight)
{
	const float fFontHeight = afFontHeight > 0.0f ? afFontHeight : 0.0f;
	const float fScaledHeight = fFontHeight * 1.5f;
	return fScaledHeight > 50.0f ? fScaledHeight : 50.0f;
}

inline float LuxMainMenuMobileTopRowStep(float afButtonHeight)
{
	return afButtonHeight + 8.0f;
}

inline float LuxMainMenuMobileTopStartY(float afPreferredY,
	float afSafeTop, float afSafeHeight, int alRowCount,
	float afButtonHeight, float afRowStep)
{
	if(alRowCount <= 0 || afSafeHeight <= 0.0f)
		return afPreferredY;

	const float fMargin = 16.0f;
	const float fStackHeight = afButtonHeight +
		(alRowCount - 1) * afRowStep;
	float fMinY = afSafeTop + fMargin;
	float fMaxY = afSafeTop + afSafeHeight - fMargin - fStackHeight;
	if(fMaxY < fMinY) fMaxY = fMinY;
	if(afPreferredY < fMinY) return fMinY;
	if(afPreferredY > fMaxY) return fMaxY;
	return afPreferredY;
}

inline float LuxMainMenuMobileOptionsFontSize()
{
	return 15.0f;
}

inline float LuxMainMenuMobileOptionsButtonHeight()
{
	return 34.0f;
}

inline bool LuxMainMenuPlatformOwnsApplicationQuit(bool abAndroid,
	bool abVita)
{
	return abAndroid || abVita;
}

inline bool LuxMainMenuShowsApplicationQuit(bool abPlatformOwnsApplicationQuit)
{
	return abPlatformOwnsApplicationQuit == false;
}

inline bool LuxMainMenuUsesApplicationQuit(bool abPlatformOwnsApplicationQuit,
	bool abMapLoaded,
	bool abExitMenuDirectly)
{
	return LuxMainMenuShowsApplicationQuit(abPlatformOwnsApplicationQuit) &&
		(abMapLoaded == false || abExitMenuDirectly);
}

inline bool LuxMainMenuShowsExitToMainMenu(bool abPlatformOwnsApplicationQuit,
	bool abMapLoaded, bool abExitMenuDirectly)
{
	return abMapLoaded &&
		LuxMainMenuUsesApplicationQuit(abPlatformOwnsApplicationQuit, abMapLoaded,
			abExitMenuDirectly) == false;
}

#endif // LUX_MAIN_MENU_MOBILE_POLICY_H
