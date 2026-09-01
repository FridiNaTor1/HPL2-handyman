/*
 * Copyright © 2009-2020 Frictional Games
 * Copyright © 2026 HPL2-handyman contributors
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 */

#include "impl/VitaGxmContext.h"

#if defined(HPL2_VITA)

#include "impl/VitaGxmBootstrapShaders.h"
#include "impl/VitaGxmColorShaders.h"
#include "impl/VitaGxmMeshShaders.h"
#include "impl/VitaGxmResourcePolicy.h"
#include "impl/VitaGxmTexturedShaders.h"

#include <psp2/display.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr/thread.h>

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <utility>

namespace hpl {
	struct cVitaGxmTextureArenaPage;

	/**
	 * A live texture owns one record. It becomes an intrusive deferred queue node
	 * while submitted GPU work drains and then an intrusive arena free-span node.
	 * The transition from a live texture never allocates host memory.
	 */
	struct cVitaGxmDeferredTexture
	{
		cVitaGxmTextureArenaPage* mpPage;
		unsigned int mlOffset;
		unsigned int mlAllocationSize;
		eVitaGxmMemoryDomain mMemoryDomain;
		SceUID mDedicatedUid;
		void* mpDedicatedAddress;
		cVitaGxmDeferredTexture* mpNext;
	};

	/** A forward mesh owns one empty record from creation until destruction.
	 * During an active frame the allocation is moved into this record, allowing
	 * the engine-side vertex-buffer object to disappear without allocating or
	 * invalidating storage that submitted draws can still read. */
	struct cVitaGxmDeferredForwardMesh
	{
		SceUID mVertexUid;
		SceUID mIndexUid;
		void* mpVertices;
		void* mpIndices;
		unsigned int mlVertexAllocationSize;
		unsigned int mlIndexAllocationSize;
		cVitaGxmDeferredForwardMesh* mpNext;
	};

	/** A retained kernel mapping split into 4 KiB texture slices. */
	struct cVitaGxmTextureArenaPage
	{
		SceUID mUid;
		void* mpAddress;
		unsigned int mlSize;
		cVitaGxmDeferredTexture* mpFreeSpans;
		cVitaGxmTextureArenaPage* mpNext;
	};

	namespace {
		const unsigned int kDisplayQueueMaxPendingCount = 2;
		const unsigned int kPatcherBufferSize = 64 * 1024;
		const unsigned int kPatcherVertexUsseSize = 64 * 1024;
		const unsigned int kPatcherFragmentUsseSize = 64 * 1024;
		// SDL's native renderer uses a 2 MiB per-frame pool. This also leaves
		// room for several HPL GUI material batches before presentation.
		const unsigned int kDynamicVertexBufferSize = 2 * 1024 * 1024;

		unsigned int AlignUp(unsigned int alValue, unsigned int alAlignment)
		{
			return (alValue + alAlignment - 1) & ~(alAlignment - 1);
		}

		float ClampUnit(float afValue)
		{
			if(afValue < 0.0f) return 0.0f;
			if(afValue > 1.0f) return 1.0f;
			return afValue;
		}

		bool OffscreenDepthSurvivesSceneBoundary(
			const SceGxmDepthStencilSurface* apDepthStencilSurface)
		{
			if(apDepthStencilSurface == NULL) return false;
			if(!sceGxmDepthStencilSurfaceIsEnabled(apDepthStencilSurface))
				return true;
			return sceGxmDepthStencilSurfaceGetForceLoadMode(
				apDepthStencilSurface) ==
					SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED &&
				sceGxmDepthStencilSurfaceGetForceStoreMode(
					apDepthStencilSurface) ==
					SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED;
		}

		bool IsPowerOfTwo(unsigned int alValue)
		{
			return alValue != 0 && (alValue & (alValue - 1u)) == 0;
		}

		SceGxmTextureFormat ToGxmCompressedTextureFormat(
			eVitaGxmBlockCompression aCompression)
		{
			switch(aCompression)
			{
			case eVitaGxmBlockCompression_BC1:
				return SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR;
			case eVitaGxmBlockCompression_BC2:
				return SCE_GXM_TEXTURE_FORMAT_UBC2_ABGR;
			case eVitaGxmBlockCompression_BC3:
				return SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR;
			default:
				return SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR;
			}
		}

		const unsigned int kCubeFaceCount = 6;
		const unsigned int kMaximumTextureMipCount = 13;

		struct cCubeRgbaMipLayout
		{
			unsigned int mlWidth;
			unsigned int mlHeight;
			unsigned int mlStorageOffset;
			unsigned int mlStorageByteSize;
		};

		bool TryAlignUpBounded(unsigned int alValue,
			unsigned int alAlignment, unsigned int& alAlignedValue)
		{
			if(alAlignment == 0 ||
				(alAlignment & (alAlignment - 1u)) != 0 ||
				alValue > UINT32_MAX - (alAlignment - 1u))
				return false;
			alAlignedValue = (alValue + alAlignment - 1u) &
				~(alAlignment - 1u);
			return alAlignedValue >= alValue;
		}

		bool TryCubeFaceAllocationLayout(unsigned int alFaceByteSize,
			unsigned int alFaceAlignment, unsigned int& alFaceStride,
			unsigned int& alTotalByteSize)
		{
			if(!TryAlignUpBounded(alFaceByteSize, alFaceAlignment,
				alFaceStride) ||
				alFaceStride > UINT32_MAX / kCubeFaceCount)
				return false;
			alTotalByteSize = alFaceStride * kCubeFaceCount;
			return alTotalByteSize != 0;
		}

		unsigned int CubeFaceAlignment(unsigned int alWidth,
			unsigned int alHeight, bool abCompressed,
			unsigned int alAuthoredLevelCount)
		{
			// GXM places non-mipmapped faces consecutively. Mipmapped faces use
			// the hardware's documented 2 KiB boundary for these base formats and
			// dimensions; smaller faces retain the universal four-byte boundary.
			if(alAuthoredLevelCount <= 1) return 4;
			if(abCompressed)
				return alWidth >= 32 && alHeight >= 32 ? 2048 : 4;
			return alWidth >= 16 && alHeight >= 16 ? 2048 : 4;
		}

		bool CubeDimensionsAreValid(unsigned int alWidth,
			unsigned int alHeight, unsigned int alAuthoredLevelCount)
		{
			if(alWidth == 0 || alWidth != alHeight ||
				alWidth > kVitaGxmMaximumLinearTextureDimension ||
				!IsPowerOfTwo(alWidth) || !IsPowerOfTwo(alHeight) ||
				alAuthoredLevelCount == 0 ||
				alAuthoredLevelCount > kMaximumTextureMipCount)
				return false;
			return alAuthoredLevelCount <=
				VitaGxmFullMipCount(alWidth, alHeight);
		}

		bool TryCubeRgbaMipChainLayout(unsigned int alWidth,
			unsigned int alHeight, unsigned int alAuthoredLevelCount,
			cCubeRgbaMipLayout* apLayouts,
			unsigned int& alStorageLevelCount,
			unsigned int& alFaceStride,
			unsigned int& alTotalByteSize)
		{
			if(apLayouts == NULL || !CubeDimensionsAreValid(alWidth,
				alHeight, alAuthoredLevelCount))
				return false;
			alStorageLevelCount = alAuthoredLevelCount > 1
				? VitaGxmFullMipCount(alWidth, alHeight) : 1;
			if(alStorageLevelCount == 0 ||
				alStorageLevelCount > kMaximumTextureMipCount)
				return false;

			unsigned int width = alWidth;
			unsigned int height = alHeight;
			unsigned int offset = 0;
			for(unsigned int level = 0; level < alStorageLevelCount; ++level)
			{
				const uint64_t byteSize = static_cast<uint64_t>(width) *
					height * 4u;
				if(byteSize > UINT32_MAX || byteSize > UINT32_MAX - offset)
					return false;
				apLayouts[level].mlWidth = width;
				apLayouts[level].mlHeight = height;
				apLayouts[level].mlStorageOffset = offset;
				apLayouts[level].mlStorageByteSize =
					static_cast<unsigned int>(byteSize);
				offset += static_cast<unsigned int>(byteSize);
				if(width > 1) width >>= 1;
				if(height > 1) height >>= 1;
			}
			return TryCubeFaceAllocationLayout(offset,
				CubeFaceAlignment(alWidth, alHeight, false,
					alAuthoredLevelCount),
				alFaceStride, alTotalByteSize);
		}

		bool SwizzleCubeRgbaMip(eVitaGxmTextureSourceFormat aSourceFormat,
			const cVitaGxmTextureMipView& aSource,
			const cCubeRgbaMipLayout& aLayout,
			unsigned char* apDestination)
		{
			const unsigned int bytesPerPixel =
				VitaGxmTextureSourceBytesPerPixel(aSourceFormat);
			if(bytesPerPixel == 0 || aSource.mpPixels == NULL ||
				apDestination == NULL ||
				aLayout.mlWidth > UINT32_MAX / bytesPerPixel)
				return false;
			const unsigned int sourceRowSize =
				aLayout.mlWidth * bytesPerPixel;
			const unsigned int sourcePitch = aSource.mlSourcePitch == 0
				? sourceRowSize : aSource.mlSourcePitch;
			if(sourcePitch < sourceRowSize) return false;
			const uint64_t requiredByteSize =
				static_cast<uint64_t>(aLayout.mlHeight - 1u) * sourcePitch +
				sourceRowSize;
			if(requiredByteSize > aSource.mlByteSize ||
				aLayout.mlStorageByteSize !=
					static_cast<uint64_t>(aLayout.mlWidth) *
						aLayout.mlHeight * 4u)
				return false;

			const unsigned char* pSource =
				static_cast<const unsigned char*>(aSource.mpPixels);
			for(unsigned int y = 0; y < aLayout.mlHeight; ++y)
			{
				const unsigned char* pSourceRow = pSource + y * sourcePitch;
				for(unsigned int x = 0; x < aLayout.mlWidth; ++x)
				{
					unsigned int destinationPixel = 0;
					if(!VitaGxmTryCompressedBlockIndex(x, y,
						aLayout.mlWidth, aLayout.mlHeight,
						destinationPixel) ||
						!VitaGxmConvertTextureRowToRgba8(aSourceFormat,
							pSourceRow + x * bytesPerPixel, 1,
							apDestination + destinationPixel * 4u))
						return false;
				}
			}
			return true;
		}

		int InitNativeCubeTexture(SceGxmTexture& aTexture,
			const void* apPixels, SceGxmTextureFormat aFormat,
			unsigned int alWidth, unsigned int alHeight,
			unsigned int alAuthoredLevelCount)
		{
			const unsigned int nativeMipCount = alAuthoredLevelCount > 1
				? alAuthoredLevelCount : 0;
			int result = sceGxmTextureInitCube(&aTexture, apPixels, aFormat,
				alWidth, alHeight, nativeMipCount);
			if(result >= 0) result = sceGxmTextureSetMinFilter(
				&aTexture, SCE_GXM_TEXTURE_FILTER_POINT);
			if(result >= 0) result = sceGxmTextureSetMagFilter(
				&aTexture, SCE_GXM_TEXTURE_FILTER_POINT);
			if(result >= 0) result = sceGxmTextureSetMipFilter(
				&aTexture, SCE_GXM_TEXTURE_MIP_FILTER_DISABLED);
			if(result >= 0) result = sceGxmTextureSetUAddrMode(
				&aTexture, SCE_GXM_TEXTURE_ADDR_CLAMP);
			if(result >= 0) result = sceGxmTextureSetVAddrMode(
				&aTexture, SCE_GXM_TEXTURE_ADDR_CLAMP);
			if(result >= 0) result = sceGxmTextureSetGammaMode(
				&aTexture, SCE_GXM_TEXTURE_GAMMA_NONE);
			if(result >= 0) result = sceGxmTextureValidate(&aTexture);
			if(result >= 0 && sceGxmTextureGetType(&aTexture) !=
				SCE_GXM_TEXTURE_CUBE)
				result = -1;
			return result;
		}

		SceGxmBlendFactor ToGxmBlendFactor(eVitaGxmGuiBlendFactor aFactor)
		{
			switch(aFactor)
			{
			case eVitaGxmGuiBlendFactor_Zero:
				return SCE_GXM_BLEND_FACTOR_ZERO;
			case eVitaGxmGuiBlendFactor_One:
				return SCE_GXM_BLEND_FACTOR_ONE;
			case eVitaGxmGuiBlendFactor_SourceAlpha:
				return SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
			case eVitaGxmGuiBlendFactor_OneMinusSourceAlpha:
				return SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
			case eVitaGxmGuiBlendFactor_DestinationColor:
				return SCE_GXM_BLEND_FACTOR_DST_COLOR;
			}
			return SCE_GXM_BLEND_FACTOR_ZERO;
		}

		void MakeScreenOrtho(float* apMatrix)
		{
			memset(apMatrix, 0, 16 * sizeof(float));
			apMatrix[0] = 2.0f / cVitaGxmContext::kScreenWidth;
			apMatrix[5] = -2.0f / cVitaGxmContext::kScreenHeight;
			apMatrix[10] = -2.0f;
			apMatrix[12] = -1.0f;
			apMatrix[13] = 1.0f;
			apMatrix[14] = 1.0f;
			apMatrix[15] = 1.0f;
		}
	}

	//-----------------------------------------------------------------------

	void cVitaGxmContext::ResetMemoryBlock(cMemoryBlock& aBlock)
	{
		aBlock.mUid = -1;
		aBlock.mpAddress = NULL;
		aBlock.mlSize = 0;
	}

	void cVitaGxmContext::ResetTextureHandle(cVitaGxmTexture2D& aTexture)
	{
		aTexture.mUid = -1;
		aTexture.mpPixels = NULL;
		aTexture.mlAllocationSize = 0;
		aTexture.mlWidth = 0;
		aTexture.mlHeight = 0;
		aTexture.mlPitch = 0;
		aTexture.mlMipCount = 0;
		aTexture.mlStorageByteSize = 0;
		aTexture.mbCompressed = false;
		aTexture.mbCube = false;
		aTexture.mRequestedMemoryDomain = eVitaGxmMemoryDomain_MainArena;
		aTexture.mActualMemoryDomain = eVitaGxmMemoryDomain_MainArena;
		aTexture.mbMemoryDomainFallback = false;
		aTexture.mpOwner = NULL;
		aTexture.mpRetirementRecord = NULL;
		memset(&aTexture.mTexture, 0, sizeof(aTexture.mTexture));
	}

	void cVitaGxmContext::ResetForwardMeshHandle(
		cVitaGxmForwardMesh& aMesh)
	{
		aMesh.mVertexUid = -1;
		aMesh.mIndexUid = -1;
		aMesh.mpVertices = NULL;
		aMesh.mpIndices = NULL;
		aMesh.mlVertexAllocationSize = 0;
		aMesh.mlIndexAllocationSize = 0;
		aMesh.mlVertexCount = 0;
		aMesh.mlIndexCount = 0;
		aMesh.mpOwner = NULL;
		aMesh.mpRetirementRecord = NULL;
	}

	bool cVitaGxmContext::AllocateTextureArenaSlice(
		unsigned int alByteSize, cVitaGxmDeferredTexture*& apRecord,
		SceUID& aUid, void*& apPixels, unsigned int& alAllocationSize)
	{
		apRecord = NULL;
		aUid = -1;
		apPixels = NULL;
		alAllocationSize = 0;
		unsigned int allocationSize = 0;
		unsigned int pageSize = 0;
		if(!VitaGxmTryTextureArenaSliceLayout(alByteSize,
			allocationSize, pageSize))
		{
			mlLastErrorCode = -1;
			return false;
		}

		// Prefer an exact free span: it already is the texture's preallocated
		// retirement record, so allocation can succeed under host heap pressure.
		for(cVitaGxmTextureArenaPage* pPage = mpTextureArenaPages;
			pPage != NULL; pPage = pPage->mpNext)
		{
			cVitaGxmDeferredTexture** ppSpan = &pPage->mpFreeSpans;
			while(*ppSpan != NULL)
			{
				cVitaGxmDeferredTexture* pSpan = *ppSpan;
				if(pSpan->mlAllocationSize == allocationSize)
				{
					*ppSpan = pSpan->mpNext;
					pSpan->mpNext = NULL;
					apRecord = pSpan;
					aUid = pPage->mUid;
					apPixels = static_cast<unsigned char*>(pPage->mpAddress) +
						pSpan->mlOffset;
					alAllocationSize = allocationSize;
					return true;
				}
				ppSpan = &pSpan->mpNext;
			}
		}

		// Splitting retains the old node for the remainder and allocates the live
		// texture's record now, never later from its destruction path.
		for(cVitaGxmTextureArenaPage* pPage = mpTextureArenaPages;
			pPage != NULL; pPage = pPage->mpNext)
		{
			for(cVitaGxmDeferredTexture* pSpan = pPage->mpFreeSpans;
				pSpan != NULL; pSpan = pSpan->mpNext)
			{
				if(pSpan->mlAllocationSize <= allocationSize) continue;
				cVitaGxmDeferredTexture* pTextureRecord =
					static_cast<cVitaGxmDeferredTexture*>(
						malloc(sizeof(cVitaGxmDeferredTexture)));
				if(pTextureRecord == NULL)
				{
					mlLastErrorCode = -1;
					return false;
				}
				pTextureRecord->mpPage = pPage;
				pTextureRecord->mlOffset = pSpan->mlOffset;
				pTextureRecord->mlAllocationSize = allocationSize;
				pTextureRecord->mMemoryDomain =
					eVitaGxmMemoryDomain_MainArena;
				pTextureRecord->mDedicatedUid = -1;
				pTextureRecord->mpDedicatedAddress = NULL;
				pTextureRecord->mpNext = NULL;
				pSpan->mlOffset += allocationSize;
				pSpan->mlAllocationSize -= allocationSize;
				apRecord = pTextureRecord;
				aUid = pPage->mUid;
				apPixels = static_cast<unsigned char*>(pPage->mpAddress) +
					pTextureRecord->mlOffset;
				alAllocationSize = allocationSize;
				return true;
			}
		}

		cVitaGxmTextureArenaPage* pPage =
			static_cast<cVitaGxmTextureArenaPage*>(
				malloc(sizeof(cVitaGxmTextureArenaPage)));
		cVitaGxmDeferredTexture* pTextureRecord =
			static_cast<cVitaGxmDeferredTexture*>(
				malloc(sizeof(cVitaGxmDeferredTexture)));
		cVitaGxmDeferredTexture* pRemainder = NULL;
		if(pageSize > allocationSize)
			pRemainder = static_cast<cVitaGxmDeferredTexture*>(
				malloc(sizeof(cVitaGxmDeferredTexture)));
		if(pPage == NULL || pTextureRecord == NULL ||
			(pageSize > allocationSize && pRemainder == NULL))
		{
			free(pRemainder);
			free(pTextureRecord);
			free(pPage);
			mlLastErrorCode = -1;
			return false;
		}

		cMemoryBlock block;
		ResetMemoryBlock(block);
		if(!AllocateMappedMemory("hpl2_gxm_texture_arena",
			SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, pageSize,
			SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE,
			block))
		{
			free(pRemainder);
			free(pTextureRecord);
			free(pPage);
			return false;
		}

		pPage->mUid = block.mUid;
		pPage->mpAddress = block.mpAddress;
		pPage->mlSize = block.mlSize;
		pPage->mpFreeSpans = pRemainder;
		pPage->mpNext = mpTextureArenaPages;
		pTextureRecord->mpPage = pPage;
		pTextureRecord->mlOffset = 0;
		pTextureRecord->mlAllocationSize = allocationSize;
		pTextureRecord->mMemoryDomain = eVitaGxmMemoryDomain_MainArena;
		pTextureRecord->mDedicatedUid = -1;
		pTextureRecord->mpDedicatedAddress = NULL;
		pTextureRecord->mpNext = NULL;
		if(pRemainder != NULL)
		{
			pRemainder->mpPage = pPage;
			pRemainder->mlOffset = allocationSize;
			pRemainder->mlAllocationSize = block.mlSize - allocationSize;
			pRemainder->mMemoryDomain = eVitaGxmMemoryDomain_MainArena;
			pRemainder->mDedicatedUid = -1;
			pRemainder->mpDedicatedAddress = NULL;
			pRemainder->mpNext = NULL;
		}
		mpTextureArenaPages = pPage;
		ResetMemoryBlock(block);
		apRecord = pTextureRecord;
		aUid = pPage->mUid;
		apPixels = pPage->mpAddress;
		alAllocationSize = allocationSize;
		return true;
	}

	bool cVitaGxmContext::ReturnTextureArenaSlice(
		cVitaGxmDeferredTexture* apRecord)
	{
		if(apRecord == NULL ||
			apRecord->mMemoryDomain != eVitaGxmMemoryDomain_MainArena ||
			apRecord->mDedicatedUid >= 0 ||
			apRecord->mpDedicatedAddress != NULL || apRecord->mpPage == NULL ||
			apRecord->mlAllocationSize == 0 ||
			(apRecord->mlOffset &
				(kVitaGxmTextureArenaSliceAlignment - 1u)) != 0 ||
			(apRecord->mlAllocationSize &
				(kVitaGxmTextureArenaSliceAlignment - 1u)) != 0)
			return false;
		cVitaGxmTextureArenaPage* pPage = apRecord->mpPage;
		bool foundPage = false;
		for(cVitaGxmTextureArenaPage* pCandidate = mpTextureArenaPages;
			pCandidate != NULL; pCandidate = pCandidate->mpNext)
		{
			if(pCandidate == pPage)
			{
				foundPage = true;
				break;
			}
		}
		if(!foundPage || pPage->mUid < 0 || pPage->mpAddress == NULL ||
			apRecord->mlOffset > pPage->mlSize ||
			apRecord->mlAllocationSize >
				pPage->mlSize - apRecord->mlOffset)
			return false;

		cVitaGxmDeferredTexture* pPrevious = NULL;
		cVitaGxmDeferredTexture* pNext = pPage->mpFreeSpans;
		while(pNext != NULL && pNext->mlOffset < apRecord->mlOffset)
		{
			if(pNext->mpPage != pPage || pNext->mlAllocationSize == 0 ||
				pNext->mlOffset > pPage->mlSize ||
				pNext->mlAllocationSize > pPage->mlSize - pNext->mlOffset)
				return false;
			pPrevious = pNext;
			pNext = pNext->mpNext;
		}
		if(pNext != NULL && (pNext->mpPage != pPage ||
			pNext->mlAllocationSize == 0 || pNext->mlOffset > pPage->mlSize ||
			pNext->mlAllocationSize > pPage->mlSize - pNext->mlOffset))
			return false;
		const unsigned int recordEnd =
			apRecord->mlOffset + apRecord->mlAllocationSize;
		unsigned int previousEnd = 0;
		if(pPrevious != NULL)
		{
			previousEnd = pPrevious->mlOffset +
				pPrevious->mlAllocationSize;
			if(previousEnd > apRecord->mlOffset) return false;
		}
		if(pNext != NULL && recordEnd > pNext->mlOffset) return false;

		apRecord->mpNext = pNext;
		if(pPrevious != NULL)
			pPrevious->mpNext = apRecord;
		else
			pPage->mpFreeSpans = apRecord;
		if(pNext != NULL && recordEnd == pNext->mlOffset)
		{
			apRecord->mlAllocationSize += pNext->mlAllocationSize;
			apRecord->mpNext = pNext->mpNext;
			free(pNext);
		}
		if(pPrevious != NULL && previousEnd == apRecord->mlOffset)
		{
			pPrevious->mlAllocationSize += apRecord->mlAllocationSize;
			pPrevious->mpNext = apRecord->mpNext;
			free(apRecord);
		}
		return true;
	}

	bool cVitaGxmContext::AllocateDedicatedTextureStorage(
		unsigned int alByteSize, cVitaGxmDeferredTexture*& apRecord,
		SceUID& aUid, void*& apPixels, unsigned int& alAllocationSize)
	{
		apRecord = NULL;
		aUid = -1;
		apPixels = NULL;
		alAllocationSize = 0;
		unsigned int allocationSize = 0;
		if(!VitaGxmTryDedicatedAllocationSize(alByteSize,
			eVitaGxmMemoryDomain_DedicatedCdram, allocationSize))
		{
			mlLastErrorCode = -1;
			return false;
		}

		cVitaGxmDeferredTexture* pRecord =
			static_cast<cVitaGxmDeferredTexture*>(
				malloc(sizeof(cVitaGxmDeferredTexture)));
		if(pRecord == NULL)
		{
			mlLastErrorCode = -1;
			return false;
		}
		cMemoryBlock block;
		ResetMemoryBlock(block);
		if(!AllocateMappedMemory("hpl2_gxm_scene_color_cdram",
			SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, allocationSize,
			SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE, block))
		{
			free(pRecord);
			return false;
		}

		pRecord->mpPage = NULL;
		pRecord->mlOffset = 0;
		pRecord->mlAllocationSize = block.mlSize;
		pRecord->mMemoryDomain = eVitaGxmMemoryDomain_DedicatedCdram;
		pRecord->mDedicatedUid = block.mUid;
		pRecord->mpDedicatedAddress = block.mpAddress;
		pRecord->mpNext = NULL;
		apRecord = pRecord;
		aUid = block.mUid;
		apPixels = block.mpAddress;
		alAllocationSize = block.mlSize;
		ResetMemoryBlock(block);
		return true;
	}

