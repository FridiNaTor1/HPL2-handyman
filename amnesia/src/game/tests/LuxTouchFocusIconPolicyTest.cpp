/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxTouchFocusIconPolicy.h"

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
	if(!Expect(LuxTouchRoutesFocusIcon(true, true),
		"touch gameplay must route an active focus icon to Use")) return 1;
	if(!Expect(!LuxTouchRoutesFocusIcon(true, false),
		"idle touch gameplay must retain the dim fallback hand")) return 1;
	if(!Expect(!LuxTouchRoutesFocusIcon(false, true),
		"physical mouse gameplay must retain the centered focus icon")) return 1;

	std::cout << "Touch focus icon policy tests passed\n";
	return 0;
}
