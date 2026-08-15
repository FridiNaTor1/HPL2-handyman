/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "LuxImageTrailPolicy.h"
#include "graphics/PostEffect_ImageTrail.h"

#include <cmath>
#include <iostream>
#include <limits>

namespace
{
	bool NearlyEqual(double afA, double afB, double afEpsilon = 0.000001)
	{
		return std::fabs(afA - afB) <= afEpsilon;
	}

	bool Expect(bool abCondition, const char* asMessage)
	{
		if(abCondition) return true;
		std::cerr << asMessage << '\n';
		return false;
	}
}

int main()
{
	if(!Expect(LuxClampImageTrailAmountScale(-1.0f, 0.5f) == 0.0f,
		"negative scales must clamp to zero")) return 1;
	if(!Expect(LuxClampImageTrailAmountScale(2.0f, 0.5f) == 1.0f,
		"scales above one must clamp to one")) return 1;
	if(!Expect(LuxClampImageTrailAmountScale(
		std::numeric_limits<float>::quiet_NaN(), 0.5f) == 0.5f,
		"invalid configuration must use the supplied fallback")) return 1;

	const float fAuthoredAmount = 2.0f;
	if(!Expect(LuxScaledImageTrailAmount(fAuthoredAmount, 1.0f) ==
		fAuthoredAmount,
		"desktop scale one must preserve the authored amount exactly")) return 1;
	if(!Expect(LuxScaledImageTrailAmount(fAuthoredAmount, 0.5f) == 1.0f,
		"the Android default must halve the visual amount")) return 1;
	if(!Expect(LuxScaledImageTrailAmount(fAuthoredAmount, 0.0f) == 0.0f,
		"zero scale must remove temporal history")) return 1;
	if(!Expect(LuxScaledImageTrailAmount(-1.0f, 0.5f) == 0.0f,
		"invalid authored amounts must not create history")) return 1;

	const float fScaledAmount = LuxScaledImageTrailAmount(
		fAuthoredAmount, 0.5f);
	const float fAlpha30 = hpl::PostEffectImageTrailSourceAlpha(
		fScaledAmount, 1.0f / 30.0f);
	const float fAlpha60 = hpl::PostEffectImageTrailSourceAlpha(
		fScaledAmount, 1.0f / 60.0f);
	const float fAlpha120 = hpl::PostEffectImageTrailSourceAlpha(
		fScaledAmount, 1.0f / 120.0f);
	const float fAlpha240 = hpl::PostEffectImageTrailSourceAlpha(
		fScaledAmount, 1.0f / 240.0f);
	const double fRetention30 = std::pow(1.0 - fAlpha30, 30.0);
	const double fRetention60 = std::pow(1.0 - fAlpha60, 60.0);
	const double fRetention120 = std::pow(1.0 - fAlpha120, 120.0);
	const double fRetention240 = std::pow(1.0 - fAlpha240, 240.0);

	if(!Expect(NearlyEqual(fRetention30, fRetention60) &&
		NearlyEqual(fRetention30, fRetention120) &&
		NearlyEqual(fRetention30, fRetention240),
		"scaled image-trail decay must remain refresh-rate independent"))
	{
		return 1;
	}
	if(!Expect(NearlyEqual(1.0 - fAlpha30, 0.3522, 0.0001),
		"the Android default must materially reduce 30 Hz stale-frame weight"))
	{
		return 1;
	}

	std::cout << "Image trail policy tests passed\n";
	return 0;
}