	bool cVitaGxmContext::ReleaseTextureStorage(
		cVitaGxmDeferredTexture* apRecord)
	{
		if(apRecord == NULL) return false;
		if(apRecord->mMemoryDomain == eVitaGxmMemoryDomain_MainArena)
			return ReturnTextureArenaSlice(apRecord);
		if(apRecord->mMemoryDomain !=
			eVitaGxmMemoryDomain_DedicatedCdram || apRecord->mpPage != NULL ||
			apRecord->mlOffset != 0 || apRecord->mlAllocationSize == 0)
			return false;

		if(apRecord->mpDedicatedAddress != NULL)
		{
			const int result = sceGxmUnmapMemory(
				apRecord->mpDedicatedAddress);
			if(result < 0)
				return ReportError("dedicated texture unmap", result);
			apRecord->mpDedicatedAddress = NULL;
		}
		if(apRecord->mDedicatedUid >= 0)
		{
			const int result = sceKernelFreeMemBlock(apRecord->mDedicatedUid);
			if(result < 0)
				return ReportError("dedicated texture free", result);
			apRecord->mDedicatedUid = -1;
		}
		free(apRecord);
		return true;
	}

	bool cVitaGxmContext::TextureStorageMatches(
		const cVitaGxmTexture2D& aTexture,
		const cVitaGxmDeferredTexture* apRecord) const
	{
		if(apRecord == NULL ||
			aTexture.mlAllocationSize != apRecord->mlAllocationSize ||
			aTexture.mActualMemoryDomain != apRecord->mMemoryDomain)
			return false;
		if(apRecord->mMemoryDomain == eVitaGxmMemoryDomain_DedicatedCdram)
			return apRecord->mpPage == NULL && apRecord->mlOffset == 0 &&
				apRecord->mDedicatedUid >= 0 &&
				aTexture.mUid == apRecord->mDedicatedUid &&
				(apRecord->mpDedicatedAddress == NULL ||
					aTexture.mpPixels == apRecord->mpDedicatedAddress);
		if(apRecord->mMemoryDomain != eVitaGxmMemoryDomain_MainArena ||
			apRecord->mDedicatedUid >= 0 ||
			apRecord->mpDedicatedAddress != NULL)
			return false;
		cVitaGxmTextureArenaPage* pPage = apRecord->mpPage;
		return pPage != NULL && pPage->mUid >= 0 && pPage->mpAddress != NULL &&
			apRecord->mlOffset <= pPage->mlSize &&
			apRecord->mlAllocationSize <= pPage->mlSize - apRecord->mlOffset &&
			aTexture.mUid == pPage->mUid &&
			aTexture.mpPixels == static_cast<unsigned char*>(pPage->mpAddress) +
				apRecord->mlOffset;
	}

	bool cVitaGxmContext::ReleaseTextureArenaPages()
	{
		if(mlLiveTextureCount != 0 || mlDeferredTextureCount != 0 ||
			mpDeferredTextureRetirements != NULL)
			return ReportError("texture arena release with live slices", -1);
		cVitaGxmTextureArenaPage** ppPage = &mpTextureArenaPages;
		while(*ppPage != NULL)
		{
			cVitaGxmTextureArenaPage* pPage = *ppPage;
			unsigned int coveredSize = 0;
			for(cVitaGxmDeferredTexture* pSpan = pPage->mpFreeSpans;
				pSpan != NULL; pSpan = pSpan->mpNext)
			{
				if(pSpan->mMemoryDomain !=
					eVitaGxmMemoryDomain_MainArena ||
					pSpan->mDedicatedUid >= 0 ||
					pSpan->mpDedicatedAddress != NULL ||
					pSpan->mpPage != pPage || pSpan->mlOffset != coveredSize ||
					pSpan->mlAllocationSize == 0 || coveredSize > pPage->mlSize ||
					pSpan->mlAllocationSize > pPage->mlSize - coveredSize)
					return ReportError("texture arena free-span coverage", -1);
				coveredSize += pSpan->mlAllocationSize;
			}
			if(coveredSize != pPage->mlSize)
				return ReportError("texture arena incomplete page", -1);
			if(pPage->mpAddress != NULL)
			{
				const int result = sceGxmUnmapMemory(pPage->mpAddress);
				if(result < 0)
					return ReportError("texture arena page unmap", result);
				pPage->mpAddress = NULL;
			}
			if(pPage->mUid >= 0)
			{
				const int result = sceKernelFreeMemBlock(pPage->mUid);
				if(result < 0)
					return ReportError("texture arena page free", result);
				pPage->mUid = -1;
			}
			cVitaGxmDeferredTexture* pSpan = pPage->mpFreeSpans;
			while(pSpan != NULL)
			{
				cVitaGxmDeferredTexture* pNext = pSpan->mpNext;
				free(pSpan);
				pSpan = pNext;
			}
			*ppPage = pPage->mpNext;
			free(pPage);
		}
		return true;
	}

	bool cVitaGxmContext::RetryDeferredTextureRetirements()
	{
		if(mbFrameActive)
			return ReportError(
				"deferred texture retirement during an active frame", -1);

		while(mpDeferredTextureRetirements != NULL)
		{
			if(mlDeferredTextureCount == 0 || mlLiveTextureCount == 0)
				return ReportError("deferred texture count mismatch", -1);
			cVitaGxmDeferredTexture* pRecord =
				mpDeferredTextureRetirements;
			cVitaGxmDeferredTexture* pNext = pRecord->mpNext;
			if(!ReleaseTextureStorage(pRecord))
				return ReportError("deferred texture storage release", -1);
			mpDeferredTextureRetirements = pNext;
			--mlDeferredTextureCount;
			--mlLiveTextureCount;
		}
		if(mlDeferredTextureCount != 0)
			return ReportError("deferred texture count mismatch", -1);
		return true;
	}

	bool cVitaGxmContext::ReleaseDeferredForwardMesh(
		cVitaGxmDeferredForwardMesh& aRecord)
	{
		const char* pFailedOperation = NULL;
		int failedResult = 0;
		if(aRecord.mpIndices != NULL)
		{
			const int result = sceGxmUnmapMemory(aRecord.mpIndices);
			if(result < 0)
			{
				pFailedOperation = "deferred forward index unmap";
				failedResult = result;
			}
			else
				aRecord.mpIndices = NULL;
		}
		if(aRecord.mpIndices == NULL && aRecord.mIndexUid >= 0)
		{
			const int result = sceKernelFreeMemBlock(aRecord.mIndexUid);
			if(result < 0)
			{
				if(pFailedOperation == NULL)
				{
					pFailedOperation = "deferred forward index free";
					failedResult = result;
				}
			}
			else
			{
				aRecord.mIndexUid = -1;
				aRecord.mlIndexAllocationSize = 0;
			}
		}

		if(aRecord.mpVertices != NULL)
		{
			const int result = sceGxmUnmapMemory(aRecord.mpVertices);
			if(result < 0)
			{
				if(pFailedOperation == NULL)
				{
					pFailedOperation = "deferred forward vertex unmap";
					failedResult = result;
				}
			}
			else
				aRecord.mpVertices = NULL;
		}
		if(aRecord.mpVertices == NULL && aRecord.mVertexUid >= 0)
		{
			const int result = sceKernelFreeMemBlock(aRecord.mVertexUid);
			if(result < 0)
			{
				if(pFailedOperation == NULL)
				{
					pFailedOperation = "deferred forward vertex free";
					failedResult = result;
				}
			}
			else
			{
				aRecord.mVertexUid = -1;
				aRecord.mlVertexAllocationSize = 0;
			}
		}
		if(pFailedOperation != NULL)
			return ReportError(pFailedOperation, failedResult);
		return aRecord.mVertexUid < 0 && aRecord.mIndexUid < 0 &&
			aRecord.mpVertices == NULL && aRecord.mpIndices == NULL;
	}

	bool cVitaGxmContext::RetryDeferredForwardMeshRetirements()
	{
		if(mbFrameActive)
			return ReportError(
				"deferred forward mesh retirement during an active frame", -1);
		while(mpDeferredForwardMeshRetirements != NULL)
		{
			if(mlDeferredForwardMeshCount == 0 || mlLiveMeshCount == 0)
				return ReportError("deferred forward mesh count mismatch", -1);
			cVitaGxmDeferredForwardMesh* pRecord =
				mpDeferredForwardMeshRetirements;
			if(!ReleaseDeferredForwardMesh(*pRecord)) return false;
			mpDeferredForwardMeshRetirements = pRecord->mpNext;
			free(pRecord);
			--mlDeferredForwardMeshCount;
			--mlLiveMeshCount;
		}
		if(mlDeferredForwardMeshCount != 0)
			return ReportError("deferred forward mesh count mismatch", -1);
		return true;
	}

	void cVitaGxmContext::PrepareImmediateRetirement()
	{
		if(mRetirementBatchPolicy.CanRetireWithoutIdleWait()) return;
		if(mpContext != NULL) sceGxmFinish(mpContext);
		// MarkIdle is deliberately a no-op outside a scope. Standalone
		// destruction therefore retains its historical one-finish-per-call
		// behavior, while the remainder of an active batch can share this proof.
		mRetirementBatchPolicy.MarkIdle();
	}

	bool cVitaGxmContext::RegisterFrameBufferResource()
	{
		if(!mbInitialized || !IsNativeContextAlive() ||
			mlLiveFrameBufferCount == UINT32_MAX)
			return ReportError("framebuffer resource registration", -1);
		++mlLiveFrameBufferCount;
		return true;
	}

	bool cVitaGxmContext::UnregisterFrameBufferResource()
	{
		if(mlLiveFrameBufferCount == 0)
			return ReportError("framebuffer resource count mismatch", -1);
		--mlLiveFrameBufferCount;
		return true;
	}

	bool cVitaGxmContext::RegisterDepthStencilResource()
	{
		if(!mbInitialized || !IsNativeContextAlive() ||
			mlLiveDepthStencilCount == UINT32_MAX)
			return ReportError("depth/stencil resource registration", -1);
		++mlLiveDepthStencilCount;
		return true;
	}

	bool cVitaGxmContext::UnregisterDepthStencilResource()
	{
		if(mlLiveDepthStencilCount == 0)
			return ReportError("depth/stencil resource count mismatch", -1);
		--mlLiveDepthStencilCount;
		return true;
	}

	//-----------------------------------------------------------------------

	cVitaGxmTexture2D::cVitaGxmTexture2D()
		: mUid(-1), mpPixels(NULL), mlAllocationSize(0), mlWidth(0),
		  mlHeight(0), mlPitch(0), mlMipCount(0), mlStorageByteSize(0),
		  mbCompressed(false), mbCube(false),
		  mRequestedMemoryDomain(eVitaGxmMemoryDomain_MainArena),
		  mActualMemoryDomain(eVitaGxmMemoryDomain_MainArena),
		  mbMemoryDomainFallback(false), mpOwner(NULL),
		  mpRetirementRecord(NULL)
	{
		memset(&mTexture, 0, sizeof(mTexture));
	}

	cVitaGxmStaticMesh::cVitaGxmStaticMesh()
		: mVertexUid(-1), mIndexUid(-1), mpVertices(NULL), mpIndices(NULL),
		  mlVertexAllocationSize(0), mlIndexAllocationSize(0),
		  mlVertexCount(0), mlIndexCount(0), mpOwner(NULL)
	{
	}

	cVitaGxmForwardMesh::cVitaGxmForwardMesh()
		: mVertexUid(-1), mIndexUid(-1), mpVertices(NULL), mpIndices(NULL),
		  mlVertexAllocationSize(0), mlIndexAllocationSize(0),
		  mlVertexCount(0), mlIndexCount(0), mpOwner(NULL),
		  mpRetirementRecord(NULL)
	{
	}

	//-----------------------------------------------------------------------

	cVitaGxmContext::cVitaGxmContext()
		: mbLibraryInitialized(false), mbInitialized(false),
		  mbFrameActive(false), mbSceneActive(false),
		  mbActiveSceneIsDisplay(false), mbDisplayPresented(false),
		  mbVsync(true), mlActiveSceneWidth(0), mlActiveSceneHeight(0),
		  mlSceneCount(0), mlDisplaySceneCount(0), mlOffscreenSceneCount(0),
		  mlLastDynamicVertexWaitUs(0), mlLastDisplayQueueWaitUs(0),
		  mlLastSceneCount(0), mlLastDisplaySceneCount(0),
		  mlLastOffscreenSceneCount(0),
		  mlLastErrorCode(0),
		  mpContext(NULL), mpContextHostMemory(NULL), mpRenderTarget(NULL),
		  mpActiveRenderTarget(NULL), mpActiveFragmentSyncObject(NULL),
		  mpActiveColorSurface(NULL), mpActiveDepthStencilSurface(NULL),
		  mpShaderPatcher(NULL), mlFrontBufferIndex(0), mlBackBufferIndex(0),
		  mClearVertexProgramId(NULL), mClearFragmentProgramId(NULL),
		  mbClearVertexRegistered(false), mbClearFragmentRegistered(false),
		  mpClearVertexProgram(NULL), mpClearFragmentProgram(NULL),
		  mpDepthClearFragmentProgram(NULL),
		  mpClearColorParameter(NULL), mColorVertexProgramId(NULL),
		  mColorFragmentProgramId(NULL), mbColorVertexRegistered(false),
		  mbColorFragmentRegistered(false), mpColorVertexProgram(NULL),
		  mpStencilMaskFragmentProgram(NULL),
		  mpColorWvpParameter(NULL),
		  mTextureVertexProgramId(NULL),
		  mTextureFragmentProgramId(NULL), mbTextureVertexRegistered(false),
		  mbTextureFragmentRegistered(false), mpTextureVertexProgram(NULL),
		  mpTextureWvpParameter(NULL),
		  mlTextureSamplerIndex(0), mlLiveTextureCount(0),
		  mlDeferredTextureCount(0), mpDeferredTextureRetirements(NULL),
		  mpTextureArenaPages(NULL),
		  mMeshVertexProgramId(NULL), mMeshFragmentProgramId(NULL),
		  mbMeshVertexRegistered(false), mbMeshFragmentRegistered(false),
		  mpMeshVertexProgram(NULL), mpMeshFragmentProgram(NULL),
		  mpMeshWvpParameter(NULL), mlMeshSamplerIndex(0), mlLiveMeshCount(0),
		  mlDeferredForwardMeshCount(0),
		  mpDeferredForwardMeshRetirements(NULL),
		  mlLiveFrameBufferCount(0), mlLiveDepthStencilCount(0)
	{
		msLastError[0] = '\0';
		ResetMemoryBlock(mVdmRingBuffer);
		ResetMemoryBlock(mVertexRingBuffer);
		ResetMemoryBlock(mFragmentRingBuffer);
		ResetMemoryBlock(mFragmentUsseRingBuffer);
		ResetMemoryBlock(mPatcherBuffer);
		ResetMemoryBlock(mPatcherVertexUsse);
		ResetMemoryBlock(mPatcherFragmentUsse);
		ResetMemoryBlock(mDepthBuffer);
		ResetMemoryBlock(mStencilBuffer);
		ResetMemoryBlock(mClearVertices);
		ResetMemoryBlock(mClearIndices);
		ResetMemoryBlock(mGuiQuadIndices);
		ResetMemoryBlock(mVisibilityBuffer);
		memset(mvColorFragmentPrograms, 0,
			sizeof(mvColorFragmentPrograms));
		memset(mvTextureFragmentPrograms, 0,
			sizeof(mvTextureFragmentPrograms));
		memset(mfOrthoMatrix, 0, sizeof(mfOrthoMatrix));
		memset(mvDisplaySurfaces, 0, sizeof(mvDisplaySurfaces));
		memset(&mDepthSurface, 0, sizeof(mDepthSurface));
		memset(&mDisplayCallbackData, 0, sizeof(mDisplayCallbackData));
		memset(mvDynamicVertexNotifications, 0,
			sizeof(mvDynamicVertexNotifications));
		memset(&mVisibilityNotification, 0,
			sizeof(mVisibilityNotification));
		for(unsigned int i = 0; i < kDisplayBufferCount; ++i)
		{
			ResetMemoryBlock(mvDisplayBuffers[i]);
			ResetMemoryBlock(mvDynamicVertices[i]);
			mvDynamicVertexOffsets[i] = 0;
			mvDynamicVertexNotificationPending[i] = false;
			mvDisplaySync[i] = NULL;
		}
	}

	cVitaGxmContext::~cVitaGxmContext()
	{
		Shutdown();
	}

	//-----------------------------------------------------------------------

	void* cVitaGxmContext::PatcherHostAlloc(void*, unsigned int alSize)
	{
		return malloc(alSize);
	}

	void cVitaGxmContext::PatcherHostFree(void*, void* apMemory)
	{
		free(apMemory);
	}

	void cVitaGxmContext::DisplayCallback(const void* apCallbackData)
	{
		const cDisplayCallbackData* pData =
			static_cast<const cDisplayCallbackData*>(apCallbackData);
		SceDisplayFrameBuf frameBuffer;
		memset(&frameBuffer, 0, sizeof(frameBuffer));
		frameBuffer.size = sizeof(frameBuffer);
		frameBuffer.base = pData->mpAddress;
		frameBuffer.pitch = kScreenStride;
		frameBuffer.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
		frameBuffer.width = kScreenWidth;
		frameBuffer.height = kScreenHeight;
		sceDisplaySetFrameBuf(&frameBuffer, SCE_DISPLAY_SETBUF_NEXTFRAME);
		if(pData->mbWaitVblank != 0) sceDisplayWaitVblankStart();
	}

	bool cVitaGxmContext::Fail(const char* apOperation, int alResult)
	{
		ReportError(apOperation, alResult);
		// Report before cleanup: Vita3K's double-buffer memory mapper can stall
		// while unmapping a failed partial initialization and otherwise hide the
		// operation that actually failed.
		fprintf(stderr, "[vita-gxm] %s\n", msLastError);
		fflush(stderr);
		Shutdown();
		return false;
	}

	bool cVitaGxmContext::ReportError(const char* apOperation, int alResult)
	{
		mlLastErrorCode = alResult;
		snprintf(msLastError, sizeof(msLastError), "%s failed (0x%08X)",
			apOperation, static_cast<unsigned int>(alResult));
		return false;
	}

	//-----------------------------------------------------------------------

	bool cVitaGxmContext::AllocateMappedMemory(const char* apName, int alType,
		unsigned int alSize, unsigned int alAttributes, cMemoryBlock& aBlock)
	{
		unsigned int alignment = 4 * 1024;
		if(alType == SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW)
			alignment = 256 * 1024;
		else if(alType == SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW)
			alignment = 1024 * 1024;
		const unsigned int size = AlignUp(alSize, alignment);

		aBlock.mUid = sceKernelAllocMemBlock(apName, alType, size, NULL);
		if(aBlock.mUid < 0)
		{
			mlLastErrorCode = aBlock.mUid;
			return false;
		}
		int result = sceKernelGetMemBlockBase(aBlock.mUid, &aBlock.mpAddress);
		if(result < 0)
		{
			sceKernelFreeMemBlock(aBlock.mUid);
			ResetMemoryBlock(aBlock);
			mlLastErrorCode = result;
			return false;
		}
		result = sceGxmMapMemory(aBlock.mpAddress, size,
			static_cast<SceGxmMemoryAttribFlags>(alAttributes));
		if(result < 0)
		{
			sceKernelFreeMemBlock(aBlock.mUid);
			ResetMemoryBlock(aBlock);
			mlLastErrorCode = result;
			return false;
		}
		aBlock.mlSize = size;
		return true;
	}

	bool cVitaGxmContext::AllocateVertexUsse(const char* apName,
		unsigned int alSize, cMemoryBlock& aBlock, unsigned int& alOffset)
	{
		const unsigned int size = AlignUp(alSize, 4 * 1024);
		aBlock.mUid = sceKernelAllocMemBlock(apName,
			SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size, NULL);
		if(aBlock.mUid < 0)
		{
			mlLastErrorCode = aBlock.mUid;
			return false;
		}
		int result = sceKernelGetMemBlockBase(aBlock.mUid, &aBlock.mpAddress);
		if(result >= 0)
			result = sceGxmMapVertexUsseMemory(aBlock.mpAddress, size, &alOffset);
		if(result < 0)
		{
			sceKernelFreeMemBlock(aBlock.mUid);
			ResetMemoryBlock(aBlock);
			mlLastErrorCode = result;
			return false;
		}
		aBlock.mlSize = size;
		return true;
	}

	bool cVitaGxmContext::AllocateFragmentUsse(const char* apName,
		unsigned int alSize, cMemoryBlock& aBlock, unsigned int& alOffset)
	{
		const unsigned int size = AlignUp(alSize, 4 * 1024);
		aBlock.mUid = sceKernelAllocMemBlock(apName,
			SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size, NULL);
		if(aBlock.mUid < 0)
		{
			mlLastErrorCode = aBlock.mUid;
			return false;
		}
		int result = sceKernelGetMemBlockBase(aBlock.mUid, &aBlock.mpAddress);
		if(result >= 0)
			result = sceGxmMapFragmentUsseMemory(aBlock.mpAddress, size, &alOffset);
		if(result < 0)
		{
			sceKernelFreeMemBlock(aBlock.mUid);
			ResetMemoryBlock(aBlock);
			mlLastErrorCode = result;
			return false;
		}
		aBlock.mlSize = size;
		return true;
	}

	void cVitaGxmContext::FreeMappedMemory(cMemoryBlock& aBlock)
	{
		if(aBlock.mUid < 0) return;
		if(aBlock.mpAddress != NULL) sceGxmUnmapMemory(aBlock.mpAddress);
		sceKernelFreeMemBlock(aBlock.mUid);
		ResetMemoryBlock(aBlock);
	}

	void cVitaGxmContext::FreeVertexUsse(cMemoryBlock& aBlock)
	{
		if(aBlock.mUid < 0) return;
		if(aBlock.mpAddress != NULL)
			sceGxmUnmapVertexUsseMemory(aBlock.mpAddress);
		sceKernelFreeMemBlock(aBlock.mUid);
		ResetMemoryBlock(aBlock);
	}

	void cVitaGxmContext::FreeFragmentUsse(cMemoryBlock& aBlock)
	{
		if(aBlock.mUid < 0) return;
		if(aBlock.mpAddress != NULL)
			sceGxmUnmapFragmentUsseMemory(aBlock.mpAddress);
		sceKernelFreeMemBlock(aBlock.mUid);
		ResetMemoryBlock(aBlock);
	}

	//-----------------------------------------------------------------------

