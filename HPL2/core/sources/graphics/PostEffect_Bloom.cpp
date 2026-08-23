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

#include "graphics/PostEffect_Bloom.h"

#include "graphics/Graphics.h"

#include "graphics/LowLevelGraphics.h"
#include "graphics/PostEffectComposite.h"
#include "graphics/PostEffectLogicalExtentPolicy.h"
#include "graphics/FrameBuffer.h"
#include "graphics/Texture.h"
#include "graphics/GPUProgram.h"
#include "graphics/GPUShader.h"

#include "system/PreprocessParser.h"

namespace hpl {
	
	//////////////////////////////////////////////////////////////////////////
	// PROGRAM VARS
	//////////////////////////////////////////////////////////////////////////

	#define kVar_avRgbToIntensity	0

	#define kVar_afBlurSize			2
	#define kVar_avLogicalTextureSize	3
	#define kVar_avLogicalBlurDirection	4
	


	//////////////////////////////////////////////////////////////////////////
	// POST EFFECT BASE
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	cPostEffectType_Bloom::cPostEffectType_Bloom(cGraphics *apGraphics, cResources *apResources) : iPostEffectType("Bloom",apGraphics,apResources)
	{
		mpBlurProgram[0] = NULL;
		mpBlurProgram[1] = NULL;
		mpBloomProgram = NULL;
		mpLogicalBlurProgram = NULL;
		mpLogicalBlurVertexShader = NULL;
		mpLogicalBlurFragmentShader = NULL;

#ifdef HPL2_VITA
		// VitaForward owns a bounded quarter-resolution bloom chain. Keep the
		// legacy type object available to game code without compiling its separate
		// rectangle-texture shader chain.
		return;
#endif

		///////////////////////////
		// Load programs
		for(int i=0; i<2; ++i)
		{
			cParserVarContainer vars;
			if(i==1) vars.Add("BlurHorisontal");
			mpBlurProgram[i] = mpGraphics->CreateGpuProgramFromShaders("BloomBlur",	"posteffect_bloom_blur_vtx.glsl",
																					"posteffect_bloom_blur_frag.glsl", &vars);

			if(mpBlurProgram[i])
			{
				mpBlurProgram[i]->GetVariableAsId("afBlurSize",kVar_afBlurSize);
			}
		}
		cParserVarContainer vars;
		vars.Add("UseUv");
		vars.Add("UseUvCoord1");
		mpBloomProgram = mpGraphics->CreateGpuProgramFromShaders(	"BloomBlur",	"deferred_base_vtx.glsl",
																					"posteffect_bloom_add_frag.glsl", &vars);
		if(mpBloomProgram)
		{
			mpBloomProgram->GetVariableAsId("avRgbToIntensity",kVar_avRgbToIntensity);
		}

#if defined(__ANDROID__)
		// The deferred targets keep their maximum allocation while dynamic
		// resolution changes the active rectangle. The retail Bloom shader relies
		// on allocation-edge sampler clamping, so use an equivalent Android-only
		// shader that clamps every tap to the active logical texel centers.
		static const char *pLogicalBlurVertexSource =
			"#version 120\n"
			"void main()\n"
			"{\n"
			"\tgl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;\n"
			"\tgl_TexCoord[0] = gl_MultiTexCoord0;\n"
			"}\n";
		static const char *pLogicalBlurFragmentSource =
			"#version 120\n"
			"#extension GL_ARB_texture_rectangle : enable\n"
			"uniform sampler2DRect diffuseMap;\n"
			"uniform float afBlurSize;\n"
			"uniform vec2 avTextureSize;\n"
			"uniform vec2 avBlurDirection;\n"
			"vec3 SampleTap(float afOffset)\n"
			"{\n"
			"\tvec2 vMaxCoord = max(avTextureSize - vec2(0.5), vec2(0.5));\n"
			"\tvec2 vCoord = clamp(gl_TexCoord[0].xy +\n"
			"\t\tavBlurDirection * (afOffset * afBlurSize),\n"
			"\t\tvec2(0.5), vMaxCoord);\n"
			"\treturn texture2DRect(diffuseMap, vCoord).xyz;\n"
			"}\n"
			"void main()\n"
			"{\n"
			"\tvec3 vAmount = SampleTap(-2.5) * 0.25 +\n"
			"\t\tSampleTap(-0.75) * 0.3 +\n"
			"\t\tSampleTap(0.0) * 0.5 +\n"
			"\t\tSampleTap(0.75) * 0.3 +\n"
			"\t\tSampleTap(2.5) * 0.25;\n"
			"\tgl_FragColor = vec4(vAmount / 1.6, 1.0);\n"
			"}\n";

		iLowLevelGraphics *pLowLevel = mpGraphics->GetLowLevel();
		mpLogicalBlurVertexShader = pLowLevel->CreateGpuShader(
			"BloomLogicalBlurVertex", eGpuShaderType_Vertex);
		mpLogicalBlurFragmentShader = pLowLevel->CreateGpuShader(
			"BloomLogicalBlurFragment", eGpuShaderType_Fragment);
		if(mpLogicalBlurVertexShader && mpLogicalBlurFragmentShader &&
			mpLogicalBlurVertexShader->CreateFromString(
				pLogicalBlurVertexSource) &&
			mpLogicalBlurFragmentShader->CreateFromString(
				pLogicalBlurFragmentSource))
		{
			mpLogicalBlurFragmentShader->AddSamplerUnit("diffuseMap", 0);
			mpLogicalBlurProgram = mpGraphics->CreateGpuProgram(
				"BloomLogicalBlur");
			if(mpLogicalBlurProgram == NULL)
			{
				Error("Could not create the logical-extent Bloom blur program.\n");
				return;
			}
			mpLogicalBlurProgram->SetAutoDestroyShaders(false);
			mpLogicalBlurProgram->SetShader(eGpuShaderType_Vertex,
				mpLogicalBlurVertexShader);
			mpLogicalBlurProgram->SetShader(eGpuShaderType_Fragment,
				mpLogicalBlurFragmentShader);
			if(mpLogicalBlurProgram->Link())
			{
				mpLogicalBlurProgram->GetVariableAsId("afBlurSize",
					kVar_afBlurSize);
				mpLogicalBlurProgram->GetVariableAsId("avTextureSize",
					kVar_avLogicalTextureSize);
				mpLogicalBlurProgram->GetVariableAsId("avBlurDirection",
					kVar_avLogicalBlurDirection);
			}
			else
			{
				Error("Could not link the logical-extent Bloom blur program.\n");
				mpGraphics->DestroyGpuProgram(mpLogicalBlurProgram);
				mpLogicalBlurProgram = NULL;
			}
		}
		else
		{
			Error("Could not create the logical-extent Bloom blur shaders.\n");
		}
#endif
	}
	
