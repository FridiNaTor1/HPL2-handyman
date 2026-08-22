/* Portable authored-mip selection rules for the native Vita GXM backend. */

#ifndef HPL_VITA_GXM_MIP_SELECTION_POLICY_H
#define HPL_VITA_GXM_MIP_SELECTION_POLICY_H

#include "impl/VitaGxmResourcePolicy.h"

#include <stdint.h>

namespace hpl {

	/** Selection from a source chain whose level count includes the base image. */
	struct cVitaGxmMipSelection
	{
		uint32_t mlSourceStartLevel;
		uint32_t mlResidentLevelCount;
		uint32_t mlWidth;
		uint32_t mlHeight;
	};

	inline uint32_t VitaGxmTextureMipDimension(uint32_t alBaseDimension,
		uint32_t alLevel)
	{
		if(alBaseDimension == 0) return 0;
		while(alLevel != 0 && alBaseDimension > 1)
		{
			alBaseDimension >>= 1;
			--alLevel;
		}
		return alBaseDimension;
	}

	inline uint32_t VitaGxmTextureFullMipLevelCount(uint32_t alWidth,
		uint32_t alHeight)
	{
		if(alWidth == 0 || alHeight == 0) return 0;
		uint32_t dimension = alWidth > alHeight ? alWidth : alHeight;
		uint32_t count = 1;
		while(dimension > 1)
		{
			dimension >>= 1;
			++count;
		}
		return count;
	}

	/** Selects only levels already authored in the source bitmap.
	 *
	 * Downscaling never invents a level. A base-only source therefore remains at
	 * full size, which is required for compressed images that cannot be resized
	 * as ordinary pixels. When mipmapping is disabled, only the selected level is
	 * resident even if more authored levels follow it.
	 */
	inline bool VitaGxmTrySelectAuthoredMipLevels(uint32_t alBaseWidth,
		uint32_t alBaseHeight, uint32_t alSourceLevelCount,
		uint32_t alDownscaleLevel, bool abUseMipMaps,
		cVitaGxmMipSelection& aSelection)
	{
		if(alBaseWidth == 0 || alBaseHeight == 0 ||
			alBaseWidth > kVitaGxmMaximumLinearTextureDimension ||
			alBaseHeight > kVitaGxmMaximumLinearTextureDimension ||
			alSourceLevelCount == 0)
			return false;

		const uint32_t fullLevelCount =
			VitaGxmTextureFullMipLevelCount(alBaseWidth, alBaseHeight);
		if(alSourceLevelCount > fullLevelCount) return false;

		uint32_t sourceStartLevel = 0;
		if(alSourceLevelCount > 1)
		{
			const uint32_t lastSourceLevel = alSourceLevelCount - 1;
			sourceStartLevel = alDownscaleLevel < lastSourceLevel
				? alDownscaleLevel : lastSourceLevel;
		}

		cVitaGxmMipSelection selection;
		selection.mlSourceStartLevel = sourceStartLevel;
		selection.mlResidentLevelCount = abUseMipMaps
			? alSourceLevelCount - sourceStartLevel : 1;
		selection.mlWidth = VitaGxmTextureMipDimension(
			alBaseWidth, sourceStartLevel);
		selection.mlHeight = VitaGxmTextureMipDimension(
			alBaseHeight, sourceStartLevel);
		aSelection = selection;
		return true;
	}
}

#endif // HPL_VITA_GXM_MIP_SELECTION_POLICY_H