	bool cVitaGxmContext::Init()
	{
		if(mbInitialized) return true;
		Shutdown();
		if(mbLibraryInitialized)
			return ReportError("Init while GXM teardown is pending", -1);
		mlLastErrorCode = 0;
		msLastError[0] = '\0';

		SceGxmInitializeParams initializeParams;
		memset(&initializeParams, 0, sizeof(initializeParams));
		initializeParams.flags = SCE_GXM_INITIALIZE_FLAG_DEFAULT;
		initializeParams.displayQueueMaxPendingCount =
			kDisplayQueueMaxPendingCount;
		initializeParams.displayQueueCallback = DisplayCallback;
		initializeParams.displayQueueCallbackDataSize =
			sizeof(cDisplayCallbackData);
		initializeParams.parameterBufferSize =
			SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
		int result = sceGxmInitialize(&initializeParams);
		if(result < 0) return Fail("sceGxmInitialize", result);
		mbLibraryInitialized = true;
		volatile unsigned int* pNotificationRegion =
			sceGxmGetNotificationRegion();
		if(pNotificationRegion == NULL)
			return Fail("sceGxmGetNotificationRegion", -1);
		for(unsigned int i = 0; i < kDisplayBufferCount; ++i)
		{
			mvDynamicVertexNotifications[i].address =
				pNotificationRegion + i;
			mvDynamicVertexNotifications[i].value = 1;
			*mvDynamicVertexNotifications[i].address = 0;
			mvDynamicVertexNotificationPending[i] = false;
		}
		mVisibilityNotification.address = pNotificationRegion +
			kDisplayBufferCount;
		mVisibilityNotification.value = 0;
		*mVisibilityNotification.address = 0;

		if(!AllocateMappedMemory("hpl2_gxm_vdm",
			SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
			SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE, SCE_GXM_MEMORY_ATTRIB_READ,
			mVdmRingBuffer))
			return Fail("VDM ring allocation", mlLastErrorCode);
		if(!AllocateMappedMemory("hpl2_gxm_vertex",
			SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
			SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE, SCE_GXM_MEMORY_ATTRIB_READ,
			mVertexRingBuffer))
			return Fail("vertex ring allocation", mlLastErrorCode);
		if(!AllocateMappedMemory("hpl2_gxm_fragment",
			SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
			SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE, SCE_GXM_MEMORY_ATTRIB_READ,
			mFragmentRingBuffer))
			return Fail("fragment ring allocation", mlLastErrorCode);

		unsigned int fragmentUsseRingOffset = 0;
		if(!AllocateFragmentUsse("hpl2_gxm_fragment_usse",
			SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE,
			mFragmentUsseRingBuffer, fragmentUsseRingOffset))
			return Fail("fragment USSE ring allocation", mlLastErrorCode);

		mpContextHostMemory = calloc(1, SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE);
		if(mpContextHostMemory == NULL) return Fail("context host allocation", -1);
		SceGxmContextParams contextParams;
		memset(&contextParams, 0, sizeof(contextParams));
		contextParams.hostMem = mpContextHostMemory;
		contextParams.hostMemSize = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE;
		contextParams.vdmRingBufferMem = mVdmRingBuffer.mpAddress;
		contextParams.vdmRingBufferMemSize = mVdmRingBuffer.mlSize;
		contextParams.vertexRingBufferMem = mVertexRingBuffer.mpAddress;
		contextParams.vertexRingBufferMemSize = mVertexRingBuffer.mlSize;
		contextParams.fragmentRingBufferMem = mFragmentRingBuffer.mpAddress;
		contextParams.fragmentRingBufferMemSize = mFragmentRingBuffer.mlSize;
		contextParams.fragmentUsseRingBufferMem =
			mFragmentUsseRingBuffer.mpAddress;
		contextParams.fragmentUsseRingBufferMemSize =
			mFragmentUsseRingBuffer.mlSize;
		contextParams.fragmentUsseRingBufferOffset = fragmentUsseRingOffset;
		result = sceGxmCreateContext(&contextParams, &mpContext);
		if(result < 0) return Fail("sceGxmCreateContext", result);
		if(!AllocateMappedMemory("hpl2_gxm_visibility",
			SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
			kVitaGxmVisibilityBufferBytes,
			SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE,
			mVisibilityBuffer))
			return Fail("visibility buffer allocation", mlLastErrorCode);
		memset(mVisibilityBuffer.mpAddress, 0,
			kVitaGxmVisibilityBufferBytes);
		result = sceGxmSetVisibilityBuffer(mpContext,
			mVisibilityBuffer.mpAddress, kVitaGxmVisibilityStrideBytes);
		if(result < 0) return Fail("sceGxmSetVisibilityBuffer", result);

		SceGxmRenderTargetParams renderTargetParams;
		memset(&renderTargetParams, 0, sizeof(renderTargetParams));
		renderTargetParams.width = kScreenWidth;
		renderTargetParams.height = kScreenHeight;
		// Target switches and active-surface copies can end and restart display
		// scenes without presenting. Declare the same conservative bound enforced
		// by the context so those restarts cannot overrun the driver's allocation.
		renderTargetParams.scenesPerFrame = kMaximumScenesPerFrame;
		renderTargetParams.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
		renderTargetParams.driverMemBlock = -1;
		result = sceGxmCreateRenderTarget(&renderTargetParams, &mpRenderTarget);
		if(result < 0) return Fail("sceGxmCreateRenderTarget", result);

		for(unsigned int i = 0; i < kDisplayBufferCount; ++i)
		{
			if(!AllocateMappedMemory("hpl2_gxm_display",
				SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,
				4 * kScreenStride * kScreenHeight,
				SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE,
				mvDisplayBuffers[i]))
				return Fail("display buffer allocation", mlLastErrorCode);
			memset(mvDisplayBuffers[i].mpAddress, 0,
				4 * kScreenStride * kScreenHeight);
			result = sceGxmColorSurfaceInit(&mvDisplaySurfaces[i],
				SCE_GXM_COLOR_FORMAT_A8B8G8R8,
				SCE_GXM_COLOR_SURFACE_LINEAR,
				SCE_GXM_COLOR_SURFACE_SCALE_NONE,
				SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
				kScreenWidth, kScreenHeight, kScreenStride,
				mvDisplayBuffers[i].mpAddress);
			if(result < 0) return Fail("sceGxmColorSurfaceInit", result);
			result = sceGxmSyncObjectCreate(&mvDisplaySync[i]);
			if(result < 0) return Fail("sceGxmSyncObjectCreate", result);
		}

		const unsigned int alignedWidth = AlignUp(kScreenWidth,
			SCE_GXM_TILE_SIZEX);
		const unsigned int alignedHeight = AlignUp(kScreenHeight,
			SCE_GXM_TILE_SIZEY);
		const unsigned int sampleCount = alignedWidth * alignedHeight;
		if(!AllocateMappedMemory("hpl2_gxm_depth",
			SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 4 * sampleCount,
			SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE,
			mDepthBuffer))
			return Fail("depth buffer allocation", mlLastErrorCode);
		if(!AllocateMappedMemory("hpl2_gxm_stencil",
			SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 4 * sampleCount,
			SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE,
			mStencilBuffer))
			return Fail("stencil buffer allocation", mlLastErrorCode);
		result = sceGxmDepthStencilSurfaceInit(&mDepthSurface,
			SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,
			SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, alignedWidth,
			mDepthBuffer.mpAddress, mStencilBuffer.mpAddress);
		if(result < 0) return Fail("sceGxmDepthStencilSurfaceInit", result);

		if(!AllocateMappedMemory("hpl2_gxm_patcher",
			SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, kPatcherBufferSize,
			SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE,
			mPatcherBuffer))
			return Fail("shader patcher allocation", mlLastErrorCode);
		unsigned int patcherVertexUsseOffset = 0;
		unsigned int patcherFragmentUsseOffset = 0;
		if(!AllocateVertexUsse("hpl2_gxm_patcher_vusse",
			kPatcherVertexUsseSize, mPatcherVertexUsse,
			patcherVertexUsseOffset))
			return Fail("shader patcher vertex USSE allocation", mlLastErrorCode);
		if(!AllocateFragmentUsse("hpl2_gxm_patcher_fusse",
			kPatcherFragmentUsseSize, mPatcherFragmentUsse,
			patcherFragmentUsseOffset))
			return Fail("shader patcher fragment USSE allocation", mlLastErrorCode);

		SceGxmShaderPatcherParams patcherParams;
		memset(&patcherParams, 0, sizeof(patcherParams));
		patcherParams.hostAllocCallback = PatcherHostAlloc;
		patcherParams.hostFreeCallback = PatcherHostFree;
		patcherParams.bufferMem = mPatcherBuffer.mpAddress;
		patcherParams.bufferMemSize = mPatcherBuffer.mlSize;
		patcherParams.vertexUsseMem = mPatcherVertexUsse.mpAddress;
		patcherParams.vertexUsseMemSize = mPatcherVertexUsse.mlSize;
		patcherParams.vertexUsseOffset = patcherVertexUsseOffset;
		patcherParams.fragmentUsseMem = mPatcherFragmentUsse.mpAddress;
		patcherParams.fragmentUsseMemSize = mPatcherFragmentUsse.mlSize;
		patcherParams.fragmentUsseOffset = patcherFragmentUsseOffset;
		result = sceGxmShaderPatcherCreate(&patcherParams, &mpShaderPatcher);
		if(result < 0) return Fail("sceGxmShaderPatcherCreate", result);

		result = sceGxmProgramCheck(gpVitaGxmClearVertexProgram);
		if(result < 0) return Fail("clear vertex GXP validation", result);
		result = sceGxmProgramCheck(gpVitaGxmClearFragmentProgram);
		if(result < 0) return Fail("clear fragment GXP validation", result);
		result = sceGxmProgramCheck(gpVitaGxmColorVertexProgram);
		if(result < 0) return Fail("color vertex GXP validation", result);
		result = sceGxmProgramCheck(gpVitaGxmColorFragmentProgram);
		if(result < 0) return Fail("color fragment GXP validation", result);
		result = sceGxmProgramCheck(gpVitaGxmTextureVertexProgram);
		if(result < 0) return Fail("texture vertex GXP validation", result);
		result = sceGxmProgramCheck(gpVitaGxmTextureFragmentProgram);
		if(result < 0) return Fail("texture fragment GXP validation", result);
		result = sceGxmProgramCheck(gpVitaGxmMeshVertexProgram);
		if(result < 0) return Fail("mesh vertex GXP validation", result);
		result = sceGxmProgramCheck(gpVitaGxmMeshFragmentProgram);
		if(result < 0) return Fail("mesh fragment GXP validation", result);
		result = sceGxmShaderPatcherRegisterProgram(mpShaderPatcher,
			gpVitaGxmClearVertexProgram, &mClearVertexProgramId);
		if(result < 0) return Fail("clear vertex GXP registration", result);
		mbClearVertexRegistered = true;
		result = sceGxmShaderPatcherRegisterProgram(mpShaderPatcher,
			gpVitaGxmClearFragmentProgram, &mClearFragmentProgramId);
		if(result < 0) return Fail("clear fragment GXP registration", result);
		mbClearFragmentRegistered = true;
		result = sceGxmShaderPatcherRegisterProgram(mpShaderPatcher,
			gpVitaGxmColorVertexProgram, &mColorVertexProgramId);
		if(result < 0) return Fail("color vertex GXP registration", result);
		mbColorVertexRegistered = true;
		result = sceGxmShaderPatcherRegisterProgram(mpShaderPatcher,
			gpVitaGxmColorFragmentProgram, &mColorFragmentProgramId);
		if(result < 0) return Fail("color fragment GXP registration", result);
		mbColorFragmentRegistered = true;
		result = sceGxmShaderPatcherRegisterProgram(mpShaderPatcher,
			gpVitaGxmTextureVertexProgram, &mTextureVertexProgramId);
		if(result < 0) return Fail("texture vertex GXP registration", result);
		mbTextureVertexRegistered = true;
		result = sceGxmShaderPatcherRegisterProgram(mpShaderPatcher,
			gpVitaGxmTextureFragmentProgram, &mTextureFragmentProgramId);
		if(result < 0) return Fail("texture fragment GXP registration", result);
		mbTextureFragmentRegistered = true;
		result = sceGxmShaderPatcherRegisterProgram(mpShaderPatcher,
			gpVitaGxmMeshVertexProgram, &mMeshVertexProgramId);
		if(result < 0) return Fail("mesh vertex GXP registration", result);
		mbMeshVertexRegistered = true;
		result = sceGxmShaderPatcherRegisterProgram(mpShaderPatcher,
			gpVitaGxmMeshFragmentProgram, &mMeshFragmentProgramId);
		if(result < 0) return Fail("mesh fragment GXP registration", result);
		mbMeshFragmentRegistered = true;

		const SceGxmProgramParameter* pPosition =
			sceGxmProgramFindParameterByName(gpVitaGxmClearVertexProgram,
				"aPosition");
		mpClearColorParameter = sceGxmProgramFindParameterByName(
			gpVitaGxmClearFragmentProgram, "uClearColor");
		if(pPosition == NULL || mpClearColorParameter == NULL)
			return Fail("bootstrap GXP parameter lookup", -1);

		SceGxmVertexAttribute attribute;
		memset(&attribute, 0, sizeof(attribute));
		attribute.streamIndex = 0;
		attribute.offset = 0;
		attribute.format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
		attribute.componentCount = 2;
		attribute.regIndex = sceGxmProgramParameterGetResourceIndex(pPosition);
		SceGxmVertexStream stream;
		memset(&stream, 0, sizeof(stream));
		stream.stride = sizeof(cClearVertex);
		stream.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
		result = sceGxmShaderPatcherCreateVertexProgram(mpShaderPatcher,
			mClearVertexProgramId, &attribute, 1, &stream, 1,
			&mpClearVertexProgram);
		if(result < 0) return Fail("bootstrap vertex program creation", result);
		result = sceGxmShaderPatcherCreateFragmentProgram(mpShaderPatcher,
			mClearFragmentProgramId, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
			SCE_GXM_MULTISAMPLE_NONE, NULL, gpVitaGxmClearVertexProgram,
			&mpClearFragmentProgram);
		if(result < 0) return Fail("bootstrap fragment program creation", result);
		SceGxmBlendInfo depthClearBlend;
		memset(&depthClearBlend, 0, sizeof(depthClearBlend));
		depthClearBlend.colorMask = SCE_GXM_COLOR_MASK_NONE;
		depthClearBlend.colorFunc = SCE_GXM_BLEND_FUNC_NONE;
		depthClearBlend.alphaFunc = SCE_GXM_BLEND_FUNC_NONE;
		depthClearBlend.colorSrc = SCE_GXM_BLEND_FACTOR_ZERO;
		depthClearBlend.colorDst = SCE_GXM_BLEND_FACTOR_ZERO;
		depthClearBlend.alphaSrc = SCE_GXM_BLEND_FACTOR_ZERO;
		depthClearBlend.alphaDst = SCE_GXM_BLEND_FACTOR_ZERO;
		result = sceGxmShaderPatcherCreateFragmentProgram(mpShaderPatcher,
			mClearFragmentProgramId, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
			SCE_GXM_MULTISAMPLE_NONE, &depthClearBlend,
			gpVitaGxmClearVertexProgram, &mpDepthClearFragmentProgram);
		if(result < 0)
			return Fail("depth-clear fragment program creation", result);

		const SceGxmProgramParameter* pColorPosition =
			sceGxmProgramFindParameterByName(gpVitaGxmColorVertexProgram,
				"aPosition");
		const SceGxmProgramParameter* pColor =
			sceGxmProgramFindParameterByName(gpVitaGxmColorVertexProgram,
				"aColor");
		mpColorWvpParameter = sceGxmProgramFindParameterByName(
			gpVitaGxmColorVertexProgram, "wvp");
		if(pColorPosition == NULL || pColor == NULL ||
			mpColorWvpParameter == NULL)
			return Fail("color GXP parameter lookup", -1);

		SceGxmVertexAttribute colorAttributes[2];
		memset(colorAttributes, 0, sizeof(colorAttributes));
		colorAttributes[0].streamIndex = 0;
		colorAttributes[0].offset = offsetof(cColorVertex, x);
		colorAttributes[0].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
		colorAttributes[0].componentCount = 2;
		colorAttributes[0].regIndex =
			sceGxmProgramParameterGetResourceIndex(pColorPosition);
		colorAttributes[1].streamIndex = 0;
		colorAttributes[1].offset = offsetof(cColorVertex, r);
		colorAttributes[1].format = SCE_GXM_ATTRIBUTE_FORMAT_U8N;
		colorAttributes[1].componentCount = 4;
		colorAttributes[1].regIndex =
			sceGxmProgramParameterGetResourceIndex(pColor);
		SceGxmVertexStream colorStream;
		memset(&colorStream, 0, sizeof(colorStream));
		colorStream.stride = sizeof(cColorVertex);
		colorStream.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
		result = sceGxmShaderPatcherCreateVertexProgram(mpShaderPatcher,
			mColorVertexProgramId, colorAttributes, 2, &colorStream, 1,
			&mpColorVertexProgram);
		if(result < 0) return Fail("color vertex program creation", result);
		result = sceGxmShaderPatcherCreateFragmentProgram(mpShaderPatcher,
			mColorFragmentProgramId, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
			SCE_GXM_MULTISAMPLE_NONE, &depthClearBlend,
			gpVitaGxmColorVertexProgram, &mpStencilMaskFragmentProgram);
		if(result < 0)
			return Fail("stencil-mask fragment program creation", result);
		for(int mode = 0; mode < eVitaGxmGuiBlend_Count; ++mode)
		{
			cVitaGxmGuiBlendPolicy policy;
			if(!VitaGxmTryGuiBlendPolicy(
				static_cast<eVitaGxmGuiBlendMode>(mode), policy))
				return Fail("color blend policy", -1);
			SceGxmBlendInfo blend;
			memset(&blend, 0, sizeof(blend));
			const SceGxmBlendInfo* pBlend = NULL;
			if(policy.mbEnabled)
			{
				blend.colorMask = SCE_GXM_COLOR_MASK_ALL;
				blend.colorFunc = SCE_GXM_BLEND_FUNC_ADD;
				blend.alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
				blend.colorSrc = ToGxmBlendFactor(policy.mColorSource);
				blend.colorDst = ToGxmBlendFactor(policy.mColorDestination);
				blend.alphaSrc = ToGxmBlendFactor(policy.mAlphaSource);
				blend.alphaDst = ToGxmBlendFactor(policy.mAlphaDestination);
				pBlend = &blend;
			}
			result = sceGxmShaderPatcherCreateFragmentProgram(mpShaderPatcher,
				mColorFragmentProgramId,
				SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
				SCE_GXM_MULTISAMPLE_NONE, pBlend,
				gpVitaGxmColorVertexProgram,
				&mvColorFragmentPrograms[mode]);
			if(result < 0)
				return Fail("color fragment program creation", result);
		}

		const SceGxmProgramParameter* pTexturePosition =
			sceGxmProgramFindParameterByName(gpVitaGxmTextureVertexProgram,
				"aPosition");
		const SceGxmProgramParameter* pTextureCoordinate =
			sceGxmProgramFindParameterByName(gpVitaGxmTextureVertexProgram,
				"aTexcoord");
		const SceGxmProgramParameter* pTextureColor =
			sceGxmProgramFindParameterByName(gpVitaGxmTextureVertexProgram,
				"aColor");
		mpTextureWvpParameter = sceGxmProgramFindParameterByName(
			gpVitaGxmTextureVertexProgram, "wvp");
		const SceGxmProgramParameter* pTextureSampler =
			sceGxmProgramFindParameterByName(gpVitaGxmTextureFragmentProgram,
				"tex");
		if(pTexturePosition == NULL || pTextureCoordinate == NULL ||
			pTextureColor == NULL || mpTextureWvpParameter == NULL ||
			pTextureSampler == NULL ||
			sceGxmProgramParameterGetCategory(pTextureSampler) !=
				SCE_GXM_PARAMETER_CATEGORY_SAMPLER)
			return Fail("texture GXP parameter lookup", -1);
		mlTextureSamplerIndex =
			sceGxmProgramParameterGetResourceIndex(pTextureSampler);

		SceGxmVertexAttribute textureAttributes[3];
		memset(textureAttributes, 0, sizeof(textureAttributes));
		textureAttributes[0].streamIndex = 0;
		textureAttributes[0].offset = offsetof(cVitaGxmGuiVertex, x);
		textureAttributes[0].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
		textureAttributes[0].componentCount = 2;
		textureAttributes[0].regIndex =
			sceGxmProgramParameterGetResourceIndex(pTexturePosition);
		textureAttributes[1].streamIndex = 0;
		textureAttributes[1].offset = offsetof(cVitaGxmGuiVertex, u);
		textureAttributes[1].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
		textureAttributes[1].componentCount = 2;
		textureAttributes[1].regIndex =
			sceGxmProgramParameterGetResourceIndex(pTextureCoordinate);
		textureAttributes[2].streamIndex = 0;
		textureAttributes[2].offset = offsetof(cVitaGxmGuiVertex, r);
		textureAttributes[2].format = SCE_GXM_ATTRIBUTE_FORMAT_U8N;
		textureAttributes[2].componentCount = 4;
		textureAttributes[2].regIndex =
			sceGxmProgramParameterGetResourceIndex(pTextureColor);
		SceGxmVertexStream textureStream;
		memset(&textureStream, 0, sizeof(textureStream));
		textureStream.stride = sizeof(cVitaGxmGuiVertex);
		textureStream.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
		result = sceGxmShaderPatcherCreateVertexProgram(mpShaderPatcher,
			mTextureVertexProgramId, textureAttributes, 3, &textureStream, 1,
			&mpTextureVertexProgram);
		if(result < 0) return Fail("texture vertex program creation", result);

		for(int mode = 0; mode < eVitaGxmGuiBlend_Count; ++mode)
		{
			cVitaGxmGuiBlendPolicy policy;
			if(!VitaGxmTryGuiBlendPolicy(
				static_cast<eVitaGxmGuiBlendMode>(mode), policy))
				return Fail("texture blend policy", -1);
			SceGxmBlendInfo blend;
			memset(&blend, 0, sizeof(blend));
			const SceGxmBlendInfo* pBlend = NULL;
			if(policy.mbEnabled)
			{
				blend.colorMask = SCE_GXM_COLOR_MASK_ALL;
				blend.colorFunc = SCE_GXM_BLEND_FUNC_ADD;
				blend.alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
				blend.colorSrc = ToGxmBlendFactor(policy.mColorSource);
				blend.colorDst = ToGxmBlendFactor(policy.mColorDestination);
				blend.alphaSrc = ToGxmBlendFactor(policy.mAlphaSource);
				blend.alphaDst = ToGxmBlendFactor(policy.mAlphaDestination);
				pBlend = &blend;
			}
			result = sceGxmShaderPatcherCreateFragmentProgram(mpShaderPatcher,
				mTextureFragmentProgramId,
				SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
				SCE_GXM_MULTISAMPLE_NONE, pBlend,
				gpVitaGxmTextureVertexProgram,
				&mvTextureFragmentPrograms[mode]);
			if(result < 0)
				return Fail("texture fragment program creation", result);
		}

		const SceGxmProgramParameter* pMeshPosition =
			sceGxmProgramFindParameterByName(gpVitaGxmMeshVertexProgram,
				"aPosition");
		const SceGxmProgramParameter* pMeshCoordinate =
			sceGxmProgramFindParameterByName(gpVitaGxmMeshVertexProgram,
				"aTexcoord");
		const SceGxmProgramParameter* pMeshColor =
			sceGxmProgramFindParameterByName(gpVitaGxmMeshVertexProgram,
				"aColor");
		mpMeshWvpParameter = sceGxmProgramFindParameterByName(
			gpVitaGxmMeshVertexProgram, "wvp");
		const SceGxmProgramParameter* pMeshSampler =
			sceGxmProgramFindParameterByName(gpVitaGxmMeshFragmentProgram,
				"tex");
		if(pMeshPosition == NULL || pMeshCoordinate == NULL ||
			mpMeshWvpParameter == NULL || pMeshSampler == NULL ||
			!VitaGxmMeshShaderReflectionIsExpected(
				sceGxmProgramParameterGetComponentCount(pMeshPosition),
				sceGxmProgramParameterGetComponentCount(pMeshCoordinate),
				pMeshColor != NULL) ||
			sceGxmProgramParameterGetCategory(pMeshPosition) !=
				SCE_GXM_PARAMETER_CATEGORY_ATTRIBUTE ||
			sceGxmProgramParameterGetCategory(pMeshCoordinate) !=
				SCE_GXM_PARAMETER_CATEGORY_ATTRIBUTE ||
			sceGxmProgramParameterGetType(pMeshPosition) !=
				SCE_GXM_PARAMETER_TYPE_F32 ||
			sceGxmProgramParameterGetType(pMeshCoordinate) !=
				SCE_GXM_PARAMETER_TYPE_F32 ||
			sceGxmProgramParameterGetCategory(mpMeshWvpParameter) !=
				SCE_GXM_PARAMETER_CATEGORY_UNIFORM ||
			sceGxmProgramParameterGetType(mpMeshWvpParameter) !=
				SCE_GXM_PARAMETER_TYPE_F32 ||
			sceGxmProgramParameterGetComponentCount(mpMeshWvpParameter) != 4 ||
			sceGxmProgramParameterGetArraySize(mpMeshWvpParameter) != 4 ||
			sceGxmProgramParameterGetCategory(pMeshSampler) !=
				SCE_GXM_PARAMETER_CATEGORY_SAMPLER)
			return Fail("mesh GXP parameter ABI", -1);
		mlMeshSamplerIndex =
			sceGxmProgramParameterGetResourceIndex(pMeshSampler);

		SceGxmVertexAttribute meshAttributes[2];
		memset(meshAttributes, 0, sizeof(meshAttributes));
		meshAttributes[0].streamIndex = 0;
		meshAttributes[0].offset = offsetof(cVitaGxmMeshVertex, x);
		meshAttributes[0].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
		meshAttributes[0].componentCount = 3;
		meshAttributes[0].regIndex =
			sceGxmProgramParameterGetResourceIndex(pMeshPosition);
		meshAttributes[1].streamIndex = 0;
		meshAttributes[1].offset = offsetof(cVitaGxmMeshVertex, u);
		meshAttributes[1].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
		meshAttributes[1].componentCount = 2;
		meshAttributes[1].regIndex =
			sceGxmProgramParameterGetResourceIndex(pMeshCoordinate);
		SceGxmVertexStream meshStream;
		memset(&meshStream, 0, sizeof(meshStream));
		meshStream.stride = sizeof(cVitaGxmMeshVertex);
		meshStream.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
		result = sceGxmShaderPatcherCreateVertexProgram(mpShaderPatcher,
			mMeshVertexProgramId, meshAttributes, 2, &meshStream, 1,
			&mpMeshVertexProgram);
		if(result < 0) return Fail("mesh vertex program creation", result);
		result = sceGxmShaderPatcherCreateFragmentProgram(mpShaderPatcher,
			mMeshFragmentProgramId, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
			SCE_GXM_MULTISAMPLE_NONE, NULL, gpVitaGxmMeshVertexProgram,
			&mpMeshFragmentProgram);
		if(result < 0) return Fail("mesh fragment program creation", result);

		if(!AllocateMappedMemory("hpl2_gxm_clear_vertices",
			SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 3 * sizeof(cClearVertex),
			SCE_GXM_MEMORY_ATTRIB_READ, mClearVertices))
			return Fail("bootstrap vertex allocation", mlLastErrorCode);
		if(!AllocateMappedMemory("hpl2_gxm_clear_indices",
			SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 3 * sizeof(uint16_t),
			SCE_GXM_MEMORY_ATTRIB_READ, mClearIndices))
			return Fail("bootstrap index allocation", mlLastErrorCode);
		cClearVertex* pVertices = static_cast<cClearVertex*>(mClearVertices.mpAddress);
		pVertices[0].x = -1.0f; pVertices[0].y = -1.0f;
		pVertices[1].x =  3.0f; pVertices[1].y = -1.0f;
		pVertices[2].x = -1.0f; pVertices[2].y =  3.0f;
		uint16_t* pIndices = static_cast<uint16_t*>(mClearIndices.mpAddress);
		pIndices[0] = 0; pIndices[1] = 1; pIndices[2] = 2;

		if(sizeof(cVitaGxmGuiVertex) != 20 || sizeof(cColorVertex) != 12 ||
			sizeof(cVitaGxmMeshVertex) != 24)
			return Fail("GXM vertex layout", -1);
		if(!AllocateMappedMemory("hpl2_gxm_gui_quad_indices",
			SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
			kVitaGxmMaximumQuadBatchIndices * sizeof(uint16_t),
			SCE_GXM_MEMORY_ATTRIB_READ, mGuiQuadIndices))
			return Fail("texture index allocation", mlLastErrorCode);
		uint16_t* pGuiQuadIndices =
			static_cast<uint16_t*>(mGuiQuadIndices.mpAddress);
		for(unsigned int i = 0; i < kVitaGxmMaximumQuadBatchIndices; ++i)
			pGuiQuadIndices[i] = VitaGxmQuadBatchIndex(i);
		for(unsigned int i = 0; i < kDisplayBufferCount; ++i)
		{
			if(!AllocateMappedMemory("hpl2_gxm_dynamic_vertices",
				SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,
				kDynamicVertexBufferSize, SCE_GXM_MEMORY_ATTRIB_READ,
				mvDynamicVertices[i]))
				return Fail("dynamic vertex allocation", mlLastErrorCode);
			mvDynamicVertexOffsets[i] = 0;
		}
		MakeScreenOrtho(mfOrthoMatrix);

		mlFrontBufferIndex = 0;
		mlBackBufferIndex = 0;
		mbDisplayPresented = false;
		ResetActiveSceneTracking();
		ResetLogicalFrameTracking();
		mbInitialized = true;
		return true;
	}

