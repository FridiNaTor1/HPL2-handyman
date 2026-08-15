/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef HPL_VULKAN_TEXTURE_COMPRESSION_H
#define HPL_VULKAN_TEXTURE_COMPRESSION_H

#include <stddef.h>

namespace hpl {

	enum eVulkanDXTDecodeFormat
	{
		eVulkanDXTDecodeFormat_DXT1,
		eVulkanDXTDecodeFormat_DXT3,
		eVulkanDXTDecodeFormat_DXT5
	};

	/** Decode one complete DXT mip/layer payload into tightly packed RGBA8. */
	bool DecodeVulkanDXTToRGBA8(eVulkanDXTDecodeFormat aFormat,
		const unsigned char* apSource, size_t alSourceBytes,
		unsigned int alWidth, unsigned int alHeight, unsigned int alDepth,
		unsigned char* apDestination, size_t alDestinationBytes);
}

#endif // HPL_VULKAN_TEXTURE_COMPRESSION_H
