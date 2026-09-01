/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_MAP_CACHE_POLICY_H
#define HPL_VITA_MAP_CACHE_POLICY_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace hpl {

	// Version 3 invalidates v2-derived static geometry so bounded lit-decal
	// batches are regenerated. The chunk wire layout itself remains unchanged.
	static const uint32_t kVitaMapCacheFormatVersion = 3u;
	static const uint32_t kVitaMapCacheNewtonAbi = 231u;
	static const uint32_t kVitaMapCacheHeaderSize = 96u;
	static const uint32_t kVitaMapCacheChunkHeaderSize = 32u;
	static const uint32_t kVitaMapCacheMaximumChunkSize = 64u * 1024u * 1024u;
	static const uint64_t kVitaMapCacheMaximumFileSize =
		UINT64_C(128) * 1024u * 1024u;
	static const uint64_t kVitaMapCacheMaximumDecodedSize =
		UINT64_C(128) * 1024u * 1024u;
	static const uint64_t kVitaMapCacheMinimumFreeReserve =
		UINT64_C(128) * 1024u * 1024u;
	static const uint32_t kVitaMapCacheMaximumObjectCount = 100000u;
	static const uint32_t kVitaMapCacheMaximumStringSize = 4096u;
	static const uint32_t kVitaMapCacheMaximumColliderCount = 4096u;
	static const uint32_t kVitaMapCacheCompressionZlib = 1u;
	static const uint32_t kVitaMapCacheFlagFastPhysics = 1u << 0;
	static const uint32_t kVitaMapCacheFlagFastStatic = 1u << 1;
	static const uint32_t kVitaMapCacheSupportedFlags =
		kVitaMapCacheFlagFastPhysics | kVitaMapCacheFlagFastStatic;
	static const size_t kVitaMapCacheMaximumPath = 160u;
	static const size_t kVitaMapCacheStreamBlockSize = 16u * 1024u;

	enum eVitaMapCacheChunkType
	{
		eVitaMapCacheChunkType_MeshBody = 1,
		eVitaMapCacheChunkType_ShapeBody = 2,
		eVitaMapCacheChunkType_StaticMesh = 3
	};

	enum eVitaMapCacheValidation
	{
		eVitaMapCacheValidation_Valid = 0,
		eVitaMapCacheValidation_InvalidArgument,
		eVitaMapCacheValidation_InvalidMagic,
		eVitaMapCacheValidation_UnsupportedVersion,
		eVitaMapCacheValidation_IncompatibleAbi,
		eVitaMapCacheValidation_InvalidHeader,
		eVitaMapCacheValidation_SourceMismatch,
		eVitaMapCacheValidation_InvalidCounts,
		eVitaMapCacheValidation_InvalidChunk,
		eVitaMapCacheValidation_HashMismatch
	};

	struct cVitaMapCacheSourceIdentity
	{
		cVitaMapCacheSourceIdentity()
			: mlPathHash(0), mlFileSize(0), mlModifiedTime(0),
			  mlContentHash(0), mlDependencyHash(0) {}

		uint64_t mlPathHash;
		uint64_t mlFileSize;
		uint64_t mlModifiedTime;
		uint64_t mlContentHash;
		uint64_t mlDependencyHash;
	};

	struct cVitaMapCacheHeader
	{
		cVitaMapCacheHeader()
			: mlFlags(0), mlMeshBodyCount(0), mlShapeBodyCount(0),
			  mlStaticMeshCount(0), mlChunkCount(0) {}

		uint32_t mlFlags;
		uint32_t mlMeshBodyCount;
		uint32_t mlShapeBodyCount;
		uint32_t mlStaticMeshCount;
		uint32_t mlChunkCount;
		cVitaMapCacheSourceIdentity mSource;
	};

	struct cVitaMapCacheChunkHeader
	{
		cVitaMapCacheChunkHeader()
			: mType(eVitaMapCacheChunkType_MeshBody), mlOrdinal(0),
			  mlUncompressedSize(0), mlStoredSize(0), mlPayloadHash(0) {}

		eVitaMapCacheChunkType mType;
		uint32_t mlOrdinal;
		uint32_t mlUncompressedSize;
		uint32_t mlStoredSize;
		uint64_t mlPayloadHash;
	};

	inline uint32_t VitaMapCacheReadU32(const unsigned char* apBytes)
	{
		return static_cast<uint32_t>(apBytes[0]) |
			(static_cast<uint32_t>(apBytes[1]) << 8) |
			(static_cast<uint32_t>(apBytes[2]) << 16) |
			(static_cast<uint32_t>(apBytes[3]) << 24);
	}

	inline uint16_t VitaMapCacheReadU16(const unsigned char* apBytes)
	{
		return static_cast<uint16_t>(apBytes[0]) |
			(static_cast<uint16_t>(apBytes[1]) << 8);
	}

	inline uint64_t VitaMapCacheReadU64(const unsigned char* apBytes)
	{
		return static_cast<uint64_t>(VitaMapCacheReadU32(apBytes)) |
			(static_cast<uint64_t>(VitaMapCacheReadU32(apBytes + 4)) << 32);
	}

	inline void VitaMapCacheWriteU32(unsigned char* apBytes, uint32_t alValue)
	{
		apBytes[0] = static_cast<unsigned char>(alValue);
		apBytes[1] = static_cast<unsigned char>(alValue >> 8);
		apBytes[2] = static_cast<unsigned char>(alValue >> 16);
		apBytes[3] = static_cast<unsigned char>(alValue >> 24);
	}

	inline void VitaMapCacheWriteU64(unsigned char* apBytes, uint64_t alValue)
	{
		VitaMapCacheWriteU32(apBytes, static_cast<uint32_t>(alValue));
		VitaMapCacheWriteU32(apBytes + 4,
			static_cast<uint32_t>(alValue >> 32));
	}

	/**
	 * Validate the canonical packed static-mesh streams without assuming that
	 * either cache pointer is naturally aligned. The first four floats in every
	 * vertex are the VitaForward position used temporarily by bounds/one-sided
	 * construction; the complete interleaved record remains opaque here.
	 */
	inline bool VitaMapCachePackedStaticMeshStreamsAreValid(
		const unsigned char* apVertices, size_t alVertexByteSize,
		uint32_t alVertexCount, uint32_t alVertexStride,
		const unsigned char* apIndices, size_t alIndexByteSize,
		uint32_t alIndexCount)
	{
		if(apVertices == NULL || apIndices == NULL || alVertexCount == 0 ||
			alVertexStride < sizeof(float) * 4u || alIndexCount < 3u ||
			(alIndexCount % 3u) != 0u)
			return false;
		const uint64_t vertexBytes = static_cast<uint64_t>(alVertexCount) *
			static_cast<uint64_t>(alVertexStride);
		const uint64_t indexBytes = static_cast<uint64_t>(alIndexCount) * 2u;
		const uint64_t maximumSize = static_cast<uint64_t>(
			static_cast<size_t>(-1));
		if(vertexBytes > maximumSize || indexBytes > maximumSize ||
			alVertexByteSize != static_cast<size_t>(vertexBytes) ||
			alIndexByteSize != static_cast<size_t>(indexBytes))
			return false;
		for(uint32_t index = 0; index < alIndexCount; ++index)
		{
			if(static_cast<uint32_t>(VitaMapCacheReadU16(
				apIndices + static_cast<size_t>(index) * 2u)) >= alVertexCount)
				return false;
		}
		return true;
	}

	/**
	 * Copy only the CPU data that HPL still needs before an immutable cached
	 * mesh can release its source arrays. All bounds, capacities, and indices
	 * are validated before either destination is touched.
	 */
	inline bool VitaMapCacheCopyPackedStaticMeshCpuData(
		const unsigned char* apVertices, size_t alVertexByteSize,
		uint32_t alVertexCount, uint32_t alVertexStride,
		const unsigned char* apIndices, size_t alIndexByteSize,
		uint32_t alIndexCount, float* apPositions,
		size_t alPositionFloatCapacity, uint16_t* apPackedIndices,
		size_t alPackedIndexCapacity, uint32_t* apCpuIndices,
		size_t alCpuIndexCapacity)
	{
		if(!VitaMapCachePackedStaticMeshStreamsAreValid(apVertices,
			alVertexByteSize, alVertexCount, alVertexStride, apIndices,
			alIndexByteSize, alIndexCount) || apPositions == NULL ||
			apPackedIndices == NULL || apCpuIndices == NULL ||
			static_cast<uint64_t>(alPositionFloatCapacity) <
				static_cast<uint64_t>(alVertexCount) * 4u ||
			static_cast<uint64_t>(alPackedIndexCapacity) < alIndexCount ||
			static_cast<uint64_t>(alCpuIndexCapacity) < alIndexCount)
			return false;

		for(uint32_t vertex = 0; vertex < alVertexCount; ++vertex)
		{
			// memcpy is intentional: cache records follow variable-length strings
			// and therefore are not guaranteed to satisfy float alignment.
			memcpy(apPositions + static_cast<size_t>(vertex) * 4u,
				apVertices + static_cast<size_t>(vertex) * alVertexStride,
				sizeof(float) * 4u);
		}
		for(uint32_t index = 0; index < alIndexCount; ++index)
		{
			const uint16_t value = VitaMapCacheReadU16(
				apIndices + static_cast<size_t>(index) * 2u);
			apPackedIndices[index] = value;
			apCpuIndices[index] = value;
		}
		return true;
	}

	inline uint64_t VitaMapCacheFnv1a64Begin()
	{
		return UINT64_C(14695981039346656037);
	}

	inline uint64_t VitaMapCacheFnv1a64Update(uint64_t alHash,
		const void* apData, size_t alSize)
	{
		if(apData == NULL && alSize != 0) return 0;
		const unsigned char* pBytes =
			static_cast<const unsigned char*>(apData);
		for(size_t i = 0; i < alSize; ++i)
		{
			alHash ^= pBytes[i];
			alHash *= UINT64_C(1099511628211);
		}
		return alHash;
	}

	inline uint64_t VitaMapCacheFnv1a64(const void* apData, size_t alSize)
	{
		return VitaMapCacheFnv1a64Update(VitaMapCacheFnv1a64Begin(),
			apData, alSize);
	}

	inline cVitaMapCacheSourceIdentity VitaMapCacheMakeSourceIdentity(
		const char* apCanonicalPath, uint64_t alFileSize,
		uint64_t alModifiedTime, uint64_t alContentHash,
		uint64_t alDependencyHash)
	{
		cVitaMapCacheSourceIdentity identity;
		if(apCanonicalPath == NULL || apCanonicalPath[0] == '\0')
			return identity;
		identity.mlPathHash = VitaMapCacheFnv1a64(apCanonicalPath,
			strlen(apCanonicalPath));
		identity.mlFileSize = alFileSize;
		identity.mlModifiedTime = alModifiedTime;
		identity.mlContentHash = alContentHash;
		identity.mlDependencyHash = alDependencyHash;
		return identity;
	}

	inline bool VitaMapCacheSourceIdentitiesEqual(
		const cVitaMapCacheSourceIdentity& aLeft,
		const cVitaMapCacheSourceIdentity& aRight)
	{
		return aLeft.mlPathHash == aRight.mlPathHash &&
			aLeft.mlFileSize == aRight.mlFileSize &&
			aLeft.mlModifiedTime == aRight.mlModifiedTime &&
			aLeft.mlContentHash == aRight.mlContentHash &&
			aLeft.mlDependencyHash == aRight.mlDependencyHash;
	}

	inline bool VitaMapCacheCanStartWrite(uint64_t alAvailableBytes)
	{
		return alAvailableBytes >= kVitaMapCacheMinimumFreeReserve +
			kVitaMapCacheMaximumFileSize;
	}

	inline bool VitaMapCacheFileGrowthFits(uint64_t alCurrentSize,
		uint64_t alAdditionalSize)
	{
		return alCurrentSize <= kVitaMapCacheMaximumFileSize &&
			alAdditionalSize <=
				kVitaMapCacheMaximumFileSize - alCurrentSize;
	}

	inline bool VitaMapCacheDecodedGrowthFits(uint64_t alCurrentSize,
		uint64_t alAdditionalSize)
	{
		return alCurrentSize <= kVitaMapCacheMaximumDecodedSize &&
			alAdditionalSize <=
				kVitaMapCacheMaximumDecodedSize - alCurrentSize;
	}

	inline uint64_t VitaMapCacheVariantKey(uint64_t alPathHash,
		uint32_t alFlags)
	{
		if(alPathHash == 0 || (alFlags & ~kVitaMapCacheSupportedFlags) != 0)
			return 0;
		unsigned char flags[4];
		VitaMapCacheWriteU32(flags, alFlags);
		return VitaMapCacheFnv1a64Update(alPathHash, flags, sizeof(flags));
	}

	inline bool VitaMapCacheEncodeHeader(const cVitaMapCacheHeader& aHeader,
		unsigned char* apBytes, size_t alSize)
	{
		if(apBytes == NULL || alSize < kVitaMapCacheHeaderSize ||
			aHeader.mSource.mlPathHash == 0 ||
			aHeader.mSource.mlContentHash == 0 ||
			aHeader.mSource.mlDependencyHash == 0 ||
			(aHeader.mlFlags & ~kVitaMapCacheSupportedFlags) != 0 ||
			aHeader.mlMeshBodyCount > kVitaMapCacheMaximumObjectCount ||
			aHeader.mlShapeBodyCount > kVitaMapCacheMaximumObjectCount ||
			aHeader.mlStaticMeshCount > kVitaMapCacheMaximumObjectCount ||
			aHeader.mlChunkCount != aHeader.mlMeshBodyCount +
				aHeader.mlShapeBodyCount + aHeader.mlStaticMeshCount)
			return false;

		memset(apBytes, 0, kVitaMapCacheHeaderSize);
		memcpy(apBytes, "H2VMCACH", 8);
		VitaMapCacheWriteU32(apBytes + 8, kVitaMapCacheFormatVersion);
		VitaMapCacheWriteU32(apBytes + 12, kVitaMapCacheHeaderSize);
		VitaMapCacheWriteU32(apBytes + 16, kVitaMapCacheNewtonAbi);
		VitaMapCacheWriteU32(apBytes + 20, aHeader.mlFlags);
		VitaMapCacheWriteU32(apBytes + 24, aHeader.mlMeshBodyCount);
		VitaMapCacheWriteU32(apBytes + 28, aHeader.mlShapeBodyCount);
		VitaMapCacheWriteU32(apBytes + 32, aHeader.mlStaticMeshCount);
		VitaMapCacheWriteU32(apBytes + 36, aHeader.mlChunkCount);
		VitaMapCacheWriteU64(apBytes + 40, aHeader.mSource.mlFileSize);
		VitaMapCacheWriteU64(apBytes + 48, aHeader.mSource.mlModifiedTime);
		VitaMapCacheWriteU64(apBytes + 56, aHeader.mSource.mlPathHash);
		VitaMapCacheWriteU64(apBytes + 64, aHeader.mSource.mlContentHash);
		VitaMapCacheWriteU64(apBytes + 72, aHeader.mSource.mlDependencyHash);
		VitaMapCacheWriteU32(apBytes + 80, kVitaMapCacheCompressionZlib);
		VitaMapCacheWriteU64(apBytes + 88,
			VitaMapCacheFnv1a64(apBytes, 88));
		return true;
	}

	inline eVitaMapCacheValidation VitaMapCacheDecodeHeader(
		const unsigned char* apBytes, size_t alSize,
		const cVitaMapCacheSourceIdentity& aExpectedSource,
		cVitaMapCacheHeader& aHeader)
	{
		aHeader = cVitaMapCacheHeader();
		if(apBytes == NULL || alSize < kVitaMapCacheHeaderSize)
			return eVitaMapCacheValidation_InvalidArgument;
		if(memcmp(apBytes, "H2VMCACH", 8) != 0)
			return eVitaMapCacheValidation_InvalidMagic;
		if(VitaMapCacheReadU32(apBytes + 8) != kVitaMapCacheFormatVersion)
			return eVitaMapCacheValidation_UnsupportedVersion;
		if(VitaMapCacheReadU32(apBytes + 16) != kVitaMapCacheNewtonAbi)
			return eVitaMapCacheValidation_IncompatibleAbi;
		if(VitaMapCacheReadU32(apBytes + 12) != kVitaMapCacheHeaderSize ||
			VitaMapCacheReadU32(apBytes + 80) !=
				kVitaMapCacheCompressionZlib ||
			VitaMapCacheReadU32(apBytes + 84) != 0)
			return eVitaMapCacheValidation_InvalidHeader;
		if(VitaMapCacheReadU64(apBytes + 88) !=
			VitaMapCacheFnv1a64(apBytes, 88))
			return eVitaMapCacheValidation_HashMismatch;

		aHeader.mlFlags = VitaMapCacheReadU32(apBytes + 20);
		aHeader.mlMeshBodyCount = VitaMapCacheReadU32(apBytes + 24);
		aHeader.mlShapeBodyCount = VitaMapCacheReadU32(apBytes + 28);
		aHeader.mlStaticMeshCount = VitaMapCacheReadU32(apBytes + 32);
		aHeader.mlChunkCount = VitaMapCacheReadU32(apBytes + 36);
		aHeader.mSource.mlFileSize = VitaMapCacheReadU64(apBytes + 40);
		aHeader.mSource.mlModifiedTime = VitaMapCacheReadU64(apBytes + 48);
		aHeader.mSource.mlPathHash = VitaMapCacheReadU64(apBytes + 56);
		aHeader.mSource.mlContentHash = VitaMapCacheReadU64(apBytes + 64);
		aHeader.mSource.mlDependencyHash = VitaMapCacheReadU64(apBytes + 72);
		if((aHeader.mlFlags & ~kVitaMapCacheSupportedFlags) != 0 ||
			aHeader.mSource.mlContentHash == 0 ||
			aHeader.mSource.mlDependencyHash == 0 ||
			aHeader.mlMeshBodyCount > kVitaMapCacheMaximumObjectCount ||
			aHeader.mlShapeBodyCount > kVitaMapCacheMaximumObjectCount ||
			aHeader.mlStaticMeshCount > kVitaMapCacheMaximumObjectCount ||
			aHeader.mlChunkCount != aHeader.mlMeshBodyCount +
				aHeader.mlShapeBodyCount + aHeader.mlStaticMeshCount)
			return eVitaMapCacheValidation_InvalidCounts;
		if(!VitaMapCacheSourceIdentitiesEqual(aHeader.mSource,
			aExpectedSource))
			return eVitaMapCacheValidation_SourceMismatch;
		return eVitaMapCacheValidation_Valid;
	}

	inline bool VitaMapCacheEncodeChunkHeader(
		const cVitaMapCacheChunkHeader& aHeader,
		unsigned char* apBytes, size_t alSize)
	{
		if(apBytes == NULL || alSize < kVitaMapCacheChunkHeaderSize ||
			aHeader.mType < eVitaMapCacheChunkType_MeshBody ||
			aHeader.mType > eVitaMapCacheChunkType_StaticMesh ||
			aHeader.mlUncompressedSize == 0 || aHeader.mlStoredSize == 0 ||
			aHeader.mlUncompressedSize > kVitaMapCacheMaximumChunkSize ||
			aHeader.mlStoredSize > kVitaMapCacheMaximumChunkSize)
			return false;
		memset(apBytes, 0, kVitaMapCacheChunkHeaderSize);
		VitaMapCacheWriteU32(apBytes, static_cast<uint32_t>(aHeader.mType));
		VitaMapCacheWriteU32(apBytes + 4, aHeader.mlOrdinal);
		VitaMapCacheWriteU32(apBytes + 8, aHeader.mlUncompressedSize);
		VitaMapCacheWriteU32(apBytes + 12, aHeader.mlStoredSize);
		VitaMapCacheWriteU64(apBytes + 16, aHeader.mlPayloadHash);
		VitaMapCacheWriteU64(apBytes + 24,
			VitaMapCacheFnv1a64(apBytes, 24));
		return true;
	}

	inline eVitaMapCacheValidation VitaMapCacheDecodeChunkHeader(
		const unsigned char* apBytes, size_t alSize,
		cVitaMapCacheChunkHeader& aHeader)
	{
		aHeader = cVitaMapCacheChunkHeader();
		if(apBytes == NULL || alSize < kVitaMapCacheChunkHeaderSize)
			return eVitaMapCacheValidation_InvalidArgument;
		if(VitaMapCacheReadU64(apBytes + 24) !=
			VitaMapCacheFnv1a64(apBytes, 24))
			return eVitaMapCacheValidation_HashMismatch;
		const uint32_t type = VitaMapCacheReadU32(apBytes);
		if(type < eVitaMapCacheChunkType_MeshBody ||
			type > eVitaMapCacheChunkType_StaticMesh)
			return eVitaMapCacheValidation_InvalidChunk;
		aHeader.mType = static_cast<eVitaMapCacheChunkType>(type);
		aHeader.mlOrdinal = VitaMapCacheReadU32(apBytes + 4);
		aHeader.mlUncompressedSize = VitaMapCacheReadU32(apBytes + 8);
		aHeader.mlStoredSize = VitaMapCacheReadU32(apBytes + 12);
		aHeader.mlPayloadHash = VitaMapCacheReadU64(apBytes + 16);
		if(aHeader.mlUncompressedSize == 0 || aHeader.mlStoredSize == 0 ||
			aHeader.mlUncompressedSize > kVitaMapCacheMaximumChunkSize ||
			aHeader.mlStoredSize > kVitaMapCacheMaximumChunkSize)
			return eVitaMapCacheValidation_InvalidChunk;
		return eVitaMapCacheValidation_Valid;
	}

	inline bool VitaMapCacheBuildPath(uint64_t alPathHash,
		char* apPath, size_t alPathCapacity, bool abTemporary)
	{
		if(alPathHash == 0 || apPath == NULL || alPathCapacity == 0)
			return false;
		const int written = snprintf(apPath, alPathCapacity,
			"ux0:data/Amnesia/cache/maps-v1/%08x%08x.h2vm%s",
			static_cast<unsigned int>(alPathHash >> 32),
			static_cast<unsigned int>(alPathHash),
			abTemporary ? ".tmp" : "");
		return written > 0 && static_cast<size_t>(written) < alPathCapacity;
	}

	inline bool VitaMapCacheBuildBackupPath(uint64_t alPathHash,
		char* apPath, size_t alPathCapacity)
	{
		if(!VitaMapCacheBuildPath(alPathHash, apPath, alPathCapacity,
			false))
			return false;
		const size_t length = strlen(apPath);
		if(length > alPathCapacity || alPathCapacity - length <= 4)
			return false;
		memcpy(apPath + length, ".bak", 5);
		return true;
	}

	inline const char* VitaMapCacheValidationName(
		eVitaMapCacheValidation aValidation)
	{
		switch(aValidation)
		{
		case eVitaMapCacheValidation_Valid: return "valid";
		case eVitaMapCacheValidation_InvalidArgument: return "invalid argument";
		case eVitaMapCacheValidation_InvalidMagic: return "invalid magic";
		case eVitaMapCacheValidation_UnsupportedVersion: return "unsupported version";
		case eVitaMapCacheValidation_IncompatibleAbi: return "incompatible ABI";
		case eVitaMapCacheValidation_InvalidHeader: return "invalid header";
		case eVitaMapCacheValidation_SourceMismatch: return "source mismatch";
		case eVitaMapCacheValidation_InvalidCounts: return "invalid counts";
		case eVitaMapCacheValidation_InvalidChunk: return "invalid chunk";
		case eVitaMapCacheValidation_HashMismatch: return "hash mismatch";
		default: return "unknown";
		}
	}
}

#endif // HPL_VITA_MAP_CACHE_POLICY_H