	//-----------------------------------------------------------------------

	cPostEffectType_Bloom::~cPostEffectType_Bloom()
	{
		if(mpLogicalBlurProgram)
			mpGraphics->DestroyGpuProgram(mpLogicalBlurProgram);
		hplDelete(mpLogicalBlurVertexShader);
		hplDelete(mpLogicalBlurFragmentShader);
	}

	//-----------------------------------------------------------------------

	iPostEffect * cPostEffectType_Bloom::CreatePostEffect(iPostEffectParams *apParams)
	{
		cPostEffect_Bloom *pEffect = hplNew(cPostEffect_Bloom, (mpGraphics,mpResources,this));
		cPostEffectParams_Bloom *pBloomParams = static_cast<cPostEffectParams_Bloom*>(apParams);

		return pEffect;
	}
	
	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// POST EFFECT
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cPostEffect_Bloom::cPostEffect_Bloom(cGraphics *apGraphics, cResources *apResources, iPostEffectType *apType) : iPostEffect(apGraphics,apResources,apType)
	{
		mvLogicalBlurAllocationSize = cVector2l(0, 0);
		for(int i=0;i<2; ++i)
		{
			mpBlurBuffer[i] = NULL;
			mpBlurTexture[i] = NULL;
			mpLogicalBlurBuffer[i] = NULL;
			mpLogicalBlurTexture[i] = NULL;
		}

		mpBloomType = static_cast<cPostEffectType_Bloom*>(mpType);
#ifdef HPL2_VITA
		SetDisabled(true);
		return;
#endif
		OnScreenSizeChanged();
	}

	//-----------------------------------------------------------------------

	cPostEffect_Bloom::~cPostEffect_Bloom()
	{
	}

	//-----------------------------------------------------------------------

