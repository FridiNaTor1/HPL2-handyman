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

#include "impl/FrameBufferVitaGxm.h"

#if defined(HPL2_VITA)

#include "graphics/Texture.h"
#include "impl/DepthStencilBufferVitaGxm.h"
#include "impl/TextureVitaGxm.h"
#include "impl/VitaGxmContext.h"
#include "impl/VitaGxmResourcePolicy.h"
#include "system/LowLevelSystem.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <type_traits>

namespace hpl {
	static_assert(!std::is_abstract<cFrameBufferVitaGxm>::value,
		"cFrameBufferVitaGxm must implement the complete framebuffer API");

	namespace {
		bool IsCompatibleNativeColorTarget(
			const cVitaGxmTexture2D* apNative)
		{
			if(apNative == NULL || !apNative->IsValid() ||
				apNative->IsCompressed() || apNative->GetMipCount() != 1 ||
				apNative->GetWidth() == 0 || apNative->GetHeight() == 0 ||
				apNative->GetWidth() > kVitaGxmMaximumLinearTextureDimension ||
				apNative->GetHeight() > kVitaGxmMaximumLinearTextureDimension)
				return false;
			const unsigned int expectedPitch =
				((apNative->GetWidth() + 7u) & ~7u) * 4u;
			if(apNative->GetPitch() != expectedPitch ||
				apNative->GetHeight() > UINT32_MAX / expectedPitch ||
				apNative->GetStorageByteSize() <
					expectedPitch * apNative->GetHeight())
				return false;
			const SceGxmTexture* pTexture = apNative->GetNativeTexture();
			if(pTexture == NULL ||
				sceGxmTextureGetType(pTexture) != SCE_GXM_TEXTURE_LINEAR ||
				sceGxmTextureGetFormat(pTexture) !=
					SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR ||
				sceGxmTextureGetData(pTexture) == NULL ||
				sceGxmTextureValidate(pTexture) < 0)
				return false;
			return true;
		}
	}

	//-----------------------------------------------------------------------

	cFrameBufferVitaGxm::cFrameBufferVitaGxm(const tString& asName,
		iLowLevelGraphics* apLowLevelGraphics, cVitaGxmContext* apContext)
		: iFrameBuffer(asName, apLowLevelGraphics), mpContext(apContext),
		  mpColorTexture(NULL), mpNativeDepthStencilBuffer(NULL),
		  mpRenderTarget(NULL), mbCompiled(false), mbIsUpdated(true),
		  mbRegisteredWithContext(false), mlLastErrorCode(0)
	{
		memset(&mColorSurface, 0, sizeof(mColorSurface));
		memset(&mDisabledDepthStencilSurface, 0,
			sizeof(mDisabledDepthStencilSurface));
		msLastError[0] = '\0';
	}

	cFrameBufferVitaGxm::~cFrameBufferVitaGxm()
	{
		(void)ReleaseNativeResources();
	}

	//-----------------------------------------------------------------------

	void cFrameBufferVitaGxm::SetTexture2D(int alColorIdx,
		iTexture* apTexture, int alMipmapLevel)
	{
		if(alColorIdx != 0)
		{
			Reject("only color attachment zero is supported");
			return;
		}
		if(apTexture == NULL)
		{
			DetachColor();
			return;
		}
		if(alMipmapLevel != 0)
		{
			Reject("render-target mip levels are not supported");
			return;
		}
		if(apTexture->GetType() != eTextureType_2D &&
			apTexture->GetType() != eTextureType_Rect)
		{
			Reject("color attachment must be a 2D or rectangle texture");
			return;
		}
		if(apTexture->GetUsage() != eTextureUsage_RenderTarget)
		{
			Reject("color attachment must have render-target usage");
			return;
		}

		cTextureVitaGxm* pTexture =
			dynamic_cast<cTextureVitaGxm*>(apTexture);
		if(pTexture == NULL)
		{
			Reject("color attachment is not a native Vita GXM texture");
			return;
		}
		const cVitaGxmTexture2D* pNative =
			pTexture->GetNativeTextureForPreview();
		if(!IsCompatibleNativeColorTarget(pNative) ||
			pNative->GetOwnerContext() != mpContext)
		{
			Reject("color attachment has no compatible same-context native "
				"RGBA8 storage");
			return;
		}

		mpColorTexture = pTexture;
		mpColorBuffer[0] = apTexture;
		MarkChanged();
	}

