/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_GXM_SHADER_CACHE_POLICY_H
#define HPL_VITA_GXM_SHADER_CACHE_POLICY_H

#include "impl/VitaGxmShaderCompilePolicy.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace hpl
{
	/*
	 * A cache file is this fixed little-endian envelope followed immediately by
	 * exactly sceGxmProgramGetSize() bytes.  It is deliberately not a generic
	 * shader container: program, stage and the exact catalog-source identity are
	 * all part of the key.
	 */
	static const size_t kVitaGxmShaderCacheEnvelopeSize = 64u;
	static const uint32_t kVitaGxmShaderCacheFormatVersion = 1u;
	/* Bump when the SHARK_OPT_FAST/fast-math/precision/integer tuple changes. */
	static const uint32_t kVitaGxmShaderCacheCompileProfile = 1u;
	static const uint32_t kVitaGxmShaderCacheMinimumProgramSize = 12u;
	static const uint32_t kVitaGxmShaderCacheMaximumProgramSize =
		4u * 1024u * 1024u;
	static const size_t kVitaGxmShaderCacheMaximumPath = 256u;
	static const char * const kVitaGxmShaderCacheWritableDirectory =
		"ux0:data/Amnesia/gxm-shader-cache-v1";
	static const char * const kVitaGxmShaderCacheBundledDirectory =
		"app0:/gxm-shader-cache-v1";

	enum eVitaGxmShaderCacheLocation
	{
		eVitaGxmShaderCacheLocation_Writable,
		eVitaGxmShaderCacheLocation_Bundled
	};

	enum eVitaGxmShaderCacheEntryState
	{
		eVitaGxmShaderCacheEntryState_Missing,
		eVitaGxmShaderCacheEntryState_Valid,
		eVitaGxmShaderCacheEntryState_Rejected
	};

	enum eVitaGxmShaderCacheSelection
	{
		eVitaGxmShaderCacheSelection_Writable,
		eVitaGxmShaderCacheSelection_Bundled,
		eVitaGxmShaderCacheSelection_Compile
	};

	struct cVitaGxmShaderCacheKey
	{
		cVitaGxmShaderCacheKey()
			: mProgram(eVitaGxmForwardProgram_Count),
			  mStage(static_cast<eVitaGxmForwardStage>(-1)),
			  mlSourceSize(0), mlSourceFnv1a64(0)
		{
		}

		eVitaGxmForwardProgram mProgram;
		eVitaGxmForwardStage mStage;
		uint32_t mlSourceSize;
		uint64_t mlSourceFnv1a64;
	};

	struct cVitaGxmShaderCacheEnvelope
	{
		cVitaGxmShaderCacheEnvelope()
			: mlProgramSize(0), mlProgramFnv1a64(0)
		{
		}

		cVitaGxmShaderCacheKey mKey;
		uint32_t mlProgramSize;
		uint64_t mlProgramFnv1a64;
	};

	enum eVitaGxmShaderCacheValidation
	{
		eVitaGxmShaderCacheValidation_Valid = 0,
		eVitaGxmShaderCacheValidation_InvalidArgument,
		eVitaGxmShaderCacheValidation_InvalidMagic,
		eVitaGxmShaderCacheValidation_UnsupportedVersion,
		eVitaGxmShaderCacheValidation_InvalidHeader,
		eVitaGxmShaderCacheValidation_KeyMismatch,
		eVitaGxmShaderCacheValidation_InvalidProgramSize,
		eVitaGxmShaderCacheValidation_FileSizeMismatch,
		eVitaGxmShaderCacheValidation_ProgramHashMismatch,
		eVitaGxmShaderCacheValidation_InvalidGxp
	};

	inline uint32_t VitaGxmShaderCacheReadU32(const unsigned char *apBytes)
	{
		return static_cast<uint32_t>(apBytes[0]) |
			(static_cast<uint32_t>(apBytes[1]) << 8) |
			(static_cast<uint32_t>(apBytes[2]) << 16) |
			(static_cast<uint32_t>(apBytes[3]) << 24);
	}

	inline uint64_t VitaGxmShaderCacheReadU64(const unsigned char *apBytes)
	{
		return static_cast<uint64_t>(VitaGxmShaderCacheReadU32(apBytes)) |
			(static_cast<uint64_t>(VitaGxmShaderCacheReadU32(apBytes + 4)) << 32);
	}

	inline void VitaGxmShaderCacheWriteU32(unsigned char *apBytes,
		uint32_t alValue)
	{
		apBytes[0] = static_cast<unsigned char>(alValue);
		apBytes[1] = static_cast<unsigned char>(alValue >> 8);
		apBytes[2] = static_cast<unsigned char>(alValue >> 16);
		apBytes[3] = static_cast<unsigned char>(alValue >> 24);
	}

	inline void VitaGxmShaderCacheWriteU64(unsigned char *apBytes,
		uint64_t alValue)
	{
		VitaGxmShaderCacheWriteU32(apBytes, static_cast<uint32_t>(alValue));
		VitaGxmShaderCacheWriteU32(apBytes + 4,
			static_cast<uint32_t>(alValue >> 32));
	}

	inline uint64_t VitaGxmShaderCacheFnv1a64(const void *apData,
		size_t alSize)
	{
		if(apData == NULL && alSize != 0) return 0;
		const unsigned char *pBytes =
			static_cast<const unsigned char *>(apData);
		uint64_t hash = UINT64_C(14695981039346656037);
		for(size_t i = 0; i < alSize; ++i)
		{
			hash ^= pBytes[i];
			hash *= UINT64_C(1099511628211);
		}
		return hash;
	}

	inline bool VitaGxmShaderCacheKeysEqual(
		const cVitaGxmShaderCacheKey& aLeft,
		const cVitaGxmShaderCacheKey& aRight)
	{
		return aLeft.mProgram == aRight.mProgram &&
			aLeft.mStage == aRight.mStage &&
			aLeft.mlSourceSize == aRight.mlSourceSize &&
			aLeft.mlSourceFnv1a64 == aRight.mlSourceFnv1a64;
	}

	inline const char *VitaGxmShaderCacheDirectory(
		eVitaGxmShaderCacheLocation aLocation)
	{
		return aLocation == eVitaGxmShaderCacheLocation_Writable
			? kVitaGxmShaderCacheWritableDirectory
			: (aLocation == eVitaGxmShaderCacheLocation_Bundled
				? kVitaGxmShaderCacheBundledDirectory : NULL);
	}

	inline const char *VitaGxmShaderCacheEntryStateName(
		eVitaGxmShaderCacheEntryState aState)
	{
		switch(aState)
		{
		case eVitaGxmShaderCacheEntryState_Missing: return "missing";
		case eVitaGxmShaderCacheEntryState_Valid: return "valid";
		case eVitaGxmShaderCacheEntryState_Rejected: return "rejected";
		default: return "invalid";
		}
	}

	inline bool VitaGxmShouldProbeBundledShaderCache(
		eVitaGxmShaderCacheEntryState aWritableState)
	{
		return aWritableState != eVitaGxmShaderCacheEntryState_Valid;
	}

	inline eVitaGxmShaderCacheSelection VitaGxmSelectShaderCacheEntry(
		eVitaGxmShaderCacheEntryState aWritableState,
		eVitaGxmShaderCacheEntryState aBundledState)
	{
		if(aWritableState == eVitaGxmShaderCacheEntryState_Valid)
			return eVitaGxmShaderCacheSelection_Writable;
		if(aBundledState == eVitaGxmShaderCacheEntryState_Valid)
			return eVitaGxmShaderCacheSelection_Bundled;
		return eVitaGxmShaderCacheSelection_Compile;
	}

	inline bool VitaGxmBuildShaderCachePath(
		const cVitaGxmShaderCacheKey& aKey,
		eVitaGxmShaderCacheLocation aLocation, char *apPath,
		size_t alPathSize, bool abTemporary)
	{
		if(apPath == NULL || alPathSize == 0 ||
			(abTemporary &&
				aLocation != eVitaGxmShaderCacheLocation_Writable))
			return false;
		const char *pDirectory = VitaGxmShaderCacheDirectory(aLocation);
		const cVitaGxmForwardProgramContract *pContract =
			VitaGxmGetForwardProgramContract(aKey.mProgram);
		if(pDirectory == NULL || pContract == NULL) return false;
		const char *pStage = aKey.mStage == eVitaGxmForwardStage_Vertex
			? "vert" : (aKey.mStage == eVitaGxmForwardStage_Fragment
				? "frag" : NULL);
		if(pStage == NULL) return false;
		const uint32_t hashHigh =
			static_cast<uint32_t>(aKey.mlSourceFnv1a64 >> 32);
		const uint32_t hashLow =
			static_cast<uint32_t>(aKey.mlSourceFnv1a64);
		const int written = snprintf(apPath, alPathSize,
			"%s/%s.%s.%08X%08X.h2gxp%s", pDirectory,
			pContract->mpName, pStage, hashHigh, hashLow,
			abTemporary ? ".tmp" : "");
		return written > 0 && static_cast<size_t>(written) < alPathSize;
	}

	inline bool VitaGxmMakeShaderCacheKey(
		const cVitaGxmShaderCompileDecision& aDecision,
		const char *apSource, size_t alSourceSize,
		cVitaGxmShaderCacheKey& aKey)
	{
		aKey = cVitaGxmShaderCacheKey();
		if(aDecision.mAdmission != eVitaGxmShaderCompileAdmission_Allowed ||
			aDecision.mProgram < eVitaGxmForwardProgram_Solid ||
			aDecision.mProgram >= eVitaGxmForwardProgram_Count ||
			(aDecision.mStage != eVitaGxmForwardStage_Vertex &&
			 aDecision.mStage != eVitaGxmForwardStage_Fragment))
			return false;

		const cVitaGxmForwardShaderSourceIdentity *pIdentity =
			VitaGxmGetForwardShaderSourceIdentity(
				aDecision.mProgram, aDecision.mStage);
		cVitaGxmForwardShaderSourceView catalog;
		if(pIdentity == NULL || apSource == NULL ||
			!VitaGxmGetForwardShaderSource(aDecision.mProgram,
				aDecision.mStage, catalog) || catalog.mpSource == NULL ||
			pIdentity->mlSourceSize == 0 ||
			pIdentity->mlSourceSize > UINT32_MAX ||
			alSourceSize != pIdentity->mlSourceSize ||
			catalog.mlSourceSize != alSourceSize ||
			memcmp(catalog.mpSource, apSource, alSourceSize) != 0 ||
			VitaGxmForwardShaderSourceFnv1a64(apSource, alSourceSize) !=
				pIdentity->mlFnv1a64)
			return false;

		aKey.mProgram = aDecision.mProgram;
		aKey.mStage = aDecision.mStage;
		aKey.mlSourceSize = static_cast<uint32_t>(pIdentity->mlSourceSize);
		aKey.mlSourceFnv1a64 = pIdentity->mlFnv1a64;
		return true;
	}

	inline bool VitaGxmEncodeShaderCacheEnvelope(
		const cVitaGxmShaderCacheEnvelope& aEnvelope,
		unsigned char *apBytes, size_t alSize)
	{
		if(apBytes == NULL || alSize < kVitaGxmShaderCacheEnvelopeSize ||
			aEnvelope.mKey.mProgram < eVitaGxmForwardProgram_Solid ||
			aEnvelope.mKey.mProgram >= eVitaGxmForwardProgram_Count ||
			(aEnvelope.mKey.mStage != eVitaGxmForwardStage_Vertex &&
			 aEnvelope.mKey.mStage != eVitaGxmForwardStage_Fragment) ||
			aEnvelope.mKey.mlSourceSize == 0 ||
			aEnvelope.mlProgramSize < kVitaGxmShaderCacheMinimumProgramSize ||
			aEnvelope.mlProgramSize > kVitaGxmShaderCacheMaximumProgramSize)
			return false;

		memset(apBytes, 0, kVitaGxmShaderCacheEnvelopeSize);
		static const unsigned char magic[8] = {
			'H', 'P', 'L', '2', 'G', 'X', 'P', 'C'
		};
		memcpy(apBytes, magic, sizeof(magic));
		VitaGxmShaderCacheWriteU32(apBytes + 8,
			kVitaGxmShaderCacheFormatVersion);
		VitaGxmShaderCacheWriteU32(apBytes + 12,
			static_cast<uint32_t>(kVitaGxmShaderCacheEnvelopeSize));
		VitaGxmShaderCacheWriteU32(apBytes + 16,
			static_cast<uint32_t>(aEnvelope.mKey.mProgram));
		VitaGxmShaderCacheWriteU32(apBytes + 20,
			static_cast<uint32_t>(aEnvelope.mKey.mStage));
		VitaGxmShaderCacheWriteU32(apBytes + 24,
			aEnvelope.mKey.mlSourceSize);
		VitaGxmShaderCacheWriteU32(apBytes + 28,
			kVitaGxmShaderCacheCompileProfile);
		VitaGxmShaderCacheWriteU64(apBytes + 32,
			aEnvelope.mKey.mlSourceFnv1a64);
		VitaGxmShaderCacheWriteU32(apBytes + 40, aEnvelope.mlProgramSize);
		VitaGxmShaderCacheWriteU64(apBytes + 48,
			aEnvelope.mlProgramFnv1a64);
		return true;
	}

	inline eVitaGxmShaderCacheValidation VitaGxmDecodeShaderCacheEnvelope(
		const unsigned char *apBytes, size_t alSize,
		const cVitaGxmShaderCacheKey& aExpectedKey, size_t alFileSize,
		cVitaGxmShaderCacheEnvelope& aEnvelope)
	{
		aEnvelope = cVitaGxmShaderCacheEnvelope();
		if(apBytes == NULL || alSize < kVitaGxmShaderCacheEnvelopeSize)
			return eVitaGxmShaderCacheValidation_InvalidArgument;
		static const unsigned char magic[8] = {
			'H', 'P', 'L', '2', 'G', 'X', 'P', 'C'
		};
		if(memcmp(apBytes, magic, sizeof(magic)) != 0)
			return eVitaGxmShaderCacheValidation_InvalidMagic;
		if(VitaGxmShaderCacheReadU32(apBytes + 8) !=
			kVitaGxmShaderCacheFormatVersion)
			return eVitaGxmShaderCacheValidation_UnsupportedVersion;
		if(VitaGxmShaderCacheReadU32(apBytes + 12) !=
			kVitaGxmShaderCacheEnvelopeSize ||
			VitaGxmShaderCacheReadU32(apBytes + 28) !=
				kVitaGxmShaderCacheCompileProfile ||
			VitaGxmShaderCacheReadU32(apBytes + 44) != 0 ||
			VitaGxmShaderCacheReadU64(apBytes + 56) != 0)
			return eVitaGxmShaderCacheValidation_InvalidHeader;

		aEnvelope.mKey.mProgram = static_cast<eVitaGxmForwardProgram>(
			VitaGxmShaderCacheReadU32(apBytes + 16));
		aEnvelope.mKey.mStage = static_cast<eVitaGxmForwardStage>(
			VitaGxmShaderCacheReadU32(apBytes + 20));
		aEnvelope.mKey.mlSourceSize = VitaGxmShaderCacheReadU32(apBytes + 24);
		aEnvelope.mKey.mlSourceFnv1a64 =
			VitaGxmShaderCacheReadU64(apBytes + 32);
		if(!VitaGxmShaderCacheKeysEqual(aEnvelope.mKey, aExpectedKey))
			return eVitaGxmShaderCacheValidation_KeyMismatch;

		aEnvelope.mlProgramSize = VitaGxmShaderCacheReadU32(apBytes + 40);
		aEnvelope.mlProgramFnv1a64 = VitaGxmShaderCacheReadU64(apBytes + 48);
		if(aEnvelope.mlProgramSize < kVitaGxmShaderCacheMinimumProgramSize ||
			aEnvelope.mlProgramSize > kVitaGxmShaderCacheMaximumProgramSize)
			return eVitaGxmShaderCacheValidation_InvalidProgramSize;
		if(alFileSize != kVitaGxmShaderCacheEnvelopeSize +
			static_cast<size_t>(aEnvelope.mlProgramSize))
			return eVitaGxmShaderCacheValidation_FileSizeMismatch;
		return eVitaGxmShaderCacheValidation_Valid;
	}

	inline eVitaGxmShaderCacheValidation VitaGxmValidateShaderCachePayload(
		const cVitaGxmShaderCacheEnvelope& aEnvelope,
		const unsigned char *apProgram, size_t alProgramSize)
	{
		if(apProgram == NULL || alProgramSize != aEnvelope.mlProgramSize)
			return eVitaGxmShaderCacheValidation_FileSizeMismatch;
		if(VitaGxmShaderCacheFnv1a64(apProgram, alProgramSize) !=
			aEnvelope.mlProgramFnv1a64)
			return eVitaGxmShaderCacheValidation_ProgramHashMismatch;
		if(alProgramSize < kVitaGxmShaderCacheMinimumProgramSize ||
			alProgramSize > kVitaGxmShaderCacheMaximumProgramSize ||
			apProgram[0] != 'G' || apProgram[1] != 'X' ||
			apProgram[2] != 'P' || apProgram[3] != 0 ||
			VitaGxmShaderCacheReadU32(apProgram + 8) != alProgramSize)
			return eVitaGxmShaderCacheValidation_InvalidGxp;
		return eVitaGxmShaderCacheValidation_Valid;
	}
}

#endif // HPL_VITA_GXM_SHADER_CACHE_POLICY_H
