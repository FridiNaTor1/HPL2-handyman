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

#include "LuxPostEffects.h"

#include "LuxMapHandler.h"
#if defined(HPL2_VITA)
#include "graphics/RendererVitaForward.h"
#endif

//////////////////////////////////////////////////////////////////////////
// VARIABLES
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

#define kVar_afAlpha			0
#define kVar_afT				1
#define kVar_avScreenSize		2
#define kVar_afAmpT				3
#define kVar_afWaveAlpha		4
#define kVar_afZoomAlpha		5

#define kVar_afUltrawideTangentHalfHorizontal	6
#define kVar_avUltrawideTextureSize			7
#define kVar_afUltrawideDistance				8
#define kVar_afUltrawideClampToActiveExtent	9

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// INSANITY
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxPostEffect_Insanity::cLuxPostEffect_Insanity(cGraphics *apGraphics, cResources *apResources) : iLuxPostEffect(apGraphics, apResources)
{
	mpProgram = NULL;
	mpZoomMap = NULL;
	mfT = 0;
	mfAnimCount = 0;
	mfWaveAlpha = 0.0f;
	mfZoomAlpha = 0.0f;
	mfWaveSpeed = 0.0f;

#if !defined(HPL2_VITA)
	//////////////////////////////
	// Create program
	cParserVarContainer vars;
	vars.Add("UseUv");
	mpProgram = mpGraphics->CreateGpuProgramFromShaders("LuxInsanity","deferred_base_vtx.glsl", "posteffect_insanity_frag.glsl", &vars);
	if(mpProgram)
	{
		mpProgram->GetVariableAsId("afAlpha",kVar_afAlpha);
		mpProgram->GetVariableAsId("afT",kVar_afT);
		mpProgram->GetVariableAsId("avScreenSize",kVar_avScreenSize);
		mpProgram->GetVariableAsId("afAmpT",kVar_afAmpT);
		mpProgram->GetVariableAsId("afWaveAlpha",kVar_afWaveAlpha);
		mpProgram->GetVariableAsId("afZoomAlpha",kVar_afZoomAlpha);
	}
#endif


	//////////////////////////////
	// Textures
	mvAmpMaps.resize(3);
	
	for(size_t i=0; i<mvAmpMaps.size(); ++i)
		mvAmpMaps[i] = mpResources->GetTextureManager()->Create2D("posteffect_insanity_ampmap"+cString::ToString((int)i), false);

	mpZoomMap = mpResources->GetTextureManager()->Create2D("posteffect_insanity_zoom.jpg", false);

	//////////////////////////////
	// Init vars
	SyncVitaRenderer();
}

//-----------------------------------------------------------------------

cLuxPostEffect_Insanity::~cLuxPostEffect_Insanity()
{

}

//-----------------------------------------------------------------------

void cLuxPostEffect_Insanity::Update(float afTimeStep)
{
	mfT += afTimeStep * mfWaveSpeed;
	
	mfAnimCount += afTimeStep * 0.15f;

	float fMaxAnim = (float)mvAmpMaps.size();
	if(mfAnimCount >= fMaxAnim) mfAnimCount = mfAnimCount-fMaxAnim;
	SyncVitaRenderer();
}

void cLuxPostEffect_Insanity::Reset()
{
	mfT = 0.0f;
	mfAnimCount = 0.0f;
	mfWaveAlpha = 0.0f;
	mfZoomAlpha = 0.0f;
	mfWaveSpeed = 0.0f;
	SetActive(false);
	// SetActive may be a no-op when a map reset reaches an already-inactive
	// effect. Publish the zero state explicitly so no renderer-owned uniform can
	// survive into the next world.
	SyncVitaRenderer();
}

void cLuxPostEffect_Insanity::SetWaveAlpha(float afX)
{
	mfWaveAlpha = afX;
	SyncVitaRenderer();
}

void cLuxPostEffect_Insanity::SetZoomAlpha(float afX)
{
	mfZoomAlpha = afX;
	SyncVitaRenderer();
}

void cLuxPostEffect_Insanity::SetWaveSpeed(float afX)
{
	mfWaveSpeed = afX;
}

void cLuxPostEffect_Insanity::OnSetActive(bool abX)
{
	(void)abX;
	SyncVitaRenderer();
}

