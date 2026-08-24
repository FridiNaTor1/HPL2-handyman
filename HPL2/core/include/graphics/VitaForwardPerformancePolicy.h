/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_FORWARD_PERFORMANCE_POLICY_H
#define HPL_VITA_FORWARD_PERFORMANCE_POLICY_H

namespace hpl
{
	/*
	 * The OLED/LCD scanout and all GUI rendering remain 960x544. Only the
	 * renderer-owned 3D scene targets are smaller and are bilinearly resolved by
	 * the final gamma/effects composite. Vita has one hardware target, so real
	 * hardware measurements select one fixed policy rather than exposing a set of
	 * independently unsafe switches. The 360x204 policy is the first configuration
	 * measured to sustain playable frame rates on retail hardware.
	 */
	struct cVitaForwardPerformanceSettings
	{
		cVitaForwardPerformanceSettings()
			: mlSceneWidth(360), mlSceneHeight(204),
			  mlBloomWidth(90), mlBloomHeight(51), mlMaximumLights(1),
			  mlTargetRenderFPS(60), mbNativeBloom(false),
			  mbNormalMaps(false), mbSpecularMaps(false),
			  mbAuthoredCubeReflections(false), mbSpotShadows(false),
			  mbSpotGobos(false)
		{
		}

		int mlSceneWidth;
		int mlSceneHeight;
		int mlBloomWidth;
		int mlBloomHeight;
		int mlMaximumLights;
		int mlTargetRenderFPS;
		bool mbNativeBloom;
		bool mbNormalMaps;
		bool mbSpecularMaps;
		bool mbAuthoredCubeReflections;
		bool mbSpotShadows;
		bool mbSpotGobos;
	};

	inline cVitaForwardPerformanceSettings VitaForwardPerformanceSettings()
	{
		return cVitaForwardPerformanceSettings();
	}
}

#endif // HPL_VITA_FORWARD_PERFORMANCE_POLICY_H