	void cFrameBufferVitaGxm::SetTexture3D(int alColorIdx,
		iTexture* apTexture, int alZ, int alMipmapLevel)
	{
		(void)alZ;
		(void)alMipmapLevel;
		if(apTexture == NULL && alColorIdx == 0)
		{
			DetachColor();
			return;
		}
		Reject("3D color attachments are not supported by the native Vita path");
	}

	void cFrameBufferVitaGxm::SetTextureCubeMap(int alColorIdx,
		iTexture* apTexture, int alFace, int alMipmapLevel)
	{
		(void)alFace;
		(void)alMipmapLevel;
		if(apTexture == NULL && alColorIdx == 0)
		{
			DetachColor();
			return;
		}
		Reject("cube-map color attachments are not supported by the native Vita path");
	}

	void cFrameBufferVitaGxm::SetDepthTexture2D(iTexture* apTexture,
		int alMipmapLevel)
	{
		(void)alMipmapLevel;
		if(apTexture == NULL)
		{
			SetDepthStencilBuffer(NULL);
			return;
		}
		Reject("depth textures are not supported; attach a native depth/stencil buffer");
	}

	void cFrameBufferVitaGxm::SetDepthTextureCubeMap(iTexture* apTexture,
		int alFace, int alMipmapLevel)
	{
		(void)alFace;
		(void)alMipmapLevel;
		if(apTexture == NULL)
		{
			SetDepthStencilBuffer(NULL);
			return;
		}
		Reject("cube-map depth textures are not supported by the native Vita path");
	}

	void cFrameBufferVitaGxm::SetDepthStencilBuffer(
		iDepthStencilBuffer* apBuffer)
	{
		if(apBuffer == NULL)
		{
			mpNativeDepthStencilBuffer = NULL;
			mpDepthBuffer = NULL;
			mpStencilBuffer = NULL;
			MarkChanged();
			return;
		}

		cDepthStencilBufferVitaGxm* pBuffer =
			dynamic_cast<cDepthStencilBufferVitaGxm*>(apBuffer);
		if(pBuffer == NULL)
		{
			Reject("depth/stencil attachment is not a native Vita GXM buffer");
			return;
		}
		if(!pBuffer->IsValid())
		{
			Reject("depth/stencil attachment has no valid native surface");
			return;
		}
		if(pBuffer->GetOwnerContext() != mpContext)
		{
			Reject("depth/stencil attachment belongs to a different GXM owner");
			return;
		}
		if(pBuffer->GetDepthBits() <= 0 && pBuffer->GetStencilBits() <= 0)
		{
			Reject("depth/stencil attachment has no enabled aspect");
			return;
		}

		mpNativeDepthStencilBuffer = pBuffer;
		mpDepthBuffer = pBuffer->GetDepthBits() > 0 ? apBuffer : NULL;
		mpStencilBuffer = pBuffer->GetStencilBits() > 0 ? apBuffer : NULL;
		MarkChanged();
	}

	//-----------------------------------------------------------------------