	//-----------------------------------------------------------------------

	void cVitaGxmContext::ResetActiveSceneTracking()
	{
		mbSceneActive = false;
		mbActiveSceneIsDisplay = false;
		mlActiveSceneWidth = 0;
		mlActiveSceneHeight = 0;
		mpActiveRenderTarget = NULL;
		mpActiveFragmentSyncObject = NULL;
		mpActiveColorSurface = NULL;
		mpActiveDepthStencilSurface = NULL;
	}

	void cVitaGxmContext::ResetLogicalFrameTracking()
	{
		mbFrameActive = false;
		mlSceneCount = 0;
		mlDisplaySceneCount = 0;
		mlOffscreenSceneCount = 0;
	}

	void cVitaGxmContext::AbandonLogicalFrame()
	{
		if(mbSceneActive && mpContext != NULL) (void)EndNativeScene();
		// No completion notification is emitted for an abandoned frame. A full
		// finish is restricted to this failure path so its transient arena can
		// still be reused safely by a later BeginFrame.
		if(mpContext != NULL) sceGxmFinish(mpContext);
		ResetActiveSceneTracking();
		ResetLogicalFrameTracking();
	}

	void cVitaGxmContext::ResetActiveSceneDefaults(unsigned int alWidth,
		unsigned int alHeight)
	{
		DisableNativeVisibilityTest();
		sceGxmSetFrontVisibilityTestIndex(mpContext, 0);
		sceGxmSetFrontVisibilityTestOp(mpContext,
			SCE_GXM_VISIBILITY_TEST_OP_SET);
		sceGxmSetViewport(mpContext,
			static_cast<float>(alWidth) * 0.5f,
			static_cast<float>(alWidth) * 0.5f,
			static_cast<float>(alHeight) * 0.5f,
			-static_cast<float>(alHeight) * 0.5f,
			0.5f, 0.5f);
		sceGxmSetRegionClip(mpContext, SCE_GXM_REGION_CLIP_NONE,
			0, 0, alWidth - 1u, alHeight - 1u);
		sceGxmSetTwoSidedEnable(mpContext, SCE_GXM_TWO_SIDED_ENABLED);
		sceGxmSetFrontStencilRef(mpContext, 1);
		sceGxmSetBackStencilRef(mpContext, 1);
		sceGxmSetFrontStencilFunc(mpContext, SCE_GXM_STENCIL_FUNC_ALWAYS,
			SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
			SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
		sceGxmSetBackStencilFunc(mpContext, SCE_GXM_STENCIL_FUNC_ALWAYS,
			SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
			SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
	}

	int cVitaGxmContext::BeginNativeScene(
		const SceGxmRenderTarget* apRenderTarget,
		SceGxmSyncObject* apFragmentSyncObject,
		const SceGxmColorSurface* apColorSurface,
		const SceGxmDepthStencilSurface* apDepthStencilSurface,
		unsigned int alWidth, unsigned int alHeight, bool abDisplayScene)
	{
		if(mbSceneActive || mpContext == NULL || apRenderTarget == NULL ||
			apColorSurface == NULL || apDepthStencilSurface == NULL ||
			alWidth == 0 || alHeight == 0 ||
			alWidth > kVitaGxmMaximumLinearTextureDimension ||
			alHeight > kVitaGxmMaximumLinearTextureDimension)
			return -1;
		ResetActiveSceneTracking();
		SceGxmValidRegion validRegion;
		validRegion.xMax = alWidth - 1u;
		validRegion.yMax = alHeight - 1u;
		const int result = sceGxmBeginScene(mpContext, 0, apRenderTarget,
			&validRegion, NULL, apFragmentSyncObject, apColorSurface,
			apDepthStencilSurface);
		if(result < 0) return result;
		mbSceneActive = true;
		mbActiveSceneIsDisplay = abDisplayScene;
		mlActiveSceneWidth = alWidth;
		mlActiveSceneHeight = alHeight;
		mpActiveRenderTarget = apRenderTarget;
		mpActiveFragmentSyncObject = apFragmentSyncObject;
		mpActiveColorSurface = apColorSurface;
		mpActiveDepthStencilSurface = apDepthStencilSurface;
		ResetActiveSceneDefaults(alWidth, alHeight);
		return 0;
	}

	int cVitaGxmContext::EndNativeScene(
		const SceGxmNotification* apVertexNotification)
	{
		if(!mbSceneActive || mpContext == NULL) return -1;
		cVitaGxmVisibilityBatchHandle submittedHandle;
		uint32_t completionToken = 0;
		const eVitaGxmVisibilitySceneEndResult visibilityResult =
			mVisibilityBatchPolicy.EndScene(submittedHandle, completionToken);
		const SceGxmNotification* pFragmentNotification = NULL;
		if(visibilityResult == eVitaGxmVisibilitySceneEnd_Submitted)
		{
			DisableNativeVisibilityTest();
			mVisibilityNotification.value = completionToken;
			pFragmentNotification = &mVisibilityNotification;
		}
		else if(visibilityResult == eVitaGxmVisibilitySceneEnd_Aborted)
		{
			// An unterminated query is discarded. The scene itself remains valid and
			// callers conservatively keep the corresponding objects visible.
			DisableNativeVisibilityTest();
			ReportError("visibility query active at scene end", -1);
		}
		const int result = sceGxmEndScene(mpContext,
			apVertexNotification, pFragmentNotification);
		if(result < 0 && submittedHandle.IsValid())
			(void)mVisibilityBatchPolicy.Release(submittedHandle);
		ResetActiveSceneTracking();
		return result;
	}

	bool cVitaGxmContext::ActiveSceneStateIsConsistent() const
	{
		if(!mbFrameActive || !mbSceneActive || mpContext == NULL ||
			mpActiveRenderTarget == NULL || mpActiveColorSurface == NULL ||
			mpActiveDepthStencilSurface == NULL || mlActiveSceneWidth == 0 ||
			mlActiveSceneHeight == 0 || mlSceneCount == 0 ||
			mlSceneCount > kMaximumScenesPerFrame ||
			mlSceneCount != mlDisplaySceneCount + mlOffscreenSceneCount)
			return false;

		if(mbActiveSceneIsDisplay)
		{
			return mlBackBufferIndex < kDisplayBufferCount &&
				mlDisplaySceneCount != 0 &&
				mpActiveRenderTarget == mpRenderTarget &&
				mpActiveFragmentSyncObject == mvDisplaySync[mlBackBufferIndex] &&
				mpActiveColorSurface == &mvDisplaySurfaces[mlBackBufferIndex] &&
				mpActiveDepthStencilSurface == &mDepthSurface &&
				mlActiveSceneWidth == kScreenWidth &&
				mlActiveSceneHeight == kScreenHeight;
		}

		return mlOffscreenSceneCount != 0 &&
			mpActiveRenderTarget != mpRenderTarget &&
			mpActiveFragmentSyncObject == NULL &&
			OffscreenDepthSurvivesSceneBoundary(mpActiveDepthStencilSurface);
	}

	int cVitaGxmContext::WaitForDynamicVertexArena(
		unsigned int alDisplaySlot)
	{
		if(alDisplaySlot >= kDisplayBufferCount) return -1;
		SceGxmNotification& notification =
			mvDynamicVertexNotifications[alDisplaySlot];
		if(notification.address == NULL) return -1;
		if(!mvDynamicVertexNotificationPending[alDisplaySlot]) return 0;
		const int result = sceGxmNotificationWait(&notification);
		if(result < 0) return result;
		mvDynamicVertexNotificationPending[alDisplaySlot] = false;
		++notification.value;
		if(notification.value == 0) notification.value = 1;
		return 0;
	}

	void cVitaGxmContext::DisableNativeVisibilityTest()
	{
		if(mpContext == NULL) return;
		// The explicit query API never enables the back-face test. Keeping this
		// reset front-only also avoids Vita3K's currently unsupported back-test
		// entry points without weakening real-hardware state restoration.
		sceGxmSetFrontVisibilityTestEnable(mpContext,
			SCE_GXM_VISIBILITY_TEST_DISABLED);
	}

	bool cVitaGxmContext::AbortActiveVisibilityBatch(
		const char* apOperation)
	{
		DisableNativeVisibilityTest();
		mVisibilityBatchPolicy.AbortActive();
		return ReportError(apOperation, -1);
	}

	bool cVitaGxmContext::BeginVisibilityBatch(
		cVitaGxmVisibilityBatchHandle& aHandle)
	{
		aHandle.Invalidate();
		if(!mbInitialized || !mbFrameActive || !mbSceneActive ||
			mpContext == NULL || mVisibilityBuffer.mpAddress == NULL)
			return AbortActiveVisibilityBatch(
				"BeginVisibilityBatch outside an active scene");
		const eVitaGxmVisibilityBatchBeginResult result =
			mVisibilityBatchPolicy.BeginBatch(aHandle);
		if(result == eVitaGxmVisibilityBatchBegin_Success) return true;
		if(result == eVitaGxmVisibilityBatchBegin_Busy) return false;
		return AbortActiveVisibilityBatch(
			"nested native visibility batch");
	}

	bool cVitaGxmContext::BeginVisibilityQuery(
		const cVitaGxmVisibilityBatchHandle& aHandle,
		unsigned int& alQueryIndex)
	{
		alQueryIndex = 0;
		unsigned int bankIndex = 0;
		const eVitaGxmVisibilityQueryBeginResult result =
			mVisibilityBatchPolicy.BeginQuery(aHandle, alQueryIndex,
				bankIndex);
		if(result == eVitaGxmVisibilityQueryBegin_Full) return false;
		if(result != eVitaGxmVisibilityQueryBegin_Success)
			return AbortActiveVisibilityBatch(
				"invalid native visibility query begin");
		if(mVisibilityBuffer.mpAddress == NULL ||
			bankIndex >= kVitaGxmVisibilityEntriesPerCore)
			return AbortActiveVisibilityBatch(
				"native visibility query storage");

		volatile uint32_t* pVisibility =
			static_cast<volatile uint32_t*>(mVisibilityBuffer.mpAddress);
		for(unsigned int core = 0; core < kVitaGxmVisibilityCoreCount;
			++core)
			pVisibility[core * kVitaGxmVisibilityEntriesPerCore +
				bankIndex] = 0;

		// Visibility proxies deliberately use only their front-facing triangles.
		// SET keeps every lane bounded to zero/one and makes the four-lane sum an
		// inexpensive any-samples signal rather than a sample-count accumulator.
		sceGxmSetFrontVisibilityTestIndex(mpContext, bankIndex);
		sceGxmSetFrontVisibilityTestOp(mpContext,
			SCE_GXM_VISIBILITY_TEST_OP_SET);
		sceGxmSetFrontVisibilityTestEnable(mpContext,
			SCE_GXM_VISIBILITY_TEST_ENABLED);
		return true;
	}

	bool cVitaGxmContext::EndVisibilityQuery(
		const cVitaGxmVisibilityBatchHandle& aHandle)
	{
		DisableNativeVisibilityTest();
		if(mVisibilityBatchPolicy.EndQuery(aHandle)) return true;
		return AbortActiveVisibilityBatch(
			"invalid native visibility query end");
	}

	eVitaGxmVisibilityPollResult cVitaGxmContext::PollVisibilityBatch(
		const cVitaGxmVisibilityBatchHandle& aHandle,
		cVitaGxmVisibilityBatchResults& aResults)
	{
		aResults.mlQueryCount = 0;
		if(mVisibilityNotification.address == NULL)
			return eVitaGxmVisibilityPoll_Invalid;
		unsigned int queryCount = 0;
		const eVitaGxmVisibilityPollResult result =
			mVisibilityBatchPolicy.Poll(aHandle,
				*mVisibilityNotification.address, queryCount);
		if(result != eVitaGxmVisibilityPoll_Ready) return result;
		if(mVisibilityBuffer.mpAddress == NULL ||
			queryCount > kVitaGxmVisibilityQueriesPerSlot)
			return eVitaGxmVisibilityPoll_Invalid;

		const volatile uint32_t* pVisibility =
			static_cast<const volatile uint32_t*>(
				mVisibilityBuffer.mpAddress);
		for(unsigned int query = 0; query < queryCount; ++query)
			aResults.mvSamples[query] = VitaGxmVisibilitySumLanes(
				pVisibility, aHandle.mlSlot, query);
		aResults.mlQueryCount = queryCount;
		if(!mVisibilityBatchPolicy.Release(aHandle))
		{
			aResults.mlQueryCount = 0;
			return eVitaGxmVisibilityPoll_Invalid;
		}
		return eVitaGxmVisibilityPoll_Ready;
	}

	//-----------------------------------------------------------------------

	bool cVitaGxmContext::PrepareLogicalFrame()
	{
		if(!mbInitialized)
			return ReportError("PrepareLogicalFrame before Init", -1);
		if(mbFrameActive || mbSceneActive)
			return ReportError("nested logical frame", -1);
		if(mpDeferredTextureRetirements != NULL ||
			mpDeferredForwardMeshRetirements != NULL)
		{
			// A resource can be released by game code during the previous scene.
			// Finish only when that exceptional path is pending, then retry before
			// opening the next scene; ordinary frames pay no synchronization cost.
			if(mpContext != NULL) sceGxmFinish(mpContext);
			if(mpDeferredTextureRetirements != NULL &&
				!RetryDeferredTextureRetirements())
				return false;
			if(mpDeferredForwardMeshRetirements != NULL &&
				!RetryDeferredForwardMeshRetirements())
				return false;
		}
		ResetLogicalFrameTracking();
		const SceUInt64 waitStart = sceKernelGetSystemTimeWide();
		int result = WaitForDynamicVertexArena(mlBackBufferIndex);
		const SceUInt64 waited = sceKernelGetSystemTimeWide() - waitStart;
		mlLastDynamicVertexWaitUs = waited > UINT32_MAX ? UINT32_MAX :
			static_cast<unsigned int>(waited);
		if(result < 0)
			return ReportError(
				"sceGxmNotificationWait for transient arena", result);
		// The notification proves all vertex reads from this display slot have
		// completed. Only now may its fixed arena be rewound for the new frame.
		mvDynamicVertexOffsets[mlBackBufferIndex] = 0;
		return true;
	}

	bool cVitaGxmContext::BeginFrame()
	{
		if(!PrepareLogicalFrame()) return false;
		sceGxmDepthStencilSurfaceSetBackgroundDepth(&mDepthSurface, 1.0f);
		sceGxmDepthStencilSurfaceSetBackgroundStencil(&mDepthSurface, 0);
		sceGxmDepthStencilSurfaceSetForceLoadMode(&mDepthSurface,
			SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
		sceGxmDepthStencilSurfaceSetForceStoreMode(&mDepthSurface,
			SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
		// Display depth/stencil is transient unless a later operation explicitly
		// ends and resumes this scene. Normal presentation must not spill the full
		// 960x544 S8D24 plus stencil surfaces after the final composite and GUI.
		const int result = BeginNativeScene(mpRenderTarget,
			mvDisplaySync[mlBackBufferIndex],
			&mvDisplaySurfaces[mlBackBufferIndex], &mDepthSurface,
			kScreenWidth, kScreenHeight, true);
		if(result < 0) return ReportError("sceGxmBeginScene", result);
		// A successful scene can reference any live texture or mesh, so an idle
		// proof established by a surrounding teardown scope no longer applies.
		mRetirementBatchPolicy.InvalidateIdle();
		mbFrameActive = true;
		mlSceneCount = 1;
		mlDisplaySceneCount = 1;
		return true;
	}

	bool cVitaGxmContext::BeginFrameOffscreen(
		const SceGxmRenderTarget* apRenderTarget,
		const SceGxmColorSurface* apColorSurface,
		const SceGxmDepthStencilSurface* apDepthStencilSurface,
		unsigned int alWidth, unsigned int alHeight)
	{
		if(apRenderTarget == NULL || apRenderTarget == mpRenderTarget ||
			apColorSurface == NULL || apDepthStencilSurface == NULL ||
			!OffscreenDepthSurvivesSceneBoundary(apDepthStencilSurface) ||
			alWidth == 0 || alHeight == 0 ||
			alWidth > kVitaGxmMaximumLinearTextureDimension ||
			alHeight > kVitaGxmMaximumLinearTextureDimension)
			return ReportError("BeginFrameOffscreen target", -1);
		if(!PrepareLogicalFrame()) return false;
		const int result = BeginNativeScene(apRenderTarget, NULL,
			apColorSurface, apDepthStencilSurface, alWidth, alHeight, false);
		if(result < 0)
			return ReportError("sceGxmBeginScene offscreen frame", result);
		mRetirementBatchPolicy.InvalidateIdle();
		mbFrameActive = true;
		mlSceneCount = 1;
		mlOffscreenSceneCount = 1;
		return true;
	}

	bool cVitaGxmContext::SwitchToOffscreenScene(
		const SceGxmRenderTarget* apRenderTarget,
		const SceGxmColorSurface* apColorSurface,
		const SceGxmDepthStencilSurface* apDepthStencilSurface,
		unsigned int alWidth, unsigned int alHeight)
	{
		if(!mbInitialized)
			return ReportError("SwitchToOffscreenScene before Init", -1);
		if(!mbFrameActive || !mbSceneActive)
			return ReportError(
				"SwitchToOffscreenScene without an active scene", -1);
		if(!ActiveSceneStateIsConsistent())
			return ReportError(
				"SwitchToOffscreenScene active scene invariant", -1);
		if(mlSceneCount >= kMaximumScenesPerFrame)
			return ReportError(
				"SwitchToOffscreenScene scene budget exhausted", -1);
		if(apRenderTarget == NULL || apRenderTarget == mpRenderTarget ||
			apRenderTarget == mpActiveRenderTarget ||
			apColorSurface == NULL || apDepthStencilSurface == NULL ||
			!OffscreenDepthSurvivesSceneBoundary(apDepthStencilSurface) ||
			alWidth == 0 || alHeight == 0 ||
			alWidth > kVitaGxmMaximumLinearTextureDimension ||
			alHeight > kVitaGxmMaximumLinearTextureDimension)
			return ReportError("SwitchToOffscreenScene target", -1);

		const bool wasDisplayScene = mbActiveSceneIsDisplay;
		const SceGxmRenderTarget* pPreviousRenderTarget =
			mpActiveRenderTarget;
		SceGxmSyncObject* pPreviousFragmentSyncObject =
			mpActiveFragmentSyncObject;
		const SceGxmColorSurface* pPreviousColorSurface =
			mpActiveColorSurface;
		const SceGxmDepthStencilSurface* pPreviousDepthStencilSurface =
			mpActiveDepthStencilSurface;
		const unsigned int previousWidth = mlActiveSceneWidth;
		const unsigned int previousHeight = mlActiveSceneHeight;

		if(wasDisplayScene)
		{
			// This generic transition can return to the display scene. Opt into the
			// otherwise-disabled native depth/stencil store only for that boundary.
			sceGxmDepthStencilSurfaceSetForceStoreMode(&mDepthSurface,
				SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
		}
		int result = EndNativeScene();
		if(result < 0)
		{
			AbandonLogicalFrame();
			return ReportError(
				"sceGxmEndScene before offscreen switch", result);
		}
		result = BeginNativeScene(apRenderTarget, NULL, apColorSurface,
			apDepthStencilSurface, alWidth, alHeight, false);
		if(result >= 0)
		{
			++mlSceneCount;
			++mlOffscreenSceneCount;
			return true;
		}

		// Keep a rejected target switch non-destructive when possible. Resuming
		// the previous target consumes one additional bounded scene.
		const int offscreenResult = result;
		if(wasDisplayScene)
		{
			sceGxmDepthStencilSurfaceSetForceLoadMode(&mDepthSurface,
				SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
			sceGxmDepthStencilSurfaceSetForceStoreMode(&mDepthSurface,
				SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
		}
		result = BeginNativeScene(pPreviousRenderTarget,
			pPreviousFragmentSyncObject, pPreviousColorSurface,
			pPreviousDepthStencilSurface, previousWidth, previousHeight,
			wasDisplayScene);
		if(result >= 0)
		{
			++mlSceneCount;
			if(wasDisplayScene)
				++mlDisplaySceneCount;
			else
				++mlOffscreenSceneCount;
			return ReportError(
				"sceGxmBeginScene offscreen (previous scene restored)",
				offscreenResult);
		}
		AbandonLogicalFrame();
		return ReportError(
			"sceGxmBeginScene offscreen and previous scene restore", result);
	}

	bool cVitaGxmContext::SwitchToDisplayScene()
	{
		if(!mbInitialized)
			return ReportError("SwitchToDisplayScene before Init", -1);
		if(!mbFrameActive || !mbSceneActive || mbActiveSceneIsDisplay)
			return ReportError(
				"SwitchToDisplayScene without an active offscreen scene", -1);
		if(!ActiveSceneStateIsConsistent())
			return ReportError(
				"SwitchToDisplayScene active scene invariant", -1);
		if(mlSceneCount >= kMaximumScenesPerFrame)
			return ReportError(
				"SwitchToDisplayScene scene budget exhausted", -1);

		int result = EndNativeScene();
		if(result < 0)
		{
			AbandonLogicalFrame();
			return ReportError(
				"sceGxmEndScene before display restore", result);
		}
		// A frame that started offscreen has no display depth to preserve. Avoid
		// loading stale native-resolution depth before the final full-screen
		// composite; later display restores inside the same frame retain it. Depth
		// stays tile-local unless one of the explicit resume paths opts into a store.
		sceGxmDepthStencilSurfaceSetBackgroundDepth(&mDepthSurface, 1.0f);
		sceGxmDepthStencilSurfaceSetBackgroundStencil(&mDepthSurface, 0);
		sceGxmDepthStencilSurfaceSetForceLoadMode(&mDepthSurface,
			mlDisplaySceneCount == 0
				? SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED
				: SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
		sceGxmDepthStencilSurfaceSetForceStoreMode(&mDepthSurface,
			SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
		result = BeginNativeScene(mpRenderTarget,
			mvDisplaySync[mlBackBufferIndex],
			&mvDisplaySurfaces[mlBackBufferIndex], &mDepthSurface,
			kScreenWidth, kScreenHeight, true);
		if(result < 0)
		{
			AbandonLogicalFrame();
			return ReportError("sceGxmBeginScene display restore", result);
		}
		++mlSceneCount;
		++mlDisplaySceneCount;
		return true;
	}

	bool cVitaGxmContext::CopyActiveColorSurfaceToTexture(
		cVitaGxmTexture2D& aDestination,
		unsigned int alSourceX, unsigned int alSourceY,
		unsigned int alWidth, unsigned int alHeight,
		unsigned int alDestinationX, unsigned int alDestinationY)
	{
		if(!mbInitialized)
			return ReportError(
				"CopyActiveColorSurfaceToTexture before Init", -1);
		if(!ActiveSceneStateIsConsistent())
			return ReportError(
				"CopyActiveColorSurfaceToTexture without an active scene", -1);
		if(alWidth == 0 || alHeight == 0 ||
			alSourceX > mlActiveSceneWidth ||
			alWidth > mlActiveSceneWidth - alSourceX ||
			alSourceY > mlActiveSceneHeight ||
			alHeight > mlActiveSceneHeight - alSourceY)
			return ReportError(
				"CopyActiveColorSurfaceToTexture source rectangle", -1);
		if(mlSceneCount >= kMaximumScenesPerFrame)
			return ReportError(
				"CopyActiveColorSurfaceToTexture scene budget exhausted", -1);
		if(!sceGxmColorSurfaceIsEnabled(mpActiveColorSurface) ||
			sceGxmColorSurfaceGetFormat(mpActiveColorSurface) !=
				SCE_GXM_COLOR_FORMAT_U8U8U8U8_ABGR ||
			sceGxmColorSurfaceGetType(mpActiveColorSurface) !=
				SCE_GXM_COLOR_SURFACE_LINEAR)
			return ReportError(
				"CopyActiveColorSurfaceToTexture source surface", -1);
		void* pSourceData =
			sceGxmColorSurfaceGetData(mpActiveColorSurface);
		const unsigned int sourceStridePixels =
			sceGxmColorSurfaceGetStrideInPixels(mpActiveColorSurface);
		if(pSourceData == NULL ||
			(reinterpret_cast<uintptr_t>(pSourceData) &
				(SCE_GXM_COLOR_SURFACE_ALIGNMENT - 1u)) != 0 ||
			sourceStridePixels < mlActiveSceneWidth ||
			sourceStridePixels >
				static_cast<unsigned int>(INT32_MAX) / 4u)
			return ReportError(
				"CopyActiveColorSurfaceToTexture source pitch", -1);
		const unsigned int sourceStride = sourceStridePixels * 4u;
		const uint64_t sourceStorageByteSize =
			static_cast<uint64_t>(sourceStride) * mlActiveSceneHeight;

		if(!aDestination.IsValid() || aDestination.mpOwner != this ||
			aDestination.mbCompressed || aDestination.mbCube ||
			aDestination.mlMipCount != 1 ||
			aDestination.mlWidth == 0 || aDestination.mlHeight == 0 ||
			alDestinationX > aDestination.mlWidth ||
			alWidth > aDestination.mlWidth - alDestinationX ||
			alDestinationY > aDestination.mlHeight ||
			alHeight > aDestination.mlHeight - alDestinationY ||
			aDestination.mlPitch == 0 ||
			aDestination.mlPitch < aDestination.mlWidth * 4u ||
			(aDestination.mlPitch & 3u) != 0 ||
			aDestination.mlPitch > static_cast<unsigned int>(INT32_MAX) ||
			aDestination.mlHeight >
				UINT32_MAX / aDestination.mlPitch ||
			aDestination.mlStorageByteSize <
				aDestination.mlPitch * aDestination.mlHeight ||
			aDestination.mlAllocationSize <
				aDestination.mlStorageByteSize)
			return ReportError(
				"CopyActiveColorSurfaceToTexture destination layout", -1);
		const SceGxmTexture* pDestinationTexture =
			&aDestination.mTexture;
		void* pDestinationData = sceGxmTextureGetData(pDestinationTexture);
		if(pDestinationData == NULL ||
			(reinterpret_cast<uintptr_t>(pDestinationData) &
				(SCE_GXM_TEXTURE_ALIGNMENT - 1u)) != 0 ||
			pDestinationData != aDestination.mpPixels ||
			sceGxmTextureGetType(pDestinationTexture) !=
				SCE_GXM_TEXTURE_LINEAR ||
			sceGxmTextureGetFormat(pDestinationTexture) !=
				SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR ||
			sceGxmTextureGetWidth(pDestinationTexture) !=
				aDestination.mlWidth ||
			sceGxmTextureGetHeight(pDestinationTexture) !=
				aDestination.mlHeight ||
			sceGxmTextureValidate(pDestinationTexture) < 0)
			return ReportError(
				"CopyActiveColorSurfaceToTexture destination texture", -1);

		// Transfers between aliased surface allocations are not specified. Use
		// full storage ranges rather than just base equality so arena slices are
		// accepted while every genuine overlap is rejected.
		const uintptr_t sourceBegin =
			reinterpret_cast<uintptr_t>(pSourceData);
		const uintptr_t destinationBegin =
			reinterpret_cast<uintptr_t>(pDestinationData);
		const uint64_t destinationStorageByteSize =
			aDestination.mlStorageByteSize;
		if(sourceStorageByteSize > UINTPTR_MAX - sourceBegin ||
			destinationStorageByteSize > UINTPTR_MAX - destinationBegin)
			return ReportError(
				"CopyActiveColorSurfaceToTexture address overflow", -1);
		const uintptr_t sourceEnd = sourceBegin +
			static_cast<uintptr_t>(sourceStorageByteSize);
		const uintptr_t destinationEnd = destinationBegin +
			static_cast<uintptr_t>(destinationStorageByteSize);
		if(sourceBegin < destinationEnd && destinationBegin < sourceEnd)
			return ReportError(
				"CopyActiveColorSurfaceToTexture aliased storage", -1);

		const bool wasDisplayScene = mbActiveSceneIsDisplay;
		const SceGxmRenderTarget* pRenderTarget = mpActiveRenderTarget;
		SceGxmSyncObject* pFragmentSyncObject =
			mpActiveFragmentSyncObject;
		const SceGxmColorSurface* pColorSurface = mpActiveColorSurface;
		const SceGxmDepthStencilSurface* pDepthStencilSurface =
			mpActiveDepthStencilSurface;
		const unsigned int sceneWidth = mlActiveSceneWidth;
		const unsigned int sceneHeight = mlActiveSceneHeight;

		if(wasDisplayScene)
			sceGxmDepthStencilSurfaceSetForceStoreMode(&mDepthSurface,
				SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
		int result = EndNativeScene();
		if(result < 0)
		{
			AbandonLogicalFrame();
			return ReportError(
				"sceGxmEndScene before active color copy", result);
		}
		// EndScene submits prior draws; finish them before the independent transfer
		// engine reads the surface.
		sceGxmFinish(mpContext);
		const int copyResult = sceGxmTransferCopy(alWidth, alHeight,
			0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE,
			SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR,
			SCE_GXM_TRANSFER_LINEAR, pSourceData,
			alSourceX, alSourceY, static_cast<int32_t>(sourceStride),
			SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR,
			SCE_GXM_TRANSFER_LINEAR, pDestinationData,
			alDestinationX, alDestinationY,
			static_cast<int32_t>(aDestination.mlPitch),
			NULL, 0, NULL);
		const int transferResult = copyResult < 0
			? copyResult : sceGxmTransferFinish();

		if(wasDisplayScene)
		{
			sceGxmDepthStencilSurfaceSetForceLoadMode(&mDepthSurface,
				SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
			sceGxmDepthStencilSurfaceSetForceStoreMode(&mDepthSurface,
				SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
		}
		result = BeginNativeScene(pRenderTarget, pFragmentSyncObject,
			pColorSurface, pDepthStencilSurface, sceneWidth, sceneHeight,
			wasDisplayScene);
		if(result < 0)
		{
			AbandonLogicalFrame();
			return ReportError(
				"sceGxmBeginScene after active color copy", result);
		}
		if(wasDisplayScene)
			++mlDisplaySceneCount;
		else
			++mlOffscreenSceneCount;
		++mlSceneCount;
		if(transferResult < 0)
			return ReportError(copyResult < 0
				? "sceGxmTransferCopy" : "sceGxmTransferFinish",
				transferResult);
		return true;
	}

	bool cVitaGxmContext::CopyPresentedColorSurfaceToTexture(
		cVitaGxmTexture2D& aDestination,
		unsigned int alSourceX, unsigned int alSourceY,
		unsigned int alWidth, unsigned int alHeight,
		unsigned int alDestinationX, unsigned int alDestinationY)
	{
		if(!mbInitialized)
			return ReportError(
				"CopyPresentedColorSurfaceToTexture before Init", -1);
		if(mbFrameActive || mbSceneActive)
			return ReportError(
				"CopyPresentedColorSurfaceToTexture during an active frame", -1);
		if(!mbDisplayPresented || mlFrontBufferIndex >= kDisplayBufferCount ||
			mpContext == NULL)
			return ReportError(
				"CopyPresentedColorSurfaceToTexture without a submitted display", -1);
		if(alWidth == 0 || alHeight == 0 ||
			alSourceX > kScreenWidth || alWidth > kScreenWidth - alSourceX ||
			alSourceY > kScreenHeight || alHeight > kScreenHeight - alSourceY)
			return ReportError(
				"CopyPresentedColorSurfaceToTexture source rectangle", -1);

		const SceGxmColorSurface* pColorSurface =
			&mvDisplaySurfaces[mlFrontBufferIndex];
		if(!sceGxmColorSurfaceIsEnabled(pColorSurface) ||
			sceGxmColorSurfaceGetFormat(pColorSurface) !=
				SCE_GXM_COLOR_FORMAT_U8U8U8U8_ABGR ||
			sceGxmColorSurfaceGetType(pColorSurface) !=
				SCE_GXM_COLOR_SURFACE_LINEAR)
			return ReportError(
				"CopyPresentedColorSurfaceToTexture source surface", -1);
		void* pSourceData = sceGxmColorSurfaceGetData(pColorSurface);
		const unsigned int sourceStridePixels =
			sceGxmColorSurfaceGetStrideInPixels(pColorSurface);
		if(pSourceData == NULL ||
			(reinterpret_cast<uintptr_t>(pSourceData) &
				(SCE_GXM_COLOR_SURFACE_ALIGNMENT - 1u)) != 0 ||
			sourceStridePixels < kScreenWidth ||
			sourceStridePixels > static_cast<unsigned int>(INT32_MAX) / 4u)
			return ReportError(
				"CopyPresentedColorSurfaceToTexture source pitch", -1);
		const unsigned int sourceStride = sourceStridePixels * 4u;
		const uint64_t sourceStorageByteSize =
			static_cast<uint64_t>(sourceStride) * kScreenHeight;

		if(!aDestination.IsValid() || aDestination.mpOwner != this ||
			aDestination.mbCompressed || aDestination.mbCube ||
			aDestination.mlMipCount != 1 || aDestination.mlWidth == 0 ||
			aDestination.mlHeight == 0 ||
			alDestinationX > aDestination.mlWidth ||
			alWidth > aDestination.mlWidth - alDestinationX ||
			alDestinationY > aDestination.mlHeight ||
			alHeight > aDestination.mlHeight - alDestinationY ||
			aDestination.mlPitch == 0 ||
			aDestination.mlPitch < aDestination.mlWidth * 4u ||
			(aDestination.mlPitch & 3u) != 0 ||
			aDestination.mlPitch > static_cast<unsigned int>(INT32_MAX) ||
			aDestination.mlHeight > UINT32_MAX / aDestination.mlPitch ||
			aDestination.mlStorageByteSize <
				aDestination.mlPitch * aDestination.mlHeight ||
			aDestination.mlAllocationSize < aDestination.mlStorageByteSize)
			return ReportError(
				"CopyPresentedColorSurfaceToTexture destination layout", -1);
		const SceGxmTexture* pDestinationTexture = &aDestination.mTexture;
		void* pDestinationData = sceGxmTextureGetData(pDestinationTexture);
		if(pDestinationData == NULL ||
			(reinterpret_cast<uintptr_t>(pDestinationData) &
				(SCE_GXM_TEXTURE_ALIGNMENT - 1u)) != 0 ||
			pDestinationData != aDestination.mpPixels ||
			sceGxmTextureGetType(pDestinationTexture) != SCE_GXM_TEXTURE_LINEAR ||
			sceGxmTextureGetFormat(pDestinationTexture) !=
				SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR ||
			sceGxmTextureGetWidth(pDestinationTexture) != aDestination.mlWidth ||
			sceGxmTextureGetHeight(pDestinationTexture) !=
				aDestination.mlHeight ||
			sceGxmTextureValidate(pDestinationTexture) < 0)
			return ReportError(
				"CopyPresentedColorSurfaceToTexture destination texture", -1);

		const uintptr_t sourceBegin = reinterpret_cast<uintptr_t>(pSourceData);
		const uintptr_t destinationBegin =
			reinterpret_cast<uintptr_t>(pDestinationData);
		const uint64_t destinationStorageByteSize =
			aDestination.mlStorageByteSize;
		if(sourceStorageByteSize > UINTPTR_MAX - sourceBegin ||
			destinationStorageByteSize > UINTPTR_MAX - destinationBegin)
			return ReportError(
				"CopyPresentedColorSurfaceToTexture address overflow", -1);
		const uintptr_t sourceEnd = sourceBegin +
			static_cast<uintptr_t>(sourceStorageByteSize);
		const uintptr_t destinationEnd = destinationBegin +
			static_cast<uintptr_t>(destinationStorageByteSize);
		if(sourceBegin < destinationEnd && destinationBegin < sourceEnd)
			return ReportError(
				"CopyPresentedColorSurfaceToTexture aliased storage", -1);

		// EndFrame has submitted the display surface. Finish that work before the
		// transfer engine reads it, and finish the transfer before the next scene is
		// allowed to sample the destination texture.
		sceGxmFinish(mpContext);
		const int copyResult = sceGxmTransferCopy(alWidth, alHeight,
			0, 0, SCE_GXM_TRANSFER_COLORKEY_NONE,
			SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR,
			SCE_GXM_TRANSFER_LINEAR, pSourceData,
			alSourceX, alSourceY, static_cast<int32_t>(sourceStride),
			SCE_GXM_TRANSFER_FORMAT_U8U8U8U8_ABGR,
			SCE_GXM_TRANSFER_LINEAR, pDestinationData,
			alDestinationX, alDestinationY,
			static_cast<int32_t>(aDestination.mlPitch), NULL, 0, NULL);
		const int transferResult = copyResult < 0
			? copyResult : sceGxmTransferFinish();
		if(transferResult < 0)
			return ReportError(copyResult < 0
				? "sceGxmTransferCopy presented display"
				: "sceGxmTransferFinish presented display", transferResult);
		return true;
	}

	bool cVitaGxmContext::CopyPresentedColorSurfaceToRgba8(
		unsigned char* apDestination, unsigned int alDestinationPitch,
		unsigned int alSourceX, unsigned int alSourceY,
		unsigned int alWidth, unsigned int alHeight)
	{
		if(!mbInitialized)
			return ReportError(
				"CopyPresentedColorSurfaceToRgba8 before Init", -1);
		if(mbFrameActive || mbSceneActive)
			return ReportError(
				"CopyPresentedColorSurfaceToRgba8 during an active frame", -1);
		if(!mbDisplayPresented || mlFrontBufferIndex >= kDisplayBufferCount ||
			mpContext == NULL)
			return ReportError(
				"CopyPresentedColorSurfaceToRgba8 without a submitted display", -1);
		if(apDestination == NULL || alWidth == 0 || alHeight == 0 ||
			alWidth > UINT32_MAX / 4u ||
			alDestinationPitch < alWidth * 4u ||
			alSourceX > kScreenWidth || alWidth > kScreenWidth - alSourceX ||
			alSourceY > kScreenHeight || alHeight > kScreenHeight - alSourceY)
			return ReportError(
				"CopyPresentedColorSurfaceToRgba8 rectangle", -1);

		const SceGxmColorSurface* pColorSurface =
			&mvDisplaySurfaces[mlFrontBufferIndex];
		if(!sceGxmColorSurfaceIsEnabled(pColorSurface) ||
			sceGxmColorSurfaceGetFormat(pColorSurface) !=
				SCE_GXM_COLOR_FORMAT_U8U8U8U8_ABGR ||
			sceGxmColorSurfaceGetType(pColorSurface) !=
				SCE_GXM_COLOR_SURFACE_LINEAR)
			return ReportError(
				"CopyPresentedColorSurfaceToRgba8 source surface", -1);
		const unsigned char* pSource = static_cast<const unsigned char*>(
			sceGxmColorSurfaceGetData(pColorSurface));
		const unsigned int sourceStridePixels =
			sceGxmColorSurfaceGetStrideInPixels(pColorSurface);
		if(pSource == NULL || sourceStridePixels < kScreenWidth ||
			sourceStridePixels > UINT32_MAX / 4u)
			return ReportError(
				"CopyPresentedColorSurfaceToRgba8 source pitch", -1);

		// The display surface is A8B8G8R8 register order. On the Vita's
		// little-endian CPU its mapped bytes are R, G, B, A, matching HPL's
		// ePixelFormat_RGBA bitmap layout.
		sceGxmFinish(mpContext);
		const unsigned int sourcePitch = sourceStridePixels * 4u;
		const unsigned int rowBytes = alWidth * 4u;
		pSource += alSourceY * sourcePitch + alSourceX * 4u;
		for(unsigned int y = 0; y < alHeight; ++y)
		{
			memcpy(apDestination + y * alDestinationPitch,
				pSource + y * sourcePitch, rowBytes);
		}
		return true;
	}

	bool cVitaGxmContext::CopyPresentedColorSurfaceToHalfRgb8(
		unsigned char* apDestination, unsigned int alDestinationPitch)
	{
		static const unsigned int kCaptureWidth = kScreenWidth / 2u;
		static const unsigned int kCaptureHeight = kScreenHeight / 2u;
		if(!mbInitialized)
			return ReportError(
				"CopyPresentedColorSurfaceToHalfRgb8 before Init", -1);
		if(mbFrameActive || mbSceneActive)
			return ReportError(
				"CopyPresentedColorSurfaceToHalfRgb8 during an active frame", -1);
		if(!mbDisplayPresented || mlFrontBufferIndex >= kDisplayBufferCount ||
			mpContext == NULL)
			return ReportError(
				"CopyPresentedColorSurfaceToHalfRgb8 without a submitted display", -1);
		if(apDestination == NULL ||
			alDestinationPitch < kCaptureWidth * 3u)
			return ReportError(
				"CopyPresentedColorSurfaceToHalfRgb8 destination", -1);

		const SceGxmColorSurface* pColorSurface =
			&mvDisplaySurfaces[mlFrontBufferIndex];
		if(!sceGxmColorSurfaceIsEnabled(pColorSurface) ||
			sceGxmColorSurfaceGetFormat(pColorSurface) !=
				SCE_GXM_COLOR_FORMAT_U8U8U8U8_ABGR ||
			sceGxmColorSurfaceGetType(pColorSurface) !=
				SCE_GXM_COLOR_SURFACE_LINEAR)
			return ReportError(
				"CopyPresentedColorSurfaceToHalfRgb8 source surface", -1);
		const unsigned char* pSource = static_cast<const unsigned char*>(
			sceGxmColorSurfaceGetData(pColorSurface));
		const unsigned int sourceStridePixels =
			sceGxmColorSurfaceGetStrideInPixels(pColorSurface);
		if(pSource == NULL || sourceStridePixels < kScreenWidth ||
			sourceStridePixels > UINT32_MAX / 4u)
			return ReportError(
				"CopyPresentedColorSurfaceToHalfRgb8 source pitch", -1);

		// A8B8G8R8 register order maps to R,G,B,A bytes on the little-endian
		// CPU. Sample every second source pixel and row, omitting alpha.
		sceGxmFinish(mpContext);
		const unsigned int sourcePitch = sourceStridePixels * 4u;
		for(unsigned int y = 0; y < kCaptureHeight; ++y)
		{
			const unsigned char* pSourceRow = pSource + y * 2u * sourcePitch;
			unsigned char* pDestinationRow =
				apDestination + y * alDestinationPitch;
			for(unsigned int x = 0; x < kCaptureWidth; ++x)
			{
				const unsigned char* pPixel = pSourceRow + x * 8u;
				pDestinationRow[x * 3u + 0u] = pPixel[0];
				pDestinationRow[x * 3u + 1u] = pPixel[1];
				pDestinationRow[x * 3u + 2u] = pPixel[2];
			}
		}
		return true;
	}

	bool cVitaGxmContext::SynchronizeActiveScene()
	{
		if(!mbInitialized)
			return ReportError("SynchronizeActiveScene before Init", -1);
		if(!ActiveSceneStateIsConsistent())
			return ReportError(
				"SynchronizeActiveScene without an active scene", -1);
		if(mlSceneCount >= kMaximumScenesPerFrame)
			return ReportError(
				"SynchronizeActiveScene scene budget exhausted", -1);
		const bool wasDisplayScene = mbActiveSceneIsDisplay;
		const SceGxmRenderTarget* pRenderTarget = mpActiveRenderTarget;
		SceGxmSyncObject* pFragmentSyncObject = mpActiveFragmentSyncObject;
		const SceGxmColorSurface* pColorSurface = mpActiveColorSurface;
		const SceGxmDepthStencilSurface* pDepthStencilSurface =
			mpActiveDepthStencilSurface;
		const unsigned int sceneWidth = mlActiveSceneWidth;
		const unsigned int sceneHeight = mlActiveSceneHeight;

		if(wasDisplayScene)
			sceGxmDepthStencilSurfaceSetForceStoreMode(&mDepthSurface,
				SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
		int result = EndNativeScene();
		if(result < 0)
		{
			AbandonLogicalFrame();
			return ReportError(
				"sceGxmEndScene before active synchronization", result);
		}
		sceGxmFinish(mpContext);
		if(wasDisplayScene)
		{
			sceGxmDepthStencilSurfaceSetForceLoadMode(&mDepthSurface,
				SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
			sceGxmDepthStencilSurfaceSetForceStoreMode(&mDepthSurface,
				SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
		}
		result = BeginNativeScene(pRenderTarget, pFragmentSyncObject,
			pColorSurface, pDepthStencilSurface, sceneWidth, sceneHeight,
			wasDisplayScene);
		if(result < 0)
		{
			AbandonLogicalFrame();
			return ReportError(
				"sceGxmBeginScene after active synchronization", result);
		}
		if(wasDisplayScene)
			++mlDisplaySceneCount;
		else
			++mlOffscreenSceneCount;
		++mlSceneCount;
		return true;
	}

	void* cVitaGxmContext::AllocateDynamicVertices(unsigned int alSize,
		unsigned int alAlignment)
	{
		cMemoryBlock& block = mvDynamicVertices[mlBackBufferIndex];
		unsigned int offset = 0;
		unsigned int nextOffset = 0;
		if(!VitaGxmTryArenaAllocation(
			mvDynamicVertexOffsets[mlBackBufferIndex], alSize, block.mlSize,
			alAlignment, offset, nextOffset))
		{
			ReportError("dynamic vertex buffer exhausted", -1);
			return NULL;
		}
		mvDynamicVertexOffsets[mlBackBufferIndex] = nextOffset;
		return static_cast<unsigned char*>(block.mpAddress) + offset;
	}

	bool cVitaGxmContext::Clear(float afRed, float afGreen, float afBlue,
		float afAlpha, unsigned int alX, unsigned int alY,
		unsigned int alWidth, unsigned int alHeight)
	{
		if(!mbFrameActive || !mbSceneActive)
			return ReportError("Clear outside a frame", -1);
		if(alWidth == 0 && alHeight == 0)
		{
			alX = 0;
			alY = 0;
			alWidth = mlActiveSceneWidth;
			alHeight = mlActiveSceneHeight;
		}
		if(alWidth == 0 || alHeight == 0 || alX >= mlActiveSceneWidth ||
			alY >= mlActiveSceneHeight ||
			alWidth > mlActiveSceneWidth - alX ||
			alHeight > mlActiveSceneHeight - alY)
			return ReportError("Clear rectangle", -1);
		if(!DisableGuiClipRect()) return false;
		ResetActiveSceneDefaults(mlActiveSceneWidth, mlActiveSceneHeight);
		// A GXM region clip is tile-granular. Rasterize the full-screen clear
		// triangle through an exact rectangle viewport so arbitrary HPL scissor
		// clears cannot bleed into neighboring tiles.
		sceGxmSetViewport(mpContext,
			static_cast<float>(alX) + static_cast<float>(alWidth) * 0.5f,
			static_cast<float>(alWidth) * 0.5f,
			static_cast<float>(alY) + static_cast<float>(alHeight) * 0.5f,
			-static_cast<float>(alHeight) * 0.5f, 0.5f, 0.5f);
		const float color[4] = {
			ClampUnit(afRed), ClampUnit(afGreen), ClampUnit(afBlue),
			ClampUnit(afAlpha)
		};
		sceGxmSetCullMode(mpContext, SCE_GXM_CULL_NONE);
		sceGxmSetFrontDepthFunc(mpContext, SCE_GXM_DEPTH_FUNC_ALWAYS);
		sceGxmSetBackDepthFunc(mpContext, SCE_GXM_DEPTH_FUNC_ALWAYS);
		sceGxmSetFrontDepthWriteEnable(mpContext,
			SCE_GXM_DEPTH_WRITE_DISABLED);
			sceGxmSetBackDepthWriteEnable(mpContext,
				SCE_GXM_DEPTH_WRITE_DISABLED);
			sceGxmSetVertexProgram(mpContext, mpClearVertexProgram);
			sceGxmSetFragmentProgram(mpContext, mpClearFragmentProgram);
		void* pUniformBuffer = NULL;
		int result = sceGxmReserveFragmentDefaultUniformBuffer(mpContext,
			&pUniformBuffer);
		if(result >= 0)
			result = sceGxmSetUniformDataF(pUniformBuffer,
				mpClearColorParameter, 0, 4, color);
		if(result >= 0)
			result = sceGxmSetVertexStream(mpContext, 0,
				mClearVertices.mpAddress);
		if(result >= 0)
			result = sceGxmDraw(mpContext, SCE_GXM_PRIMITIVE_TRIANGLES,
				SCE_GXM_INDEX_FORMAT_U16, mClearIndices.mpAddress, 3);
		ResetActiveSceneDefaults(mlActiveSceneWidth, mlActiveSceneHeight);
		if(result < 0) return ReportError("clear draw", result);
		return true;
	}

	bool cVitaGxmContext::ClearDepth(float afDepth, unsigned int alX,
		unsigned int alY, unsigned int alWidth, unsigned int alHeight)
	{
		if(!mbFrameActive || !mbSceneActive)
			return ReportError("ClearDepth outside a frame", -1);
		if(alWidth == 0 && alHeight == 0)
		{
			alX = 0;
			alY = 0;
			alWidth = mlActiveSceneWidth;
			alHeight = mlActiveSceneHeight;
		}
		if(alWidth == 0 || alHeight == 0 || alX >= mlActiveSceneWidth ||
			alY >= mlActiveSceneHeight ||
			alWidth > mlActiveSceneWidth - alX ||
			alHeight > mlActiveSceneHeight - alY)
			return ReportError("ClearDepth rectangle", -1);
		if(!DisableGuiClipRect()) return false;
		ResetActiveSceneDefaults(mlActiveSceneWidth, mlActiveSceneHeight);
		const float depth = afDepth == afDepth ? ClampUnit(afDepth) : 1.0f;
		sceGxmSetCullMode(mpContext, SCE_GXM_CULL_NONE);
		sceGxmSetFrontDepthFunc(mpContext, SCE_GXM_DEPTH_FUNC_ALWAYS);
		sceGxmSetBackDepthFunc(mpContext, SCE_GXM_DEPTH_FUNC_ALWAYS);
		sceGxmSetFrontDepthWriteEnable(mpContext, SCE_GXM_DEPTH_WRITE_ENABLED);
		sceGxmSetBackDepthWriteEnable(mpContext, SCE_GXM_DEPTH_WRITE_ENABLED);
		// The embedded clear vertex emits clip z/w=1. A zero Z scale makes the
		// viewport offset the exact clear value, independent of shader output.
		sceGxmSetViewport(mpContext,
			static_cast<float>(alX) + static_cast<float>(alWidth) * 0.5f,
			static_cast<float>(alWidth) * 0.5f,
			static_cast<float>(alY) + static_cast<float>(alHeight) * 0.5f,
			-static_cast<float>(alHeight) * 0.5f,
			depth, 0.0f);
		sceGxmSetVertexProgram(mpContext, mpClearVertexProgram);
		sceGxmSetFragmentProgram(mpContext, mpDepthClearFragmentProgram);
		// The fragment shader still declares this uniform even though its patched
		// color mask is NONE. Supplying it keeps the program state deterministic.
		const float ignoredColor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		void* pUniformBuffer = NULL;
		int result = sceGxmReserveFragmentDefaultUniformBuffer(mpContext,
			&pUniformBuffer);
		if(result >= 0)
			result = sceGxmSetUniformDataF(pUniformBuffer,
				mpClearColorParameter, 0, 4, ignoredColor);
		if(result >= 0)
			result = sceGxmSetVertexStream(mpContext, 0,
				mClearVertices.mpAddress);
		if(result >= 0)
			result = sceGxmDraw(mpContext, SCE_GXM_PRIMITIVE_TRIANGLES,
				SCE_GXM_INDEX_FORMAT_U16, mClearIndices.mpAddress, 3);
		// Restore the standard viewport, region, and stencil defaults for later
		// draws even when submission failed partway through.
		ResetActiveSceneDefaults(mlActiveSceneWidth, mlActiveSceneHeight);
		if(result < 0) return ReportError("depth clear draw", result);
		return true;
	}

	bool cVitaGxmContext::CreateTextureRgba8(cVitaGxmTexture2D& aTexture,
		unsigned int alWidth, unsigned int alHeight, const void* apPixels,
		unsigned int alSourcePitch)
	{
		return CreateTexture2D(aTexture, alWidth, alHeight,
			eVitaGxmTextureSource_RGBA8, apPixels, alSourcePitch);
	}

	bool cVitaGxmContext::CreateTexture2D(cVitaGxmTexture2D& aTexture,
		unsigned int alWidth, unsigned int alHeight,
		eVitaGxmTextureSourceFormat aSourceFormat, const void* apPixels,
		unsigned int alSourcePitch,
		eVitaGxmMemoryDomain aRequestedMemoryDomain)
	{
		if(!mbInitialized)
			return ReportError("CreateTexture2D before Init", -1);
		if(mbFrameActive)
			return ReportError("CreateTexture2D during an active frame", -1);
		if(aTexture.NeedsRetirement())
			return ReportError("CreateTexture2D on a live texture", -1);
		if(mlLiveTextureCount == UINT32_MAX)
			return ReportError("CreateTexture2D live texture count", -1);
		if(!VitaGxmMemoryDomainIsValid(aRequestedMemoryDomain))
			return ReportError("CreateTexture2D invalid memory domain", -1);
		unsigned int sourceRowSize = 0;
		unsigned int pitch = 0;
		unsigned int byteSize = 0;
		if(!VitaGxmTryTextureUploadLayout(alWidth, alHeight, aSourceFormat,
			apPixels == NULL ? 0 : alSourcePitch, sourceRowSize, pitch,
			byteSize))
			return ReportError("CreateTexture2D layout", -1);
		if(alSourcePitch == 0) alSourcePitch = sourceRowSize;
		cVitaGxmDeferredTexture* pRetirementRecord = NULL;
		SceUID textureUid = -1;
		void* pTexturePixels = NULL;
		unsigned int allocationSize = 0;
		eVitaGxmMemoryDomain actualMemoryDomain =
			eVitaGxmMemoryDomain_MainArena;
		bool memoryDomainFallback = false;
		int cdramFailure = 0;
		if(aRequestedMemoryDomain == eVitaGxmMemoryDomain_DedicatedCdram)
		{
			if(AllocateDedicatedTextureStorage(byteSize, pRetirementRecord,
				textureUid, pTexturePixels, allocationSize))
				actualMemoryDomain = eVitaGxmMemoryDomain_DedicatedCdram;
			else
			{
				cdramFailure = mlLastErrorCode;
				memoryDomainFallback = true;
			}
		}
		if(pRetirementRecord == NULL &&
			!AllocateTextureArenaSlice(byteSize, pRetirementRecord,
				textureUid, pTexturePixels, allocationSize))
			return ReportError("RGBA8 texture storage allocation",
				mlLastErrorCode);
		if(aRequestedMemoryDomain == eVitaGxmMemoryDomain_DedicatedCdram)
		{
			fprintf(stderr, "[vita-gxm-cdram] texture requested=%s actual=%s "
				"fallback=%u bytes=%u allocation=%u reason=0x%08X\n",
				VitaGxmMemoryDomainName(aRequestedMemoryDomain),
				VitaGxmMemoryDomainName(actualMemoryDomain),
				memoryDomainFallback ? 1u : 0u, byteSize, allocationSize,
				static_cast<unsigned int>(cdramFailure));
			fflush(stderr);
		}
		memset(pTexturePixels, 0, allocationSize);
		if(apPixels != NULL)
		{
			const unsigned char* pSource =
				static_cast<const unsigned char*>(apPixels);
			unsigned char* pDestination =
				static_cast<unsigned char*>(pTexturePixels);
			for(unsigned int y = 0; y < alHeight; ++y)
			{
				const unsigned char* pSourceRow =
					pSource + y * alSourcePitch;
				unsigned char* pDestinationRow = pDestination + y * pitch;
				if(aSourceFormat == eVitaGxmTextureSource_RGBA8)
				{
					memcpy(pDestinationRow, pSourceRow, sourceRowSize);
					continue;
				}
				if(!VitaGxmConvertTextureRowToRgba8(aSourceFormat,
					pSourceRow, alWidth, pDestinationRow))
				{
					if(!ReleaseTextureStorage(pRetirementRecord))
						return ReportError(
							"CreateTexture2D conversion rollback", -1);
					return ReportError("CreateTexture2D conversion", -1);
				}
			}
		}

		SceGxmTexture nativeTexture;
		memset(&nativeTexture, 0, sizeof(nativeTexture));
		int result = sceGxmTextureInitLinear(&nativeTexture,
			pTexturePixels, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR,
			alWidth, alHeight, 0);
		if(result >= 0) result = sceGxmTextureSetMinFilter(
			&nativeTexture, SCE_GXM_TEXTURE_FILTER_POINT);
		if(result >= 0) result = sceGxmTextureSetMagFilter(
			&nativeTexture, SCE_GXM_TEXTURE_FILTER_POINT);
		if(result >= 0) result = sceGxmTextureSetMipFilter(
			&nativeTexture, SCE_GXM_TEXTURE_MIP_FILTER_DISABLED);
		if(result >= 0) result = sceGxmTextureSetUAddrMode(
			&nativeTexture, SCE_GXM_TEXTURE_ADDR_CLAMP);
		if(result >= 0) result = sceGxmTextureSetVAddrMode(
			&nativeTexture, SCE_GXM_TEXTURE_ADDR_CLAMP);
		if(result >= 0) result = sceGxmTextureSetGammaMode(
			&nativeTexture, SCE_GXM_TEXTURE_GAMMA_NONE);
		if(result >= 0) result = sceGxmTextureValidate(&nativeTexture);
		if(result < 0)
		{
			if(!ReleaseTextureStorage(pRetirementRecord))
				return ReportError("RGBA8 texture initialization rollback", -1);
			return ReportError("RGBA8 texture initialization", result);
		}

		aTexture.mUid = textureUid;
		aTexture.mpPixels = pTexturePixels;
		aTexture.mlAllocationSize = allocationSize;
		aTexture.mlWidth = alWidth;
		aTexture.mlHeight = alHeight;
		aTexture.mlPitch = pitch;
		aTexture.mlMipCount = 1;
		aTexture.mlStorageByteSize = byteSize;
		aTexture.mbCompressed = false;
		aTexture.mbCube = false;
		aTexture.mRequestedMemoryDomain = aRequestedMemoryDomain;
		aTexture.mActualMemoryDomain = actualMemoryDomain;
		aTexture.mbMemoryDomainFallback = memoryDomainFallback;
		aTexture.mTexture = nativeTexture;
		aTexture.mpOwner = this;
		aTexture.mpRetirementRecord = pRetirementRecord;
		++mlLiveTextureCount;
		mlLastErrorCode = 0;
		msLastError[0] = '\0';
		return true;
	}

	bool cVitaGxmContext::CreateCompressedTexture2D(
		cVitaGxmTexture2D& aTexture, unsigned int alWidth,
		unsigned int alHeight, eVitaGxmBlockCompression aCompression,
		const cVitaGxmCompressedMipView* apLevels,
		unsigned int alLevelCount)
	{
		if(!mbInitialized)
			return ReportError("CreateCompressedTexture2D before Init", -1);
		if(mbFrameActive)
			return ReportError(
				"CreateCompressedTexture2D during an active frame", -1);
		if(aTexture.NeedsRetirement())
			return ReportError(
				"CreateCompressedTexture2D on a live texture", -1);
		if(mlLiveTextureCount == UINT32_MAX)
			return ReportError(
				"CreateCompressedTexture2D live texture count", -1);

		cVitaGxmCompressedMipLayout layouts[13];
		uint32_t storageByteSize = 0;
		if(apLevels == NULL || alLevelCount == 0 || alLevelCount > 13 ||
			!VitaGxmTryCompressedMipChainLayout(alWidth, alHeight,
				aCompression, alLevelCount, layouts, 13, storageByteSize))
			return ReportError("CreateCompressedTexture2D layout", -1);
		for(unsigned int level = 0; level < alLevelCount; ++level)
		{
			if(apLevels[level].mpBlocks == NULL ||
				apLevels[level].mlByteSize != layouts[level].mlSourceByteSize)
				return ReportError(
					"CreateCompressedTexture2D source level", -1);
		}

		cVitaGxmDeferredTexture* pRetirementRecord = NULL;
		SceUID textureUid = -1;
		void* pTexturePixels = NULL;
		unsigned int allocationSize = 0;
		if(!AllocateTextureArenaSlice(storageByteSize, pRetirementRecord,
			textureUid, pTexturePixels, allocationSize))
			return ReportError("compressed texture arena allocation",
				mlLastErrorCode);
		memset(pTexturePixels, 0, allocationSize);
		for(unsigned int level = 0; level < alLevelCount; ++level)
		{
			unsigned char* pDestination =
				static_cast<unsigned char*>(pTexturePixels) +
				layouts[level].mlStorageOffset;
			if(!VitaGxmSwizzleCompressedMip(aCompression, layouts[level],
				static_cast<const unsigned char*>(apLevels[level].mpBlocks),
				apLevels[level].mlByteSize, pDestination,
				layouts[level].mlStorageByteSize))
			{
				if(!ReturnTextureArenaSlice(pRetirementRecord))
					return ReportError(
						"CreateCompressedTexture2D swizzle rollback", -1);
				return ReportError(
					"CreateCompressedTexture2D block swizzle", -1);
			}
		}

		SceGxmTexture nativeTexture;
		memset(&nativeTexture, 0, sizeof(nativeTexture));
		const SceGxmTextureFormat format =
			ToGxmCompressedTextureFormat(aCompression);
		const unsigned int nativeMipCount =
			alLevelCount > 1 ? alLevelCount : 0;
		int result = 0;
		if(IsPowerOfTwo(alWidth) && IsPowerOfTwo(alHeight))
			result = sceGxmTextureInitSwizzled(&nativeTexture,
				pTexturePixels, format, alWidth, alHeight, nativeMipCount);
		else
			result = sceGxmTextureInitSwizzledArbitrary(&nativeTexture,
				pTexturePixels, format, alWidth, alHeight, nativeMipCount);
		if(result >= 0) result = sceGxmTextureSetMinFilter(
			&nativeTexture, SCE_GXM_TEXTURE_FILTER_POINT);
		if(result >= 0) result = sceGxmTextureSetMagFilter(
			&nativeTexture, SCE_GXM_TEXTURE_FILTER_POINT);
		if(result >= 0) result = sceGxmTextureSetMipFilter(
			&nativeTexture, SCE_GXM_TEXTURE_MIP_FILTER_DISABLED);
		if(result >= 0) result = sceGxmTextureSetUAddrMode(
			&nativeTexture, SCE_GXM_TEXTURE_ADDR_CLAMP);
		if(result >= 0) result = sceGxmTextureSetVAddrMode(
			&nativeTexture, SCE_GXM_TEXTURE_ADDR_CLAMP);
		if(result >= 0) result = sceGxmTextureSetGammaMode(
			&nativeTexture, SCE_GXM_TEXTURE_GAMMA_NONE);
		if(result >= 0) result = sceGxmTextureValidate(&nativeTexture);
		if(result < 0)
		{
			if(!ReturnTextureArenaSlice(pRetirementRecord))
				return ReportError(
					"compressed texture initialization rollback", -1);
			return ReportError("compressed texture initialization", result);
		}

		aTexture.mUid = textureUid;
		aTexture.mpPixels = pTexturePixels;
		aTexture.mlAllocationSize = allocationSize;
		aTexture.mlWidth = alWidth;
		aTexture.mlHeight = alHeight;
		aTexture.mlPitch = 0;
		aTexture.mlMipCount = alLevelCount;
		aTexture.mlStorageByteSize = storageByteSize;
		aTexture.mbCompressed = true;
		aTexture.mbCube = false;
		aTexture.mTexture = nativeTexture;
		aTexture.mpOwner = this;
		aTexture.mpRetirementRecord = pRetirementRecord;
		++mlLiveTextureCount;
		return true;
	}

	bool cVitaGxmContext::CreateTextureCube(
		cVitaGxmTexture2D& aTexture, unsigned int alWidth,
		unsigned int alHeight, eVitaGxmTextureSourceFormat aSourceFormat,
		const cVitaGxmTextureMipView* apFaceLevels,
		unsigned int alLevelCount)
	{
		if(!mbInitialized)
			return ReportError("CreateTextureCube before Init", -1);
		if(mbFrameActive)
			return ReportError("CreateTextureCube during an active frame", -1);
		if(aTexture.NeedsRetirement())
			return ReportError("CreateTextureCube on a live texture", -1);
		if(mlLiveTextureCount == UINT32_MAX)
			return ReportError("CreateTextureCube live texture count", -1);
		if(apFaceLevels == NULL ||
			VitaGxmTextureSourceBytesPerPixel(aSourceFormat) == 0)
			return ReportError("CreateTextureCube source", -1);

		cCubeRgbaMipLayout layouts[kMaximumTextureMipCount];
		memset(layouts, 0, sizeof(layouts));
		unsigned int storageLevelCount = 0;
		unsigned int faceStride = 0;
		unsigned int storageByteSize = 0;
		if(!TryCubeRgbaMipChainLayout(alWidth, alHeight, alLevelCount,
			layouts, storageLevelCount, faceStride, storageByteSize))
			return ReportError("CreateTextureCube layout", -1);
		(void)storageLevelCount;

		cVitaGxmDeferredTexture* pRetirementRecord = NULL;
		SceUID textureUid = -1;
		void* pTexturePixels = NULL;
		unsigned int allocationSize = 0;
		if(!AllocateTextureArenaSlice(storageByteSize, pRetirementRecord,
			textureUid, pTexturePixels, allocationSize))
			return ReportError("RGBA8 cube texture arena allocation",
				mlLastErrorCode);
		memset(pTexturePixels, 0, allocationSize);
		for(unsigned int face = 0; face < kCubeFaceCount; ++face)
		{
			for(unsigned int level = 0; level < alLevelCount; ++level)
			{
				const cVitaGxmTextureMipView& source =
					apFaceLevels[face * alLevelCount + level];
				unsigned char* pDestination =
					static_cast<unsigned char*>(pTexturePixels) +
					face * faceStride + layouts[level].mlStorageOffset;
				if(!SwizzleCubeRgbaMip(aSourceFormat, source,
					layouts[level], pDestination))
				{
					if(!ReturnTextureArenaSlice(pRetirementRecord))
						return ReportError(
							"CreateTextureCube conversion rollback", -1);
					return ReportError("CreateTextureCube conversion", -1);
				}
			}
		}

		SceGxmTexture nativeTexture;
		memset(&nativeTexture, 0, sizeof(nativeTexture));
		const int result = InitNativeCubeTexture(nativeTexture,
			pTexturePixels, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR,
			alWidth, alHeight, alLevelCount);
		if(result < 0)
		{
			if(!ReturnTextureArenaSlice(pRetirementRecord))
				return ReportError("RGBA8 cube initialization rollback", -1);
			return ReportError("RGBA8 cube initialization", result);
		}

		aTexture.mUid = textureUid;
		aTexture.mpPixels = pTexturePixels;
		aTexture.mlAllocationSize = allocationSize;
		aTexture.mlWidth = alWidth;
		aTexture.mlHeight = alHeight;
		aTexture.mlPitch = 0;
		aTexture.mlMipCount = alLevelCount;
		aTexture.mlStorageByteSize = storageByteSize;
		aTexture.mbCompressed = false;
		aTexture.mbCube = true;
		aTexture.mTexture = nativeTexture;
		aTexture.mpOwner = this;
		aTexture.mpRetirementRecord = pRetirementRecord;
		++mlLiveTextureCount;
		return true;
	}

	bool cVitaGxmContext::CreateCompressedTextureCube(
		cVitaGxmTexture2D& aTexture, unsigned int alWidth,
		unsigned int alHeight, eVitaGxmBlockCompression aCompression,
		const cVitaGxmCompressedMipView* apFaceLevels,
		unsigned int alLevelCount)
	{
		if(!mbInitialized)
			return ReportError("CreateCompressedTextureCube before Init", -1);
		if(mbFrameActive)
			return ReportError(
				"CreateCompressedTextureCube during an active frame", -1);
		if(aTexture.NeedsRetirement())
			return ReportError(
				"CreateCompressedTextureCube on a live texture", -1);
		if(mlLiveTextureCount == UINT32_MAX)
			return ReportError(
				"CreateCompressedTextureCube live texture count", -1);
		if(apFaceLevels == NULL || !CubeDimensionsAreValid(alWidth,
			alHeight, alLevelCount))
			return ReportError("CreateCompressedTextureCube layout", -1);

		const unsigned int storageLevelCount = alLevelCount > 1
			? VitaGxmFullMipCount(alWidth, alHeight) : 1;
		cVitaGxmCompressedMipLayout layouts[kMaximumTextureMipCount];
		memset(layouts, 0, sizeof(layouts));
		uint32_t faceByteSize = 0;
		unsigned int faceStride = 0;
		unsigned int storageByteSize = 0;
		if(!VitaGxmTryCompressedMipChainLayout(alWidth, alHeight,
			aCompression, storageLevelCount, layouts,
			kMaximumTextureMipCount, faceByteSize) ||
			!TryCubeFaceAllocationLayout(faceByteSize,
				CubeFaceAlignment(alWidth, alHeight, true, alLevelCount),
				faceStride, storageByteSize))
			return ReportError("CreateCompressedTextureCube layout", -1);
		for(unsigned int face = 0; face < kCubeFaceCount; ++face)
		{
			for(unsigned int level = 0; level < alLevelCount; ++level)
			{
				const cVitaGxmCompressedMipView& source =
					apFaceLevels[face * alLevelCount + level];
				if(source.mpBlocks == NULL ||
					source.mlByteSize != layouts[level].mlSourceByteSize)
					return ReportError(
						"CreateCompressedTextureCube source level", -1);
			}
		}

		cVitaGxmDeferredTexture* pRetirementRecord = NULL;
		SceUID textureUid = -1;
		void* pTexturePixels = NULL;
		unsigned int allocationSize = 0;
		if(!AllocateTextureArenaSlice(storageByteSize, pRetirementRecord,
			textureUid, pTexturePixels, allocationSize))
			return ReportError("compressed cube texture arena allocation",
				mlLastErrorCode);
		memset(pTexturePixels, 0, allocationSize);
		for(unsigned int face = 0; face < kCubeFaceCount; ++face)
		{
			for(unsigned int level = 0; level < alLevelCount; ++level)
			{
				const cVitaGxmCompressedMipView& source =
					apFaceLevels[face * alLevelCount + level];
				unsigned char* pDestination =
					static_cast<unsigned char*>(pTexturePixels) +
					face * faceStride + layouts[level].mlStorageOffset;
				if(!VitaGxmSwizzleCompressedMip(aCompression,
					layouts[level],
					static_cast<const unsigned char*>(source.mpBlocks),
					source.mlByteSize, pDestination,
					layouts[level].mlStorageByteSize))
				{
					if(!ReturnTextureArenaSlice(pRetirementRecord))
						return ReportError(
							"CreateCompressedTextureCube swizzle rollback", -1);
					return ReportError(
						"CreateCompressedTextureCube block swizzle", -1);
				}
			}
		}

		SceGxmTexture nativeTexture;
		memset(&nativeTexture, 0, sizeof(nativeTexture));
		const int result = InitNativeCubeTexture(nativeTexture,
			pTexturePixels, ToGxmCompressedTextureFormat(aCompression),
			alWidth, alHeight, alLevelCount);
		if(result < 0)
		{
			if(!ReturnTextureArenaSlice(pRetirementRecord))
				return ReportError(
					"compressed cube initialization rollback", -1);
			return ReportError("compressed cube initialization", result);
		}

		aTexture.mUid = textureUid;
		aTexture.mpPixels = pTexturePixels;
		aTexture.mlAllocationSize = allocationSize;
		aTexture.mlWidth = alWidth;
		aTexture.mlHeight = alHeight;
		aTexture.mlPitch = 0;
		aTexture.mlMipCount = alLevelCount;
		aTexture.mlStorageByteSize = storageByteSize;
		aTexture.mbCompressed = true;
		aTexture.mbCube = true;
		aTexture.mTexture = nativeTexture;
		aTexture.mpOwner = this;
		aTexture.mpRetirementRecord = pRetirementRecord;
		++mlLiveTextureCount;
		return true;
	}

	bool cVitaGxmContext::DestroyTexture2D(cVitaGxmTexture2D& aTexture)
	{
		if(!aTexture.NeedsRetirement())
			return true;
		if(aTexture.mpOwner != this)
			return ReportError(
				"DestroyTexture2D with the wrong GXM context", -1);
		if(mbFrameActive)
			return ReportError(
				"DestroyTexture2D during an active frame", -1);
		if(aTexture.mpRetirementRecord == NULL)
			return ReportError(
				"DestroyTexture2D without a retirement record", -1);
		if(mlLiveTextureCount == 0 ||
			mlLiveTextureCount <= mlDeferredTextureCount)
			return ReportError("DestroyTexture2D live texture count", -1);
		cVitaGxmDeferredTexture* pRecord = aTexture.mpRetirementRecord;
		if(!TextureStorageMatches(aTexture, pRecord))
			return ReportError("DestroyTexture2D storage mismatch", -1);

		PrepareImmediateRetirement();
		if(!ReleaseTextureStorage(pRecord))
			return ReportError("DestroyTexture2D storage release", -1);
		ResetTextureHandle(aTexture);
		--mlLiveTextureCount;
		return true;
	}

	bool cVitaGxmContext::RetireTexture2D(cVitaGxmTexture2D& aTexture)
	{
		if(!aTexture.NeedsRetirement()) return true;
		if(aTexture.mpOwner != this)
			return ReportError(
				"RetireTexture2D with the wrong GXM context", -1);
		if(aTexture.mpRetirementRecord == NULL)
			return ReportError(
				"RetireTexture2D without a retirement record", -1);

		// Between scenes the GPU can be finished and the slice reused immediately.
		// During a scene, transfer the existing record to the safe-point queue.
		if(!mbFrameActive) return DestroyTexture2D(aTexture);
		if(mlLiveTextureCount == 0 ||
			mlDeferredTextureCount >= mlLiveTextureCount ||
			mlDeferredTextureCount == UINT32_MAX)
			return ReportError("RetireTexture2D texture count", -1);

		cVitaGxmDeferredTexture* pRecord = aTexture.mpRetirementRecord;
		if(!TextureStorageMatches(aTexture, pRecord))
			return ReportError("RetireTexture2D storage mismatch", -1);
		pRecord->mpNext = mpDeferredTextureRetirements;
		mpDeferredTextureRetirements = pRecord;
		++mlDeferredTextureCount;
		ResetTextureHandle(aTexture);
		return true;
	}

	bool cVitaGxmContext::ExchangeTexture2DStorage(
		cVitaGxmTexture2D& aFirst, cVitaGxmTexture2D& aSecond)
	{
		if(mbFrameActive)
			return ReportError(
				"ExchangeTexture2DStorage during an active frame", -1);
		if(!aFirst.IsValid() || !aSecond.IsValid() ||
			aFirst.mpOwner != this || aSecond.mpOwner != this)
			return ReportError(
				"ExchangeTexture2DStorage with an invalid texture", -1);

		using std::swap;
		swap(aFirst.mUid, aSecond.mUid);
		swap(aFirst.mpPixels, aSecond.mpPixels);
		swap(aFirst.mlAllocationSize, aSecond.mlAllocationSize);
		swap(aFirst.mlWidth, aSecond.mlWidth);
		swap(aFirst.mlHeight, aSecond.mlHeight);
		swap(aFirst.mlPitch, aSecond.mlPitch);
		swap(aFirst.mlMipCount, aSecond.mlMipCount);
		swap(aFirst.mlStorageByteSize, aSecond.mlStorageByteSize);
		swap(aFirst.mbCompressed, aSecond.mbCompressed);
		swap(aFirst.mbCube, aSecond.mbCube);
		swap(aFirst.mRequestedMemoryDomain, aSecond.mRequestedMemoryDomain);
		swap(aFirst.mActualMemoryDomain, aSecond.mActualMemoryDomain);
		swap(aFirst.mbMemoryDomainFallback, aSecond.mbMemoryDomainFallback);
		swap(aFirst.mTexture, aSecond.mTexture);
		swap(aFirst.mpOwner, aSecond.mpOwner);
		swap(aFirst.mpRetirementRecord, aSecond.mpRetirementRecord);
		return true;
	}

	void cVitaGxmContext::DestroyTexture(cVitaGxmTexture2D& aTexture)
	{
		(void)RetireTexture2D(aTexture);
	}

	bool cVitaGxmContext::SetTextureFilter(cVitaGxmTexture2D& aTexture,
		SceGxmTextureFilter aMinFilter, SceGxmTextureFilter aMagFilter,
		SceGxmTextureMipFilter aMipFilter)
	{
		if(!aTexture.IsValid() || aTexture.mpOwner != this)
			return ReportError("SetTextureFilter with an invalid texture", -1);
		if(mbFrameActive)
			return ReportError("SetTextureFilter during an active frame", -1);

		const SceGxmTexture oldTexture = aTexture.mTexture;
		int result = sceGxmTextureSetMinFilter(
			&aTexture.mTexture, aMinFilter);
		if(result >= 0)
			result = sceGxmTextureSetMagFilter(
				&aTexture.mTexture, aMagFilter);
		if(result >= 0)
			result = sceGxmTextureSetMipFilter(
				&aTexture.mTexture, aMipFilter);
		if(result >= 0) result = sceGxmTextureValidate(&aTexture.mTexture);
		if(result >= 0) return true;

		aTexture.mTexture = oldTexture;
		return ReportError("texture filter update", result);
	}

	bool cVitaGxmContext::SetTextureAddressMode(
		cVitaGxmTexture2D& aTexture,
		SceGxmTextureAddrMode aUAddressMode,
		SceGxmTextureAddrMode aVAddressMode)
	{
		if(!aTexture.IsValid() || aTexture.mpOwner != this)
			return ReportError(
				"SetTextureAddressMode with an invalid texture", -1);
		if(mbFrameActive)
			return ReportError(
				"SetTextureAddressMode during an active frame", -1);

		const SceGxmTexture oldTexture = aTexture.mTexture;
		int result = sceGxmTextureSetUAddrMode(
			&aTexture.mTexture, aUAddressMode);
		if(result >= 0)
			result = sceGxmTextureSetVAddrMode(
				&aTexture.mTexture, aVAddressMode);
		if(result >= 0) result = sceGxmTextureValidate(&aTexture.mTexture);
		if(result >= 0) return true;

		aTexture.mTexture = oldTexture;
		return ReportError("texture address update", result);
	}

	bool cVitaGxmContext::CreateStaticMesh(cVitaGxmStaticMesh& aMesh,
		const cVitaGxmMeshVertex* apVertices, unsigned int alVertexCount,
		const uint16_t* apIndices, unsigned int alIndexCount)
	{
		if(!mbInitialized)
			return ReportError("CreateStaticMesh before Init", -1);
		if(mbFrameActive)
			return ReportError("CreateStaticMesh during an active frame", -1);
		if(aMesh.IsValid() || aMesh.mpOwner != NULL)
			return ReportError("CreateStaticMesh on a live mesh", -1);
		if(apVertices == NULL || apIndices == NULL)
			return ReportError("CreateStaticMesh with null input", -1);
		unsigned int vertexByteSize = 0;
		unsigned int indexByteSize = 0;
		if(!VitaGxmTryStaticMeshLayout(alVertexCount, alIndexCount,
			sizeof(cVitaGxmMeshVertex), vertexByteSize, indexByteSize))
			return ReportError("CreateStaticMesh layout", -1);
		if(!VitaGxmStaticMeshIndicesInRange(apIndices, alIndexCount,
			alVertexCount))
			return ReportError("CreateStaticMesh index range", -1);

		cMemoryBlock vertexBlock;
		cMemoryBlock indexBlock;
		ResetMemoryBlock(vertexBlock);
		ResetMemoryBlock(indexBlock);
		if(!AllocateMappedMemory("hpl2_gxm_static_vertices",
			SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, vertexByteSize,
			SCE_GXM_MEMORY_ATTRIB_READ, vertexBlock))
			return ReportError("static vertex allocation", mlLastErrorCode);
		if(!AllocateMappedMemory("hpl2_gxm_static_indices",
			SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, indexByteSize,
			SCE_GXM_MEMORY_ATTRIB_READ, indexBlock))
		{
			FreeMappedMemory(vertexBlock);
			return ReportError("static index allocation", mlLastErrorCode);
		}
		memcpy(vertexBlock.mpAddress, apVertices, vertexByteSize);
		memcpy(indexBlock.mpAddress, apIndices, indexByteSize);

		aMesh.mVertexUid = vertexBlock.mUid;
		aMesh.mIndexUid = indexBlock.mUid;
		aMesh.mpVertices = vertexBlock.mpAddress;
		aMesh.mpIndices = indexBlock.mpAddress;
		aMesh.mlVertexAllocationSize = vertexBlock.mlSize;
		aMesh.mlIndexAllocationSize = indexBlock.mlSize;
		aMesh.mlVertexCount = alVertexCount;
		aMesh.mlIndexCount = alIndexCount;
		aMesh.mpOwner = this;
		++mlLiveMeshCount;
		ResetMemoryBlock(vertexBlock);
		ResetMemoryBlock(indexBlock);
		return true;
	}

	void cVitaGxmContext::DestroyStaticMesh(cVitaGxmStaticMesh& aMesh)
	{
		if(!aMesh.IsValid()) return;
		if(aMesh.mpOwner != this)
		{
			ReportError("DestroyStaticMesh with the wrong GXM context", -1);
			return;
		}
		if(mbFrameActive)
		{
			ReportError("DestroyStaticMesh during an active frame", -1);
			return;
		}
		if(mpContext != NULL) sceGxmFinish(mpContext);
		if(aMesh.mpIndices != NULL) sceGxmUnmapMemory(aMesh.mpIndices);
		sceKernelFreeMemBlock(aMesh.mIndexUid);
		if(aMesh.mpVertices != NULL) sceGxmUnmapMemory(aMesh.mpVertices);
		sceKernelFreeMemBlock(aMesh.mVertexUid);
		aMesh.mVertexUid = -1;
		aMesh.mIndexUid = -1;
		aMesh.mpVertices = NULL;
		aMesh.mpIndices = NULL;
		aMesh.mlVertexAllocationSize = 0;
		aMesh.mlIndexAllocationSize = 0;
		aMesh.mlVertexCount = 0;
		aMesh.mlIndexCount = 0;
		aMesh.mpOwner = NULL;
		if(mlLiveMeshCount != 0) --mlLiveMeshCount;
	}

	bool cVitaGxmContext::CreateForwardMesh(cVitaGxmForwardMesh& aMesh,
		const cVitaGxmForwardVertex* apVertices,
		unsigned int alVertexCount, const uint16_t* apIndices,
		unsigned int alIndexCount)
	{
		if(!mbInitialized)
			return ReportError("CreateForwardMesh before Init", -1);
		if(mbFrameActive)
			return ReportError("CreateForwardMesh during an active frame", -1);
		if(aMesh.NeedsRetirement())
			return ReportError("CreateForwardMesh on a live mesh", -1);
		if(apVertices == NULL || apIndices == NULL)
			return ReportError("CreateForwardMesh with null input", -1);

		uint32_t vertexByteSize = 0;
		uint32_t indexByteSize = 0;
		if(!VitaGxmTryForwardMeshUploadLayout(alVertexCount, alIndexCount,
			vertexByteSize, indexByteSize))
			return ReportError("CreateForwardMesh layout", -1);
		if(!VitaGxmStaticMeshIndicesInRange(apIndices, alIndexCount,
			alVertexCount))
			return ReportError("CreateForwardMesh index range", -1);
		if(mlLiveMeshCount == UINT32_MAX)
			return ReportError("CreateForwardMesh live mesh count", -1);

		cVitaGxmDeferredForwardMesh* pRetirementRecord =
			static_cast<cVitaGxmDeferredForwardMesh*>(
				malloc(sizeof(cVitaGxmDeferredForwardMesh)));
		if(pRetirementRecord == NULL)
			return ReportError("forward mesh retirement record allocation", -1);
		pRetirementRecord->mVertexUid = -1;
		pRetirementRecord->mIndexUid = -1;
		pRetirementRecord->mpVertices = NULL;
		pRetirementRecord->mpIndices = NULL;
		pRetirementRecord->mlVertexAllocationSize = 0;
		pRetirementRecord->mlIndexAllocationSize = 0;
		pRetirementRecord->mpNext = NULL;

		cMemoryBlock vertexBlock;
		cMemoryBlock indexBlock;
		ResetMemoryBlock(vertexBlock);
		ResetMemoryBlock(indexBlock);
		if(!AllocateMappedMemory("hpl2_gxm_forward_vertices",
			SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, vertexByteSize,
			SCE_GXM_MEMORY_ATTRIB_READ, vertexBlock))
		{
			free(pRetirementRecord);
			return ReportError("forward vertex allocation", mlLastErrorCode);
		}
		if(!AllocateMappedMemory("hpl2_gxm_forward_indices",
			SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, indexByteSize,
			SCE_GXM_MEMORY_ATTRIB_READ, indexBlock))
		{
			FreeMappedMemory(vertexBlock);
			free(pRetirementRecord);
			return ReportError("forward index allocation", mlLastErrorCode);
		}
		memcpy(vertexBlock.mpAddress, apVertices, vertexByteSize);
		memcpy(indexBlock.mpAddress, apIndices, indexByteSize);

		aMesh.mVertexUid = vertexBlock.mUid;
		aMesh.mIndexUid = indexBlock.mUid;
		aMesh.mpVertices = vertexBlock.mpAddress;
		aMesh.mpIndices = indexBlock.mpAddress;
		aMesh.mlVertexAllocationSize = vertexBlock.mlSize;
		aMesh.mlIndexAllocationSize = indexBlock.mlSize;
		aMesh.mlVertexCount = alVertexCount;
		aMesh.mlIndexCount = alIndexCount;
		aMesh.mpOwner = this;
		aMesh.mpRetirementRecord = pRetirementRecord;
		++mlLiveMeshCount;
		ResetMemoryBlock(vertexBlock);
		ResetMemoryBlock(indexBlock);
		return true;
	}

	bool cVitaGxmContext::UploadTransientForwardMesh(
		const cVitaGxmForwardVertex* apVertices,
		unsigned int alVertexCount, const uint16_t* apIndices,
		unsigned int alIndexCount,
		const cVitaGxmForwardVertex*& apUploadedVertices,
		const uint16_t*& apUploadedIndices)
	{
		apUploadedVertices = NULL;
		apUploadedIndices = NULL;
		if(!mbInitialized)
			return ReportError("UploadTransientForwardMesh before Init", -1);
		if(!mbFrameActive || !mbSceneActive)
			return ReportError(
				"UploadTransientForwardMesh outside an active scene", -1);
		if(apVertices == NULL || apIndices == NULL)
			return ReportError(
				"UploadTransientForwardMesh with null input", -1);

		uint32_t vertexByteSize = 0;
		uint32_t indexByteSize = 0;
		if(!VitaGxmTryForwardMeshUploadLayout(alVertexCount, alIndexCount,
			vertexByteSize, indexByteSize))
			return ReportError("UploadTransientForwardMesh layout", -1);
		if(!VitaGxmStaticMeshIndicesInRange(apIndices, alIndexCount,
			alVertexCount))
			return ReportError("UploadTransientForwardMesh index range", -1);

		cMemoryBlock& arena = mvDynamicVertices[mlBackBufferIndex];
		if(arena.mUid < 0 || arena.mpAddress == NULL || arena.mlSize == 0)
			return ReportError("UploadTransientForwardMesh arena", -1);
		unsigned int vertexOffset = 0;
		unsigned int afterVertices = 0;
		unsigned int indexOffset = 0;
		unsigned int afterIndices = 0;
		// Sixteen-byte vertex alignment covers every F32 attribute fetch; four
		// bytes conservatively aligns the U16 index stream.
		if(!VitaGxmTryArenaAllocation(
			mvDynamicVertexOffsets[mlBackBufferIndex], vertexByteSize,
			arena.mlSize, 16, vertexOffset, afterVertices) ||
			!VitaGxmTryArenaAllocation(afterVertices, indexByteSize,
				arena.mlSize, 4, indexOffset, afterIndices))
			return ReportError(
				"UploadTransientForwardMesh arena exhausted", -1);

		unsigned char* pArena =
			static_cast<unsigned char*>(arena.mpAddress);
		cVitaGxmForwardVertex* pVertices =
			reinterpret_cast<cVitaGxmForwardVertex*>(pArena + vertexOffset);
		uint16_t* pIndices =
			reinterpret_cast<uint16_t*>(pArena + indexOffset);
		memcpy(pVertices, apVertices, vertexByteSize);
		memcpy(pIndices, apIndices, indexByteSize);
		mvDynamicVertexOffsets[mlBackBufferIndex] = afterIndices;
		apUploadedVertices = pVertices;
		apUploadedIndices = pIndices;
		return true;
	}

	bool cVitaGxmContext::DestroyForwardMesh(cVitaGxmForwardMesh& aMesh)
	{
		if(!aMesh.NeedsRetirement()) return true;
		if(aMesh.mpOwner != this)
			return ReportError(
				"DestroyForwardMesh with the wrong GXM context", -1);
		if(mbFrameActive)
			return ReportError(
				"DestroyForwardMesh during an active frame", -1);

		if(!IsNativeContextAlive())
			return ReportError(
				"DestroyForwardMesh after native context teardown", -1);
		if(aMesh.mpRetirementRecord == NULL)
			return ReportError(
				"DestroyForwardMesh without a retirement record", -1);
		if(mlLiveMeshCount == 0 ||
			mlDeferredForwardMeshCount >= mlLiveMeshCount)
			return ReportError("DestroyForwardMesh live mesh count", -1);

		PrepareImmediateRetirement();
		cVitaGxmDeferredForwardMesh* pRecord = aMesh.mpRetirementRecord;
		pRecord->mVertexUid = aMesh.mVertexUid;
		pRecord->mIndexUid = aMesh.mIndexUid;
		pRecord->mpVertices = aMesh.mpVertices;
		pRecord->mpIndices = aMesh.mpIndices;
		pRecord->mlVertexAllocationSize = aMesh.mlVertexAllocationSize;
		pRecord->mlIndexAllocationSize = aMesh.mlIndexAllocationSize;
		pRecord->mpNext = NULL;
		const bool released = ReleaseDeferredForwardMesh(*pRecord);
		// Preserve the exact remaining state after a partial unmap/free failure so
		// the same engine object can retry without touching an already freed half.
		aMesh.mVertexUid = pRecord->mVertexUid;
		aMesh.mIndexUid = pRecord->mIndexUid;
		aMesh.mpVertices = pRecord->mpVertices;
		aMesh.mpIndices = pRecord->mpIndices;
		aMesh.mlVertexAllocationSize = pRecord->mlVertexAllocationSize;
		aMesh.mlIndexAllocationSize = pRecord->mlIndexAllocationSize;
		if(!released) return false;

		free(pRecord);
		ResetForwardMeshHandle(aMesh);
		--mlLiveMeshCount;
		return true;
	}

	bool cVitaGxmContext::RetireForwardMesh(cVitaGxmForwardMesh& aMesh)
	{
		if(!aMesh.NeedsRetirement()) return true;
		if(aMesh.mpOwner != this)
			return ReportError(
				"RetireForwardMesh with the wrong GXM context", -1);
		if(!mbFrameActive) return DestroyForwardMesh(aMesh);
		if(aMesh.mpRetirementRecord == NULL)
			return ReportError(
				"RetireForwardMesh without a retirement record", -1);
		if(mlLiveMeshCount == 0 ||
			mlDeferredForwardMeshCount >= mlLiveMeshCount ||
			mlDeferredForwardMeshCount == UINT32_MAX)
			return ReportError("RetireForwardMesh mesh count", -1);

		cVitaGxmDeferredForwardMesh* pRecord = aMesh.mpRetirementRecord;
		if(pRecord->mpNext != NULL)
			return ReportError("RetireForwardMesh queued record", -1);
		pRecord->mVertexUid = aMesh.mVertexUid;
		pRecord->mIndexUid = aMesh.mIndexUid;
		pRecord->mpVertices = aMesh.mpVertices;
		pRecord->mpIndices = aMesh.mpIndices;
		pRecord->mlVertexAllocationSize = aMesh.mlVertexAllocationSize;
		pRecord->mlIndexAllocationSize = aMesh.mlIndexAllocationSize;
		pRecord->mpNext = mpDeferredForwardMeshRetirements;
		mpDeferredForwardMeshRetirements = pRecord;
		++mlDeferredForwardMeshCount;
		ResetForwardMeshHandle(aMesh);
		return true;
	}

	bool cVitaGxmContext::DrawTexturedMesh(
		const cVitaGxmStaticMesh& aMesh,
		const cVitaGxmTexture2D& aTexture, const float* apWvpMatrix)
	{
		if(!mbFrameActive)
			return ReportError("DrawTexturedMesh outside a frame", -1);
		if(!aMesh.IsValid() || aMesh.mpOwner != this)
			return ReportError("DrawTexturedMesh with an invalid mesh", -1);
		if(!aTexture.IsValid() || aTexture.mpOwner != this)
			return ReportError("DrawTexturedMesh with an invalid texture", -1);
		if(apWvpMatrix == NULL)
			return ReportError("DrawTexturedMesh with a null matrix", -1);
		if(!DisableGuiClipRect()) return false;

		sceGxmSetCullMode(mpContext, SCE_GXM_CULL_NONE);
		sceGxmSetFrontDepthFunc(mpContext, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
		sceGxmSetBackDepthFunc(mpContext, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
		sceGxmSetFrontDepthWriteEnable(mpContext, SCE_GXM_DEPTH_WRITE_ENABLED);
		sceGxmSetBackDepthWriteEnable(mpContext, SCE_GXM_DEPTH_WRITE_ENABLED);
		sceGxmSetVertexProgram(mpContext, mpMeshVertexProgram);
		sceGxmSetFragmentProgram(mpContext, mpMeshFragmentProgram);
		void* pUniformBuffer = NULL;
		int result = sceGxmReserveVertexDefaultUniformBuffer(mpContext,
			&pUniformBuffer);
		if(result >= 0)
			result = sceGxmSetUniformDataF(pUniformBuffer, mpMeshWvpParameter,
				0, 16, apWvpMatrix);
		if(result >= 0)
			result = sceGxmSetFragmentTexture(mpContext, mlMeshSamplerIndex,
				&aTexture.mTexture);
		if(result >= 0)
			result = sceGxmSetVertexStream(mpContext, 0, aMesh.mpVertices);
		if(result >= 0)
			result = sceGxmDraw(mpContext, SCE_GXM_PRIMITIVE_TRIANGLES,
				SCE_GXM_INDEX_FORMAT_U16, aMesh.mpIndices, aMesh.mlIndexCount);
		if(result < 0) return ReportError("textured mesh draw", result);
		return true;
	}

	bool cVitaGxmContext::DrawGuiQuads(
		const cVitaGxmTexture2D& aTexture,
		const cVitaGxmGuiVertex* apVertices, unsigned int alQuadCount,
		eVitaGxmGuiBlendMode aBlendMode, const float* apWvpMatrix)
	{
		if(!mbFrameActive)
			return ReportError("DrawGuiQuads outside a frame", -1);
		if(!aTexture.IsValid() || aTexture.mpOwner != this)
			return ReportError("DrawGuiQuads with an invalid texture", -1);
		if(alQuadCount == 0) return true;
		if(apVertices == NULL)
			return ReportError("DrawGuiQuads with null vertices", -1);
		if(static_cast<unsigned int>(aBlendMode) >=
			static_cast<unsigned int>(eVitaGxmGuiBlend_Count))
			return ReportError("DrawGuiQuads with an invalid blend mode", -1);

		unsigned int vertexCount = 0;
		unsigned int indexCount = 0;
		unsigned int vertexByteSize = 0;
		if(!VitaGxmTryQuadBatchLayout(alQuadCount,
			sizeof(cVitaGxmGuiVertex), vertexCount, indexCount, vertexByteSize))
			return ReportError("DrawGuiQuads layout", -1);
		cVitaGxmGuiVertex* pVertices = static_cast<cVitaGxmGuiVertex*>(
			AllocateDynamicVertices(vertexByteSize, 4));
		if(pVertices == NULL) return false;
		memcpy(pVertices, apVertices, vertexByteSize);

		sceGxmSetCullMode(mpContext, SCE_GXM_CULL_NONE);
		sceGxmSetFrontDepthFunc(mpContext, SCE_GXM_DEPTH_FUNC_ALWAYS);
		sceGxmSetBackDepthFunc(mpContext, SCE_GXM_DEPTH_FUNC_ALWAYS);
		sceGxmSetFrontDepthWriteEnable(mpContext,
			SCE_GXM_DEPTH_WRITE_DISABLED);
		sceGxmSetBackDepthWriteEnable(mpContext,
			SCE_GXM_DEPTH_WRITE_DISABLED);
		sceGxmSetVertexProgram(mpContext, mpTextureVertexProgram);
		sceGxmSetFragmentProgram(mpContext,
			mvTextureFragmentPrograms[aBlendMode]);
		void* pUniformBuffer = NULL;
		int result = sceGxmReserveVertexDefaultUniformBuffer(mpContext,
			&pUniformBuffer);
		if(result < 0) return ReportError("texture uniform reservation", result);
		result = sceGxmSetUniformDataF(pUniformBuffer, mpTextureWvpParameter,
			0, 16, apWvpMatrix == NULL ? mfOrthoMatrix : apWvpMatrix);
		if(result < 0) return ReportError("texture matrix upload", result);
		result = sceGxmSetFragmentTexture(mpContext, mlTextureSamplerIndex,
			&aTexture.mTexture);
		if(result < 0) return ReportError("texture binding", result);
		result = sceGxmSetVertexStream(mpContext, 0, pVertices);
		if(result < 0) return ReportError("texture vertex stream binding", result);
		result = sceGxmDraw(mpContext, SCE_GXM_PRIMITIVE_TRIANGLES,
			SCE_GXM_INDEX_FORMAT_U16, mGuiQuadIndices.mpAddress, indexCount);
		if(result < 0) return ReportError("texture draw", result);
		return true;
	}

	bool cVitaGxmContext::DrawColorQuads(
		const cVitaGxmGuiVertex* apVertices, unsigned int alQuadCount,
		eVitaGxmGuiBlendMode aBlendMode, const float* apWvpMatrix)
	{
		if(!mbFrameActive)
			return ReportError("DrawColorQuads outside a frame", -1);
		if(alQuadCount == 0) return true;
		if(apVertices == NULL)
			return ReportError("DrawColorQuads with null vertices", -1);
		if(static_cast<unsigned int>(aBlendMode) >=
			static_cast<unsigned int>(eVitaGxmGuiBlend_Count))
			return ReportError("DrawColorQuads with an invalid blend mode", -1);

		unsigned int vertexCount = 0;
		unsigned int indexCount = 0;
		unsigned int ignoredSourceByteSize = 0;
		if(!VitaGxmTryQuadBatchLayout(alQuadCount,
			sizeof(cVitaGxmGuiVertex), vertexCount, indexCount,
			ignoredSourceByteSize))
			return ReportError("DrawColorQuads layout", -1);
		(void)ignoredSourceByteSize;
		if(vertexCount > UINT32_MAX / sizeof(cColorVertex))
			return ReportError("DrawColorQuads byte size", -1);
		const unsigned int vertexByteSize =
			vertexCount * sizeof(cColorVertex);
		cColorVertex* pVertices = static_cast<cColorVertex*>(
			AllocateDynamicVertices(vertexByteSize, 4));
		if(pVertices == NULL) return false;
		for(unsigned int i = 0; i < vertexCount; ++i)
		{
			pVertices[i].x = apVertices[i].x;
			pVertices[i].y = apVertices[i].y;
			pVertices[i].r = apVertices[i].r;
			pVertices[i].g = apVertices[i].g;
			pVertices[i].b = apVertices[i].b;
			pVertices[i].a = apVertices[i].a;
		}

		sceGxmSetCullMode(mpContext, SCE_GXM_CULL_NONE);
		sceGxmSetFrontDepthFunc(mpContext, SCE_GXM_DEPTH_FUNC_ALWAYS);
		sceGxmSetBackDepthFunc(mpContext, SCE_GXM_DEPTH_FUNC_ALWAYS);
		sceGxmSetFrontDepthWriteEnable(mpContext,
			SCE_GXM_DEPTH_WRITE_DISABLED);
		sceGxmSetBackDepthWriteEnable(mpContext,
			SCE_GXM_DEPTH_WRITE_DISABLED);
		sceGxmSetVertexProgram(mpContext, mpColorVertexProgram);
		sceGxmSetFragmentProgram(mpContext,
			mvColorFragmentPrograms[aBlendMode]);
		void* pUniformBuffer = NULL;
		int result = sceGxmReserveVertexDefaultUniformBuffer(mpContext,
			&pUniformBuffer);
		if(result < 0) return ReportError("color uniform reservation", result);
		result = sceGxmSetUniformDataF(pUniformBuffer, mpColorWvpParameter,
			0, 16, apWvpMatrix == NULL ? mfOrthoMatrix : apWvpMatrix);
		if(result < 0) return ReportError("color matrix upload", result);
		result = sceGxmSetVertexStream(mpContext, 0, pVertices);
		if(result < 0) return ReportError("color vertex stream binding", result);
		result = sceGxmDraw(mpContext, SCE_GXM_PRIMITIVE_TRIANGLES,
			SCE_GXM_INDEX_FORMAT_U16, mGuiQuadIndices.mpAddress, indexCount);
		if(result < 0) return ReportError("color draw", result);
		return true;
	}

	bool cVitaGxmContext::DrawTexturedQuad(
		const cVitaGxmTexture2D& aTexture, float afX, float afY,
		float afWidth, float afHeight, float afU0, float afV0,
		float afU1, float afV1, unsigned char alRed,
		unsigned char alGreen, unsigned char alBlue, unsigned char alAlpha,
		eVitaGxmGuiBlendMode aBlendMode)
	{
		if(afWidth == 0.0f || afHeight == 0.0f) return true;

		cVitaGxmGuiVertex vertices[4];
		const float right = afX + afWidth;
		const float bottom = afY + afHeight;
		vertices[0].x = afX;  vertices[0].y = afY;
		vertices[0].u = afU0; vertices[0].v = afV0;
		vertices[1].x = right; vertices[1].y = afY;
		vertices[1].u = afU1; vertices[1].v = afV0;
		vertices[2].x = right; vertices[2].y = bottom;
		vertices[2].u = afU1; vertices[2].v = afV1;
		vertices[3].x = afX;  vertices[3].y = bottom;
		vertices[3].u = afU0; vertices[3].v = afV1;
		for(unsigned int i = 0; i < 4; ++i)
		{
			vertices[i].r = alRed;
			vertices[i].g = alGreen;
			vertices[i].b = alBlue;
			vertices[i].a = alAlpha;
		}
		return DrawGuiQuads(aTexture, vertices, 1, aBlendMode, NULL);
	}

	bool cVitaGxmContext::SetGuiClipRect(
		const cVitaGxmClipRect& aRequestedRect,
		const cVitaGxmClipRect& aCoordinateBounds,
		const float* apWvpMatrix)
	{
		if(!mbFrameActive || !mbSceneActive ||
			mlActiveSceneWidth == 0 || mlActiveSceneHeight == 0)
			return ReportError("SetGuiClipRect outside a scene", -1);
		cVitaGxmClipRect intersection;
		const eVitaGxmClipIntersection clipResult =
			VitaGxmIntersectClipRect(aRequestedRect, aCoordinateBounds,
				intersection);
		if(clipResult == eVitaGxmClipIntersection_Invalid)
			return ReportError("SetGuiClipRect invalid rectangle", -1);

		cColorVertex* pVertices = NULL;
		if(clipResult == eVitaGxmClipIntersection_Visible)
		{
			pVertices = static_cast<cColorVertex*>(AllocateDynamicVertices(
				4 * sizeof(cColorVertex), 4));
			if(pVertices == NULL) return false;
			const float right = intersection.mfX + intersection.mfWidth;
			const float bottom = intersection.mfY + intersection.mfHeight;
			pVertices[0].x = intersection.mfX;
			pVertices[0].y = intersection.mfY;
			pVertices[1].x = right;
			pVertices[1].y = intersection.mfY;
			pVertices[2].x = right;
			pVertices[2].y = bottom;
			pVertices[3].x = intersection.mfX;
			pVertices[3].y = bottom;
			for(unsigned int i = 0; i < 4; ++i)
			{
				pVertices[i].r = 0;
				pVertices[i].g = 0;
				pVertices[i].b = 0;
				pVertices[i].a = 0;
			}
		}

		// Region clip works on 32x32 tiles. Keep it disabled and use the S8
		// attachment so fractional/projected GUI edges remain pixel-exact.
		sceGxmSetRegionClip(mpContext, SCE_GXM_REGION_CLIP_NONE,
			0, 0, mlActiveSceneWidth - 1u, mlActiveSceneHeight - 1u);
		sceGxmSetTwoSidedEnable(mpContext, SCE_GXM_TWO_SIDED_ENABLED);
		sceGxmSetCullMode(mpContext, SCE_GXM_CULL_NONE);
		sceGxmSetFrontDepthFunc(mpContext, SCE_GXM_DEPTH_FUNC_ALWAYS);
		sceGxmSetBackDepthFunc(mpContext, SCE_GXM_DEPTH_FUNC_ALWAYS);
		sceGxmSetFrontDepthWriteEnable(mpContext,
			SCE_GXM_DEPTH_WRITE_DISABLED);
		sceGxmSetBackDepthWriteEnable(mpContext,
			SCE_GXM_DEPTH_WRITE_DISABLED);
		sceGxmSetFrontStencilRef(mpContext, 1);
		sceGxmSetBackStencilRef(mpContext, 1);
		sceGxmSetFrontStencilFunc(mpContext, SCE_GXM_STENCIL_FUNC_NEVER,
			SCE_GXM_STENCIL_OP_ZERO, SCE_GXM_STENCIL_OP_ZERO,
			SCE_GXM_STENCIL_OP_ZERO, 0xFF, 0xFF);
		sceGxmSetBackStencilFunc(mpContext, SCE_GXM_STENCIL_FUNC_NEVER,
			SCE_GXM_STENCIL_OP_ZERO, SCE_GXM_STENCIL_OP_ZERO,
			SCE_GXM_STENCIL_OP_ZERO, 0xFF, 0xFF);

		// A fullscreen clip-space triangle removes stale stencil values from any
		// earlier clip without depending on the caller's projection.
		sceGxmSetVertexProgram(mpContext, mpClearVertexProgram);
		sceGxmSetFragmentProgram(mpContext, mpDepthClearFragmentProgram);
		void* pUniformBuffer = NULL;
		int result = sceGxmReserveFragmentDefaultUniformBuffer(mpContext,
			&pUniformBuffer);
		const float transparent[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		if(result >= 0)
			result = sceGxmSetUniformDataF(pUniformBuffer,
				mpClearColorParameter, 0, 4, transparent);
		if(result >= 0)
			result = sceGxmSetVertexStream(mpContext, 0,
				mClearVertices.mpAddress);
		if(result >= 0)
			result = sceGxmDraw(mpContext, SCE_GXM_PRIMITIVE_TRIANGLES,
				SCE_GXM_INDEX_FORMAT_U16, mClearIndices.mpAddress, 3);
		if(result < 0)
		{
			DisableGuiClipRect();
			return ReportError("stencil clear draw", result);
		}

		if(clipResult == eVitaGxmClipIntersection_Visible)
		{
			sceGxmSetFrontStencilFunc(mpContext, SCE_GXM_STENCIL_FUNC_NEVER,
				SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE,
				SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
			sceGxmSetBackStencilFunc(mpContext, SCE_GXM_STENCIL_FUNC_NEVER,
				SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE,
				SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
			sceGxmSetVertexProgram(mpContext, mpColorVertexProgram);
			sceGxmSetFragmentProgram(mpContext,
				mpStencilMaskFragmentProgram);
			pUniformBuffer = NULL;
			result = sceGxmReserveVertexDefaultUniformBuffer(mpContext,
				&pUniformBuffer);
			if(result >= 0)
				result = sceGxmSetUniformDataF(pUniformBuffer,
					mpColorWvpParameter, 0, 16,
					apWvpMatrix == NULL ? mfOrthoMatrix : apWvpMatrix);
			if(result >= 0)
				result = sceGxmSetVertexStream(mpContext, 0, pVertices);
			if(result >= 0)
				result = sceGxmDraw(mpContext, SCE_GXM_PRIMITIVE_TRIANGLES,
					SCE_GXM_INDEX_FORMAT_U16, mGuiQuadIndices.mpAddress, 6);
			if(result < 0)
			{
				DisableGuiClipRect();
				return ReportError("stencil clip draw", result);
			}
		}

		sceGxmSetFrontStencilFunc(mpContext, SCE_GXM_STENCIL_FUNC_EQUAL,
			SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
			SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
		sceGxmSetBackStencilFunc(mpContext, SCE_GXM_STENCIL_FUNC_EQUAL,
			SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
			SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
		return true;
	}

	bool cVitaGxmContext::DisableGuiClipRect()
	{
		if(!mbFrameActive || !mbSceneActive ||
			mlActiveSceneWidth == 0 || mlActiveSceneHeight == 0)
			return ReportError("DisableGuiClipRect outside a scene", -1);
		sceGxmSetRegionClip(mpContext, SCE_GXM_REGION_CLIP_NONE,
			0, 0, mlActiveSceneWidth - 1u, mlActiveSceneHeight - 1u);
		sceGxmSetFrontStencilFunc(mpContext, SCE_GXM_STENCIL_FUNC_ALWAYS,
			SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
			SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
		sceGxmSetBackStencilFunc(mpContext, SCE_GXM_STENCIL_FUNC_ALWAYS,
			SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
			SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
		return true;
	}

	bool cVitaGxmContext::EndFrame()
	{
		if(!mbFrameActive) return ReportError("EndFrame without BeginFrame", -1);
		if(!ActiveSceneStateIsConsistent())
		{
			AbandonLogicalFrame();
			return ReportError("EndFrame active scene invariant", -1);
		}
		if(!mbActiveSceneIsDisplay && !SwitchToDisplayScene())
		{
			// Never queue an offscreen surface as a display buffer. Close a scene
			// that could not be restored, then abandon this logical frame.
			AbandonLogicalFrame();
			return false;
		}
		if(!mbSceneActive || !mbActiveSceneIsDisplay)
		{
			AbandonLogicalFrame();
			return ReportError("EndFrame display restore invariant", -1);
		}
		SceGxmNotification& vertexNotification =
			mvDynamicVertexNotifications[mlBackBufferIndex];
		if(vertexNotification.address == NULL ||
			mvDynamicVertexNotificationPending[mlBackBufferIndex])
		{
			AbandonLogicalFrame();
			return ReportError("EndFrame transient arena notification", -1);
		}
		const unsigned int completedSceneCount = mlSceneCount;
		const unsigned int completedDisplaySceneCount = mlDisplaySceneCount;
		const unsigned int completedOffscreenSceneCount = mlOffscreenSceneCount;
		int result = EndNativeScene(&vertexNotification);
		if(result < 0)
		{
			AbandonLogicalFrame();
			return ReportError("sceGxmEndScene", result);
		}
		mvDynamicVertexNotificationPending[mlBackBufferIndex] = true;
		ResetLogicalFrameTracking();
		mlLastSceneCount = completedSceneCount;
		mlLastDisplaySceneCount = completedDisplaySceneCount;
		mlLastOffscreenSceneCount = completedOffscreenSceneCount;

		mDisplayCallbackData.mpAddress =
			mvDisplayBuffers[mlBackBufferIndex].mpAddress;
		mDisplayCallbackData.mbWaitVblank = mbVsync ? 1 : 0;
		const SceUInt64 queueStart = sceKernelGetSystemTimeWide();
		result = sceGxmDisplayQueueAddEntry(
			mvDisplaySync[mlFrontBufferIndex],
			mvDisplaySync[mlBackBufferIndex], &mDisplayCallbackData);
		const SceUInt64 queueWaited = sceKernelGetSystemTimeWide() - queueStart;
		mlLastDisplayQueueWaitUs = queueWaited > UINT32_MAX ? UINT32_MAX :
			static_cast<unsigned int>(queueWaited);
		if(result < 0)
			return ReportError("sceGxmDisplayQueueAddEntry", result);
		mbDisplayPresented = true;
		mlFrontBufferIndex = mlBackBufferIndex;
		mlBackBufferIndex = (mlBackBufferIndex + 1) % kDisplayBufferCount;
		return true;
	}

	void cVitaGxmContext::WaitIdle()
	{
		if(mbSceneActive && mpContext != NULL)
		{
			const int result = EndNativeScene();
			if(result < 0)
			{
				mlLastErrorCode = result;
				snprintf(msLastError, sizeof(msLastError),
					"sceGxmEndScene during WaitIdle failed (0x%08X)",
					static_cast<unsigned int>(result));
			}
		}
		ResetActiveSceneTracking();
		ResetLogicalFrameTracking();
		if(mpContext != NULL) sceGxmFinish(mpContext);
		mRetirementBatchPolicy.MarkIdle();
		if(mbLibraryInitialized)
		{
			const int result = sceGxmDisplayQueueFinish();
			if(result < 0 && mlLastErrorCode == 0)
			{
				mlLastErrorCode = result;
				snprintf(msLastError, sizeof(msLastError),
					"sceGxmDisplayQueueFinish failed (0x%08X)",
					static_cast<unsigned int>(result));
			}
		}
		if(mpDeferredTextureRetirements != NULL)
			(void)RetryDeferredTextureRetirements();
		if(mpDeferredForwardMeshRetirements != NULL)
			(void)RetryDeferredForwardMeshRetirements();
	}

	bool cVitaGxmContext::BeginRetirementBatch()
	{
		if(!mbInitialized || !IsNativeContextAlive())
			return ReportError("retirement batch before Init", -1);
		if(mbFrameActive || mbSceneActive)
			return ReportError(
				"retirement batch during an active frame", -1);

		bool needsInitialIdle = false;
		if(!mRetirementBatchPolicy.BeginScope(needsInitialIdle))
			return ReportError("retirement batch nesting overflow", -1);
		if(!needsInitialIdle) return true;

		// This matches the immediate retirement contract without waiting for the
		// display queue: map-owned sampled textures and meshes only need all
		// submitted uses on this context to complete. Deferred records are then
		// reclaimable before the destination map reaches its memory high-water mark.
		if(mpContext != NULL) sceGxmFinish(mpContext);
		mRetirementBatchPolicy.MarkIdle();
		if(mpDeferredTextureRetirements != NULL)
			(void)RetryDeferredTextureRetirements();
		if(mpDeferredForwardMeshRetirements != NULL)
			(void)RetryDeferredForwardMeshRetirements();
		return true;
	}

	bool cVitaGxmContext::EndRetirementBatch()
	{
		if(!mRetirementBatchPolicy.EndScope())
			return ReportError("retirement batch scope underflow", -1);
		return true;
	}

	//-----------------------------------------------------------------------

	void cVitaGxmContext::Shutdown()
	{
		mbInitialized = false;
		if(mbSceneActive && mpContext != NULL) (void)EndNativeScene();
		ResetActiveSceneTracking();
		ResetLogicalFrameTracking();
		if(mpContext != NULL) sceGxmFinish(mpContext);
		if(mbLibraryInitialized)
		{
			const int result = sceGxmDisplayQueueFinish();
			if(result < 0)
			{
				// Pending callbacks may still reference every swapchain object.
				// Retaining them until a later teardown attempt (or process exit)
				// is safer than releasing memory still owned by the display queue.
				if(mlLastErrorCode == 0)
				{
					mlLastErrorCode = result;
					snprintf(msLastError, sizeof(msLastError),
						"sceGxmDisplayQueueFinish during Shutdown failed "
						"(0x%08X)", static_cast<unsigned int>(result));
				}
				return;
			}
		}
		if(mpDeferredTextureRetirements != NULL)
			(void)RetryDeferredTextureRetirements();
		if(mpDeferredForwardMeshRetirements != NULL)
			(void)RetryDeferredForwardMeshRetirements();
		if(mbDisplayPresented)
		{
			// The display hardware can keep scanning out the last queued address
			// after the GXM queue itself is empty. Detach it before releasing the
			// underlying CDRAM allocation.
			int result = sceDisplaySetFrameBuf(NULL,
				SCE_DISPLAY_SETBUF_NEXTFRAME);
			if(result >= 0) result = sceDisplayWaitVblankStart();
			if(result < 0)
			{
				if(mlLastErrorCode == 0)
				{
					mlLastErrorCode = result;
					snprintf(msLastError, sizeof(msLastError),
						"display detach during Shutdown failed (0x%08X)",
						static_cast<unsigned int>(result));
				}
				return;
			}
			mbDisplayPresented = false;
		}
		if(mlLiveTextureCount != 0 || mlDeferredTextureCount != 0 ||
			mpDeferredTextureRetirements != NULL || mlLiveMeshCount != 0 ||
			mlDeferredForwardMeshCount != 0 ||
			mpDeferredForwardMeshRetirements != NULL ||
			mlLiveFrameBufferCount != 0 || mlLiveDepthStencilCount != 0)
		{
			// External resource handles must be invalidated before the GXM library
			// and its mappings disappear. Keep the context alive so the owner can
			// destroy them and retry Shutdown safely.
			if(mlLastErrorCode == 0)
			{
				mlLastErrorCode = -1;
				snprintf(msLastError, sizeof(msLastError),
					"Shutdown deferred: %u texture(s), %u mesh(es), %u "
					"framebuffer(s), %u depth/stencil buffer(s)",
					mlLiveTextureCount, mlLiveMeshCount,
					mlLiveFrameBufferCount, mlLiveDepthStencilCount);
			}
			return;
		}
		if(!ReleaseTextureArenaPages()) return;

		if(mpShaderPatcher != NULL)
		{
			if(mpMeshFragmentProgram != NULL)
				sceGxmShaderPatcherReleaseFragmentProgram(mpShaderPatcher,
					mpMeshFragmentProgram);
			if(mpMeshVertexProgram != NULL)
				sceGxmShaderPatcherReleaseVertexProgram(mpShaderPatcher,
					mpMeshVertexProgram);
			for(int mode = 0; mode < eVitaGxmGuiBlend_Count; ++mode)
			{
				if(mvTextureFragmentPrograms[mode] != NULL)
					sceGxmShaderPatcherReleaseFragmentProgram(mpShaderPatcher,
						mvTextureFragmentPrograms[mode]);
				mvTextureFragmentPrograms[mode] = NULL;
			}
			if(mpTextureVertexProgram != NULL)
				sceGxmShaderPatcherReleaseVertexProgram(mpShaderPatcher,
					mpTextureVertexProgram);
			for(int mode = 0; mode < eVitaGxmGuiBlend_Count; ++mode)
			{
				if(mvColorFragmentPrograms[mode] != NULL)
					sceGxmShaderPatcherReleaseFragmentProgram(mpShaderPatcher,
						mvColorFragmentPrograms[mode]);
				mvColorFragmentPrograms[mode] = NULL;
			}
			if(mpStencilMaskFragmentProgram != NULL)
				sceGxmShaderPatcherReleaseFragmentProgram(mpShaderPatcher,
					mpStencilMaskFragmentProgram);
			if(mpColorVertexProgram != NULL)
				sceGxmShaderPatcherReleaseVertexProgram(mpShaderPatcher,
					mpColorVertexProgram);
			if(mpClearFragmentProgram != NULL)
				sceGxmShaderPatcherReleaseFragmentProgram(mpShaderPatcher,
					mpClearFragmentProgram);
			if(mpDepthClearFragmentProgram != NULL)
				sceGxmShaderPatcherReleaseFragmentProgram(mpShaderPatcher,
					mpDepthClearFragmentProgram);
			if(mpClearVertexProgram != NULL)
				sceGxmShaderPatcherReleaseVertexProgram(mpShaderPatcher,
					mpClearVertexProgram);
			mpTextureVertexProgram = NULL;
			mpStencilMaskFragmentProgram = NULL;
			mpMeshFragmentProgram = NULL;
			mpMeshVertexProgram = NULL;
			mpColorVertexProgram = NULL;
			mpClearFragmentProgram = NULL;
			mpDepthClearFragmentProgram = NULL;
			mpClearVertexProgram = NULL;
			if(mbTextureFragmentRegistered)
				sceGxmShaderPatcherUnregisterProgram(mpShaderPatcher,
					mTextureFragmentProgramId);
			if(mbTextureVertexRegistered)
				sceGxmShaderPatcherUnregisterProgram(mpShaderPatcher,
					mTextureVertexProgramId);
			if(mbMeshFragmentRegistered)
				sceGxmShaderPatcherUnregisterProgram(mpShaderPatcher,
					mMeshFragmentProgramId);
			if(mbMeshVertexRegistered)
				sceGxmShaderPatcherUnregisterProgram(mpShaderPatcher,
					mMeshVertexProgramId);
			if(mbColorFragmentRegistered)
				sceGxmShaderPatcherUnregisterProgram(mpShaderPatcher,
					mColorFragmentProgramId);
			if(mbColorVertexRegistered)
				sceGxmShaderPatcherUnregisterProgram(mpShaderPatcher,
					mColorVertexProgramId);
			if(mbClearFragmentRegistered)
				sceGxmShaderPatcherUnregisterProgram(mpShaderPatcher,
					mClearFragmentProgramId);
			if(mbClearVertexRegistered)
				sceGxmShaderPatcherUnregisterProgram(mpShaderPatcher,
					mClearVertexProgramId);
			mbTextureFragmentRegistered = false;
			mbTextureVertexRegistered = false;
			mbMeshFragmentRegistered = false;
			mbMeshVertexRegistered = false;
			mbColorFragmentRegistered = false;
			mbColorVertexRegistered = false;
			mbClearFragmentRegistered = false;
			mbClearVertexRegistered = false;
			mTextureFragmentProgramId = NULL;
			mTextureVertexProgramId = NULL;
			mMeshFragmentProgramId = NULL;
			mMeshVertexProgramId = NULL;
			mColorFragmentProgramId = NULL;
			mColorVertexProgramId = NULL;
			mClearFragmentProgramId = NULL;
			mClearVertexProgramId = NULL;
			sceGxmShaderPatcherDestroy(mpShaderPatcher);
			mpShaderPatcher = NULL;
		}
		mpClearColorParameter = NULL;
		mpColorWvpParameter = NULL;
		mpTextureWvpParameter = NULL;
		mlTextureSamplerIndex = 0;
		mpMeshWvpParameter = NULL;
		mlMeshSamplerIndex = 0;
		for(unsigned int i = 0; i < kDisplayBufferCount; ++i)
		{
			FreeMappedMemory(mvDynamicVertices[i]);
			mvDynamicVertexOffsets[i] = 0;
		}
		FreeMappedMemory(mGuiQuadIndices);
		FreeMappedMemory(mClearIndices);
		FreeMappedMemory(mClearVertices);
		FreeFragmentUsse(mPatcherFragmentUsse);
		FreeVertexUsse(mPatcherVertexUsse);
		FreeMappedMemory(mPatcherBuffer);

		for(unsigned int i = 0; i < kDisplayBufferCount; ++i)
		{
			if(mvDisplaySync[i] != NULL)
			{
				sceGxmSyncObjectDestroy(mvDisplaySync[i]);
				mvDisplaySync[i] = NULL;
			}
			FreeMappedMemory(mvDisplayBuffers[i]);
		}
		FreeMappedMemory(mStencilBuffer);
		FreeMappedMemory(mDepthBuffer);
		if(mpRenderTarget != NULL)
		{
			sceGxmDestroyRenderTarget(mpRenderTarget);
			mpRenderTarget = NULL;
		}
		if(mpContext != NULL)
		{
			sceGxmDestroyContext(mpContext);
			mpContext = NULL;
		}
		// The visibility mapping is retained until its owning context is gone.
		// Shutdown's finish above guarantees no fragment lane can still write it.
		FreeMappedMemory(mVisibilityBuffer);
		if(mpContextHostMemory != NULL)
		{
			free(mpContextHostMemory);
			mpContextHostMemory = NULL;
		}
		FreeFragmentUsse(mFragmentUsseRingBuffer);
		FreeMappedMemory(mFragmentRingBuffer);
		FreeMappedMemory(mVertexRingBuffer);
		FreeMappedMemory(mVdmRingBuffer);
		if(mbLibraryInitialized)
		{
			sceGxmTerminate();
			mbLibraryInitialized = false;
		}
		for(unsigned int i = 0; i < kDisplayBufferCount; ++i)
		{
			mvDynamicVertexNotifications[i].address = NULL;
			mvDynamicVertexNotifications[i].value = 0;
			mvDynamicVertexNotificationPending[i] = false;
		}
		mVisibilityNotification.address = NULL;
		mVisibilityNotification.value = 0;
		mVisibilityBatchPolicy.Reset();
		mlFrontBufferIndex = 0;
		mlBackBufferIndex = 0;
		mlLiveTextureCount = 0;
		mlDeferredTextureCount = 0;
		mpDeferredTextureRetirements = NULL;
		mpTextureArenaPages = NULL;
		mlLiveMeshCount = 0;
		mlDeferredForwardMeshCount = 0;
		mpDeferredForwardMeshRetirements = NULL;
		mlLiveFrameBufferCount = 0;
		mlLiveDepthStencilCount = 0;
		memset(mfOrthoMatrix, 0, sizeof(mfOrthoMatrix));
		memset(mvDisplaySurfaces, 0, sizeof(mvDisplaySurfaces));
		memset(&mDepthSurface, 0, sizeof(mDepthSurface));
		memset(&mDisplayCallbackData, 0, sizeof(mDisplayCallbackData));
	}
}

#endif // HPL2_VITA
