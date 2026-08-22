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

#ifndef HPL_FRAME_BUFFER_VITA_GXM_H
#define HPL_FRAME_BUFFER_VITA_GXM_H

#if defined(HPL2_VITA)

#include "graphics/FrameBuffer.h"

#include <psp2/gxm.h>

namespace hpl {

	class cDepthStencilBufferVitaGxm;
	class cTextureVitaGxm;
	class cVitaGxmContext;

	/**
	 * A single-color offscreen GXM render target.
	 *
	 * GXM has no OpenGL-style framebuffer object. This class owns the
	 * SceGxmRenderTarget driver object and builds color/depth surface descriptors
	 * over resources owned by cTextureVitaGxm and cDepthStencilBufferVitaGxm.
	 * SetCurrentFrameBuffer passes the three native getters directly to
	 * sceGxmBeginScene. Attachments are non-owning because HPL's shared framebuffer
	 * API has no portable attachment pin/unpin hook; callers must therefore detach
	 * or destroy this framebuffer before destroying its color/depth resources.
	 * Production cGraphics teardown already uses framebuffer -> depth -> texture
	 * order. Validation fails closed for foreign-context and invalid attachments.
	 */
	class cFrameBufferVitaGxm : public iFrameBuffer
	{
	public:
		cFrameBufferVitaGxm(const tString& asName,
			iLowLevelGraphics* apLowLevelGraphics, cVitaGxmContext* apContext);
		~cFrameBufferVitaGxm() override;

		void SetTexture2D(int alColorIdx, iTexture* apTexture,
			int alMipmapLevel = 0) override;
		void SetTexture3D(int alColorIdx, iTexture* apTexture,
			int alZ, int alMipmapLevel = 0) override;
		void SetTextureCubeMap(int alColorIdx, iTexture* apTexture,
			int alFace, int alMipmapLevel = 0) override;

		void SetDepthTexture2D(iTexture* apTexture,
			int alMipmapLevel = 0) override;
		void SetDepthTextureCubeMap(iTexture* apTexture,
			int alFace, int alMipmapLevel = 0) override;
		void SetDepthStencilBuffer(iDepthStencilBuffer* apBuffer) override;

		bool CompileAndValidate() override;
		void PostBindUpdate() override;

		bool IsCompiled() const { return mbCompiled; }
		bool GetIsUpdated() const { return mbIsUpdated; }
		void SetIsUpdated(bool abUpdated) { mbIsUpdated = abUpdated; }
		bool ReleaseNativeResources();

		SceGxmRenderTarget* GetNativeRenderTarget() const
		{
			return mpRenderTarget;
		}
		const SceGxmColorSurface* GetNativeColorSurface() const
		{
			return &mColorSurface;
		}
		const SceGxmDepthStencilSurface*
			GetNativeDepthStencilSurface() const;
		cTextureVitaGxm* GetColorTexture() const { return mpColorTexture; }
		cDepthStencilBufferVitaGxm* GetDepthStencilBuffer() const
		{
			return mpNativeDepthStencilBuffer;
		}
		const char* GetLastError() const { return msLastError; }
		int GetLastErrorCode() const { return mlLastErrorCode; }

	private:
		void DetachColor();
		void MarkChanged();
		bool ValidateColorAttachment(cVector2l& avSize);
		bool ValidateDepthStencilAttachment(cVector2l& avSize) const;
		bool BuildColorSurface();
		bool BuildDisabledSurfaces();
		bool Fail(const char* apOperation, int alResult);
		void Reject(const char* apMessage);

		cVitaGxmContext* mpContext;
		cTextureVitaGxm* mpColorTexture;
		cDepthStencilBufferVitaGxm* mpNativeDepthStencilBuffer;
		SceGxmRenderTarget* mpRenderTarget;
		SceGxmColorSurface mColorSurface;
		SceGxmDepthStencilSurface mDisabledDepthStencilSurface;
		bool mbCompiled;
		bool mbIsUpdated;
		bool mbRegisteredWithContext;
		int mlLastErrorCode;
		char msLastError[192];

		cFrameBufferVitaGxm(const cFrameBufferVitaGxm&);
		cFrameBufferVitaGxm& operator=(const cFrameBufferVitaGxm&);
	};
}

#endif // HPL2_VITA

#endif // HPL_FRAME_BUFFER_VITA_GXM_H
