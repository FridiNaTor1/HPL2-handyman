/* Portable BC texture layout and swizzle rules for the native Vita backend. */

#ifndef HPL_VITA_GXM_COMPRESSED_TEXTURE_POLICY_H
#define HPL_VITA_GXM_COMPRESSED_TEXTURE_POLICY_H

#include "impl/VitaGxmResourcePolicy.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace hpl {

	enum eVitaGxmBlockCompression
	{
		eVitaGxmBlockCompression_BC1,
		eVitaGxmBlockCompression_BC2,
		eVitaGxmBlockCompression_BC3,
		eVitaGxmBlockCompression_Count
	};

	struct cVitaGxmCompressedMipLayout
	{
		uint32_t mlWidth;
		uint32_t mlHeight;
		uint32_t mlSourceBlockWidth;
		uint32_t mlSourceBlockHeight;
		uint32_t mlStorageBlockWidth;
		uint32_t mlStorageBlockHeight;
		uint32_t mlSourceByteSize;
		uint32_t mlStorageByteSize;
		uint32_t mlStorageOffset;
	};

	inline uint32_t VitaGxmCompressedBlockBytes(
		eVitaGxmBlockCompression aCompression)
	{
		switch(aCompression)
		{
		case eVitaGxmBlockCompression_BC1: return 8;
		case eVitaGxmBlockCompression_BC2:
		case eVitaGxmBlockCompression_BC3: return 16;
		default: return 0;
		}
	}

	inline uint32_t VitaGxmFullMipCount(uint32_t alWidth,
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

	inline bool VitaGxmTryNextPowerOfTwo(uint32_t alValue,
		uint32_t& alPowerOfTwo)
	{
		if(alValue == 0 ||
			alValue > kVitaGxmMaximumLinearTextureDimension)
			return false;
		uint32_t value = alValue - 1;
		value |= value >> 1;
		value |= value >> 2;
		value |= value >> 4;
		value |= value >> 8;
		value |= value >> 16;
		alPowerOfTwo = value + 1;
		return alPowerOfTwo != 0 &&
			alPowerOfTwo <= kVitaGxmMaximumLinearTextureDimension;
	}

	inline bool VitaGxmTryCompressedMipChainLayout(uint32_t alWidth,
		uint32_t alHeight, eVitaGxmBlockCompression aCompression,
		uint32_t alMipCount, cVitaGxmCompressedMipLayout* apLevels,
		uint32_t alLevelCapacity, uint32_t& alTotalStorageByteSize)
	{
		alTotalStorageByteSize = 0;
		const uint32_t blockBytes =
			VitaGxmCompressedBlockBytes(aCompression);
		if(blockBytes == 0 || alWidth == 0 || alHeight == 0 ||
			alWidth > kVitaGxmMaximumLinearTextureDimension ||
			alHeight > kVitaGxmMaximumLinearTextureDimension ||
			alMipCount == 0 || alMipCount > VitaGxmFullMipCount(alWidth, alHeight) ||
			apLevels == NULL || alLevelCapacity < alMipCount)
			return false;

		uint32_t alignedWidth = 0;
		uint32_t alignedHeight = 0;
		if(!VitaGxmTryNextPowerOfTwo(alWidth, alignedWidth) ||
			!VitaGxmTryNextPowerOfTwo(alHeight, alignedHeight))
			return false;

		uint32_t width = alWidth;
		uint32_t height = alHeight;
		uint32_t storageWidth = alignedWidth;
		uint32_t storageHeight = alignedHeight;
		uint32_t offset = 0;
		for(uint32_t level = 0; level < alMipCount; ++level)
		{
			cVitaGxmCompressedMipLayout& layout = apLevels[level];
			layout.mlWidth = width;
			layout.mlHeight = height;
			layout.mlSourceBlockWidth = (width + 3u) / 4u;
			layout.mlSourceBlockHeight = (height + 3u) / 4u;
			layout.mlStorageBlockWidth = (storageWidth + 3u) / 4u;
			layout.mlStorageBlockHeight = (storageHeight + 3u) / 4u;

			const uint64_t sourceSize =
				static_cast<uint64_t>(layout.mlSourceBlockWidth) *
				layout.mlSourceBlockHeight * blockBytes;
			const uint64_t storageSize =
				static_cast<uint64_t>(layout.mlStorageBlockWidth) *
				layout.mlStorageBlockHeight * blockBytes;
			if(sourceSize > UINT32_MAX || storageSize > UINT32_MAX ||
				storageSize > UINT32_MAX - offset)
				return false;
			layout.mlSourceByteSize = static_cast<uint32_t>(sourceSize);
			layout.mlStorageByteSize = static_cast<uint32_t>(storageSize);
			layout.mlStorageOffset = offset;
			offset += layout.mlStorageByteSize;

			if(width > 1) width >>= 1;
			if(height > 1) height >>= 1;
			if(storageWidth > 1) storageWidth >>= 1;
			if(storageHeight > 1) storageHeight >>= 1;
		}
		alTotalStorageByteSize = offset;
		return true;
	}

	inline uint32_t VitaGxmPart1By1(uint32_t alValue)
	{
		uint32_t value = alValue & 0x0000ffffu;
		value = (value ^ (value << 8)) & 0x00ff00ffu;
		value = (value ^ (value << 4)) & 0x0f0f0f0fu;
		value = (value ^ (value << 2)) & 0x33333333u;
		value = (value ^ (value << 1)) & 0x55555555u;
		return value;
	}

	/** Returns GXM's rectangular Morton index for a BC block coordinate.
	 * Storage dimensions must be powers of two. X occupies the odd Morton bits,
	 * matching GXM's native texture swizzle.
	 */
	inline bool VitaGxmTryCompressedBlockIndex(uint32_t alBlockX,
		uint32_t alBlockY, uint32_t alStorageBlockWidth,
		uint32_t alStorageBlockHeight, uint32_t& alIndex)
	{
		if(alStorageBlockWidth == 0 || alStorageBlockHeight == 0 ||
			(alStorageBlockWidth & (alStorageBlockWidth - 1u)) != 0 ||
			(alStorageBlockHeight & (alStorageBlockHeight - 1u)) != 0 ||
			alBlockX >= alStorageBlockWidth ||
			alBlockY >= alStorageBlockHeight)
			return false;
		const uint32_t tileSize = alStorageBlockWidth < alStorageBlockHeight
			? alStorageBlockWidth : alStorageBlockHeight;
		const uint64_t storageBlockCount =
			static_cast<uint64_t>(alStorageBlockWidth) *
			alStorageBlockHeight;
		const uint64_t tileArea =
			static_cast<uint64_t>(tileSize) * tileSize;
		if(storageBlockCount > UINT32_MAX || tileArea > UINT32_MAX)
			return false;
		const uint32_t localX = alBlockX & (tileSize - 1u);
		const uint32_t localY = alBlockY & (tileSize - 1u);
		const uint64_t morton =
			(static_cast<uint64_t>(VitaGxmPart1By1(localX)) << 1) |
			VitaGxmPart1By1(localY);
		const uint32_t tileIndex = alStorageBlockWidth > tileSize
			? alBlockX / tileSize : alBlockY / tileSize;
		const uint64_t index =
			static_cast<uint64_t>(tileIndex) * tileArea + morton;
		if(index >= storageBlockCount || index > UINT32_MAX) return false;
		alIndex = static_cast<uint32_t>(index);
		return true;
	}

	inline bool VitaGxmSwizzleCompressedMip(
		eVitaGxmBlockCompression aCompression,
		const cVitaGxmCompressedMipLayout& aLayout,
		const unsigned char* apSource, uint32_t alSourceByteSize,
		unsigned char* apDestination, uint32_t alDestinationByteSize)
	{
		const uint32_t blockBytes =
			VitaGxmCompressedBlockBytes(aCompression);
		if(blockBytes == 0 || apSource == NULL || apDestination == NULL ||
			aLayout.mlStorageBlockWidth == 0 ||
			aLayout.mlStorageBlockHeight == 0 ||
			(aLayout.mlStorageBlockWidth &
				(aLayout.mlStorageBlockWidth - 1u)) != 0 ||
			(aLayout.mlStorageBlockHeight &
				(aLayout.mlStorageBlockHeight - 1u)) != 0 ||
			alSourceByteSize != aLayout.mlSourceByteSize ||
			alDestinationByteSize != aLayout.mlStorageByteSize ||
			aLayout.mlSourceBlockWidth == 0 ||
			aLayout.mlSourceBlockHeight == 0 ||
			aLayout.mlSourceBlockWidth > aLayout.mlStorageBlockWidth ||
			aLayout.mlSourceBlockHeight > aLayout.mlStorageBlockHeight)
			return false;
		if(aLayout.mlSourceBlockWidth >
			UINT32_MAX / aLayout.mlSourceBlockHeight ||
			aLayout.mlStorageBlockWidth >
			UINT32_MAX / aLayout.mlStorageBlockHeight)
			return false;
		const uint32_t sourceBlockCount =
			aLayout.mlSourceBlockWidth * aLayout.mlSourceBlockHeight;
		const uint32_t storageBlockCount =
			aLayout.mlStorageBlockWidth * aLayout.mlStorageBlockHeight;
		if(sourceBlockCount > UINT32_MAX / blockBytes ||
			storageBlockCount > UINT32_MAX / blockBytes)
			return false;
		const uint32_t sourceByteSize = sourceBlockCount * blockBytes;
		const uint32_t storageByteSize = storageBlockCount * blockBytes;
		if(aLayout.mlSourceByteSize != sourceByteSize ||
			aLayout.mlStorageByteSize != storageByteSize)
			return false;

		memset(apDestination, 0, aLayout.mlStorageByteSize);
		for(uint32_t y = 0; y < aLayout.mlSourceBlockHeight; ++y)
		{
			for(uint32_t x = 0; x < aLayout.mlSourceBlockWidth; ++x)
			{
				uint32_t destinationBlock = 0;
				if(!VitaGxmTryCompressedBlockIndex(x, y,
					aLayout.mlStorageBlockWidth,
					aLayout.mlStorageBlockHeight, destinationBlock))
					return false;
				const uint32_t sourceBlock =
					y * aLayout.mlSourceBlockWidth + x;
				memcpy(apDestination + destinationBlock * blockBytes,
					apSource + sourceBlock * blockBytes, blockBytes);
			}
		}
		return true;
	}
}

#endif // HPL_VITA_GXM_COMPRESSED_TEXTURE_POLICY_H
