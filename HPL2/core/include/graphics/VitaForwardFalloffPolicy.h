/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_FORWARD_FALLOFF_POLICY_H
#define HPL_VITA_FORWARD_FALLOFF_POLICY_H

namespace hpl {

	/**
	 * Texture-free representations of the three falloff ramps shipped with the
	 * retail game. The numeric values are part of the renderer/shader ABI.
	 */
	enum eVitaForwardFalloffMode
	{
		eVitaForwardFalloffMode_Core = 0,
		eVitaForwardFalloffMode_ShortFade = 1,
		eVitaForwardFalloffMode_InstantFade = 2,
		eVitaForwardFalloffMode_Count = 3
	};

	inline char VitaForwardFalloffLowerAscii(char acValue)
	{
		return acValue >= 'A' && acValue <= 'Z'
			? static_cast<char>(acValue - 'A' + 'a') : acValue;
	}

	inline bool VitaForwardFalloffBaseNameEquals(const char *apPath,
		const char *apExpectedBaseName)
	{
		if(apPath == 0 || apExpectedBaseName == 0 ||
			*apExpectedBaseName == '\0') return false;
		const char *pBaseName = apPath;
		const char *pExtension = 0;
		for(const char *p = apPath; *p != '\0'; ++p)
		{
			if(*p == '/' || *p == '\\')
			{
				pBaseName = p + 1;
				pExtension = 0;
			}
			else if(*p == '.')
				pExtension = p;
		}
		const char *pEnd = pExtension;
		if(pEnd == 0)
		{
			pEnd = pBaseName;
			while(*pEnd != '\0') ++pEnd;
		}
		const char *pExpected = apExpectedBaseName;
		const char *pActual = pBaseName;
		while(pActual != pEnd && *pExpected != '\0' &&
			VitaForwardFalloffLowerAscii(*pActual) ==
				VitaForwardFalloffLowerAscii(*pExpected))
		{
			++pActual;
			++pExpected;
		}
		return pActual == pEnd && *pExpected == '\0';
	}

	inline eVitaForwardFalloffMode VitaForwardClassifyFalloffMap(
		const char *apMapName)
	{
		if(VitaForwardFalloffBaseNameEquals(apMapName,
			"falloff_instant_fade"))
			return eVitaForwardFalloffMode_InstantFade;
		if(VitaForwardFalloffBaseNameEquals(apMapName,
			"light_falloff_short_fade") ||
			VitaForwardFalloffBaseNameEquals(apMapName,
				"falloff_short_fade"))
			return eVitaForwardFalloffMode_ShortFade;
		return eVitaForwardFalloffMode_Core;
	}

	inline bool VitaForwardFalloffMapIsKnown(const char *apMapName)
	{
		return apMapName == 0 || *apMapName == '\0' ||
			VitaForwardFalloffBaseNameEquals(apMapName,
				"light_falloff_short_fade") ||
			VitaForwardFalloffBaseNameEquals(apMapName,
				"falloff_short_fade") ||
			VitaForwardFalloffBaseNameEquals(apMapName,
				"falloff_instant_fade") ||
			VitaForwardFalloffBaseNameEquals(apMapName,
				"core_falloff_linear") ||
			VitaForwardFalloffBaseNameEquals(apMapName,
				"falloff_linear");
	}

	inline eVitaForwardFalloffMode VitaForwardSanitizeFalloffMode(
		eVitaForwardFalloffMode aMode)
	{
		return aMode >= eVitaForwardFalloffMode_Core &&
			aMode < eVitaForwardFalloffMode_Count
				? aMode : eVitaForwardFalloffMode_Core;
	}

	inline int VitaForwardPackFalloffModes(
		eVitaForwardFalloffMode aRadialMode,
		eVitaForwardFalloffMode aSpotMode)
	{
		return static_cast<int>(VitaForwardSanitizeFalloffMode(aRadialMode)) +
			static_cast<int>(VitaForwardSanitizeFalloffMode(aSpotMode)) *
				eVitaForwardFalloffMode_Count;
	}

	inline eVitaForwardFalloffMode VitaForwardUnpackRadialFalloffMode(
		int alPackedModes)
	{
		if(alPackedModes < 0 || alPackedModes >=
			eVitaForwardFalloffMode_Count * eVitaForwardFalloffMode_Count)
			return eVitaForwardFalloffMode_Core;
		return static_cast<eVitaForwardFalloffMode>(
			alPackedModes % eVitaForwardFalloffMode_Count);
	}

	inline eVitaForwardFalloffMode VitaForwardUnpackSpotFalloffMode(
		int alPackedModes)
	{
		if(alPackedModes < 0 || alPackedModes >=
			eVitaForwardFalloffMode_Count * eVitaForwardFalloffMode_Count)
			return eVitaForwardFalloffMode_Core;
		return static_cast<eVitaForwardFalloffMode>(
			alPackedModes / eVitaForwardFalloffMode_Count);
	}

	inline float VitaForwardFalloffEnvelope(float afPosition)
	{
		if(afPosition <= 0.0f) return 1.0f;
		if(afPosition >= 1.0f) return 0.0f;
		return 1.0f - afPosition +
			0.5f * afPosition * (1.0f - afPosition) *
				(1.0f - 2.0f * afPosition);
	}

	/**
	 * Reconstructs the authored 256x1 ramps to 8-bit precision. The input is
	 * the same normalized coordinate used by deferred_light_frag.glsl: squared
	 * radius for radial falloff, or one-minus-cosine normalized by the spotlight
	 * cone for spot falloff.
	 */
	inline float VitaForwardEvaluateFalloff(eVitaForwardFalloffMode aMode,
		float afCoordinate)
	{
		float fStart = 14.0f / 255.0f;
		float fEnd = 256.0f / 255.0f;
		float fScale = 1.0f;
		switch(VitaForwardSanitizeFalloffMode(aMode))
		{
		case eVitaForwardFalloffMode_ShortFade:
			fStart = 193.0f / 255.0f;
			fEnd = 253.0f / 255.0f;
			break;
		case eVitaForwardFalloffMode_InstantFade:
			fStart = 245.0f / 255.0f;
			fEnd = 253.0f / 255.0f;
			fScale = 252.0f / 255.0f;
			break;
		case eVitaForwardFalloffMode_Core:
		default:
			break;
		}
		return fScale * VitaForwardFalloffEnvelope(
			(afCoordinate - fStart) / (fEnd - fStart));
	}
}

#endif // HPL_VITA_FORWARD_FALLOFF_POLICY_H
