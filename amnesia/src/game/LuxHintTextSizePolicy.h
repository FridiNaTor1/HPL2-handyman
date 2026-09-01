/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_HINT_TEXT_SIZE_POLICY_H
#define LUX_HINT_TEXT_SIZE_POLICY_H

// These values are persisted in each profile's Game section. Keep Small at
// zero so existing desktop and Android profiles retain the original hint size.
enum eLuxHintTextSize
{
	eLuxHintTextSize_Small = 0,
	eLuxHintTextSize_Medium = 1,
	eLuxHintTextSize_Large = 2,
	eLuxHintTextSize_LastEnum
};

inline eLuxHintTextSize LuxHintTextSizeDefault(bool abVita)
{
	return abVita ? eLuxHintTextSize_Medium : eLuxHintTextSize_Small;
}

inline eLuxHintTextSize LuxHintTextSizeFromInt(int alValue,
	eLuxHintTextSize aFallback)
{
	switch(alValue)
	{
	case eLuxHintTextSize_Small: return eLuxHintTextSize_Small;
	case eLuxHintTextSize_Medium: return eLuxHintTextSize_Medium;
	case eLuxHintTextSize_Large: return eLuxHintTextSize_Large;
	default: return aFallback;
	}
}

inline eLuxHintTextSize LuxHintTextSizeFromConfig(int alValue, bool abVita)
{
	return LuxHintTextSizeFromInt(alValue, LuxHintTextSizeDefault(abVita));
}

inline int LuxHintTextSizeToConfig(eLuxHintTextSize aSize)
{
	return static_cast<int>(LuxHintTextSizeFromInt(
		static_cast<int>(aSize), eLuxHintTextSize_Small));
}

inline float LuxHintTextSizeScale(eLuxHintTextSize aSize)
{
	switch(aSize)
	{
	case eLuxHintTextSize_Medium: return 1.25f;
	case eLuxHintTextSize_Large: return 1.5f;
	case eLuxHintTextSize_Small:
	default: return 1.0f;
	}
}

#endif // LUX_HINT_TEXT_SIZE_POLICY_H
