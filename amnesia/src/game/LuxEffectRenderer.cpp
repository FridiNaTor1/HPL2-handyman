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

#include "LuxEffectRenderer.h"

#if defined(__ANDROID__)
#include "LuxConfigHandler.h"
#include "LuxEffectHandler.h"
#include "LuxMapHandler.h"
#endif


//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PROGRAM VARIABLES
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

#define kVar_afBlurSize			0
#define kVar_afColorMul			1

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxEffectRenderer::cLuxEffectRenderer() : iLuxUpdateable("LuxEffectRenderer")
#if defined(__ANDROID__)
	, mDynamicResolutionState(cRendererDeferred::GetRenderScale())
#endif
{
	// The first Vita milestone deliberately uses the single-target diagnostic
	// renderer while the MRT-dependent deferred path is replaced.  Its outline
	// buffers share deferred depth/accumulation attachments, so constructing them
	// against the diagnostic renderer would be an invalid down-cast.  Keep the
	// public module alive (gameplay code queues highlights unconditionally), but
	// make the deferred-only drawing path a safe no-op until the Vita renderer
	// advertises equivalent attachments.
#if defined(HPL2_VITA)
	mpDeferredAccumBuffer = NULL;
	mpFrameBufferColor = NULL;
	mpOutlineColorTexture = NULL;
	mpFlashProgram = NULL;
	mpEnemyGlowProgram = NULL;
	mpOutlineStencilProgram = NULL;
	mpOutlineStencilAlphaProgram = NULL;
	mlBlurSizeDiv = 4;
	for(int i=0; i<2; ++i)
	{
		mpBlurProgram[i] = NULL;
		mpBlurBuffer[i] = NULL;
		mpBlurTexture[i] = NULL;
		mpOutlineColorProgram[i] = NULL;
	}
	Reset();
	Log(" Vita effect renderer: deferred object outline/flash highlights "
		"disabled; full-screen GUI flashes remain available.\n");
	return;
#endif

	/////////////////////////////
	//Setup vars
	cGraphics *pGraphics = gpBase->mpEngine->GetGraphics();

	/////////////////////////////
	//Get deferred renderer stuff
	cRendererDeferred *pRendererDeferred = static_cast<cRendererDeferred*>(pGraphics->GetRenderer(eRenderer_Main));
	const cVector2l vScreenSize =
		pRendererDeferred->GetRenderTargetAllocationSize();

	mpDeferredAccumBuffer = pRendererDeferred->GetAccumBuffer();

#if defined(__ANDROID__)
	mDynamicResolutionSettings.mbEnabled =
		gpBase->mpConfigHandler->mbDynamicResolutionEnabled;
	mDynamicResolutionSettings.mfTargetFramesPerSecond =
		gpBase->mpConfigHandler->mfDynamicResolutionTargetFPS;
	mDynamicResolutionSettings.mfMinimumScale =
		gpBase->mpConfigHandler->mfDynamicResolutionMinimumScale;
	mDynamicResolutionSettings.mfMaximumScale =
		gpBase->mpConfigHandler->mfDynamicResolutionMaximumScale;
	mDynamicResolutionSettings = NormalizeDeferredDynamicResolutionSettings(
		mDynamicResolutionSettings);
	mbDynamicResolutionWorldRendered = false;
	mbDynamicResolutionChangePending = false;
	mfPendingDynamicResolutionScale = mDynamicResolutionState.mfCurrentScale;
	mlDynamicResolutionIgnoreFrames = 2;
#endif

	/////////////////////////////
	//Create Outline color buffer
	mpOutlineColorTexture = pGraphics->GetTempFrameBuffer(vScreenSize,ePixelFormat_RGBA,0)->GetColorBuffer(0)->ToTexture();

	mpFrameBufferColor = pGraphics->CreateFrameBuffer("OutlineColor");
	mpFrameBufferColor->SetDepthStencilBuffer(pRendererDeferred->GetDepthStencilBuffer());
	mpFrameBufferColor->SetTexture2D(0,mpOutlineColorTexture);

	mpFrameBufferColor->CompileAndValidate();	

	cParserVarContainer programVars;

	/////////////////////////////
	//Load Flash programs

	programVars.Add("UseUv");
	programVars.Add("UseNormals");
	mpFlashProgram = pGraphics->CreateGpuProgramFromShaders("GameOutline","deferred_base_vtx.glsl", "game_object_flash_frag.glsl",&programVars);
	mpFlashProgram->GetVariableAsId("afColorMul",kVar_afColorMul);
	programVars.Clear();

	/////////////////////////////
	//Load Enemy Glow programs

	programVars.Add("UseUv");
	programVars.Add("UseNormals");
	mpEnemyGlowProgram = pGraphics->CreateGpuProgramFromShaders("EnemyGlow","deferred_base_vtx.glsl", "game_enemy_darkness_glow_frag.glsl",&programVars);
	mpEnemyGlowProgram->GetVariableAsId("afColorMul",kVar_afColorMul);
	programVars.Clear();
		
	/////////////////////////////
	//Load Outline programs

	//TODO: Could perhaps use deferred_base_vtx for color? Since the scale can be done to matrix.
	for(int i=0; i<2; ++i)
	{
		if(i==1) programVars.Add("UseAlpha");
		mpOutlineColorProgram[i] = pGraphics->CreateGpuProgramFromShaders("GameOutline","game_outline_vtx.glsl", "game_outline_frag.glsl",&programVars);
		programVars.Clear();
	}

	mpOutlineStencilProgram = pGraphics->CreateGpuProgramFromShaders("GameOutline","deferred_base_vtx.glsl", "deferred_base_frag.glsl",&programVars);
	
	programVars.Add("UseUv");
	programVars.Add("UseDiffuse");
	mpOutlineStencilAlphaProgram = pGraphics->CreateGpuProgramFromShaders("GameOutline","deferred_base_vtx.glsl", "deferred_base_frag.glsl",&programVars);
	programVars.Clear();

	

	///////////////////////////
	// Load Blur Programs
	mlBlurSizeDiv = 4;
	for(int i=0; i<2; ++i)
	{
		cParserVarContainer vars;
		if(i==1) vars.Add("BlurHorisontal");
		mpBlurProgram[i] = pGraphics->CreateGpuProgramFromShaders("BloomBlur","posteffect_bloom_blur_vtx.glsl", "posteffect_bloom_blur_frag.glsl", &vars);

		if(mpBlurProgram[i])
			mpBlurProgram[i]->GetVariableAsId("afBlurSize",kVar_afBlurSize);

		mpBlurBuffer[i] = pGraphics->GetTempFrameBuffer(vScreenSize/mlBlurSizeDiv,ePixelFormat_RGBA,i);
		if(mpBlurBuffer[i])
			mpBlurTexture[i] = mpBlurBuffer[i]->GetColorBuffer(0)->ToTexture();
	}


	///////////////////////////
	// Reset variables
	mFlashOscill.SetUp(0,1,0,1,1);

	///////////////////////////
	// Reset variables
	Reset();
}

