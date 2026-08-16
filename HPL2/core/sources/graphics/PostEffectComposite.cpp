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
		SetupRenderFunctions(mpGraphics->GetLowLevel());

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
		////////////////////////////////
		//Set up stuff needed for rendering
		BeginRendering(afFrameTime, apFrustum, apInputTexture,
			avInputTextureSize, apRenderTarget);

		////////////////////////////////
		//Iterate post effects and find the last one.
		iPostEffect *pLastEffect = NULL;
		tPostEffectMapIt it = m_mapPostEffects.begin();
        for(; it!= m_mapPostEffects.end(); ++it)
		{
			iPostEffect *pPostEffect = it->second;
			if(pPostEffect->IsActive()==false) continue;
			
			pLastEffect = pPostEffect;
		}

		////////////////////////////////
		//Iterate post effects and render them
		int lCurrentTempBuffer =0;
		iTexture *pInputTex = apInputTexture;
		if(apInputTexture &&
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

			pInputTex = pPostEffect->Render(this,pInputTex,mpFinalTempBuffer[lCurrentTempBuffer] ,bLastEffect);

			lCurrentTempBuffer = lCurrentTempBuffer==0 ? 1 : 0;
		}

		///////////////////////////////
		// Reset rendering stuff
		EndRendering();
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

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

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
