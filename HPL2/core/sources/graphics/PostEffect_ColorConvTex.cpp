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

#include "graphics/PostEffect_ColorConvTex.h"

#include "graphics/Graphics.h"
#include "resources/Resources.h"

#include "graphics/LowLevelGraphics.h"
#include "graphics/PostEffectComposite.h"
#include "graphics/FrameBuffer.h"
#include "graphics/Texture.h"
#include "graphics/GPUProgram.h"
#include "graphics/GPUShader.h"
#if defined(HPL2_VITA)
#include "graphics/RendererVitaForward.h"
#endif

#include "resources/TextureManager.h"

#include "system/PreprocessParser.h"
#include "system/String.h"

#include "math/Math.h"

namespace hpl {
	
	//////////////////////////////////////////////////////////////////////////
	// PROGRAM VARS
	//////////////////////////////////////////////////////////////////////////

	#define kVar_afFadeAlpha	0

	//////////////////////////////////////////////////////////////////////////
	// POST EFFECT BASE
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	cPostEffectType_ColorConvTex::cPostEffectType_ColorConvTex(cGraphics *apGraphics, cResources *apResources) : iPostEffectType("ColorConvTex",apGraphics,apResources)
	{
		mpProgram[0] = NULL;
		mpProgram[1] = NULL;
#ifdef HPL2_VITA
		return;
#endif
		///////////////////////////
		// Load programs
		for(int i=0; i<2; ++i)
		{
			cParserVarContainer vars;
			vars.Add("UseUv");
			if(i==1) vars.Add("UseFadeAlpha");

			mpProgram[i] = mpGraphics->CreateGpuProgramFromShaders("BloomBlur"+cString::ToString(i),"deferred_base_vtx.glsl",
																	"posteffect_color_conv_tex_frag.glsl", &vars);
			if(i==1)
			{
				if(mpProgram[i])
				{
					mpProgram[i]->GetVariableAsId("afFadeAlpha",kVar_afFadeAlpha);
				}
			}
		}
	}
	
	//-----------------------------------------------------------------------

	cPostEffectType_ColorConvTex::~cPostEffectType_ColorConvTex()
	{

	}

	//-----------------------------------------------------------------------

	iPostEffect * cPostEffectType_ColorConvTex::CreatePostEffect(iPostEffectParams *apParams)
	{
		cPostEffect_ColorConvTex *pEffect = hplNew(cPostEffect_ColorConvTex, (mpGraphics,mpResources,this));
		cPostEffectParams_ColorConvTex *pBloomParams = static_cast<cPostEffectParams_ColorConvTex*>(apParams);

		return pEffect;
	}
	
	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// POST EFFECT
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cPostEffect_ColorConvTex::cPostEffect_ColorConvTex(cGraphics *apGraphics,cResources *apResources, iPostEffectType *apType) : iPostEffect(apGraphics,apResources,apType)
	{
		mpSpecificType = static_cast<cPostEffectType_ColorConvTex*>(mpType);

		mpColorConvTex = NULL;
#ifdef HPL2_VITA
		SetDisabled(true);
#endif
	}

	//-----------------------------------------------------------------------

	cPostEffect_ColorConvTex::~cPostEffect_ColorConvTex()
	{

	}

	//-----------------------------------------------------------------------

	void cPostEffect_ColorConvTex::Reset()
	{
#if defined(HPL2_VITA)
		mParams.mfFadeAlpha = 0.0f;
		static_cast<cRendererVitaForward *>(
			mpGraphics->GetRenderer(eRenderer_Main))->SetSepiaPostEffect(
				mpColorConvTex, 0.0f);
#endif
	}

	//-----------------------------------------------------------------------

	void cPostEffect_ColorConvTex::OnSetActive(bool abX)
	{
		(void)abX;
		SyncVitaRenderer();
	}

	//-----------------------------------------------------------------------

	void cPostEffect_ColorConvTex::OnSetParams()
	{
#ifdef HPL2_VITA
		if(mParams.msTextureFile != "")
		{
			if(mpColorConvTex)
				mpResources->GetTextureManager()->Destroy(mpColorConvTex);
			// GXM exposes this authored 256x1 lookup through a normal height-one
			// 2D texture; the native backend intentionally has no logical 1D type.
			mpColorConvTex = mpResources->GetTextureManager()->Create2D(
				mParams.msTextureFile, false);
			if(mpColorConvTex)
				mpColorConvTex->SetWrapSTR(eTextureWrap_ClampToEdge);
		}
		SyncVitaRenderer();
		return;
#endif
		if(mParams.msTextureFile == "") return;

		if(mpColorConvTex)
		{
			mpResources->GetTextureManager()->Destroy(mpColorConvTex);
		}

		mpColorConvTex = mpResources->GetTextureManager()->Create1D(mParams.msTextureFile,false);
		mpColorConvTex->SetWrapSTR(eTextureWrap_ClampToEdge);
	}

	//-----------------------------------------------------------------------

	void cPostEffect_ColorConvTex::SyncVitaRenderer()
	{
#ifdef HPL2_VITA
		static_cast<cRendererVitaForward *>(
			mpGraphics->GetRenderer(eRenderer_Main))->
			SetSepiaPostEffect(mpColorConvTex,
				VitaForwardPublishedEffectAmount(
					mbActive, mParams.mfFadeAlpha));
#endif
	}

	//-----------------------------------------------------------------------


	iTexture* cPostEffect_ColorConvTex::RenderEffect(iTexture *apInputTexture, iFrameBuffer *apFinalTempBuffer)
	{
		/////////////////////////
		// Init render states
		mpCurrentComposite->SetFlatProjection();
		mpCurrentComposite->SetBlendMode(eMaterialBlendMode_None);
		mpCurrentComposite->SetChannelMode(eMaterialChannelMode_RGBA);

		/////////////////////////
		// Render the to final buffer
		// This function sets to frame buffer is post effect is last!
        SetFinalFrameBuffer(apFinalTempBuffer);

		mpCurrentComposite->SetTexture(0, apInputTexture);
		mpCurrentComposite->SetTexture(1, mpColorConvTex);
		
		if(mParams.mfFadeAlpha >= 1)
		{
			mpCurrentComposite->SetProgram(mpSpecificType->mpProgram[0]);
		}
		else
		{
			float fAlpha = cMath::Max(mParams.mfFadeAlpha,0.0f);
			mpCurrentComposite->SetProgram(mpSpecificType->mpProgram[1]);
			if(mpSpecificType->mpProgram[1])
			{
				mpSpecificType->mpProgram[1]->SetFloat(kVar_afFadeAlpha,fAlpha);
			}
		}
		
		
		DrawQuad(0,1,apInputTexture, true);
		
		return apFinalTempBuffer->GetColorBuffer(0)->ToTexture();
	}

	//-----------------------------------------------------------------------

}