void cLuxPostEffect_Insanity::SyncVitaRenderer()
{
#if defined(HPL2_VITA)
	if(mvAmpMaps.empty()) return;
	int lAmp0 = (int)mfAnimCount;
	if(lAmp0 < 0 || lAmp0 >= (int)mvAmpMaps.size()) lAmp0 = 0;
	int lAmp1 = lAmp0 + 1;
	if(lAmp1 >= (int)mvAmpMaps.size()) lAmp1 = 0;
	static_cast<cRendererVitaForward *>(
		mpGraphics->GetRenderer(eRenderer_Main))->SetInsanityPostEffect(
			mvAmpMaps[lAmp0], mvAmpMaps[lAmp1], mpZoomMap, mfT,
			cMath::GetFraction(mfAnimCount),
			hpl::VitaForwardPublishedEffectAmount(mbActive, mfWaveAlpha),
			hpl::VitaForwardPublishedEffectAmount(mbActive, mfZoomAlpha));
#endif
}

//-----------------------------------------------------------------------


iTexture* cLuxPostEffect_Insanity::RenderEffect(iTexture *apInputTexture, iFrameBuffer *apFinalTempBuffer)
{
	/////////////////////////
	// Init render states
	mpCurrentComposite->SetFlatProjection();
	mpCurrentComposite->SetBlendMode(eMaterialBlendMode_None);
	mpCurrentComposite->SetChannelMode(eMaterialChannelMode_RGBA);

	/////////////////////////
	// Render the to final buffer
	// This function sets to frame buffer if post effect is last!
	SetFinalFrameBuffer(apFinalTempBuffer);

	mpCurrentComposite->SetTexture(0, apInputTexture);
	
	int lAmp0 = (int)mfAnimCount;
	int lAmp1 = (int)(mfAnimCount+1);
	if(lAmp1 >= (int) mvAmpMaps.size()) lAmp1 = 0;
	float fAmpT = cMath::GetFraction(mfAnimCount);

	//Log("AnimCount: %f - %d %d - %f\n", mfAnimCount, lAmp0, lAmp1, fAmpT);

	mpCurrentComposite->SetTexture(1, mvAmpMaps[lAmp0]);
	mpCurrentComposite->SetTexture(2, mvAmpMaps[lAmp1]);
	mpCurrentComposite->SetTexture(3, mpZoomMap);
	
	mpCurrentComposite->SetProgram(mpProgram);
	if(mpProgram)
	{
		mpProgram->SetFloat(kVar_afAlpha, 1.0f);
		mpProgram->SetFloat(kVar_afT, mfT);
		mpProgram->SetVec2f(kVar_avScreenSize, mpLowLevelGraphics->GetScreenSizeFloat());
		mpProgram->SetFloat(kVar_afAmpT, fAmpT);
		mpProgram->SetFloat(kVar_afWaveAlpha, mfWaveAlpha);
		mpProgram->SetFloat(kVar_afZoomAlpha, mfZoomAlpha);
	}
	

	DrawQuad(0,1,apInputTexture, true);

	mpCurrentComposite->SetTextureRange(NULL, 1);
	
	return apFinalTempBuffer->GetColorBuffer(0)->ToTexture();
}


