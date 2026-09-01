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

#include "impl/DepthStencilBufferVitaGxm.h"

#if defined(HPL2_VITA)

#include "impl/VitaGxmContext.h"
#include "impl/VitaGxmResourcePolicy.h"
#include "system/LowLevelSystem.h"

#include <psp2/kernel/sysmem.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <type_traits>

namespace hpl {
	static_assert(!std::is_abstract<cDepthStencilBufferVitaGxm>::value,
		"cDepthStencilBufferVitaGxm must implement the complete attachment API");

	namespace {
		unsigned int AlignUp(unsigned int alValue,
			unsigned int alAlignment)
		{
			return (alValue + alAlignment - 1u) & ~(alAlignment - 1u);
		}
	}

	//-----------------------------------------------------------------------

	cDepthStencilBufferVitaGxm::cDepthStencilBufferVitaGxm(
		const cVector2l& avSize, int alDepthBits, int alStencilBits,
		cVitaGxmContext* apContext,
		eVitaGxmMemoryDomain aRequestedMemoryDomain)
		: iDepthStencilBuffer(avSize, alDepthBits, alStencilBits),
		  mpContext(apContext),
		  mFormat(SCE_GXM_DEPTH_STENCIL_FORMAT_D16),
		  mlStrideInSamples(0), mbRegisteredWithContext(false),
		  mRequestedMemoryDomain(aRequestedMemoryDomain),
		  mActualMemoryDomain(eVitaGxmMemoryDomain_MainArena),
		  mbMemoryDomainFallback(false),
		  mlLastErrorCode(0)
	{
		memset(&mSurface, 0, sizeof(mSurface));
		msLastError[0] = '\0';
		(void)Initialize();
	}

	cDepthStencilBufferVitaGxm::~cDepthStencilBufferVitaGxm()
	{
		(void)ReleaseNativeResources();
	}

	//-----------------------------------------------------------------------

	bool cDepthStencilBufferVitaGxm::IsValid() const
	{
		if(mpContext == NULL || !mpContext->IsInitialized() ||
			mlStrideInSamples == 0 || !mDepthMemory.mbMapped ||
			mDepthMemory.mUid < 0 || mDepthMemory.mpAddress == NULL)
			return false;
		if(mFormat == SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24)
			return mStencilMemory.mbMapped && mStencilMemory.mUid >= 0 &&
				mStencilMemory.mpAddress != NULL;
		return mFormat == SCE_GXM_DEPTH_STENCIL_FORMAT_D16;
	}

	const SceGxmDepthStencilSurface*
	cDepthStencilBufferVitaGxm::GetNativeSurface() const
	{
		return IsValid() ? &mSurface : NULL;
	}

	//-----------------------------------------------------------------------

