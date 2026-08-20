/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "../LuxVitaLeanMode.h"

#include <cstdlib>
#include <iostream>

namespace
{
	void Require(bool abCondition, const char* apMessage)
	{
		if(abCondition) return;
		std::cerr << "FAILED: " << apMessage << '\n';
		std::exit(1);
	}
}

int main()
{
	Require(LuxVitaLeanModeFromInt(0) == eLuxVitaLeanMode_RearTouch,
		"rear touch must remain the zero/default persisted value");
	Require(LuxVitaLeanModeFromInt(1) == eLuxVitaLeanMode_Motion,
		"the motion persisted value must round trip");
	Require(LuxVitaLeanModeFromInt(-1) == eLuxVitaLeanMode_RearTouch,
		"negative config corruption must fail safe to rear touch");
	Require(LuxVitaLeanModeFromInt(42) == eLuxVitaLeanMode_RearTouch,
		"unknown future values must fail safe to rear touch");
	Require(LuxVitaLeanModeToInt(eLuxVitaLeanMode_RearTouch) == 0,
		"rear touch must serialize as zero");
	Require(LuxVitaLeanModeToInt(eLuxVitaLeanMode_Motion) == 1,
		"motion must serialize as one");

	std::cout << "Lux Vita lean-mode tests passed\n";
	return 0;
}