//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// ULTRAWIDE PROJECTION
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxPostEffect_Ultrawide::cLuxPostEffect_Ultrawide(cGraphics *apGraphics,
													 cResources *apResources)
	: iLuxPostEffect(apGraphics, apResources), mpProgram(NULL),
	  mpVertexShader(NULL), mpFragmentShader(NULL)
{
	#if defined(HPL2_VITA)
	// Vita's fixed 960x544 output never enters the ultrawide correction range,
	// and its single-target forward renderer has no rectangle-texture post input.
	// Leave the effect explicitly not ready instead of asking vitaShaRK to
	// compile an unsupported sampler2DRect program.
	Log(" Vita post effects: ultrawide projection disabled (rectangle textures unavailable).\n");
	return;
	#endif

	// Keep these shaders inline so the native renderer does not require an
	// extra loose asset beside the original Steam data files.
	static const char *pVertexSource =
		"#version 120\n"
		"void main()\n"
		"{\n"
		"\tgl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;\n"
		"\tgl_TexCoord[0] = gl_MultiTexCoord0;\n"
		"}\n";
	static const char *pFragmentSource =
		"#version 120\n"
		"#extension GL_ARB_texture_rectangle : enable\n"
		"uniform sampler2DRect diffuseMap;\n"
		"uniform float afTangentHalfHorizontal;\n"
		"uniform float afDistance;\n"
		"uniform vec2 avTextureSize;\n"
		"uniform float afClampToActiveExtent;\n"
		"void main()\n"
		"{\n"
		"\tvec2 vTexCoord = gl_TexCoord[0].xy;\n"
		"\tfloat fOutputX = (vTexCoord.x / avTextureSize.x) * 2.0 - 1.0;\n"
		"\tfloat fOutputY = (vTexCoord.y / avTextureSize.y) * 2.0 - 1.0;\n"
		"\tfloat fTarget = abs(fOutputX);\n"
		"\tfloat fTangentRoot = sqrt(1.0 + afTangentHalfHorizontal *\n"
		"\t\tafTangentHalfHorizontal);\n"
		"\tfloat fPaniniEdge = (afDistance + 1.0) *\n"
		"\t\tafTangentHalfHorizontal / (afDistance * fTangentRoot + 1.0);\n"
		"\tfloat fPanini = fTarget * fPaniniEdge / (afDistance + 1.0);\n"
		"\tfloat fDiscriminant = max(0.0, 1.0 - fPanini * fPanini *\n"
		"\t\t(afDistance * afDistance - 1.0));\n"
		"\tfloat fHalfTheta = fPanini * (afDistance + 1.0) /\n"
		"\t\t(1.0 + sqrt(fDiscriminant));\n"
		"\tfloat fHalfThetaSquared = fHalfTheta * fHalfTheta;\n"
		"\tfloat fOneMinusHalfThetaSquared =\n"
		"\t\tmax(1.0 - fHalfThetaSquared, 0.000001);\n"
		"\tfloat fCosTheta = fOneMinusHalfThetaSquared /\n"
		"\t\t(1.0 + fHalfThetaSquared);\n"
		"\tfloat fRadius = clamp((2.0 * fHalfTheta /\n"
		"\t\tfOneMinusHalfThetaSquared) /\n"
		"\t\tmax(afTangentHalfHorizontal, 0.000001), 0.0, 1.0);\n"
		"\tfloat fVerticalScale = (afTangentHalfHorizontal /\n"
		"\t\tfPaniniEdge) * (afDistance + 1.0) * fCosTheta /\n"
		"\t\t(afDistance + fCosTheta);\n"
		"\tfloat fSourceX = fOutputX < 0.0 ? -fRadius : fRadius;\n"
		"\tfloat fSourceY = clamp(fOutputY /\n"
		"\t\tmax(fVerticalScale, 1.0), -1.0, 1.0);\n"
		"\tvTexCoord.x = (fSourceX * 0.5 + 0.5) * avTextureSize.x;\n"
		"\tvTexCoord.y = (fSourceY * 0.5 + 0.5) * avTextureSize.y;\n"
		"\tif(afClampToActiveExtent > 0.5)\n"
		"\t{\n"
		"\t\tvec2 vMaxCoord = max(avTextureSize - vec2(0.5), vec2(0.5));\n"
		"\t\tvTexCoord = clamp(vTexCoord, vec2(0.5), vMaxCoord);\n"
		"\t}\n"
		"\tgl_FragColor = texture2DRect(diffuseMap, vTexCoord);\n"
		"}\n";

	iLowLevelGraphics *pLowLevel = mpGraphics->GetLowLevel();
	mpVertexShader = pLowLevel->CreateGpuShader("LuxUltrawideVertex",
		eGpuShaderType_Vertex);
	mpFragmentShader = pLowLevel->CreateGpuShader("LuxUltrawideFragment",
		eGpuShaderType_Fragment);
	if(mpVertexShader == NULL || mpFragmentShader == NULL ||
		mpVertexShader->CreateFromString(pVertexSource) == false ||
		mpFragmentShader->CreateFromString(pFragmentSource) == false)
	{
		Error("Could not create the ultrawide projection shaders.\n");
		return;
	}

	mpFragmentShader->AddSamplerUnit("diffuseMap", 0);
	mpProgram = mpGraphics->CreateGpuProgram("LuxUltrawideProjection");
	mpProgram->SetAutoDestroyShaders(false);
	mpProgram->SetShader(eGpuShaderType_Vertex, mpVertexShader);
	mpProgram->SetShader(eGpuShaderType_Fragment, mpFragmentShader);
	if(mpProgram->Link() == false)
	{
		Error("Could not link the ultrawide projection program.\n");
		mpGraphics->DestroyGpuProgram(mpProgram);
		mpProgram = NULL;
		return;
	}

	mpProgram->GetVariableAsId("afTangentHalfHorizontal",
		kVar_afUltrawideTangentHalfHorizontal);
	mpProgram->GetVariableAsId("avTextureSize", kVar_avUltrawideTextureSize);
	mpProgram->GetVariableAsId("afDistance", kVar_afUltrawideDistance);
	mpProgram->GetVariableAsId("afClampToActiveExtent",
		kVar_afUltrawideClampToActiveExtent);
}