	void cPostEffect_Bloom::OnScreenSizeChanged()
	{
		mvLogicalBlurAllocationSize = cVector2l(0, 0);
		mpLogicalBlurBuffer[0] = NULL;
		mpLogicalBlurBuffer[1] = NULL;
		mpLogicalBlurTexture[0] = NULL;
		mpLogicalBlurTexture[1] = NULL;
#ifdef HPL2_VITA
		return;
#endif
		const cVector2l vSize = mpLowLevelGraphics->GetScreenSizeInt();
		for(int i=0; i<2; ++i)
		{
			mpBlurBuffer[i] =
				mpGraphics->GetTempFrameBuffer(vSize/4, ePixelFormat_RGBA, i);
			mpBlurTexture[i] = mpBlurBuffer[i]
				? mpBlurBuffer[i]->GetColorBuffer(0)->ToTexture() : NULL;
		}
	}

	//-----------------------------------------------------------------------

	bool cPostEffect_Bloom::SupportsLogicalPostEffectExtent() const
	{
		return mpBloomType->mpLogicalBlurProgram != NULL &&
			mpBloomType->mpBloomProgram != NULL;
	}

	//-----------------------------------------------------------------------

	bool cPostEffect_Bloom::PrepareLogicalPostEffectExtent(
		const cVector2l&, const cVector2l& avAllocationSize)
	{
		return SupportsLogicalPostEffectExtent() &&
			EnsureLogicalBlurBuffers(avAllocationSize);
	}

	//-----------------------------------------------------------------------

	void cPostEffect_Bloom::OnSetParams()
	{
		
	}

	//-----------------------------------------------------------------------


	iTexture* cPostEffect_Bloom::RenderEffect(iTexture *apInputTexture, iFrameBuffer *apFinalTempBuffer)
	{
		/////////////////////////
		// Init render states
		mpCurrentComposite->SetFlatProjection();
		mpCurrentComposite->SetBlendMode(eMaterialBlendMode_None);
		mpCurrentComposite->SetChannelMode(eMaterialChannelMode_RGBA);

		for(int i=0; i<2; ++i)
		{
			//Reverse order so blur program is not set unneeded times
			if(mpBloomType->mpBlurProgram[1-i])
			{
				mpBloomType->mpBlurProgram[1-i]->SetFloat(kVar_afBlurSize, mParams.mfBlurSize);	
			}
		}
		if(mpCurrentComposite->IsRenderingLogicalExtent() &&
			mpBloomType->mpLogicalBlurProgram)
		{
			mpBloomType->mpLogicalBlurProgram->SetFloat(kVar_afBlurSize,
				mParams.mfBlurSize);
		}
		
		/////////////////////////
		// Render blur
		RenderBlur(apInputTexture);
		for(int i=1; i<mParams.mlBlurIterations;++i)
		{
			RenderBlur(GetActiveBlurTexture(1));
		}
		

		/////////////////////////
		// Render the input and blur as bloom onto the final buffer.
		// This function sets to frame buffer is post effect is last!
        SetFinalFrameBuffer(apFinalTempBuffer);

		iTexture *pBlurTexture = GetActiveBlurTexture(1);
		mpCurrentComposite->SetTexture(0, pBlurTexture);
		mpCurrentComposite->SetTexture(1, apInputTexture);
		
		mpCurrentComposite->SetProgram(mpBloomType->mpBloomProgram);
		if(mpBloomType->mpBloomProgram)
		{
			mpBloomType->mpBloomProgram->SetVec3f(kVar_avRgbToIntensity, mParams.mvRgbToIntensity);
		}
		
		DrawQuad(0,1,pBlurTexture, apInputTexture, true, true);
		
		return apFinalTempBuffer->GetColorBuffer(0)->ToTexture();
	}

	//-----------------------------------------------------------------------

