/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_MAP_CACHE_COMPRESSION_H
#define HPL_MAP_CACHE_COMPRESSION_H

namespace hpl {

	inline int MapCacheSignedByteValue(unsigned int alEncoded)
	{
		const unsigned int lValue = alEncoded & 0xffu;
		return lValue < 0x80u ? static_cast<int>(lValue) :
			static_cast<int>(lValue) - 0x100;
	}

	inline float MapCacheSignedByteToFloat(unsigned int alEncoded)
	{
		return static_cast<float>(MapCacheSignedByteValue(alEncoded)) / 127.0f;
	}

	inline unsigned char MapCacheSignedByteBits(int alValue)
	{
		return static_cast<unsigned char>(alValue < 0 ? alValue + 0x100 : alValue);
	}

	inline int MapCacheSignedShortValue(unsigned int alEncoded)
	{
		const unsigned int lValue = alEncoded & 0xffffu;
		return lValue < 0x8000u ? static_cast<int>(lValue) :
			static_cast<int>(lValue) - 0x10000;
	}

	inline float MapCacheSignedShortToFloat(unsigned int alEncoded)
	{
		return static_cast<float>(MapCacheSignedShortValue(alEncoded)) / 32767.0f;
	}

}

#endif // HPL_MAP_CACHE_COMPRESSION_H
