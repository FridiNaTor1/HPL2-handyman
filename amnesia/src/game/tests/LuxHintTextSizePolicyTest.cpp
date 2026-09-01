/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "../LuxHintTextSizePolicy.h"

#include <cmath>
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

	bool Near(float afA, float afB)
	{
		return std::fabs(afA - afB) < 0.001f;
	}
}

int main()
{
	Require(LuxHintTextSizeDefault(false) == eLuxHintTextSize_Small,
		"desktop and Android must preserve the original Small default");
	Require(LuxHintTextSizeDefault(true) == eLuxHintTextSize_Medium,
		"Vita must default missing settings to Medium");

	for(int i = eLuxHintTextSize_Small; i < eLuxHintTextSize_LastEnum; ++i)
	{
		const eLuxHintTextSize size = static_cast<eLuxHintTextSize>(i);
		Require(LuxHintTextSizeFromConfig(i, false) == size &&
			LuxHintTextSizeFromConfig(i, true) == size,
			"valid persisted choices must override either platform default");
		Require(LuxHintTextSizeToConfig(size) == i,
			"valid hint-size choices must round trip through the config value");
	}

	Require(LuxHintTextSizeFromConfig(-1, false) == eLuxHintTextSize_Small &&
		LuxHintTextSizeFromConfig(99, false) == eLuxHintTextSize_Small,
		"invalid desktop/Android settings must repair to Small");
	Require(LuxHintTextSizeFromConfig(-1, true) == eLuxHintTextSize_Medium &&
		LuxHintTextSizeFromConfig(99, true) == eLuxHintTextSize_Medium,
		"invalid Vita settings must repair to Medium");

	Require(Near(LuxHintTextSizeScale(eLuxHintTextSize_Small), 1.0f) &&
		Near(LuxHintTextSizeScale(eLuxHintTextSize_Medium), 1.25f) &&
		Near(LuxHintTextSizeScale(eLuxHintTextSize_Large), 1.5f),
		"Small must preserve authored sizing while larger choices scale predictably");

	std::cout << "Lux hint text-size policy tests passed\n";
	return 0;
}
