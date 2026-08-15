/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#include "impl/VulkanTextureCompression.h"

#include <cstring>
#include <limits>

namespace hpl {
	namespace {
		void DecodeRGB565(unsigned int alColor, unsigned char* apColor)
		{
			apColor[0] = static_cast<unsigned char>(((alColor >> 11) & 31) * 255 / 31);
			apColor[1] = static_cast<unsigned char>(((alColor >> 5) & 63) * 255 / 63);
			apColor[2] = static_cast<unsigned char>((alColor & 31) * 255 / 31);
			apColor[3] = 255;
		}

		unsigned int ReadLittleEndian32(const unsigned char* apData)
		{
			return static_cast<unsigned int>(apData[0]) |
				(static_cast<unsigned int>(apData[1]) << 8) |
				(static_cast<unsigned int>(apData[2]) << 16) |
				(static_cast<unsigned int>(apData[3]) << 24);
		}

		void DecodeColorPalette(const unsigned char* apBlock,
			bool abAllowTransparentEntry, unsigned char aPalette[4][4])
		{
			const unsigned int color0 = static_cast<unsigned int>(apBlock[0]) |
				(static_cast<unsigned int>(apBlock[1]) << 8);
			const unsigned int color1 = static_cast<unsigned int>(apBlock[2]) |
				(static_cast<unsigned int>(apBlock[3]) << 8);
			DecodeRGB565(color0, aPalette[0]);
			DecodeRGB565(color1, aPalette[1]);
			if(!abAllowTransparentEntry || color0 > color1)
			{
				for(unsigned int component = 0; component < 3; ++component)
				{
					aPalette[2][component] = static_cast<unsigned char>(
						(2 * aPalette[0][component] + aPalette[1][component]) / 3);
					aPalette[3][component] = static_cast<unsigned char>(
						(aPalette[0][component] + 2 * aPalette[1][component]) / 3);
				}
				aPalette[2][3] = aPalette[3][3] = 255;
			}
			else
			{
				for(unsigned int component = 0; component < 3; ++component)
					aPalette[2][component] = static_cast<unsigned char>(
						(aPalette[0][component] + aPalette[1][component]) / 2);
				aPalette[2][3] = 255;
				aPalette[3][0] = aPalette[3][1] = aPalette[3][2] = aPalette[3][3] = 0;
			}
		}
	}

	bool DecodeVulkanDXTToRGBA8(eVulkanDXTDecodeFormat aFormat,
		const unsigned char* apSource, size_t alSourceBytes,
		unsigned int alWidth, unsigned int alHeight, unsigned int alDepth,
		unsigned char* apDestination, size_t alDestinationBytes)
	{
		if(apSource == NULL || apDestination == NULL || alWidth == 0 ||
		   alHeight == 0 || alDepth == 0) return false;
		const bool dxt1 = aFormat == eVulkanDXTDecodeFormat_DXT1;
		const bool dxt3 = aFormat == eVulkanDXTDecodeFormat_DXT3;
		const bool dxt5 = aFormat == eVulkanDXTDecodeFormat_DXT5;
		if(!dxt1 && !dxt3 && !dxt5) return false;

		const size_t blockBytes = dxt1 ? 8 : 16;
		const size_t blocksWide = (static_cast<size_t>(alWidth) + 3) / 4;
		const size_t blocksHigh = (static_cast<size_t>(alHeight) + 3) / 4;
		if(blocksWide > std::numeric_limits<size_t>::max() / blocksHigh ||
		   blocksWide * blocksHigh > std::numeric_limits<size_t>::max() / alDepth ||
		   blocksWide * blocksHigh * alDepth >
			std::numeric_limits<size_t>::max() / blockBytes)
			return false;
		const size_t requiredSource = blocksWide * blocksHigh * alDepth * blockBytes;
		if(static_cast<size_t>(alWidth) > std::numeric_limits<size_t>::max() / alHeight ||
		   static_cast<size_t>(alWidth) * alHeight >
			std::numeric_limits<size_t>::max() / alDepth ||
		   static_cast<size_t>(alWidth) * alHeight * alDepth >
			std::numeric_limits<size_t>::max() / 4)
			return false;
		const size_t requiredDestination =
			static_cast<size_t>(alWidth) * alHeight * alDepth * 4;
		if(alSourceBytes < requiredSource || alDestinationBytes < requiredDestination)
			return false;

		for(unsigned int z = 0; z < alDepth; ++z)
		{
			for(size_t blockY = 0; blockY < blocksHigh; ++blockY)
			{
				for(size_t blockX = 0; blockX < blocksWide; ++blockX)
				{
					const size_t blockIndex = (static_cast<size_t>(z) * blocksHigh + blockY) *
						blocksWide + blockX;
					const unsigned char* block = apSource + blockIndex * blockBytes;
					const unsigned char* colorBlock = block + (dxt1 ? 0 : 8);
					unsigned char palette[4][4];
					DecodeColorPalette(colorBlock, dxt1, palette);
					const unsigned int colorIndices = ReadLittleEndian32(colorBlock + 4);

					unsigned long long explicitAlpha = 0;
					unsigned char alphaPalette[8] = {255, 255, 255, 255, 255, 255, 255, 255};
					if(dxt3)
					{
						for(unsigned int i = 0; i < 8; ++i)
							explicitAlpha |= static_cast<unsigned long long>(block[i]) << (i * 8);
					}
					else if(dxt5)
					{
						alphaPalette[0] = block[0];
						alphaPalette[1] = block[1];
						if(alphaPalette[0] > alphaPalette[1])
						{
							for(unsigned int i = 1; i <= 6; ++i)
								alphaPalette[i + 1] = static_cast<unsigned char>(
									((7 - i) * alphaPalette[0] + i * alphaPalette[1]) / 7);
						}
						else
						{
							for(unsigned int i = 1; i <= 4; ++i)
								alphaPalette[i + 1] = static_cast<unsigned char>(
									((5 - i) * alphaPalette[0] + i * alphaPalette[1]) / 5);
							alphaPalette[6] = 0;
							alphaPalette[7] = 255;
						}
						for(unsigned int i = 0; i < 6; ++i)
							explicitAlpha |= static_cast<unsigned long long>(block[i + 2]) << (i * 8);
					}

					for(unsigned int localY = 0; localY < 4; ++localY)
					{
						const size_t y = blockY * 4 + localY;
						if(y >= alHeight) continue;
						for(unsigned int localX = 0; localX < 4; ++localX)
						{
							const size_t x = blockX * 4 + localX;
							if(x >= alWidth) continue;
							const unsigned int texel = localY * 4 + localX;
							const unsigned int colorIndex = (colorIndices >> (texel * 2)) & 3;
							unsigned char* destination = apDestination +
								((static_cast<size_t>(z) * alHeight + y) * alWidth + x) * 4;
							std::memcpy(destination, palette[colorIndex], 4);
							if(dxt3)
								destination[3] = static_cast<unsigned char>(
									((explicitAlpha >> (texel * 4)) & 15) * 17);
							else if(dxt5)
								destination[3] = alphaPalette[(explicitAlpha >> (texel * 3)) & 7];
						}
					}
				}
			}
		}
		return true;
	}
}