	void cPostEffect_Bloom::RenderBlur(iTexture *apInputTex)
	{
		SetFrameBuffer(GetActiveBlurBuffer(0));
		iGpuProgram *pBlurProgram = GetActiveBlurProgram(0);
		mpCurrentComposite->SetProgram(pBlurProgram);
		if(mpCurrentComposite->IsRenderingLogicalExtent() && pBlurProgram)
		{
			const cVector2l vInputSize =
				mpCurrentComposite->GetPostEffectTextureActiveSize(
					apInputTex->GetSizeInt2D());
			const cVector2l vLogicalSize =
				mpCurrentComposite->GetPostEffectRenderSize();
			const cVector2l vNativeSize =
				mpLowLevelGraphics->GetScreenSizeInt();
			const float fVerticalScale = PostEffectLogicalToNativeScale(
				vLogicalSize.y, vNativeSize.y);
			pBlurProgram->SetVec2f(kVar_avLogicalTextureSize,
				(float)vInputSize.x, (float)vInputSize.y);
			pBlurProgram->SetVec2f(kVar_avLogicalBlurDirection, 0.0f,
				fVerticalScale);
		}
		mpCurrentComposite->SetTexture(0, apInputTex);
		DrawQuad(0,1,apInputTex,true);

		SetFrameBuffer(GetActiveBlurBuffer(1));
		pBlurProgram = GetActiveBlurProgram(1);
		mpCurrentComposite->SetProgram(pBlurProgram);
		iTexture *pFirstBlurTexture = GetActiveBlurTexture(0);
		if(mpCurrentComposite->IsRenderingLogicalExtent() && pBlurProgram)
		{
			const cVector2l vInputSize =
				mpCurrentComposite->GetPostEffectTextureActiveSize(
					pFirstBlurTexture->GetSizeInt2D());
			const cVector2l vLogicalSize =
				mpCurrentComposite->GetPostEffectRenderSize();
			const cVector2l vNativeSize =
				mpLowLevelGraphics->GetScreenSizeInt();
			const float fHorizontalScale = PostEffectLogicalToNativeScale(
				vLogicalSize.x, vNativeSize.x);
			pBlurProgram->SetVec2f(kVar_avLogicalTextureSize,
				(float)vInputSize.x, (float)vInputSize.y);
			pBlurProgram->SetVec2f(kVar_avLogicalBlurDirection,
				fHorizontalScale, 0.0f);
		}
		mpCurrentComposite->SetTexture(0, pFirstBlurTexture);
		DrawQuad(0,1,pFirstBlurTexture,true);
	}

	//-----------------------------------------------------------------------

	bool cPostEffect_Bloom::EnsureLogicalBlurBuffers(
		const cVector2l& avAllocationSize)
	{
		const cVector2l vBlurAllocationSize = PostEffectDownsampledExtent(
			avAllocationSize, 4);
		if(vBlurAllocationSize.x <= 0 || vBlurAllocationSize.y <= 0)
			return false;
		if(mvLogicalBlurAllocationSize == vBlurAllocationSize &&
			mpLogicalBlurBuffer[0] &&
			mpLogicalBlurBuffer[1] && mpLogicalBlurTexture[0] &&
			mpLogicalBlurTexture[1])
			return true;

		iFrameBuffer *pBuffers[2] = {NULL, NULL};
		iTexture *pTextures[2] = {NULL, NULL};
		for(int i=0; i<2; ++i)
		{
			pBuffers[i] = mpGraphics->GetTempFrameBuffer(vBlurAllocationSize,
				ePixelFormat_RGBA, i);
			if(pBuffers[i] == NULL) return false;
			pTextures[i] = pBuffers[i]->GetColorBuffer(0)->ToTexture();
			if(pTextures[i] == NULL) return false;
		}

		mpLogicalBlurBuffer[0] = pBuffers[0];
		mpLogicalBlurBuffer[1] = pBuffers[1];
		mpLogicalBlurTexture[0] = pTextures[0];
		mpLogicalBlurTexture[1] = pTextures[1];
		mvLogicalBlurAllocationSize = vBlurAllocationSize;
		return true;
	}

	//-----------------------------------------------------------------------

	iFrameBuffer *cPostEffect_Bloom::GetActiveBlurBuffer(int alIndex) const
	{
		return mpCurrentComposite->IsRenderingLogicalExtent()
			? mpLogicalBlurBuffer[alIndex] : mpBlurBuffer[alIndex];
	}

	//-----------------------------------------------------------------------

	iTexture *cPostEffect_Bloom::GetActiveBlurTexture(int alIndex) const
	{
		return mpCurrentComposite->IsRenderingLogicalExtent()
			? mpLogicalBlurTexture[alIndex] : mpBlurTexture[alIndex];
	}

	//-----------------------------------------------------------------------

	iGpuProgram *cPostEffect_Bloom::GetActiveBlurProgram(int alIndex) const
	{
		return mpCurrentComposite->IsRenderingLogicalExtent()
			? mpBloomType->mpLogicalBlurProgram
			: mpBloomType->mpBlurProgram[alIndex];
	}

	//-----------------------------------------------------------------------

}
