/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "resources/MapCacheCompression.h"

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

	bool NearlyEqual(float afA, float afB)
	{
		return std::fabs(afA - afB) <= 0.000001f;
	}
}

int main()
{
	for(unsigned int i = 0; i <= 0xffu; ++i)
	{
		const int lExpected = i < 0x80u ? static_cast<int>(i) :
			static_cast<int>(i) - 0x100;
		if(!Expect(hpl::MapCacheSignedByteValue(i) == lExpected,
			"signed byte cache decoding changed")) return 1;
		if(!Expect(NearlyEqual(hpl::MapCacheSignedByteToFloat(i),
			static_cast<float>(lExpected) / 127.0f),
			"signed byte cache normalization changed")) return 1;
		if(!Expect(hpl::MapCacheSignedByteBits(lExpected) == i,
			"signed byte cache encoding changed")) return 1;
	}

	const unsigned int vShortCases[] =
	{
		0u, 1u, 0x7ffeu, 0x7fffu, 0x8000u, 0x8001u, 0xfffeu, 0xffffu
	};
	for(unsigned int i = 0; i < sizeof(vShortCases) / sizeof(vShortCases[0]); ++i)
	{
		const unsigned int lEncoded = vShortCases[i];
		const int lExpected = lEncoded < 0x8000u ?
			static_cast<int>(lEncoded) : static_cast<int>(lEncoded) - 0x10000;
		if(!Expect(hpl::MapCacheSignedShortValue(lEncoded) == lExpected,
			"signed short cache decoding changed")) return 1;
		if(!Expect(NearlyEqual(hpl::MapCacheSignedShortToFloat(lEncoded),
			static_cast<float>(lExpected) / 32767.0f),
			"signed short cache normalization changed")) return 1;
	}

	std::cout << "Map cache compression tests passed\n";
	return 0;
}