	bool cFrameBufferVitaGxm::CompileAndValidate()
	{
		mbCompiled = false;
		if(mpContext == NULL || !mpContext->IsInitialized())
			return Fail("compile without an active GXM owner", -1);
		if(mpContext->IsFrameActive())
			return Fail("compile during an active GXM scene", -1);
		if(!ReleaseNativeResources()) return false;

		cVector2l expectedSize(-1);
		if(!ValidateColorAttachment(expectedSize)) return false;
		if(!ValidateDepthStencilAttachment(expectedSize))
			return Fail("depth/stencil attachment validation", -1);
		if(mpColorTexture == NULL && mpNativeDepthStencilBuffer == NULL)
			return Fail("framebuffer has no attachments", -1);
		if(expectedSize.x <= 0 || expectedSize.y <= 0 ||
			expectedSize.x > UINT16_MAX || expectedSize.y > UINT16_MAX)
			return Fail("framebuffer dimensions are outside GXM limits", -1);

		if(!BuildDisabledSurfaces() || !BuildColorSurface()) return false;

		SceGxmRenderTargetParams params;
		memset(&params, 0, sizeof(params));
		params.flags = 0;
		params.width = static_cast<uint16_t>(expectedSize.x);
		params.height = static_cast<uint16_t>(expectedSize.y);
		// An active framebuffer copy closes and resumes this target. Match the
		// context's bounded logical-frame budget so that second scene is legal.
		params.scenesPerFrame = cVitaGxmContext::kMaximumScenesPerFrame;
		params.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
		params.multisampleLocations = 0;
		params.driverMemBlock = -1;
		if(!mpContext->RegisterFrameBufferResource())
			return Fail("native framebuffer registration",
				mpContext->GetLastErrorCode());
		mbRegisteredWithContext = true;
		const int result = sceGxmCreateRenderTarget(&params,
			&mpRenderTarget);
		if(result < 0)
		{
			mpRenderTarget = NULL;
			if(mpContext->UnregisterFrameBufferResource())
				mbRegisteredWithContext = false;
			return Fail("sceGxmCreateRenderTarget", result);
		}

		mvSize = expectedSize;
		mbCompiled = true;
		mbIsUpdated = true;
		mlLastErrorCode = 0;
		msLastError[0] = '\0';
		return true;
	}

	void cFrameBufferVitaGxm::PostBindUpdate()
	{
		// Native render-target textures are deliberately single-level. GXM stores
		// the rendered color in the same allocation subsequently sampled through
		// SceGxmTexture, so no resolve or mip generation is needed here.
		mbIsUpdated = true;
	}

	bool cFrameBufferVitaGxm::ReleaseNativeResources()
	{
		if(mpRenderTarget == NULL)
		{
			mbCompiled = false;
			if(!mbRegisteredWithContext) return true;
			if(mpContext == NULL || !mpContext->IsNativeContextAlive())
				return Fail(
					"native resource release after GXM owner teardown", -1);
			if(!mpContext->UnregisterFrameBufferResource())
				return Fail("native framebuffer unregistration",
					mpContext->GetLastErrorCode());
			mbRegisteredWithContext = false;
			return true;
		}
		if(mpContext == NULL || !mpContext->IsNativeContextAlive())
			return Fail("native resource release after GXM owner shutdown", -1);
		if(mpContext->IsFrameActive())
			return Fail("native resource release during an active frame", -1);
		mpContext->WaitIdle();
		const int result = sceGxmDestroyRenderTarget(mpRenderTarget);
		if(result < 0) return Fail("sceGxmDestroyRenderTarget", result);
		mpRenderTarget = NULL;
		mbCompiled = false;
		if(mbRegisteredWithContext)
		{
			if(!mpContext->UnregisterFrameBufferResource())
				return Fail("native framebuffer unregistration",
					mpContext->GetLastErrorCode());
			mbRegisteredWithContext = false;
		}
		return true;
	}

	const SceGxmDepthStencilSurface*
	cFrameBufferVitaGxm::GetNativeDepthStencilSurface() const
	{
		if(mpNativeDepthStencilBuffer != NULL)
			return mpNativeDepthStencilBuffer->GetNativeSurface();
		return &mDisabledDepthStencilSurface;
	}

	//-----------------------------------------------------------------------

	void cFrameBufferVitaGxm::DetachColor()
	{
		mpColorTexture = NULL;
		mpColorBuffer[0] = NULL;
		MarkChanged();
	}

	void cFrameBufferVitaGxm::MarkChanged()
	{
		mvSize = cVector2l(-1);
		mbCompiled = false;
		mbIsUpdated = true;
	}

