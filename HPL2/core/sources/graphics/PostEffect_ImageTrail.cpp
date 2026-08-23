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

#include "graphics/PostEffect_ImageTrail.h"

#include "graphics/Graphics.h"

#include "graphics/LowLevelGraphics.h"
#include "graphics/PostEffectComposite.h"
#include "graphics/FrameBuffer.h"
#include "graphics/Texture.h"
#include "graphics/GPUProgram.h"
#include "graphics/GPUShader.h"
#if defined(HPL2_VITA)
#include "graphics/RendererVitaForward.h"
#endif

#include "system/PreprocessParser.h"

namespace hpl {
	
	//////////////////////////////////////////////////////////////////////////
	// PROGRAM VARS
	//////////////////////////////////////////////////////////////////////////

	#define kVar_afAlpha	0

	//////////////////////////////////////////////////////////////////////////
	// POST EFFECT BASE
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	cPostEffectType_ImageTrail::cPostEffectType_ImageTrail(cGraphics *apGraphics, cResources *apResources) : iPostEffectType("ImageTrail",apGraphics,apResources)
	{
		mpProgram = NULL;
#ifdef HPL2_VITA
		return;
#endif
		cParserVarContainer vars;
		vars.Add("UseUv");

		mpProgram = mpGraphics->CreateGpuProgramFromShaders("ImageTrail","deferred_base_vtx.glsl", "posteffect_image_trail_frag.glsl", &vars);
		if(mpProgram)
		{
			mpProgram->GetVariableAsId("afAlpha",kVar_afAlpha);
		}
	}
	
	//-----------------------------------------------------------------------

	cPostEffectType_ImageTrail::~cPostEffectType_ImageTrail()
	{

	}

	//-----------------------------------------------------------------------

	iPostEffect * cPostEffectType_ImageTrail::CreatePostEffect(iPostEffectParams *apParams)
	{
		cPostEffect_ImageTrail *pEffect = hplNew(cPostEffect_ImageTrail, (mpGraphics,mpResources,this));
		cPostEffectParams_ImageTrail *pImageTrailParams = static_cast<cPostEffectParams_ImageTrail*>(apParams);

		return pEffect;
	}
	
	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// POST EFFECT
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cPostEffect_ImageTrail::cPostEffect_ImageTrail(cGraphics *apGraphics, cResources *apResources, iPostEffectType *apType) : iPostEffect(apGraphics,apResources,apType)
	{
		mpAccumTexture = NULL;
		mpAccumBuffer = NULL;
		mpImageTrailType = static_cast<cPostEffectType_ImageTrail*>(mpType);
#ifdef HPL2_VITA
		mbClearFrameBuffer = true;
		SetDisabled(true);
		static_cast<cRendererVitaForward *>(
			mpGraphics->GetRenderer(eRenderer_Main))->
			ResetImageTrailPostEffect();
		return;
#endif
		OnScreenSizeChanged();
	}

	//-----------------------------------------------------------------------

	cPostEffect_ImageTrail::~cPostEffect_ImageTrail()
	{
		if(mpAccumBuffer) mpGraphics->DestroyFrameBuffer(mpAccumBuffer);
		if(mpAccumTexture) mpGraphics->DestroyTexture(mpAccumTexture);
	}

	//-----------------------------------------------------------------------

	void cPostEffect_ImageTrail::Reset()
	{
		mbClearFrameBuffer = true;
#if defined(HPL2_VITA)
		static_cast<cRendererVitaForward *>(
			mpGraphics->GetRenderer(eRenderer_Main))->
			ResetImageTrailPostEffect();
#endif
	}

	//-----------------------------------------------------------------------

	void cPostEffect_ImageTrail::OnScreenSizeChanged()
	{
#ifdef HPL2_VITA
		// The renderer owns the bounded native history target; this legacy effect
		// object must not allocate a duplicate rectangle target.
		return;
#endif
		if(mpAccumBuffer)
		{
			mpGraphics->DestroyFrameBuffer(mpAccumBuffer);
			mpAccumBuffer = NULL;
		}
		if(mpAccumTexture)
		{
			mpGraphics->DestroyTexture(mpAccumTexture);
			mpAccumTexture = NULL;
		}

		const cVector2l vSize = mpLowLevelGraphics->GetScreenSizeInt();
		mpAccumTexture = mpGraphics->CreateTexture("ImageTrailTexture",
			eTextureType_Rect, eTextureUsage_RenderTarget);
		if(mpAccumTexture)
			mpAccumTexture->CreateFromRawData(cVector3l(vSize.x, vSize.y, 1),
				ePixelFormat_RGB, NULL);

		mpAccumBuffer = mpGraphics->CreateFrameBuffer("ImageTrailBuffer");
		if(mpAccumBuffer && mpAccumTexture)
		{
			mpAccumBuffer->SetTexture2D(0, mpAccumTexture);
			if(mpAccumBuffer->CompileAndValidate() == false)
				Error("Could not compile and validate image trail frame buffer!\n");
		}

		Reset();
	}

	//-----------------------------------------------------------------------

	void cPostEffect_ImageTrail::OnSetParams()
	{
		SyncVitaRenderer();
	}

	//-----------------------------------------------------------------------

	void cPostEffect_ImageTrail::OnSetActive(bool abX)
	{
		if(abX == false)
		{
			Reset();
		}
		else
		{
			SyncVitaRenderer();
		}
	}

	//-----------------------------------------------------------------------

	void cPostEffect_ImageTrail::SyncVitaRenderer()
	{
#if defined(HPL2_VITA)
		static_cast<cRendererVitaForward *>(
			mpGraphics->GetRenderer(eRenderer_Main))->
			SetImageTrailPostEffect(VitaForwardPublishedEffectAmount(
				mbActive, mParams.mfAmount));
#endif
	}

	//-----------------------------------------------------------------------


	iTexture* cPostEffect_ImageTrail::RenderEffect(iTexture *apInputTexture, iFrameBuffer *apFinalTempBuffer)
	{
		/////////////////////////
		// Init render states
		mpCurrentComposite->SetFlatProjection();
		mpCurrentComposite->SetBlendMode(eMaterialBlendMode_Alpha);
		mpCurrentComposite->SetChannelMode(eMaterialChannelMode_RGBA);
		mpCurrentComposite->SetTextureRange(NULL,0);

		/////////////////////////
		// Render to accumulation buffer
		mpCurrentComposite->SetFrameBuffer(mpAccumBuffer);
		
		mpCurrentComposite->SetProgram(mpImageTrailType->mpProgram);
		if(mbClearFrameBuffer)
		{
			mpCurrentComposite->ClearFrameBuffer(eClearFrameBufferFlag_Color, true);
			mbClearFrameBuffer = false;
			if(mpImageTrailType->mpProgram)
				mpImageTrailType->mpProgram->SetFloat(kVar_afAlpha, 1.0f);
		}
		else
		{
			const float fAmount = PostEffectImageTrailSourceAlpha(
				mParams.mfAmount, mpCurrentComposite->GetCurrentFrameTime());
			if(mpImageTrailType->mpProgram)
				mpImageTrailType->mpProgram->SetFloat(kVar_afAlpha, fAmount);
		}
		
		mpCurrentComposite->SetTexture(0, apInputTexture);
				
		DrawQuad(0, 1, apInputTexture, true);

		mpCurrentComposite->SetProgram(NULL);
		mpCurrentComposite->SetBlendMode(eMaterialBlendMode_None);
		
		return mpAccumTexture;
	}

	//-----------------------------------------------------------------------

}