//-----------------------------------------------------------------------

cLuxEffectRenderer::~cLuxEffectRenderer()
{
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxEffectRenderer::Reset()
{
	mvOutlineObjects.clear();
	mvVisibleOutlineObjects.clear();
	ClearRenderLists();
#if defined(__ANDROID__)
	ResetDynamicResolutionTracking();
#endif
}

void cLuxEffectRenderer::ReleaseScreenSizeResources()
{
#if defined(HPL2_VITA)
	return;
#endif
	cGraphics *pGraphics = gpBase->mpEngine->GetGraphics();
	if(mpFrameBufferColor)
		pGraphics->DestroyFrameBuffer(mpFrameBufferColor);

	mpDeferredAccumBuffer = NULL;
	mpFrameBufferColor = NULL;
	mpOutlineColorTexture = NULL;
	for(int i=0; i<2; ++i)
	{
		mpBlurBuffer[i] = NULL;
		mpBlurTexture[i] = NULL;
	}
}

void cLuxEffectRenderer::OnScreenSizeChanged()
{
#if defined(HPL2_VITA)
	return;
#endif
	// Make the refresh idempotent. A failed display request may fall back to a
	// different drawable and therefore notify modules after they have already
	// rebound once while recovering the old mode.
	if(mpFrameBufferColor)
		ReleaseScreenSizeResources();

	cGraphics *pGraphics = gpBase->mpEngine->GetGraphics();
	cRendererDeferred *pRendererDeferred = static_cast<cRendererDeferred*>(
		pGraphics->GetRenderer(eRenderer_Main));
	const cVector2l vScreenSize =
		pRendererDeferred->GetRenderTargetAllocationSize();

	mpDeferredAccumBuffer = pRendererDeferred->GetAccumBuffer();
	iFrameBuffer *pOutlineBuffer = pGraphics->GetTempFrameBuffer(
		vScreenSize, ePixelFormat_RGBA, 0);
	mpOutlineColorTexture = pOutlineBuffer && pOutlineBuffer->GetColorBuffer(0)
		? pOutlineBuffer->GetColorBuffer(0)->ToTexture() : NULL;
	if(mpDeferredAccumBuffer == NULL || mpOutlineColorTexture == NULL)
	{
		Error("Could not reacquire screen-size effect renderer resources!\n");
		return;
	}
	mpFrameBufferColor = pGraphics->CreateFrameBuffer("OutlineColor");
	mpFrameBufferColor->SetDepthStencilBuffer(pRendererDeferred->GetDepthStencilBuffer());
	mpFrameBufferColor->SetTexture2D(0, mpOutlineColorTexture);
	if(!mpFrameBufferColor->CompileAndValidate())
		Error("Could not recreate the outline framebuffer after a display-mode change!\n");

	for(int i=0; i<2; ++i)
	{
		mpBlurBuffer[i] = pGraphics->GetTempFrameBuffer(
			vScreenSize / mlBlurSizeDiv, ePixelFormat_RGBA, i);
		mpBlurTexture[i] = mpBlurBuffer[i]
			? mpBlurBuffer[i]->GetColorBuffer(0)->ToTexture() : NULL;
	}

#if defined(__ANDROID__)
	mDynamicResolutionState = cDeferredDynamicResolutionState(
		cRendererDeferred::GetRenderScale());
	ResetDynamicResolutionTracking();
#endif
}

void cLuxEffectRenderer::ClearRenderLists()
{
	mvFlashObjects.clear();
	mvEnemyGlowObjects.clear();
}

//-----------------------------------------------------------------------

void cLuxEffectRenderer::Update(float afTimeStep)
{
	mFlashOscill.Update(afTimeStep);
}

#if defined(__ANDROID__)
void cLuxEffectRenderer::ResetDynamicResolutionTracking()
{
	// A lifecycle/container transition can occur after a decision was queued but
	// before the post-present application point. Rebuild from the renderer's
	// actual scale so cancelling that pending decision cannot desynchronise the
	// controller or carry a stale cooldown into resumed gameplay.
	mDynamicResolutionState = cDeferredDynamicResolutionState(
		cRendererDeferred::GetRenderScale());
	mbDynamicResolutionWorldRendered = false;
	mbDynamicResolutionChangePending = false;
	mlDynamicResolutionIgnoreFrames = 2;
}

void cLuxEffectRenderer::OnEnterContainer(const tString&)
{
	ResetDynamicResolutionTracking();
}

void cLuxEffectRenderer::OnLeaveContainer(const tString&)
{
	ResetDynamicResolutionTracking();
}

void cLuxEffectRenderer::AppGotInputFocus()
{
	ResetDynamicResolutionTracking();
}

void cLuxEffectRenderer::AppLostInputFocus()
{
	ResetDynamicResolutionTracking();
}

void cLuxEffectRenderer::AppGotVisibility()
{
	ResetDynamicResolutionTracking();
}

void cLuxEffectRenderer::AppLostVisibility()
{
	ResetDynamicResolutionTracking();
}

void cLuxEffectRenderer::OnDraw(float afFrameTime)
{
	// Engine updates this cadence after the previous SwapBuffers/present, so it
	// reflects the complete displayed frame without introducing a GPU query wait.
	const bool bWorldSample = mbDynamicResolutionWorldRendered;
	mbDynamicResolutionWorldRendered = false;

	if(!mDynamicResolutionSettings.mbEnabled || !bWorldSample ||
		gpBase->mpMapHandler == NULL || !gpBase->mpMapHandler->MapIsLoaded() ||
		(gpBase->mpEffectHandler &&
		 gpBase->mpEffectHandler->GetPlayerIsPaused()))
	{
		mDynamicResolutionState.ResetObservations();
		mDynamicResolutionState.mlCooldownFrames = 0;
		return;
	}

	if(mlDynamicResolutionIgnoreFrames > 0)
	{
		--mlDynamicResolutionIgnoreFrames;
		return;
	}

	const cDeferredDynamicResolutionDecision decision =
		UpdateDeferredDynamicResolution(mDynamicResolutionState,
			mDynamicResolutionSettings, afFrameTime);
	if(decision.mbScaleChangeRequested)
	{
		mbDynamicResolutionChangePending = true;
		mfPendingDynamicResolutionScale = decision.mfRequestedScale;
	}
}

void cLuxEffectRenderer::OnPostBufferSwap()
{
	if(!mbDynamicResolutionChangePending) return;

	cRendererDeferred *pRendererDeferred = static_cast<cRendererDeferred*>(
		gpBase->mpEngine->GetGraphics()->GetRenderer(eRenderer_Main));
	if(pRendererDeferred)
		pRendererDeferred->ApplyRenderScale(mfPendingDynamicResolutionScale);
	mbDynamicResolutionChangePending = false;
	// Ignore the first complete frame after a viewport transition. Although no
	// GPU resources are rebuilt, this keeps driver/pipeline warm-up noise out of
	// the feedback loop.
	mlDynamicResolutionIgnoreFrames = 2;
}
#endif

//-----------------------------------------------------------------------

void cLuxEffectRenderer::RenderSolid(cRendererCallbackFunctions* apFunctions)
{
	if(apFunctions->GetSettings()->mbIsReflection) return;

}

void cLuxEffectRenderer::RenderTrans(cRendererCallbackFunctions* apFunctions)
{
#if defined(HPL2_VITA)
	(void)apFunctions;
	return;
#endif
#if defined(__ANDROID__)
	if(apFunctions->GetSettings()->mbIsReflection == false)
		mbDynamicResolutionWorldRendered = true;
#endif
	/////////////////////////////////////
	// Normal and Reflection
	RenderFlashObjects(apFunctions);
	RenderEnemyGlow(apFunctions);

	
	/////////////////////////////////////
	// Only Normal
	if(apFunctions->GetSettings()->mbIsReflection==false)
	{
		RenderOutline(apFunctions);
	}
}

//-----------------------------------------------------------------------

void cLuxEffectRenderer::AddOutlineObject(iRenderable *apObject)
{
	mvOutlineObjects.push_back(apObject);
}

void cLuxEffectRenderer::ClearOutlineObjects()
{
	mvOutlineObjects.clear();
	mvVisibleOutlineObjects.clear();
}

//-----------------------------------------------------------------------

void cLuxEffectRenderer::AddFlashObject(iRenderable *apObject, float afAlpha)
{
	mvFlashObjects.push_back(cGlowObject(apObject, afAlpha) );
}

void cLuxEffectRenderer::AddEnemyGlow(iRenderable *apObject, float afAlpha)
{
	mvEnemyGlowObjects.push_back(cGlowObject(apObject, afAlpha) );
}

//-----------------------------------------------------------------------


//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cLuxEffectRenderer::RenderFlashObjects(cRendererCallbackFunctions* apFunctions)
{
	if(mvFlashObjects.empty()) return;
	if(mpFlashProgram==NULL) return;
	
	////////////////////////////////////
	// Setup functions
	apFunctions->SetDepthTestFunc(eDepthTestFunc_Equal);
	apFunctions->SetDepthTest(true);
	apFunctions->SetDepthWrite(false);
	apFunctions->SetBlendMode(eMaterialBlendMode_Add);
	apFunctions->SetAlphaMode(eMaterialAlphaMode_Solid);
	apFunctions->SetChannelMode(eMaterialChannelMode_RGBA);

	apFunctions->SetProgram(mpFlashProgram);
	
	float fGlobalAlpha = (0.5f+mFlashOscill.val*0.5f);

	////////////////////////////////////
	// Render objects
	cFrustum *pFrustum = apFunctions->GetFrustum();
	for(size_t i=0; i<mvFlashObjects.size(); ++i)
	{
		iRenderable *pObject = mvFlashObjects[i].mpObject;

		if(pObject->CollidesWithFrustum(pFrustum)==false) continue;

		if(mpFlashProgram)
			mpFlashProgram->SetFloat(kVar_afColorMul,mvFlashObjects[i].mfAlpha*fGlobalAlpha);
		
		apFunctions->SetTexture(0, pObject->GetMaterial()->GetTexture(eMaterialTexture_Diffuse));
	
		apFunctions->SetVertexBuffer(pObject->GetVertexBuffer());
		apFunctions->SetMatrix(pObject->GetModelMatrixPtr());
		
		for(int i=0; i<2; ++i)
			apFunctions->DrawCurrent();
	}

	apFunctions->SetTexture(0,NULL);
	apFunctions->SetProgram(NULL);
	apFunctions->SetDepthTestFunc(eDepthTestFunc_LessOrEqual);
}

//-----------------------------------------------------------------------

void cLuxEffectRenderer::RenderEnemyGlow(cRendererCallbackFunctions* apFunctions)
{
	if(mvEnemyGlowObjects.empty()) return;
	if(mpEnemyGlowProgram==NULL) return;

	////////////////////////////////////
	// Setup functions
	apFunctions->SetDepthTestFunc(eDepthTestFunc_Equal);
	apFunctions->SetDepthTest(true);
	apFunctions->SetDepthWrite(false);
	apFunctions->SetBlendMode(eMaterialBlendMode_Add);
	apFunctions->SetAlphaMode(eMaterialAlphaMode_Solid);
	apFunctions->SetChannelMode(eMaterialChannelMode_RGBA);

	apFunctions->SetProgram(mpEnemyGlowProgram);

	////////////////////////////////////
	// Render objects
	cFrustum *pFrustum = apFunctions->GetFrustum();
	for(size_t i=0; i<mvEnemyGlowObjects.size(); ++i)
	{
		iRenderable *pObject = mvEnemyGlowObjects[i].mpObject;

		if(pObject->CollidesWithFrustum(pFrustum)==false) continue;

		mpEnemyGlowProgram->SetFloat(kVar_afColorMul,mvEnemyGlowObjects[i].mfAlpha);

		apFunctions->SetTexture(0, pObject->GetMaterial()->GetTexture(eMaterialTexture_Diffuse));

		apFunctions->SetVertexBuffer(pObject->GetVertexBuffer());
		apFunctions->SetMatrix(pObject->GetModelMatrixPtr());

		apFunctions->DrawCurrent();
	}

	apFunctions->SetTexture(0,NULL);
	apFunctions->SetProgram(NULL);
	apFunctions->SetDepthTestFunc(eDepthTestFunc_LessOrEqual);
}

//-----------------------------------------------------------------------

void cLuxEffectRenderer::RenderOutline(cRendererCallbackFunctions* apFunctions)
{
	if(mvOutlineObjects.empty()) return;

	/////////////////////////////
	//Setup vars
	cGraphics *pGraphics = gpBase->mpEngine->GetGraphics();
	cRendererDeferred *pRendererDeferred = static_cast<cRendererDeferred*>(
		pGraphics->GetRenderer(eRenderer_Main));
	const cVector2l vScreenSize = pRendererDeferred->GetRenderSize();
	const cVector2l vBlurSize(
		cMath::Max(1, vScreenSize.x / mlBlurSizeDiv),
		cMath::Max(1, vScreenSize.y / mlBlurSizeDiv));
	
	float fScaleAdd = 0.02f;
	
	////////////////////////////////////
	// Get entities to be rendered
	cFrustum *pFrustum = apFunctions->GetFrustum();
	mvVisibleOutlineObjects.clear();
	mvVisibleOutlineObjects.reserve(mvOutlineObjects.size());
	for(size_t i=0; i<mvOutlineObjects.size(); ++i)
	{
		iRenderable *pObject = mvOutlineObjects[i];

		if(pObject->CollidesWithFrustum(pFrustum))
		{
			mvVisibleOutlineObjects.push_back(pObject);
		}
	}
	if(mvVisibleOutlineObjects.empty()) return;

	////////////////////////////////////
	// Build AABB from all objects
	cBoundingVolume totalBV;
	cVector3f vTotalMin = 100000.0f;
	cVector3f vTotalMax = -100000.0f;
	for(size_t i=0; i<mvVisibleOutlineObjects.size(); ++i)
	{
		iRenderable *pObject = mvVisibleOutlineObjects[i];
		cBoundingVolume *pBV = pObject->GetBoundingVolume();

		cMath::ExpandAABB(vTotalMin, vTotalMax, pBV->GetMin(), pBV->GetMax());        
	}
	
	//Need to scale so the outline is contained.
	cVector3f vTotalSize = vTotalMax - vTotalMin;
	cVector3f vTotalAdd = vTotalSize * (cVector3f(1.0f)/vTotalSize) * (fScaleAdd*2);
		
	totalBV.SetLocalMinMax(vTotalMin-vTotalAdd, vTotalMax+vTotalAdd);

	cRect2l clipRect;
	cMath::GetClipRectFromBV(clipRect,totalBV, apFunctions->GetFrustum(), vScreenSize,-1);

	////////////////////////////////////
	// General setup
	apFunctions->SetFrameBuffer(mpFrameBufferColor);
	apFunctions->ClearFrameBuffer(eClearFrameBufferFlag_Stencil |
		eClearFrameBufferFlag_Color, false);
	apFunctions->SetFrameBuffer(mpFrameBufferColor, true);

	apFunctions->SetDepthTest(true);
	apFunctions->SetDepthWrite(false);
	apFunctions->SetStencilActive(true);

	////////////////////////////////////
	// Render stencil

	apFunctions->SetBlendMode(eMaterialBlendMode_None);
	apFunctions->SetChannelMode(eMaterialChannelMode_None);

	apFunctions->GetLowLevelGfx()->SetStencil(eStencilFunc_Always,0xFF,0xFF,eStencilOp_Keep,eStencilOp_Keep,eStencilOp_Replace);

	
	for(size_t i=0; i<mvVisibleOutlineObjects.size(); ++i)
	{
		iRenderable *pObject = mvVisibleOutlineObjects[i];

		/////////////////
		// Solid
		if(pObject->GetMaterial()->GetTexture(eMaterialTexture_Alpha)==NULL)
		{
			apFunctions->SetAlphaMode(eMaterialAlphaMode_Solid);
			apFunctions->SetProgram(mpOutlineStencilProgram);
			apFunctions->SetTexture(0, NULL);
		}
		/////////////////
		// Trans
		else
		{
			apFunctions->SetAlphaMode(eMaterialAlphaMode_Trans);
			apFunctions->SetProgram(mpOutlineStencilAlphaProgram);
			apFunctions->SetTexture(0, pObject->GetMaterial()->GetTexture(eMaterialTexture_Alpha));
		}

		apFunctions->SetVertexBuffer(pObject->GetVertexBuffer());
		apFunctions->SetMatrix(pObject->GetModelMatrixPtr());
		apFunctions->DrawCurrent();
	}

	////////////////////////////////////
	// Render out line

	apFunctions->SetAlphaMode(eMaterialAlphaMode_Solid);
	apFunctions->SetBlendMode(eMaterialBlendMode_None);
	apFunctions->SetChannelMode(eMaterialChannelMode_RGBA);

	apFunctions->GetLowLevelGfx()->SetStencil(eStencilFunc_NotEqual,0xFF,0xFF,eStencilOp_Keep,eStencilOp_Keep,eStencilOp_Keep);

	apFunctions->SetTextureRange(NULL, 0);

	//Iterate objects and render them
	for(size_t i=0; i<mvVisibleOutlineObjects.size(); ++i)
	{
		iRenderable *pObject = mvVisibleOutlineObjects[i];
		cMaterial *pMat = pObject->GetMaterial();

		cBoundingVolume* pBV = pObject->GetBoundingVolume();
		
        if(pMat->GetTexture(eMaterialTexture_Alpha))
		{
			apFunctions->SetTexture(0, pMat->GetTexture(eMaterialTexture_Alpha));
			apFunctions->SetProgram(mpOutlineColorProgram[1]);
			mpOutlineColorProgram[1]->SetColor3f(mpOutlineColorProgram[1]->GetVariableId("gvColor"), cColor(0,0,0.5f,0));
		}
		else
		{
			apFunctions->SetTexture(0, NULL);
			apFunctions->SetProgram(mpOutlineColorProgram[0]);
			mpOutlineColorProgram[0]->SetColor3f(mpOutlineColorProgram[0]->GetVariableId("gvColor"), cColor(0,0,0.5f,0));
		}
		
		cVector3f vLocalSize = pBV->GetLocalMax() - pBV->GetLocalMin();
		cVector3f vScale = (cVector3f(1.0f)/vLocalSize) * fScaleAdd  + cVector3f(1.0f);

		cMatrixf mtxScale = cMath::MatrixMul(cMath::MatrixScale(vScale), cMath::MatrixTranslate(pBV->GetLocalCenter()*-1));
		mtxScale.SetTranslation(mtxScale.GetTranslation() + pBV->GetLocalCenter());
		m_mtxTemp = cMath::MatrixMul(pObject->GetWorldMatrix(), mtxScale);

		apFunctions->SetVertexBuffer(pObject->GetVertexBuffer());
		apFunctions->SetMatrix(NULL);
		apFunctions->SetMatrix(&m_mtxTemp);
		apFunctions->DrawCurrent();
	}

	////////////////////////////////////
	// Blur the color buffer
	apFunctions->SetFlatProjection();

	apFunctions->SetStencilActive(false);
	apFunctions->SetDepthTest(false);

	for(int i=0; i<2; ++i)
	{
		//Reverse order so blur program is not set unneeded times
		if(mpBlurProgram[1-i])
			mpBlurProgram[1-i]->SetFloat(kVar_afBlurSize, 1.0f);	
	}

	int lBlurIterations = 2;
	RenderOutlineBlur(apFunctions, mpOutlineColorTexture,
		vScreenSize, vBlurSize);
	for(int i=1; i<lBlurIterations;++i)
	{
		RenderOutlineBlur(apFunctions, mpBlurTexture[1],
			vBlurSize, vBlurSize);
	}	


	////////////////////////////////////
	// Draw the color buffer
	apFunctions->SetStencilActive(true);
	apFunctions->SetBlendMode(eMaterialBlendMode_Add);

	apFunctions->SetProgram(NULL);
	apFunctions->SetFrameBuffer(mpDeferredAccumBuffer, true);

	apFunctions->SetScissorActive(true);
	apFunctions->SetScissorRect(clipRect,false);

	apFunctions->SetTexture(0, mpBlurTexture[1]);	
	apFunctions->DrawQuad(0,1,0,cVector2f((float)vBlurSize.x,
		(float)vBlurSize.y),true);
	//apFunctions->SetTexture(0, mpOutlineColorTexture);	
	//apFunctions->DrawQuad(0,1,0,mpOutlineColorTexture->GetSizeFloat2D(),true);
	
	////////////////////////////////////
	// Reset 
	apFunctions->SetNormalFrustumProjection();
	apFunctions->SetStencilActive(false);
	apFunctions->SetScissorActive(false);
	
	apFunctions->SetTextureRange(NULL, 0);

	//Debug:
	/*apFunctions->SetBlendMode(eMaterialBlendMode_None);
	apFunctions->SetTexture(0, NULL);
	apFunctions->SetMatrix(NULL);
	apFunctions->GetLowLevelGfx()->DrawBoxMinMax(totalBV.GetMin(),totalBV.GetMax(),cColor(1,1));*/
}

void cLuxEffectRenderer::RenderOutlineBlur(
	cRendererCallbackFunctions* apFunctions, iTexture *apInputTex,
	const cVector2l& avInputSize, const cVector2l& avBlurSize)
{
	apFunctions->SetFrameBuffer(mpBlurBuffer[0]);
	apFunctions->ClearFrameBuffer(eClearFrameBufferFlag_Color, false);
	apFunctions->SetFrameBufferViewport(mpBlurBuffer[0], 0, avBlurSize);
	
	apFunctions->SetProgram(mpBlurProgram[0]);
	apFunctions->SetTexture(0, apInputTex);
	apFunctions->DrawQuad(0,1,cVector2f((float)avInputSize.x,
		(float)avInputSize.y),true);

	apFunctions->SetFrameBuffer(mpBlurBuffer[1]);
	apFunctions->ClearFrameBuffer(eClearFrameBufferFlag_Color, false);
	apFunctions->SetFrameBufferViewport(mpBlurBuffer[1], 0, avBlurSize);
	apFunctions->SetProgram(mpBlurProgram[1]);
	apFunctions->SetTexture(0, mpBlurTexture[0]);
	apFunctions->DrawQuad(0,1,cVector2f((float)avBlurSize.x,
		(float)avBlurSize.y),true);
}

//-----------------------------------------------------------------------