	bool cFrameBufferVitaGxm::ValidateColorAttachment(
		cVector2l& avSize)
	{
		if(mpColorTexture == NULL) return true;
		if(mpColorBuffer[0] != mpColorTexture ||
			mpColorTexture->GetUsage() != eTextureUsage_RenderTarget ||
			(mpColorTexture->GetType() != eTextureType_2D &&
			 mpColorTexture->GetType() != eTextureType_Rect))
			return Fail("invalid native color attachment", -1);

		const cVitaGxmTexture2D* pNative =
			mpColorTexture->GetNativeTextureForPreview();
		if(!IsCompatibleNativeColorTarget(pNative) ||
			pNative->GetOwnerContext() != mpContext)
			return Fail("incomplete native color attachment", -1);

		avSize = cVector2l(static_cast<int>(pNative->GetWidth()),
			static_cast<int>(pNative->GetHeight()));
		if(avSize.x <= 0 || avSize.y <= 0)
			return Fail("native color attachment dimensions", -1);
		return true;
	}

	bool cFrameBufferVitaGxm::ValidateDepthStencilAttachment(
		cVector2l& avSize) const
	{
		if(mpNativeDepthStencilBuffer == NULL) return true;
		if(!mpNativeDepthStencilBuffer->IsValid() ||
			mpNativeDepthStencilBuffer->GetNativeSurface() == NULL)
			return false;
		const cVector2l depthSize =
			mpNativeDepthStencilBuffer->GetSize();
		if(depthSize.x <= 0 || depthSize.y <= 0) return false;
		if(avSize.x < 0)
			avSize = depthSize;
		else if(avSize != depthSize)
			return false;
		return true;
	}

	bool cFrameBufferVitaGxm::BuildColorSurface()
	{
		if(mpColorTexture == NULL) return true;
		const cVitaGxmTexture2D* pNative =
			mpColorTexture->GetNativeTextureForPreview();
		if(pNative == NULL || pNative->GetNativeTexture() == NULL)
			return Fail("color surface source lookup", -1);
		void* pData = sceGxmTextureGetData(pNative->GetNativeTexture());
		if(pData == NULL ||
			(reinterpret_cast<uintptr_t>(pData) &
			 (SCE_GXM_COLOR_SURFACE_ALIGNMENT - 1u)) != 0)
			return Fail("color surface data alignment", -1);

		const int result = sceGxmColorSurfaceInit(&mColorSurface,
			SCE_GXM_COLOR_FORMAT_U8U8U8U8_ABGR,
			SCE_GXM_COLOR_SURFACE_LINEAR,
			SCE_GXM_COLOR_SURFACE_SCALE_NONE,
			SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
			pNative->GetWidth(), pNative->GetHeight(),
			pNative->GetPitch() / 4u, pData);
		if(result < 0) return Fail("sceGxmColorSurfaceInit", result);
		return true;
	}

	bool cFrameBufferVitaGxm::BuildDisabledSurfaces()
	{
		int result = sceGxmColorSurfaceInitDisabled(&mColorSurface);
		if(result < 0)
			return Fail("sceGxmColorSurfaceInitDisabled", result);
		result = sceGxmDepthStencilSurfaceInitDisabled(
			&mDisabledDepthStencilSurface);
		if(result < 0)
			return Fail("sceGxmDepthStencilSurfaceInitDisabled", result);
		return true;
	}

	bool cFrameBufferVitaGxm::Fail(const char* apOperation, int alResult)
	{
		mlLastErrorCode = alResult;
		snprintf(msLastError, sizeof(msLastError), "%s failed (0x%08X)",
			apOperation, static_cast<unsigned int>(alResult));
		Error("[vita-gxm-framebuffer] Frame buffer '%s': %s\n",
			msName.c_str(), msLastError);
		return false;
	}

	void cFrameBufferVitaGxm::Reject(const char* apMessage)
	{
		mlLastErrorCode = -1;
		snprintf(msLastError, sizeof(msLastError), "%s", apMessage);
		Error("[vita-gxm-framebuffer] Frame buffer '%s': %s.\n",
			msName.c_str(), msLastError);
	}
}

#endif // HPL2_VITA