//-----------------------------------------------------------------------

cLuxPostEffect_Ultrawide::~cLuxPostEffect_Ultrawide()
{
	// The inline shaders do not belong to cGpuShaderManager, so the program
	// must detach from them before they are deleted directly.
	if(mpProgram) mpGraphics->DestroyGpuProgram(mpProgram);
	hplDelete(mpVertexShader);
	hplDelete(mpFragmentShader);
}

//-----------------------------------------------------------------------

iTexture* cLuxPostEffect_Ultrawide::RenderEffect(iTexture *apInputTexture,
													 iFrameBuffer *apFinalTempBuffer)
{
	mpCurrentComposite->SetFlatProjection();
	mpCurrentComposite->SetBlendMode(eMaterialBlendMode_None);
	mpCurrentComposite->SetChannelMode(eMaterialChannelMode_RGBA);
	SetFinalFrameBuffer(apFinalTempBuffer);

	mpCurrentComposite->SetTexture(0, apInputTexture);
	mpCurrentComposite->SetProgram(mpProgram);
	if(mpProgram)
	{
		const cVector2f vScreenSize = mpLowLevelGraphics->GetScreenSizeFloat();
		const float fAspect = vScreenSize.y > 0 ? vScreenSize.x / vScreenSize.y : 1.0f;
		cCamera *pCamera = gpBase->mpMapHandler->GetViewport()->GetCamera();
		const float fTangentHalfHorizontal = pCamera != NULL
			? pCamera->GetAspect() * tan(pCamera->GetFOV() * 0.5f) : 0.0f;
		mpProgram->SetFloat(kVar_afUltrawideTangentHalfHorizontal,
			fTangentHalfHorizontal);
		mpProgram->SetFloat(kVar_afUltrawideDistance,
			LuxCalcUltrawidePaniniDistance(fAspect,
				fTangentHalfHorizontal));
		const bool bLogicalExtent =
			mpCurrentComposite->IsRenderingLogicalExtent();
		const cVector2l vTextureSize = bLogicalExtent
			? mpCurrentComposite->GetPostEffectTextureActiveSize(
				apInputTexture->GetSizeInt2D())
			: apInputTexture->GetSizeInt2D();
		mpProgram->SetVec2f(kVar_avUltrawideTextureSize,
			(float)vTextureSize.x, (float)vTextureSize.y);
		mpProgram->SetFloat(kVar_afUltrawideClampToActiveExtent,
			bLogicalExtent ? 1.0f : 0.0f);
	}

	DrawQuad(0, 1, apInputTexture, true);
	mpCurrentComposite->SetTextureRange(NULL, 1);
	return apFinalTempBuffer->GetColorBuffer(0)->ToTexture();
}


//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// POST EFFECT HANDLER
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxPostEffectHandler::cLuxPostEffectHandler() : iLuxUpdateable("LuxPostEffectHandler")
{
	cGraphics *pGraphics = gpBase->mpEngine->GetGraphics();
	cResources *pResources = gpBase->mpEngine->GetResources();

	///////////////////////
	// Create post effects
	mpInsanity = hplNew(cLuxPostEffect_Insanity, (pGraphics, pResources) );
	AddEffect(mpInsanity, 25);
	#if defined(__ANDROID__) || defined(HPL2_VITA)
	// Both distortion inputs start at zero. Avoid a neutral full-screen copy
	// until gameplay supplies a visible insanity effect. Vita fuses visible
	// distortion into the renderer-owned final composite instead.
	mpInsanity->SetActive(false);
	#if defined(HPL2_VITA)
	// Keep the legacy composite entry disabled. The renderer consumes the state
	// directly without adding another GXM scene.
	mpInsanity->SetDisabled(true);
	#endif
#else
	mpInsanity->SetActive(true);
#endif

	// Post effects run from highest to lowest priority. Remap the 3D world
	// before bloom, insanity, image trail, radial blur and sepia operate in
	// final display coordinates; the viewport GUI is still drawn afterwards.
	mpUltrawide = hplNew(cLuxPostEffect_Ultrawide, (pGraphics, pResources) );
	AddEffect(mpUltrawide, 1000);
	#if defined(HPL2_VITA)
	mpUltrawide->SetActive(false);
	mpUltrawide->SetDisabled(true);
	#else
	const cVector2f vScreenSize = pGraphics->GetLowLevel()->GetScreenSizeFloat();
	const float fAspect = vScreenSize.y > 0 ?
		vScreenSize.x / vScreenSize.y : 1.0f;
	cCamera *pCamera = gpBase->mpMapHandler->GetViewport()->GetCamera();
	const float fTangentHalfHorizontal = pCamera != NULL
		? pCamera->GetAspect() * tan(pCamera->GetFOV() * 0.5f) : 0.0f;
	mpUltrawide->SetActive(mpUltrawide->IsReady() &&
		LuxCalcUltrawidePaniniDistance(fAspect,
			fTangentHalfHorizontal) > 0.0f);
	#endif
}