	bool cDepthStencilBufferVitaGxm::Initialize()
	{
		if(mpContext == NULL || !mpContext->IsInitialized())
			return Fail("initialization without an active GXM owner", -1);
		if(mpContext->IsFrameActive())
			return Fail("initialization during an active GXM scene", -1);
		if(!VitaGxmMemoryDomainIsValid(mRequestedMemoryDomain))
			return Fail("invalid depth/stencil memory domain", -1);
		if(mvSize.x <= 0 || mvSize.y <= 0 ||
			static_cast<unsigned int>(mvSize.x) >
				kVitaGxmMaximumLinearTextureDimension ||
			static_cast<unsigned int>(mvSize.y) >
				kVitaGxmMaximumLinearTextureDimension)
			return Fail("unsupported depth/stencil dimensions", -1);

		if(mlDepthBits == 16 && mlStencilBits == 0)
			mFormat = SCE_GXM_DEPTH_STENCIL_FORMAT_D16;
		else if(mlDepthBits == 24 && mlStencilBits == 8)
			mFormat = SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24;
		else
			return Fail("unsupported depth/stencil bit layout", -1);

		const unsigned int alignedWidth = AlignUp(
			static_cast<unsigned int>(mvSize.x), SCE_GXM_TILE_SIZEX);
		const unsigned int alignedHeight = AlignUp(
			static_cast<unsigned int>(mvSize.y), SCE_GXM_TILE_SIZEY);
		if(alignedHeight != 0 && alignedWidth > UINT32_MAX / alignedHeight)
			return Fail("depth/stencil sample-count overflow", -1);
		const unsigned int sampleCount = alignedWidth * alignedHeight;
		// GXM's established S8D24 allocation contract reserves four bytes per
		// sample for each plane. Keeping the same conservative footprint for D16
		// avoids relying on an undocumented smaller driver allocation contract.
		if(sampleCount > UINT32_MAX / 4u)
			return Fail("depth/stencil allocation-size overflow", -1);
		const unsigned int planeByteSize = sampleCount * 4u;
		if(!mpContext->RegisterDepthStencilResource())
			return Fail("native depth/stencil registration",
				mpContext->GetLastErrorCode());
		mbRegisteredWithContext = true;
		mlStrideInSamples = alignedWidth;

		int cdramFailure = 0;
		if(mRequestedMemoryDomain ==
			eVitaGxmMemoryDomain_DedicatedCdram)
		{
			if(mFormat == SCE_GXM_DEPTH_STENCIL_FORMAT_D16 && mlStencilBits == 0 &&
				TryAllocateMappedMemory("hpl2_gxm_scene_depth_cdram",
					planeByteSize, eVitaGxmMemoryDomain_DedicatedCdram,
					mDepthMemory, cdramFailure))
				mActualMemoryDomain = eVitaGxmMemoryDomain_DedicatedCdram;
			else
			{
				mbMemoryDomainFallback = true;
				if(cdramFailure == 0) cdramFailure = -1;
				if(mDepthMemory.mUid >= 0 ||
					mDepthMemory.mpAddress != NULL || mDepthMemory.mbMapped)
				{
					(void)Fail("CDRAM allocation cleanup", cdramFailure);
					(void)ReleaseNativeResources();
					return false;
				}
			}
		}
		int mainMemoryFailure = 0;
		if(mDepthMemory.mUid < 0 &&
			!TryAllocateMappedMemory("hpl2_gxm_offscreen_depth", planeByteSize,
				eVitaGxmMemoryDomain_MainArena, mDepthMemory,
				mainMemoryFailure))
		{
			(void)Fail("depth mapped-memory allocation", mainMemoryFailure);
			(void)ReleaseNativeResources();
			return false;
		}
		if(mRequestedMemoryDomain ==
			eVitaGxmMemoryDomain_DedicatedCdram)
			Log("[vita-gxm-cdram] depth requested=%s actual=%s fallback=%u "
				"bytes=%u allocation=%u reason=0x%08X\n",
				VitaGxmMemoryDomainName(mRequestedMemoryDomain),
				VitaGxmMemoryDomainName(mActualMemoryDomain),
				mbMemoryDomainFallback ? 1u : 0u, planeByteSize,
				mDepthMemory.mlAllocationSize,
				static_cast<unsigned int>(mbMemoryDomainFallback
					? cdramFailure : 0));
		memset(mDepthMemory.mpAddress, 0xFF,
			mDepthMemory.mlAllocationSize);

		void* pStencilData = NULL;
		if(mFormat == SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24)
		{
			int stencilFailure = 0;
			if(!TryAllocateMappedMemory("hpl2_gxm_offscreen_stencil",
				planeByteSize, eVitaGxmMemoryDomain_MainArena,
				mStencilMemory, stencilFailure))
			{
				(void)Fail("stencil mapped-memory allocation", stencilFailure);
				(void)ReleaseNativeResources();
				return false;
			}
			memset(mStencilMemory.mpAddress, 0,
				mStencilMemory.mlAllocationSize);
			pStencilData = mStencilMemory.mpAddress;
		}

		const int result = sceGxmDepthStencilSurfaceInit(&mSurface, mFormat,
			SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, mlStrideInSamples,
			mDepthMemory.mpAddress, pStencilData);
		if(result < 0)
		{
			(void)Fail("sceGxmDepthStencilSurfaceInit", result);
			(void)ReleaseNativeResources();
			return false;
		}

		sceGxmDepthStencilSurfaceSetBackgroundDepth(&mSurface, 1.0f);
		sceGxmDepthStencilSurfaceSetBackgroundStencil(&mSurface, 0);
		sceGxmDepthStencilSurfaceSetForceLoadMode(&mSurface,
			SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
		sceGxmDepthStencilSurfaceSetForceStoreMode(&mSurface,
			SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
		mlLastErrorCode = 0;
		msLastError[0] = '\0';
		return true;
	}

	bool cDepthStencilBufferVitaGxm::TryAllocateMappedMemory(
		const char* apName, unsigned int alByteSize,
		eVitaGxmMemoryDomain aMemoryDomain, cMappedMemory& aMemory,
		int& alFailureCode)
	{
		alFailureCode = 0;
		const unsigned int alignment =
			VitaGxmMemoryDomainAlignment(aMemoryDomain);
		if(aMemory.mUid >= 0 || aMemory.mpAddress != NULL ||
			aMemory.mbMapped || alByteSize == 0 ||
			!VitaGxmMemoryDomainIsValid(aMemoryDomain) ||
			alByteSize > UINT32_MAX - (alignment - 1u))
		{
			alFailureCode = -1;
			return false;
		}

		const unsigned int allocationSize = AlignUp(alByteSize,
			alignment);
		const int memoryType = aMemoryDomain ==
			eVitaGxmMemoryDomain_DedicatedCdram
			? SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW
			: SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE;
		aMemory.mUid = sceKernelAllocMemBlock(apName,
			memoryType, allocationSize, NULL);
		if(aMemory.mUid < 0)
		{
			alFailureCode = aMemory.mUid;
			aMemory.mUid = -1;
			return false;
		}
		aMemory.mlAllocationSize = allocationSize;

		int result = sceKernelGetMemBlockBase(aMemory.mUid,
			&aMemory.mpAddress);
		if(result < 0)
		{
			alFailureCode = result;
			const int freeResult = sceKernelFreeMemBlock(aMemory.mUid);
			if(freeResult >= 0)
			{
				aMemory.mUid = -1;
				aMemory.mpAddress = NULL;
				aMemory.mlAllocationSize = 0;
			}
			else
				alFailureCode = freeResult;
			return false;
		}

		result = sceGxmMapMemory(aMemory.mpAddress, allocationSize,
			static_cast<SceGxmMemoryAttribFlags>(
				SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE));
		if(result < 0)
		{
			alFailureCode = result;
			const int freeResult = sceKernelFreeMemBlock(aMemory.mUid);
			if(freeResult >= 0)
			{
				aMemory.mUid = -1;
				aMemory.mpAddress = NULL;
				aMemory.mlAllocationSize = 0;
			}
			else
				alFailureCode = freeResult;
			return false;
		}

		aMemory.mbMapped = true;
		return true;
	}

	bool cDepthStencilBufferVitaGxm::ReleaseMappedMemory(
		cMappedMemory& aMemory, const char* apName)
	{
		if(aMemory.mbMapped)
		{
			if(aMemory.mpAddress == NULL)
				return Fail("mapped allocation has no address", -1);
			const int result = sceGxmUnmapMemory(aMemory.mpAddress);
			if(result < 0)
				return Fail(apName, result);
			aMemory.mbMapped = false;
			aMemory.mpAddress = NULL;
		}
		if(aMemory.mUid >= 0)
		{
			const int result = sceKernelFreeMemBlock(aMemory.mUid);
			if(result < 0)
				return Fail(apName, result);
			aMemory.mUid = -1;
			aMemory.mpAddress = NULL;
			aMemory.mlAllocationSize = 0;
		}
		if(!aMemory.mbMapped && aMemory.mUid < 0)
		{
			aMemory.mpAddress = NULL;
			aMemory.mlAllocationSize = 0;
		}
		return !aMemory.mbMapped && aMemory.mUid < 0;
	}

	bool cDepthStencilBufferVitaGxm::ReleaseNativeResources()
	{
		const bool depthEmpty = mDepthMemory.mUid < 0 &&
			mDepthMemory.mpAddress == NULL && !mDepthMemory.mbMapped;
		const bool stencilEmpty = mStencilMemory.mUid < 0 &&
			mStencilMemory.mpAddress == NULL && !mStencilMemory.mbMapped;
		if(depthEmpty && stencilEmpty)
		{
			mlStrideInSamples = 0;
			memset(&mSurface, 0, sizeof(mSurface));
			if(mbRegisteredWithContext)
			{
				if(mpContext == NULL || !mpContext->IsNativeContextAlive())
					return Fail(
						"native resource release after GXM owner teardown", -1);
				if(!mpContext->UnregisterDepthStencilResource())
					return Fail("native depth/stencil unregistration",
						mpContext->GetLastErrorCode());
				mbRegisteredWithContext = false;
			}
			return true;
		}
		if(mpContext == NULL || !mpContext->IsNativeContextAlive())
			return Fail("native resource release after GXM owner shutdown", -1);
		if(mpContext->IsFrameActive())
			return Fail("native resource release during an active frame", -1);
		mpContext->WaitIdle();

		const bool stencilReleased = ReleaseMappedMemory(mStencilMemory,
			"stencil allocation release");
		const bool depthReleased = ReleaseMappedMemory(mDepthMemory,
			"depth allocation release");
		if(!stencilReleased || !depthReleased) return false;
		if(mStencilMemory.mUid >= 0 || mStencilMemory.mpAddress != NULL ||
			mStencilMemory.mbMapped || mDepthMemory.mUid >= 0 ||
			mDepthMemory.mpAddress != NULL || mDepthMemory.mbMapped)
			return Fail("native depth/stencil release remained incomplete", -1);
		mlStrideInSamples = 0;
		memset(&mSurface, 0, sizeof(mSurface));
		if(mbRegisteredWithContext)
		{
			if(!mpContext->UnregisterDepthStencilResource())
				return Fail("native depth/stencil unregistration",
					mpContext->GetLastErrorCode());
			mbRegisteredWithContext = false;
		}
		return true;
	}

	bool cDepthStencilBufferVitaGxm::Fail(const char* apOperation,
		int alResult)
	{
		mlLastErrorCode = alResult;
		snprintf(msLastError, sizeof(msLastError), "%s failed (0x%08X)",
			apOperation, static_cast<unsigned int>(alResult));
		Error("[vita-gxm-depth] %s\n", msLastError);
		return false;
	}
}

#endif // HPL2_VITA
