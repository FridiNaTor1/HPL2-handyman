/* Portable source-pixel conversion rules for the native Vita GXM backend. */

#ifndef HPL_VITA_GXM_TEXTURE_POLICY_H
#define HPL_VITA_GXM_TEXTURE_POLICY_H

#include "impl/VitaGxmResourcePolicy.h"

#include <stddef.h>
#include <stdint.h>

namespace hpl {

	enum eVitaGxmTextureSourceFormat
	{
		eVitaGxmTextureSource_Alpha8,
		eVitaGxmTextureSource_Luminance8,
		eVitaGxmTextureSource_LuminanceAlpha8,
		eVitaGxmTextureSource_RGB8,
		eVitaGxmTextureSource_RGBA8,
		eVitaGxmTextureSource_BGR8,
		eVitaGxmTextureSource_BGRA8,
		eVitaGxmTextureSource_Count
	};

	inline uint32_t VitaGxmTextureSourceBytesPerPixel(
		eVitaGxmTextureSourceFormat aFormat)
	{
		switch(aFormat)
		{
		case eVitaGxmTextureSource_Alpha8:
		case eVitaGxmTextureSource_Luminance8:
			return 1;
		case eVitaGxmTextureSource_LuminanceAlpha8:
			return 2;
		case eVitaGxmTextureSource_RGB8:
		case eVitaGxmTextureSource_BGR8:
			return 3;
		case eVitaGxmTextureSource_RGBA8:
		case eVitaGxmTextureSource_BGRA8:
			return 4;
		default:
			return 0;
		}
	}

	inline bool VitaGxmTryTextureUploadLayout(uint32_t alWidth,
		uint32_t alHeight, eVitaGxmTextureSourceFormat aFormat,
		uint32_t alSourcePitch, uint32_t& alSourceRowSize,
		uint32_t& alGpuPitch, uint32_t& alGpuByteSize)
	{
		const uint32_t bytesPerPixel =
			VitaGxmTextureSourceBytesPerPixel(aFormat);
		if(bytesPerPixel == 0 ||
			alWidth > UINT32_MAX / bytesPerPixel)
			return false;
		alSourceRowSize = alWidth * bytesPerPixel;
		if(alSourcePitch != 0 && alSourcePitch < alSourceRowSize)
			return false;
		const uint32_t effectiveSourcePitch = alSourcePitch == 0
			? alSourceRowSize : alSourcePitch;
		if(alHeight != 0 &&
			effectiveSourcePitch > UINT32_MAX / alHeight)
			return false;
		return VitaGxmTryRgba8Layout(alWidth, alHeight, 0,
			alGpuPitch, alGpuByteSize);
	}

	inline bool VitaGxmConvertTextureRowToRgba8(
		eVitaGxmTextureSourceFormat aFormat, const unsigned char* apSource,
		uint32_t alPixelCount, unsigned char* apDestination)
	{
		const uint32_t bytesPerPixel =
			VitaGxmTextureSourceBytesPerPixel(aFormat);
		if(bytesPerPixel == 0 || (alPixelCount != 0 &&
			(apSource == NULL || apDestination == NULL)))
			return false;
		for(uint32_t pixel = 0; pixel < alPixelCount; ++pixel)
		{
			const unsigned char* source = apSource + pixel * bytesPerPixel;
			unsigned char* destination = apDestination + pixel * 4;
			unsigned char red = 255;
			unsigned char green = 255;
			unsigned char blue = 255;
			unsigned char alpha = 255;
			switch(aFormat)
			{
			case eVitaGxmTextureSource_Alpha8:
				alpha = source[0];
				break;
			case eVitaGxmTextureSource_Luminance8:
				red = green = blue = source[0];
				break;
			case eVitaGxmTextureSource_LuminanceAlpha8:
				red = green = blue = source[0];
				alpha = source[1];
				break;
			case eVitaGxmTextureSource_RGB8:
				red = source[0]; green = source[1]; blue = source[2];
				break;
			case eVitaGxmTextureSource_RGBA8:
				red = source[0]; green = source[1]; blue = source[2];
				alpha = source[3];
				break;
			case eVitaGxmTextureSource_BGR8:
				red = source[2]; green = source[1]; blue = source[0];
				break;
			case eVitaGxmTextureSource_BGRA8:
				red = source[2]; green = source[1]; blue = source[0];
				alpha = source[3];
				break;
			default:
				return false;
			}
			destination[0] = red;
			destination[1] = green;
			destination[2] = blue;
			destination[3] = alpha;
		}
		return true;
	}
}

#endif // HPL_VITA_GXM_TEXTURE_POLICY_H