//-----------------------------------------------------------------------

cLuxPostEffectHandler::~cLuxPostEffectHandler()
{
	STLDeleteAll(mvPostEffects);
}

//-----------------------------------------------------------------------

void cLuxPostEffectHandler::OnStart()
{

}

//-----------------------------------------------------------------------

void cLuxPostEffectHandler::Update(float afTimeStep)
{
	#if defined(HPL2_VITA)
	// The standard composite remains disabled. Active insanity effects still
	// advance through the common loop below and publish to the renderer-owned
	// fused pass exactly once per frame.
	mpUltrawide->SetActive(false);
	#else
	const cVector2f vScreenSize = gpBase->mpEngine->GetGraphics()->
		GetLowLevel()->GetScreenSizeFloat();
	const float fAspect = vScreenSize.y > 0 ?
		vScreenSize.x / vScreenSize.y : 1.0f;
	cCamera *pCamera = gpBase->mpMapHandler->GetViewport()->GetCamera();
	const float fTangentHalfHorizontal = pCamera != NULL
		? pCamera->GetAspect() * tan(pCamera->GetFOV() * 0.5f) : 0.0f;
	mpUltrawide->SetActive(mpUltrawide->IsReady() &&
		LuxCalcUltrawidePaniniDistance(fAspect,
			fTangentHalfHorizontal) > 0.0f);
	#endif

	for(size_t i=0; i<mvPostEffects.size(); ++i)
	{
		iLuxPostEffect *pPostEffect = mvPostEffects[i];

		#if defined(HPL2_VITA)
		// Disabled suppresses the legacy composite entry, but the renderer-owned
		// fused path still needs the authored animation clock while gameplay has
		// the insanity effect active.
		if(pPostEffect == mpInsanity)
		{
			if(mpInsanity->IsGameplayActive())
				mpInsanity->Update(afTimeStep);
			continue;
		}
		#endif
		if(pPostEffect->IsActive()) pPostEffect->Update(afTimeStep);
	}
}

//-----------------------------------------------------------------------

void cLuxPostEffectHandler::Reset()
{
	mpInsanity->Reset();
}

//-----------------------------------------------------------------------

void cLuxPostEffectHandler::LoadMainConfig()
{
	cConfigFile *pMainCfg = gpBase->mpMainConfig;

	#if defined(HPL2_VITA)
	(void)pMainCfg;
	// This flag controls only the legacy multi-pass object on Vita.
	mpInsanity->SetDisabled(true);
	#else
	mpInsanity->SetDisabled(pMainCfg->GetBool("Graphics", "PostEffectInsanity", true)==false);
	#endif

}

//-----------------------------------------------------------------------

void cLuxPostEffectHandler::SaveMainConfig()
{
	cConfigFile *pMainCfg = gpBase->mpMainConfig;

	pMainCfg->SetBool("Graphics", "PostEffectInsanity", mpInsanity->IsDisabled()==false);
}

//-----------------------------------------------------------------------

void cLuxPostEffectHandler::AddEffect(iLuxPostEffect *apPostEffect, int alPrio)
{
	mvPostEffects.push_back(apPostEffect);
	apPostEffect->SetActive(false);
	gpBase->mpMapHandler->GetViewport()->GetPostEffectComposite()->AddPostEffect(apPostEffect, alPrio);
}

//-----------------------------------------------------------------------
