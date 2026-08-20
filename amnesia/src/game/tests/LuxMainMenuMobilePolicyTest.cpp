/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxMainMenuMobilePolicy.h"

#include <cmath>
#include <iostream>

namespace
{
	bool Expect(bool abCondition, const char* asMessage)
	{
		if(abCondition) return true;
		std::cerr << asMessage << '\n';
		return false;
	}

	bool Near(float afA, float afB)
	{
		return std::fabs(afA - afB) < 0.01f;
	}
}

int main()
{
	cLuxMainMenuMobileSize size = LuxMainMenuMobileCanvasSize(3120.0f, 1440.0f);
	if(!Expect(Near(size.mfWidth, 1300.0f) && Near(size.mfHeight, 600.0f),
		"high-density menu canvases must cap at 600 units without changing aspect"))
	{
		return 1;
	}

	size = LuxMainMenuMobileCanvasSize(2400.0f, 1080.0f);
	if(!Expect(Near(size.mfWidth, 1333.333f) && Near(size.mfHeight, 600.0f),
		"wide phone menu canvases must preserve their drawable aspect")) return 1;

	size = LuxMainMenuMobileCanvasSize(800.0f, 480.0f);
	if(!Expect(Near(size.mfWidth, 800.0f) && Near(size.mfHeight, 480.0f),
		"small menu canvases must never be upscaled")) return 1;

	size = LuxMainMenuMobileCanvasSize(0.0f, 1080.0f);
	if(!Expect(size.mfWidth == 0.0f && size.mfHeight == 0.0f,
		"invalid drawable dimensions must have a stable empty result")) return 1;

	if(!Expect(Near(LuxMainMenuMobileTopButtonWidth(1066.667f), 426.667f) &&
		Near(LuxMainMenuMobileTopButtonWidth(2000.0f), 430.0f) &&
		Near(LuxMainMenuMobileTopButtonWidth(700.0f), 320.0f) &&
		Near(LuxMainMenuMobileTopButtonWidth(300.0f), 268.0f),
		"top-menu buttons must be broad touch targets while staying in the safe area"))
	{
		return 1;
	}

	const float fButtonHeight = LuxMainMenuMobileTopButtonHeight(30.0f);
	const float fRowStep = LuxMainMenuMobileTopRowStep(fButtonHeight);
	if(!Expect(Near(fButtonHeight, 50.0f) && Near(fRowStep, 58.0f),
		"top-menu rows must provide a minimum 50-unit touch target and separation"))
	{
		return 1;
	}

	if(!Expect(Near(LuxMainMenuMobileTopStartY(300.0f, 0.0f, 600.0f,
		5, fButtonHeight, fRowStep), 300.0f) &&
		Near(LuxMainMenuMobileTopStartY(400.0f, 0.0f, 600.0f,
		5, fButtonHeight, fRowStep), 302.0f),
		"top-menu stacks must keep their preferred anchor when possible and fit otherwise"))
	{
		return 1;
	}

	if(!Expect(LuxMainMenuMobileOptionsFontSize() == 15.0f &&
		LuxMainMenuMobileOptionsButtonHeight() == 34.0f,
		"mobile options sizing must stay conservative inside the 460-unit window"))
	{
		return 1;
	}

	if(!Expect(!LuxMainMenuPlatformOwnsApplicationQuit(false, false) &&
		LuxMainMenuPlatformOwnsApplicationQuit(true, false) &&
		LuxMainMenuPlatformOwnsApplicationQuit(false, true) &&
		LuxMainMenuPlatformOwnsApplicationQuit(true, true),
		"Android and Vita must both delegate application closing to the platform"))
	{
		return 1;
	}

	if(!Expect(!LuxMainMenuShowsApplicationQuit(true) &&
		LuxMainMenuShowsApplicationQuit(false),
		"platform-owned closing must hide redundant application Quit"))
	{
		return 1;
	}
	if(!Expect(!LuxMainMenuUsesApplicationQuit(true, false, false) &&
		!LuxMainMenuUsesApplicationQuit(true, true, true) &&
		LuxMainMenuShowsExitToMainMenu(true, true, true),
		"Android/Vita maps must retain Exit to Main Menu in direct-exit sessions"))
	{
		return 1;
	}
	if(!Expect(LuxMainMenuUsesApplicationQuit(false, false, false) &&
		LuxMainMenuUsesApplicationQuit(false, true, true) &&
		!LuxMainMenuShowsExitToMainMenu(false, true, true) &&
		LuxMainMenuShowsExitToMainMenu(false, true, false),
		"desktop application-exit and Exit to Main Menu behavior must remain unchanged"))
	{
		return 1;
	}

	std::cout << "Main-menu mobile policy tests passed\n";
	return 0;
}
