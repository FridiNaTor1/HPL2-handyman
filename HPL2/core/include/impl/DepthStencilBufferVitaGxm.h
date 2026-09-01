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

#ifndef HPL_DEPTH_STENCIL_BUFFER_VITA_GXM_H
#define HPL_DEPTH_STENCIL_BUFFER_VITA_GXM_H

#if defined(HPL2_VITA)

#include "graphics/FrameBuffer.h"
#include "impl/VitaGxmMemoryDomainPolicy.h"

#include <psp2/gxm.h>
#include <psp2/types.h>

namespace hpl {

	class cVitaGxmContext;

	/**
	 * An owned offscreen GXM depth/stencil surface.
	 *
	 * The two layouts exercised by HPL are represented exactly: D16 for the
	 * Vita forward shadow map and S8D24 for shared 24/8 engine attachments.
	 * Storage remains mapped for the lifetime of this object and must be
	 * destroyed before its cVitaGxmContext is shut down.
	 */
	class cDepthStencilBufferVitaGxm : public iDepthStencilBuffer
	{
	public:
		cDepthStencilBufferVitaGxm(const cVector2l& avSize,
			int alDepthBits, int alStencilBits, cVitaGxmContext* apContext,
			eVitaGxmMemoryDomain aRequestedMemoryDomain =
				eVitaGxmMemoryDomain_MainArena);
		~cDepthStencilBufferVitaGxm() override;

		bool IsValid() const;
		bool ReleaseNativeResources();

		const SceGxmDepthStencilSurface* GetNativeSurface() const;
		const cVitaGxmContext* GetOwnerContext() const { return mpContext; }
		SceGxmDepthStencilFormat GetNativeFormat() const { return mFormat; }
		unsigned int GetStrideInSamples() const { return mlStrideInSamples; }
		eVitaGxmMemoryDomain GetRequestedMemoryDomain() const
		{
			return mRequestedMemoryDomain;
		}
		eVitaGxmMemoryDomain GetActualMemoryDomain() const
		{
			return mActualMemoryDomain;
		}
		bool UsedMemoryDomainFallback() const { return mbMemoryDomainFallback; }
		const char* GetLastError() const { return msLastError; }
		int GetLastErrorCode() const { return mlLastErrorCode; }

	private:
		struct cMappedMemory
		{
			cMappedMemory()
				: mUid(-1), mpAddress(NULL), mlAllocationSize(0),
				  mbMapped(false)
			{
			}

			SceUID mUid;
			void* mpAddress;
			unsigned int mlAllocationSize;
			bool mbMapped;
		};

		bool Initialize();
		bool TryAllocateMappedMemory(const char* apName,
			unsigned int alByteSize, eVitaGxmMemoryDomain aMemoryDomain,
			cMappedMemory& aMemory, int& alFailureCode);
		bool ReleaseMappedMemory(cMappedMemory& aMemory,
			const char* apName);
		bool Fail(const char* apOperation, int alResult);

		cVitaGxmContext* mpContext;
		cMappedMemory mDepthMemory;
		cMappedMemory mStencilMemory;
		SceGxmDepthStencilSurface mSurface;
		SceGxmDepthStencilFormat mFormat;
		unsigned int mlStrideInSamples;
		bool mbRegisteredWithContext;
		eVitaGxmMemoryDomain mRequestedMemoryDomain;
		eVitaGxmMemoryDomain mActualMemoryDomain;
		bool mbMemoryDomainFallback;
		int mlLastErrorCode;
		char msLastError[192];

		cDepthStencilBufferVitaGxm(const cDepthStencilBufferVitaGxm&);
		cDepthStencilBufferVitaGxm& operator=(
			const cDepthStencilBufferVitaGxm&);
	};
}

#endif // HPL2_VITA

#endif // HPL_DEPTH_STENCIL_BUFFER_VITA_GXM_H
