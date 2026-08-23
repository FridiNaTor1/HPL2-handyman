/*
 * Copyright © 2009-2020 Frictional Games
 * 
 * This file is part of Amnesia: The Dark Descent.
 * 
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. 

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "graphics/PostEffectComposite.h"

#include "system/LowLevelSystem.h"

#include "graphics/LowLevelGraphics.h"
#include "graphics/Graphics.h"
#include "graphics/Texture.h"
#include "graphics/GPUProgram.h"
#include "graphics/GPUShader.h"
#include "graphics/FrameBuffer.h"
#include "graphics/PostEffect.h"
#include "graphics/PostEffectLogicalExtentPolicy.h"
#include "graphics/VertexBuffer.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cPostEffectComposite::cPostEffectComposite(cGraphics *apGraphics)
	{
		mpGraphics = apGraphics;
		SetupRenderFunctions(mpGraphics->GetLowLevel());
		mbLogicalExtentActive = false;
		mvLogicalExtentSize = cVector2l(0, 0);
		mvLogicalAllocationSize = cVector2l(0, 0);
		for(int i=0; i<2; ++i)
		{
			mpLogicalTempBuffer[i] = NULL;
			mpFinalTempBuffer[i] = NULL;
		}

#ifdef HPL2_VITA
		// VitaForward owns scene color, bounded temporal history, and its final
		// display composite. Avoid allocating the separate legacy rectangle-texture
		// ping-pong chain and its additional GXM scenes.
		Log(" Vita legacy multi-pass post composite: disabled (supported screen "
			"effects use the renderer-owned bounded path).\n");
		return;
#endif

		cVector2l vSize = mpLowLevelGraphics->GetScreenSizeInt();
		for(int i=0; i<2; ++i)
		{
			mpFinalTempBuffer[i] = mpGraphics->GetTempFrameBuffer(vSize,ePixelFormat_RGBA,i);
		}
	}

	//-----------------------------------------------------------------------

	cPostEffectComposite::~cPostEffectComposite()
	{
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cPostEffectComposite::OnScreenSizeChanged()
	{
		mbLogicalExtentActive = false;
		mvLogicalExtentSize = cVector2l(0, 0);
		mvLogicalAllocationSize = cVector2l(0, 0);
		for(int i=0; i<2; ++i)
		{
			mpLogicalTempBuffer[i] = NULL;
			mpFinalTempBuffer[i] = NULL;
		}
		SetupRenderFunctions(mpGraphics->GetLowLevel());

#ifdef HPL2_VITA
		return;
#endif

		const cVector2l vSize = mpLowLevelGraphics->GetScreenSizeInt();
		for(int i=0; i<2; ++i)
		{
			mpFinalTempBuffer[i] =
				mpGraphics->GetTempFrameBuffer(vSize, ePixelFormat_RGBA, i);
		}
	}

	//-----------------------------------------------------------------------
	
	void cPostEffectComposite::Render(float afFrameTime, cFrustum *apFrustum,
		iTexture *apInputTexture, const cVector2l& avInputTextureSize,
		cRenderTarget *apRenderTarget)
	{
#ifdef HPL2_VITA
		(void)afFrameTime;
		(void)apFrustum;
		(void)apInputTexture;
		(void)avInputTextureSize;
		(void)apRenderTarget;
		Warning("Ignoring a post-effect composite render request on the Vita "
			"forward renderer.\n");
		return;
#endif
		////////////////////////////////
		//Set up stuff needed for rendering
		BeginRendering(afFrameTime, apFrustum, apInputTexture,
			avInputTextureSize, apRenderTarget);

		////////////////////////////////
		//Iterate post effects, find the last one and verify that every active
		//effect explicitly supports fixed-allocation logical-extent rendering.
		iPostEffect *pLastEffect = NULL;
		bool bAllEffectsSupportLogicalExtent = true;
		tPostEffectMapIt it = m_mapPostEffects.begin();
        for(; it!= m_mapPostEffects.end(); ++it)
		{
			iPostEffect *pPostEffect = it->second;
			if(pPostEffect->IsActive()==false) continue;
			
			pLastEffect = pPostEffect;
			if(pPostEffect->SupportsLogicalPostEffectExtent() == false)
				bAllEffectsSupportLogicalExtent = false;
		}

		const cVector2l vDrawableSize =
			mpLowLevelGraphics->GetScreenSizeInt();
		const cVector2l vOutputBufferSize = apRenderTarget->mpFrameBuffer
			? apRenderTarget->mpFrameBuffer->GetSize() : vDrawableSize;
		cVector2l vOutputSize = apRenderTarget->mvSize;
		if(vOutputSize.x < 0) vOutputSize.x = vOutputBufferSize.x;
		if(vOutputSize.y < 0) vOutputSize.y = vOutputBufferSize.y;

		cPostEffectLogicalExtentInputs logicalInputs;
#if defined(__ANDROID__)
		logicalInputs.mbMobile = true;
#else
		logicalInputs.mbMobile = false;
#endif
		logicalInputs.mbFullDrawableTarget =
			apRenderTarget->mvPos == cVector2l(0, 0) &&
			vOutputSize == vDrawableSize &&
			vOutputBufferSize == vDrawableSize;
		logicalInputs.mbAllEffectsCompatible =
			pLastEffect != NULL && bAllEffectsSupportLogicalExtent;
		logicalInputs.mbTextureOriginTop = mpLowLevelGraphics->GetCaps(
			eGraphicCaps_RenderTargetTextureYOriginTop) != 0;
		logicalInputs.mvActiveInputSize = avInputTextureSize;
		logicalInputs.mvInputAllocationSize = apInputTexture
			? apInputTexture->GetSizeInt2D() : cVector2l(0, 0);
		logicalInputs.mvDrawableSize = vDrawableSize;

		bool bUseLogicalExtent = apInputTexture != NULL &&
			PostEffectShouldUseLogicalExtent(logicalInputs);
		if(bUseLogicalExtent)
		{
			bUseLogicalExtent = EnsureLogicalTempBuffers(
				logicalInputs.mvInputAllocationSize);
			for(it = m_mapPostEffects.begin(); bUseLogicalExtent &&
				it != m_mapPostEffects.end(); ++it)
			{
				iPostEffect *pPostEffect = it->second;
				if(pPostEffect->IsActive() == false) continue;
				bUseLogicalExtent = pPostEffect->PrepareLogicalPostEffectExtent(
					avInputTextureSize,
					logicalInputs.mvInputAllocationSize);
			}
		}
		mbLogicalExtentActive = bUseLogicalExtent;
		mvLogicalExtentSize = bUseLogicalExtent
			? avInputTextureSize : mvRenderTargetSize;
		mvLogicalAllocationSize = bUseLogicalExtent
			? logicalInputs.mvInputAllocationSize : cVector2l(0, 0);

		////////////////////////////////
		//Iterate post effects and render them
		int lCurrentTempBuffer =0;
		iTexture *pInputTex = apInputTexture;
		if(!bUseLogicalExtent && apInputTexture &&
			(avInputTextureSize != apInputTexture->GetSizeInt2D() ||
			 avInputTextureSize != mvRenderTargetSize))
		{
			// The deferred targets are allocated at the configured maximum scale.
			// Resolve only their active logical rectangle into a native temporary
			// before effects that can offset their samples (for example insanity).
			// This also prevents bilinear filtering from reaching stale texels in
			// the inactive part of the maximum-sized allocation.
			const cVector2f vScreenSize =
				mpLowLevelGraphics->GetScreenSizeFloat();
			const cVector2f vPhysicalSize =
				apInputTexture->GetSizeFloat2D();
			const cVector2f vViewportPos(
				(float)apRenderTarget->mvPos.x,
				(float)apRenderTarget->mvPos.y);
			const cVector2f vViewportSize(
				(float)mvRenderTargetSize.x,
				(float)mvRenderTargetSize.y);
			const cVector2f vSourcePos =
				(vViewportPos / vScreenSize) *
				cVector2f((float)avInputTextureSize.x,
					(float)avInputTextureSize.y);
			const cVector2f vSourceSize =
				(vViewportSize / vScreenSize) *
				cVector2f((float)avInputTextureSize.x,
					(float)avInputTextureSize.y);

			cVector2f vMinUv(vSourcePos.x, vSourcePos.y);
			cVector2f vMaxUv(vSourcePos.x + vSourceSize.x,
				vSourcePos.y + vSourceSize.y);
			if(mpLowLevelGraphics->GetCaps(
				eGraphicCaps_RenderTargetTextureYOriginTop) == 0)
			{
				vMinUv.y = vPhysicalSize.y -
					(vSourcePos.y + vSourceSize.y);
				vMaxUv.y = vPhysicalSize.y - vSourcePos.y;
			}
			if(vSourceSize.x > 1.0f)
			{
				vMinUv.x += 0.5f;
				vMaxUv.x -= 0.5f;
			}
			if(vSourceSize.y > 1.0f)
			{
				vMinUv.y += 0.5f;
				vMaxUv.y -= 0.5f;
			}

			SetFlatProjection();
			SetBlendMode(eMaterialBlendMode_None);
			SetChannelMode(eMaterialChannelMode_RGBA);
			SetFrameBuffer(mpFinalTempBuffer[0], true);
			SetProgram(NULL);
			SetTexture(0, apInputTexture);
			SetTextureRange(NULL, 1);
			DrawQuad(0, 1, vMinUv, vMaxUv, true);
			pInputTex = mpFinalTempBuffer[0]
				->GetColorBuffer(0)->ToTexture();
			lCurrentTempBuffer = 1;
		}
		it = m_mapPostEffects.begin();
		for(; it!= m_mapPostEffects.end(); ++it)
		{
			iPostEffect *pPostEffect =it->second;
			if(pPostEffect->IsActive()==false) continue;
		
			bool bLastEffect = pPostEffect == pLastEffect;

			iFrameBuffer *pTempBuffer = bUseLogicalExtent
				? mpLogicalTempBuffer[lCurrentTempBuffer]
				: mpFinalTempBuffer[lCurrentTempBuffer];
			pInputTex = pPostEffect->Render(this, pInputTex, pTempBuffer,
				bLastEffect);

			lCurrentTempBuffer = lCurrentTempBuffer==0 ? 1 : 0;
		}

		if(bUseLogicalExtent && pInputTex)
			CopyLogicalBufferToOutput(pInputTex);

		///////////////////////////////
		// Reset rendering stuff
		EndRendering();
		mbLogicalExtentActive = false;
	}

	//-----------------------------------------------------------------------

	void cPostEffectComposite::AddPostEffect(iPostEffect *apPostEffect, int alPrio)
	{
		if(apPostEffect==NULL) return;

		m_mapPostEffects.insert(tPostEffectMap::value_type(alPrio, apPostEffect));
		mvPostEffects.push_back(apPostEffect);
	}

	//-----------------------------------------------------------------------

	bool  cPostEffectComposite::HasActiveEffects()
	{
#ifdef HPL2_VITA
		// Scene rendering must never request a source texture from the direct-to-
		// display Vita forward renderer.
		return false;
#endif
		if(mvPostEffects.empty()) return false;

		bool bActiveEffect = false;
		for(size_t i=0; i<mvPostEffects.size(); ++i)
		{
			if(mvPostEffects[i]->IsActive())
			{
				bActiveEffect = true;
				break;
			}
		}

		return bActiveEffect;
	}

	//-----------------------------------------------------------------------

	void cPostEffectComposite::SetPostEffectFrameBuffer(
		iFrameBuffer *apFrameBuffer)
	{
		if(mbLogicalExtentActive)
		{
			if(apFrameBuffer == NULL) return;
			const cVector2l vActiveSize = GetPostEffectTextureActiveSize(
				apFrameBuffer->GetSize());
			if(vActiveSize.x <= 0 || vActiveSize.y <= 0) return;
			SetFrameBufferViewport(apFrameBuffer, cVector2l(0, 0),
				vActiveSize, false);
			return;
		}

		SetFrameBuffer(apFrameBuffer, true);
	}

	//-----------------------------------------------------------------------

	cVector2l cPostEffectComposite::GetPostEffectTextureActiveSize(
		const cVector2l& avTextureAllocationSize) const
	{
		if(!mbLogicalExtentActive) return avTextureAllocationSize;
		return PostEffectScaledExtent(mvLogicalExtentSize,
			mvLogicalAllocationSize, avTextureAllocationSize);
	}

	//-----------------------------------------------------------------------

	void cPostEffectComposite::GetPostEffectTextureSourceRect(
		iTexture *apTexture, cVector2f& avMin, cVector2f& avMax,
		bool abClampToTexelCenters) const
	{
		avMin = cVector2f(0, 0);
		avMax = apTexture ? apTexture->GetSizeFloat2D() : cVector2f(0, 0);
		if(!mbLogicalExtentActive || apTexture == NULL) return;

		const cVector2l vAllocationSize = apTexture->GetSizeInt2D();
		const cVector2l vActiveSize = GetPostEffectTextureActiveSize(
			vAllocationSize);
		const cPostEffectSourceRect source = abClampToTexelCenters
			? PostEffectActiveSourceRectClamped(vActiveSize, vAllocationSize,
				true)
			: PostEffectActiveSourceRect(vActiveSize, vAllocationSize, true);
		avMin = source.mvMin;
		avMax = source.mvMax;
	}
	
	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cPostEffectComposite::EnsureLogicalTempBuffers(
		const cVector2l& avAllocationSize)
	{
		if(avAllocationSize.x <= 0 || avAllocationSize.y <= 0) return false;
		if(mvLogicalAllocationSize == avAllocationSize &&
			mpLogicalTempBuffer[0] && mpLogicalTempBuffer[1])
			return true;

		iFrameBuffer *pBuffers[2] = {NULL, NULL};
		for(int i=0; i<2; ++i)
		{
			pBuffers[i] = mpGraphics->GetTempFrameBuffer(avAllocationSize,
				ePixelFormat_RGBA, i);
			if(pBuffers[i] == NULL) return false;
		}

		mpLogicalTempBuffer[0] = pBuffers[0];
		mpLogicalTempBuffer[1] = pBuffers[1];
		mvLogicalAllocationSize = avAllocationSize;
		return true;
	}

	//-----------------------------------------------------------------------

	void cPostEffectComposite::CopyLogicalBufferToOutput(
		iTexture *apOutputTexture)
	{
		SetFlatProjection();
		SetBlendMode(eMaterialBlendMode_None);
		SetChannelMode(eMaterialChannelMode_RGBA);
		SetFrameBuffer(mpCurrentRenderTarget->mpFrameBuffer, true);
		SetProgram(NULL);
		SetTexture(0, apOutputTexture);
		SetTextureRange(NULL, 1);

		cVector2f vMinUv, vMaxUv;
		GetPostEffectTextureSourceRect(apOutputTexture, vMinUv, vMaxUv,
			true);
		DrawQuad(0, 1, vMinUv, vMaxUv, true);
	}

	//-----------------------------------------------------------------------
	
	void cPostEffectComposite::BeginRendering(float afFrameTime,
		cFrustum *apFrustum, iTexture *apInputTexture,
		const cVector2l& avInputTextureSize, cRenderTarget *apRenderTarget)
	{
		///////////////////////////////
		//Init the render functions
		mfCurrentFrameTime = afFrameTime;

		InitAndResetRenderFunctions(apFrustum, apRenderTarget, false);


		///////////////////////////////
		//Init the render states
		mpLowLevelGraphics->SetColorWriteActive(true, true, true, true);

		mpLowLevelGraphics->SetCullActive(true);
		mpLowLevelGraphics->SetCullMode(eCullMode_CounterClockwise);

		SetDepthTest(false);
		SetDepthWrite(false);
		mpLowLevelGraphics->SetDepthTestFunc(eDepthTestFunc_LessOrEqual);

		mpLowLevelGraphics->SetColor(cColor(1,1,1,1));

		for(int i=0; i<kMaxTextureUnits; ++i)
			mpLowLevelGraphics->SetTexture(i, NULL);

	}
	
	//-----------------------------------------------------------------------

	void cPostEffectComposite::EndRendering()
	{
		/////////////////////////////////////////////
		// Reset all rendering states
		SetBlendMode(eMaterialBlendMode_None);
		SetChannelMode(eMaterialChannelMode_RGBA);

		/////////////////////////////////////////////
		// Unbind all rendering data
		for(int i=0; i<kMaxTextureUnits; ++i)
		{
			if(mvCurrentTexture[i]) mpLowLevelGraphics->SetTexture(i, NULL);
		}

		if(mpCurrentProgram)	mpCurrentProgram->UnBind();
		if(mpCurrentVtxBuffer)	mpCurrentVtxBuffer->UnBind();

		/////////////////////////////////////////////
		// Clean up render functions
		ExitAndCleanUpRenderFunctions();
	}

	//-----------------------------------------------------------------------

	/*void cPostEffectComposite::CopyToFrameBuffer(iTexture *apOutputTexture)
	{
		SetDepthTest(false);
		SetDepthWrite(false);
		SetBlendMode(eMaterialBlendMode_None);
		SetAlphaMode(eMaterialAlphaMode_Solid);
		SetChannelMode(eMaterialChannelMode_RGBA);

		SetFrameBuffer(mpCurrentRenderTarget->mpFrameBuffer,true);

		SetFlatProjection();

		SetProgram(NULL);
		SetTexture(0,apOutputTexture);
		SetTextureRange(NULL, 1);

		////////////////////////////////////
		//Draw the accumulation buffer to the current frame buffer
		//Since the texture v coordinate is reversed, need to do some math.
		cVector2f vViewportPos((float)mpCurrentRenderTarget->mvPos.x, (float)mpCurrentRenderTarget->mvPos.y);
		cVector2f vViewportSize((float)mvRenderTargetSize.x, (float)mvRenderTargetSize.y);
		DrawQuad(	cVector2f(0,0),1,
					cVector2f(vViewportPos.x, (mvScreenSizeFloat.y - vViewportSize.y)-vViewportPos.y ), 
					cVector2f(vViewportPos.x + vViewportSize.x,mvScreenSizeFloat.y - vViewportPos.y),
					true);
	}*/

	//-----------------------------------------------------------------------

}
