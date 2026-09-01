/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_DDS_MIP_POLICY_H
#define HPL_VITA_DDS_MIP_POLICY_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace hpl {

	/** Block formats accepted by the Vita's direct legacy-DDS path. */
	enum eVitaDdsBlockFormat
	{
		eVitaDdsBlockFormat_Unknown = 0,
		eVitaDdsBlockFormat_BC1,
		eVitaDdsBlockFormat_BC2,
		eVitaDdsBlockFormat_BC3
	};

	/** Validated on-disk layout of one ordinary legacy 2D DDS image. */
	struct cVitaDdsFileInfo
	{
		uint32_t mlWidth;
		uint32_t mlHeight;
		uint32_t mlMipLevelCount;
		eVitaDdsBlockFormat mFormat;
		uint64_t mlFileByteSize;
		uint64_t mlPayloadByteSize;
	};

	/** One complete, tightly packed BC mip within a validated DDS file. */
	struct cVitaDdsMipSlice
	{
		uint32_t mlSourceMipLevel;
		uint32_t mlWidth;
		uint32_t mlHeight;
		uint32_t mlByteSize;
		uint64_t mlFileOffset;
		eVitaDdsBlockFormat mFormat;
	};

	/** Stable source identity recorded by an optimized texture cache. */
	struct cVitaDdsSourceIdentity
	{
		uint64_t mlPathHash;
		uint64_t mlFileByteSize;
		uint64_t mlModifiedTime;
	};

	/** Metadata preceding the independently valid compact DDS in a cache file. */
	struct cVitaDdsCacheMetadata
	{
		uint32_t mlDownscaleLevel;
		uint32_t mlSourceMipLevelCount;
		uint32_t mlWidth;
		uint32_t mlHeight;
		eVitaDdsBlockFormat mFormat;
		uint64_t mlPayloadHash;
		cVitaDdsSourceIdentity mSource;
	};

	static const size_t kVitaDdsLegacyHeaderByteSize = 128;
	static const uint32_t kVitaDdsMaximumDimension = 4096;
	static const size_t kVitaDdsCacheEnvelopeByteSize = 80;
	static const uint32_t kVitaDdsCacheFormatVersion = 1;

	inline uint32_t VitaDdsReadLittleEndian32(const unsigned char* apBytes)
	{
		return static_cast<uint32_t>(apBytes[0]) |
			(static_cast<uint32_t>(apBytes[1]) << 8) |
			(static_cast<uint32_t>(apBytes[2]) << 16) |
			(static_cast<uint32_t>(apBytes[3]) << 24);
	}

	inline void VitaDdsWriteLittleEndian32(unsigned char* apBytes,
		uint32_t alValue)
	{
		apBytes[0] = static_cast<unsigned char>(alValue & 0xffu);
		apBytes[1] = static_cast<unsigned char>((alValue >> 8) & 0xffu);
		apBytes[2] = static_cast<unsigned char>((alValue >> 16) & 0xffu);
		apBytes[3] = static_cast<unsigned char>((alValue >> 24) & 0xffu);
	}

	inline uint64_t VitaDdsReadLittleEndian64(const unsigned char* apBytes)
	{
		return static_cast<uint64_t>(VitaDdsReadLittleEndian32(apBytes)) |
			(static_cast<uint64_t>(VitaDdsReadLittleEndian32(apBytes + 4))
				<< 32);
	}

	inline void VitaDdsWriteLittleEndian64(unsigned char* apBytes,
		uint64_t alValue)
	{
		VitaDdsWriteLittleEndian32(apBytes,
			static_cast<uint32_t>(alValue));
		VitaDdsWriteLittleEndian32(apBytes + 4,
			static_cast<uint32_t>(alValue >> 32));
	}

	inline uint64_t VitaDdsFnv1a64(const void* apData, size_t alByteSize,
		uint64_t alInitialHash = UINT64_C(14695981039346656037))
	{
		if(apData == NULL && alByteSize != 0) return 0;
		const unsigned char* pBytes =
			static_cast<const unsigned char*>(apData);
		uint64_t hash = alInitialHash;
		for(size_t i = 0; i < alByteSize; ++i)
		{
			hash ^= pBytes[i];
			hash *= UINT64_C(1099511628211);
		}
		return hash;
	}

	inline cVitaDdsSourceIdentity VitaDdsMakeSourceIdentity(
		const char* apCanonicalPath, uint64_t alFileByteSize,
		uint64_t alModifiedTime)
	{
		cVitaDdsSourceIdentity identity = { 0, 0, 0 };
		if(apCanonicalPath == NULL || apCanonicalPath[0] == '\0' ||
			alFileByteSize < kVitaDdsLegacyHeaderByteSize)
			return identity;
		identity.mlPathHash = VitaDdsFnv1a64(apCanonicalPath,
			strlen(apCanonicalPath));
		identity.mlFileByteSize = alFileByteSize;
		identity.mlModifiedTime = alModifiedTime;
		return identity;
	}

	inline bool VitaDdsSourceIdentitiesEqual(
		const cVitaDdsSourceIdentity& aLeft,
		const cVitaDdsSourceIdentity& aRight)
	{
		return aLeft.mlPathHash == aRight.mlPathHash &&
			aLeft.mlFileByteSize == aRight.mlFileByteSize &&
			aLeft.mlModifiedTime == aRight.mlModifiedTime;
	}

	/** Hash used as the deterministic filename within textures-v1. */
	inline uint64_t VitaDdsCacheKey(const cVitaDdsSourceIdentity& aSource,
		uint32_t alDownscaleLevel)
	{
		unsigned char key[28];
		VitaDdsWriteLittleEndian64(key + 0, aSource.mlPathHash);
		VitaDdsWriteLittleEndian64(key + 8, aSource.mlFileByteSize);
		VitaDdsWriteLittleEndian64(key + 16, aSource.mlModifiedTime);
		VitaDdsWriteLittleEndian32(key + 24, alDownscaleLevel);
		return VitaDdsFnv1a64(key, sizeof(key));
	}

	inline uint32_t VitaDdsBlockByteSize(eVitaDdsBlockFormat aFormat);

	inline bool VitaDdsEncodeCacheEnvelope(
		const cVitaDdsCacheMetadata& aMetadata, unsigned char* apBytes,
		size_t alByteSize)
	{
		if(apBytes == NULL || alByteSize < kVitaDdsCacheEnvelopeByteSize ||
			aMetadata.mSource.mlPathHash == 0 ||
			aMetadata.mSource.mlFileByteSize < kVitaDdsLegacyHeaderByteSize ||
			aMetadata.mlSourceMipLevelCount == 0 ||
			aMetadata.mlWidth == 0 || aMetadata.mlHeight == 0 ||
			aMetadata.mlWidth > kVitaDdsMaximumDimension ||
			aMetadata.mlHeight > kVitaDdsMaximumDimension ||
			VitaDdsBlockByteSize(aMetadata.mFormat) == 0 ||
			aMetadata.mlPayloadHash == 0)
			return false;
		memset(apBytes, 0, kVitaDdsCacheEnvelopeByteSize);
		memcpy(apBytes, "H2VDDSC1", 8);
		VitaDdsWriteLittleEndian32(apBytes + 8,
			kVitaDdsCacheFormatVersion);
		VitaDdsWriteLittleEndian32(apBytes + 12,
			static_cast<uint32_t>(kVitaDdsCacheEnvelopeByteSize));
		VitaDdsWriteLittleEndian32(apBytes + 16,
			aMetadata.mlDownscaleLevel);
		VitaDdsWriteLittleEndian32(apBytes + 20,
			static_cast<uint32_t>(aMetadata.mFormat));
		VitaDdsWriteLittleEndian32(apBytes + 24, aMetadata.mlWidth);
		VitaDdsWriteLittleEndian32(apBytes + 28, aMetadata.mlHeight);
		VitaDdsWriteLittleEndian32(apBytes + 32,
			aMetadata.mlSourceMipLevelCount);
		VitaDdsWriteLittleEndian64(apBytes + 40,
			aMetadata.mSource.mlPathHash);
		VitaDdsWriteLittleEndian64(apBytes + 48,
			aMetadata.mSource.mlFileByteSize);
		VitaDdsWriteLittleEndian64(apBytes + 56,
			aMetadata.mSource.mlModifiedTime);
		VitaDdsWriteLittleEndian64(apBytes + 64,
			aMetadata.mlPayloadHash);
		VitaDdsWriteLittleEndian64(apBytes + 72,
			VitaDdsFnv1a64(apBytes, 72));
		return true;
	}

	/** Validates cache metadata using only the source's path/stat identity. */
	inline bool VitaDdsDecodeCacheEnvelopeForSource(
		const unsigned char* apBytes, size_t alByteSize,
		const cVitaDdsSourceIdentity& aExpectedSource,
		uint32_t alExpectedDownscaleLevel,
		cVitaDdsCacheMetadata& aMetadata)
	{
		if(apBytes == NULL || alByteSize < kVitaDdsCacheEnvelopeByteSize ||
			memcmp(apBytes, "H2VDDSC1", 8) != 0 ||
			VitaDdsReadLittleEndian32(apBytes + 8) !=
				kVitaDdsCacheFormatVersion ||
			VitaDdsReadLittleEndian32(apBytes + 12) !=
				kVitaDdsCacheEnvelopeByteSize ||
			VitaDdsReadLittleEndian32(apBytes + 36) != 0 ||
			VitaDdsReadLittleEndian64(apBytes + 72) !=
				VitaDdsFnv1a64(apBytes, 72))
			return false;

		cVitaDdsCacheMetadata metadata;
		metadata.mlDownscaleLevel = VitaDdsReadLittleEndian32(apBytes + 16);
		metadata.mFormat = static_cast<eVitaDdsBlockFormat>(
			VitaDdsReadLittleEndian32(apBytes + 20));
		metadata.mlWidth = VitaDdsReadLittleEndian32(apBytes + 24);
		metadata.mlHeight = VitaDdsReadLittleEndian32(apBytes + 28);
		metadata.mlSourceMipLevelCount =
			VitaDdsReadLittleEndian32(apBytes + 32);
		metadata.mSource.mlPathHash = VitaDdsReadLittleEndian64(apBytes + 40);
		metadata.mSource.mlFileByteSize =
			VitaDdsReadLittleEndian64(apBytes + 48);
		metadata.mSource.mlModifiedTime =
			VitaDdsReadLittleEndian64(apBytes + 56);
		metadata.mlPayloadHash = VitaDdsReadLittleEndian64(apBytes + 64);
		if(metadata.mlDownscaleLevel != alExpectedDownscaleLevel ||
			metadata.mlSourceMipLevelCount == 0 || metadata.mlWidth == 0 ||
			metadata.mlHeight == 0 ||
			metadata.mlWidth > kVitaDdsMaximumDimension ||
			metadata.mlHeight > kVitaDdsMaximumDimension ||
			VitaDdsBlockByteSize(metadata.mFormat) == 0 ||
			metadata.mlPayloadHash == 0 ||
			!VitaDdsSourceIdentitiesEqual(metadata.mSource, aExpectedSource))
			return false;
		aMetadata = metadata;
		return true;
	}

	inline bool VitaDdsDecodeCacheEnvelope(const unsigned char* apBytes,
		size_t alByteSize, const cVitaDdsSourceIdentity& aExpectedSource,
		uint32_t alExpectedDownscaleLevel,
		const cVitaDdsMipSlice& aExpectedSlice,
		uint32_t alExpectedSourceMipLevelCount,
		cVitaDdsCacheMetadata& aMetadata)
	{
		cVitaDdsCacheMetadata metadata;
		if(!VitaDdsDecodeCacheEnvelopeForSource(apBytes, alByteSize,
			aExpectedSource, alExpectedDownscaleLevel, metadata) ||
			metadata.mlSourceMipLevelCount != alExpectedSourceMipLevelCount ||
			metadata.mlWidth != aExpectedSlice.mlWidth ||
			metadata.mlHeight != aExpectedSlice.mlHeight ||
			metadata.mFormat != aExpectedSlice.mFormat)
			return false;
		aMetadata = metadata;
		return true;
	}

	inline uint32_t VitaDdsBlockByteSize(eVitaDdsBlockFormat aFormat)
	{
		return aFormat == eVitaDdsBlockFormat_BC1 ? 8u :
			(aFormat == eVitaDdsBlockFormat_BC2 ||
			 aFormat == eVitaDdsBlockFormat_BC3 ? 16u : 0u);
	}

	inline uint32_t VitaDdsMipDimension(uint32_t alBaseDimension,
		uint32_t alLevel)
	{
		while(alLevel != 0 && alBaseDimension > 1)
		{
			alBaseDimension >>= 1;
			--alLevel;
		}
		return alBaseDimension;
	}

	inline uint32_t VitaDdsFullMipLevelCount(uint32_t alWidth,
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

	inline bool VitaDdsTryMipByteSize(uint32_t alWidth, uint32_t alHeight,
		eVitaDdsBlockFormat aFormat, uint32_t& alByteSize)
	{
		const uint32_t blockByteSize = VitaDdsBlockByteSize(aFormat);
		if(alWidth == 0 || alHeight == 0 || blockByteSize == 0) return false;
		const uint64_t blockColumns =
			(static_cast<uint64_t>(alWidth) + 3u) / 4u;
		const uint64_t blockRows =
			(static_cast<uint64_t>(alHeight) + 3u) / 4u;
		const uint64_t byteSize = blockColumns * blockRows * blockByteSize;
		if(byteSize == 0 || byteSize > UINT32_MAX) return false;
		alByteSize = static_cast<uint32_t>(byteSize);
		return true;
	}

	inline bool VitaDdsTryFourCC(uint32_t alFourCC,
		eVitaDdsBlockFormat& aFormat)
	{
		eVitaDdsBlockFormat format = eVitaDdsBlockFormat_Unknown;
		switch(alFourCC)
		{
		case 0x31545844u: format = eVitaDdsBlockFormat_BC1; break; // DXT1
		case 0x33545844u: format = eVitaDdsBlockFormat_BC2; break; // DXT3
		case 0x35545844u: format = eVitaDdsBlockFormat_BC3; break; // DXT5
		default: return false;
		}
		aFormat = format;
		return true;
	}

	inline uint32_t VitaDdsFourCC(eVitaDdsBlockFormat aFormat)
	{
		switch(aFormat)
		{
		case eVitaDdsBlockFormat_BC1: return 0x31545844u; // DXT1
		case eVitaDdsBlockFormat_BC2: return 0x33545844u; // DXT3
		case eVitaDdsBlockFormat_BC3: return 0x35545844u; // DXT5
		default: return 0;
		}
	}

	/** Strictly validates a conventional legacy DDS header and complete file.
	 *
	 * This intentionally accepts only one 2D BC1/BC2/BC3 image. DX10, ATI2,
	 * uncompressed, volume, cubemap, array, padded, truncated and extended files
	 * stay on the established DevIL path. aInfo is changed only on success.
	 */
	inline bool VitaDdsTryInspectLegacy2DBlockFile(
		const unsigned char* apHeader, size_t alHeaderByteSize,
		uint64_t alFileByteSize, cVitaDdsFileInfo& aInfo)
	{
		if(apHeader == NULL ||
			alHeaderByteSize < kVitaDdsLegacyHeaderByteSize ||
			alFileByteSize < kVitaDdsLegacyHeaderByteSize)
			return false;

		const uint32_t magic = VitaDdsReadLittleEndian32(apHeader + 0);
		const uint32_t headerSize = VitaDdsReadLittleEndian32(apHeader + 4);
		const uint32_t flags = VitaDdsReadLittleEndian32(apHeader + 8);
		const uint32_t height = VitaDdsReadLittleEndian32(apHeader + 12);
		const uint32_t width = VitaDdsReadLittleEndian32(apHeader + 16);
		const uint32_t linearSize = VitaDdsReadLittleEndian32(apHeader + 20);
		const uint32_t depth = VitaDdsReadLittleEndian32(apHeader + 24);
		const uint32_t storedMipCount = VitaDdsReadLittleEndian32(apHeader + 28);
		const uint32_t pixelFormatSize = VitaDdsReadLittleEndian32(apHeader + 76);
		const uint32_t pixelFlags = VitaDdsReadLittleEndian32(apHeader + 80);
		const uint32_t fourCC = VitaDdsReadLittleEndian32(apHeader + 84);
		const uint32_t rgbBitCount = VitaDdsReadLittleEndian32(apHeader + 88);
		const uint32_t redMask = VitaDdsReadLittleEndian32(apHeader + 92);
		const uint32_t greenMask = VitaDdsReadLittleEndian32(apHeader + 96);
		const uint32_t blueMask = VitaDdsReadLittleEndian32(apHeader + 100);
		const uint32_t alphaMask = VitaDdsReadLittleEndian32(apHeader + 104);
		const uint32_t caps = VitaDdsReadLittleEndian32(apHeader + 108);
		const uint32_t caps2 = VitaDdsReadLittleEndian32(apHeader + 112);
		const uint32_t caps3 = VitaDdsReadLittleEndian32(apHeader + 116);
		const uint32_t caps4 = VitaDdsReadLittleEndian32(apHeader + 120);
		const uint32_t reserved2 = VitaDdsReadLittleEndian32(apHeader + 124);

		static const uint32_t kRequiredHeaderFlags = 0x00001007u;
		static const uint32_t kDepthFlag = 0x00800000u;
		static const uint32_t kMipCountFlag = 0x00020000u;
		static const uint32_t kLinearSizeFlag = 0x00080000u;
		static const uint32_t kTextureCaps = 0x00001000u;
		static const uint32_t kComplexCaps = 0x00000008u;
		static const uint32_t kMipMapCaps = 0x00400000u;

		if(magic != 0x20534444u || headerSize != 124u ||
			(flags & kRequiredHeaderFlags) != kRequiredHeaderFlags ||
			(flags & kDepthFlag) != 0 || width == 0 || height == 0 ||
			width > kVitaDdsMaximumDimension ||
			height > kVitaDdsMaximumDimension || depth > 1 ||
			pixelFormatSize != 32u || pixelFlags != 0x00000004u ||
			rgbBitCount != 0 || redMask != 0 || greenMask != 0 ||
			blueMask != 0 || alphaMask != 0 ||
			(caps & kTextureCaps) == 0 || caps2 != 0 || caps3 != 0 ||
			caps4 != 0 || reserved2 != 0)
			return false;

		eVitaDdsBlockFormat format;
		if(!VitaDdsTryFourCC(fourCC, format)) return false;

		uint32_t mipCount = 1;
		if((flags & kMipCountFlag) != 0)
		{
			if(storedMipCount == 0) return false;
			mipCount = storedMipCount;
		}
		else if(storedMipCount > 1)
		{
			return false;
		}
		if(mipCount > VitaDdsFullMipLevelCount(width, height)) return false;
		if(mipCount > 1 &&
			(caps & (kComplexCaps | kMipMapCaps)) !=
				(kComplexCaps | kMipMapCaps))
			return false;

		uint64_t payloadByteSize = 0;
		uint32_t baseByteSize = 0;
		for(uint32_t mip = 0; mip < mipCount; ++mip)
		{
			uint32_t levelByteSize = 0;
			if(!VitaDdsTryMipByteSize(VitaDdsMipDimension(width, mip),
				VitaDdsMipDimension(height, mip), format, levelByteSize) ||
				payloadByteSize > UINT64_MAX - levelByteSize)
				return false;
			if(mip == 0) baseByteSize = levelByteSize;
			payloadByteSize += levelByteSize;
		}
		if((flags & kLinearSizeFlag) != 0 && linearSize != baseByteSize)
			return false;
		if((flags & kLinearSizeFlag) == 0 && linearSize != 0)
			return false;
		if(payloadByteSize > UINT64_MAX - kVitaDdsLegacyHeaderByteSize ||
			kVitaDdsLegacyHeaderByteSize + payloadByteSize != alFileByteSize)
			return false;

		cVitaDdsFileInfo info;
		info.mlWidth = width;
		info.mlHeight = height;
		info.mlMipLevelCount = mipCount;
		info.mFormat = format;
		info.mlFileByteSize = alFileByteSize;
		info.mlPayloadByteSize = payloadByteSize;
		aInfo = info;
		return true;
	}

	/** Selects the authored mip used as the Vita texture's base level. */
	inline bool VitaDdsTrySelectMip(const cVitaDdsFileInfo& aInfo,
		uint32_t alRequestedDownscaleLevel, cVitaDdsMipSlice& aSlice)
	{
		if(aInfo.mlWidth == 0 || aInfo.mlHeight == 0 ||
			aInfo.mlWidth > kVitaDdsMaximumDimension ||
			aInfo.mlHeight > kVitaDdsMaximumDimension ||
			aInfo.mlMipLevelCount == 0 ||
			aInfo.mlMipLevelCount >
				VitaDdsFullMipLevelCount(aInfo.mlWidth, aInfo.mlHeight) ||
			VitaDdsBlockByteSize(aInfo.mFormat) == 0)
			return false;

		const uint32_t lastLevel = aInfo.mlMipLevelCount - 1;
		const uint32_t selectedLevel = alRequestedDownscaleLevel < lastLevel
			? alRequestedDownscaleLevel : lastLevel;
		uint64_t offset = kVitaDdsLegacyHeaderByteSize;
		for(uint32_t mip = 0; mip < selectedLevel; ++mip)
		{
			uint32_t byteSize = 0;
			if(!VitaDdsTryMipByteSize(VitaDdsMipDimension(aInfo.mlWidth, mip),
				VitaDdsMipDimension(aInfo.mlHeight, mip), aInfo.mFormat,
				byteSize) || offset > UINT64_MAX - byteSize)
				return false;
			offset += byteSize;
		}

		cVitaDdsMipSlice slice;
		slice.mlSourceMipLevel = selectedLevel;
		slice.mlWidth = VitaDdsMipDimension(aInfo.mlWidth, selectedLevel);
		slice.mlHeight = VitaDdsMipDimension(aInfo.mlHeight, selectedLevel);
		slice.mFormat = aInfo.mFormat;
		if(!VitaDdsTryMipByteSize(slice.mlWidth, slice.mlHeight,
			slice.mFormat, slice.mlByteSize) ||
			offset > aInfo.mlFileByteSize ||
			slice.mlByteSize > aInfo.mlFileByteSize - offset)
			return false;
		slice.mlFileOffset = offset;
		aSlice = slice;
		return true;
	}

	/** Builds the complete header for a one-level compact DDS cache file. */
	inline bool VitaDdsBuildSingleMipHeader(const cVitaDdsMipSlice& aSlice,
		unsigned char* apHeader, size_t alHeaderByteSize)
	{
		uint32_t expectedByteSize = 0;
		if(apHeader == NULL ||
			alHeaderByteSize < kVitaDdsLegacyHeaderByteSize ||
			aSlice.mlWidth == 0 || aSlice.mlHeight == 0 ||
			aSlice.mlWidth > kVitaDdsMaximumDimension ||
			aSlice.mlHeight > kVitaDdsMaximumDimension ||
			VitaDdsFourCC(aSlice.mFormat) == 0 ||
			!VitaDdsTryMipByteSize(aSlice.mlWidth, aSlice.mlHeight,
				aSlice.mFormat, expectedByteSize) ||
			expectedByteSize != aSlice.mlByteSize)
			return false;

		for(size_t i = 0; i < kVitaDdsLegacyHeaderByteSize; ++i)
			apHeader[i] = 0;
		VitaDdsWriteLittleEndian32(apHeader + 0, 0x20534444u); // "DDS "
		VitaDdsWriteLittleEndian32(apHeader + 4, 124u);
		VitaDdsWriteLittleEndian32(apHeader + 8, 0x00081007u);
		VitaDdsWriteLittleEndian32(apHeader + 12, aSlice.mlHeight);
		VitaDdsWriteLittleEndian32(apHeader + 16, aSlice.mlWidth);
		VitaDdsWriteLittleEndian32(apHeader + 20, aSlice.mlByteSize);
		VitaDdsWriteLittleEndian32(apHeader + 28, 1u);
		VitaDdsWriteLittleEndian32(apHeader + 76, 32u);
		VitaDdsWriteLittleEndian32(apHeader + 80, 0x00000004u);
		VitaDdsWriteLittleEndian32(apHeader + 84,
			VitaDdsFourCC(aSlice.mFormat));
		VitaDdsWriteLittleEndian32(apHeader + 108, 0x00001000u);
		return true;
	}
}

#endif // HPL_VITA_DDS_MIP_POLICY_H
