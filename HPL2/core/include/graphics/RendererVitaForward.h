/*
 * Copyright © 2026 HPL2-handyman contributors
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef HPL_RENDERER_VITA_FORWARD_H
#define HPL_RENDERER_VITA_FORWARD_H

#include "graphics/Renderer.h"
#include "graphics/VitaForwardFalloffPolicy.h"
#include "graphics/VitaForwardGoboPolicy.h"
#include "graphics/VitaForwardLightBroadPhasePolicy.h"
#include "graphics/VitaForwardLightSlotPolicy.h"
#include "graphics/VitaForwardPostPolicy.h"

#include <map>

namespace hpl {

	class cBoundingVolume;
	class iDepthStencilBuffer;
	class iFrameBuffer;
	class cLightBox;
	class cLightSpot;
	class iGpuProgram;
	class iGpuShader;
	class iLight;
	class iRenderable;
	class iVertexBuffer;

	/**
	 * Bounded native-GXM forward renderer for the PS Vita.
	 *
	 * The Vita's bounded memory and tile-based GPU make HPL2's full deferred
	 * renderer impractical. Rendering each G-buffer attachment as a separate pass
	 * would multiply geometry and bandwidth costs, so this native-GXM path shades
	 * each solid object once with up to four stable strongest local point/spot
	 * lights.
	 * Intersecting box lights are folded into a per-object ambient term in their
	 * authored priority order.
	 */
	class cRendererVitaForward : public iRenderer
	{
	public:
		cRendererVitaForward(cGraphics *apGraphics, cResources *apResources);
		~cRendererVitaForward();

		bool LoadData();
		void DestroyData();
		void OnWorldChanged();

		/*
		 * Feed the renderer-owned bounded screen-effect path.  These
		 * setters deliberately keep the legacy multi-pass post-effect composite
		 * out of the Vita path: a shadow refresh plus scene color and bloom already
		 * consumes the hardware-safe eight-scene budget.
		 */
		void SetInsanityPostEffect(iTexture *apAmpMap0, iTexture *apAmpMap1,
			iTexture *apZoomMap, float afTime, float afAnimationBlend,
			float afWaveAlpha, float afZoomAlpha);
		void SetImageTrailPostEffect(float afAmount);
		void ResetImageTrailPostEffect();
		void InvalidateImageTrailHistory();
		void SetRadialBlurPostEffect(float afSize, float afStartDistance);
		void SetSepiaPostEffect(iTexture *apColorMap, float afAmount);

	private:
		enum { kMaxForwardLights = 4 };

		struct cForwardProgramVars
		{
			cForwardProgramVars();

			int mlHasDiffuse;
			int mlHasNormal;
			int mlHasSpecular;
			int mlAuxMode;
			int mlAlphaLimit;
			int mlIlluminationAmount;
			int mlCoverage;
			int mlEmissionOnly;
			int mlUvMatrix;
			int mlBoxAmbient;
			int mlFogEnabled;
			int mlFogStartLength;
			int mlFogColor;
			int mlFogFalloff;
			int mlInverseGamma;
			int mlLightFalloffModes;
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
			int mlShadowActive;
			int mlShadowLightIndex;
			int mlShadowViewProjection;
#endif
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
			int mlHasCubeMap;
			int mlHasCubeMapAlpha;
			int mlFresnelBiasPower;
			int mlInverseViewRotation;
#endif
			int mlLightPositionRadius[kMaxForwardLights];
			int mlLightColor[kMaxForwardLights];
			int mlLightDirectionCone[kMaxForwardLights];
		};

		struct cTransProgramVars
		{
			cTransProgramVars();

			int mlHasDiffuse;
			int mlAlpha;
			int mlBlendMode;
			int mlAlphaLimit;
			int mlCoverage;
			int mlFogEnabled;
			int mlFogStartLength;
			int mlFogColor;
			int mlFogFalloff;
			int mlInverseGamma;
		};

		struct cSkyBoxProgramVars
		{
			cSkyBoxProgramVars();

			int mlColor;
			int mlInverseGamma;
		};

		struct cBloomThresholdProgramVars
		{
			cBloomThresholdProgramVars();

			int mlSourceTexel;
		};

		struct cBloomBlurProgramVars
		{
			cBloomBlurProgramVars();

			int mlTexelStep;
		};

		struct cSceneCompositeProgramVars
		{
			cSceneCompositeProgramVars();

			int mlBloomIntensity;
			int mlInverseGamma;
		};

		struct cSceneEffectsCompositeProgramVars
		{
			cSceneEffectsCompositeProgramVars();

			int mlBloomIntensity;
			int mlInverseGamma;
			int mlSceneTexel;
			int mlDistortionTimeBlend;
			int mlDistortionAlpha;
			int mlRadialBlur;
			int mlSepiaAmount;
		};

		struct cImageTrailAccumProgramVars
		{
			cImageTrailAccumProgramVars();

			int mlBloomIntensity;
			int mlSceneTexel;
			int mlDistortionTimeBlend;
			int mlDistortionAlpha;
			int mlSourceAlpha;
		};

#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		struct cShadowProgramVars
		{
			cShadowProgramVars();

			int mlHasAlpha;
			int mlCoverage;
			int mlUvMatrix;
		};
#endif

		struct cSelectedLight
		{
			cSelectedLight();

			iLight *mpLight;
			int mlGameplayPriority;
			float mfScore;
			int mlStableOrder;
		};

		struct cLightSlotCacheEntry
		{
			cLightSlotCacheEntry()
				: mlLastTouchedFrame(-1), mlObjectUniqueId(-1),
				  mlObjectRenderType(-1), mpObjectVertexBuffer(NULL),
				  mbObjectSignatureSet(false)
			{
			}

			cVitaForwardLightSlotPolicy mPolicy;
			int mlLastTouchedFrame;
			int mlObjectUniqueId;
			int mlObjectRenderType;
			const void *mpObjectVertexBuffer;
			bool mbObjectSignatureSet;
		};

		typedef std::map<iRenderable*, cLightSlotCacheEntry>
			tLightSlotCache;
		typedef cVitaForwardLightSlotPolicy::cCandidate
			cLightSlotCandidate;

		void CopyToFrameBuffer();
		void SetupRenderList();
		void RenderObjects();

		bool CreatePrograms();
		iGpuProgram *CreateInlineProgram(const tString& asName,
			iGpuShader **appVertexShader, iGpuShader **appFragmentShader);
		void DestroyInlineProgram(iGpuProgram *&apProgram,
			iGpuShader *&apVertexShader, iGpuShader *&apFragmentShader);
		void ResolveForwardProgramVariables(iGpuProgram *apProgram,
			cForwardProgramVars& aVars);
		void ResolveTransProgramVariables();
		void ResolveSkyBoxProgramVariables();
		void ResolvePostProgramVariables();
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		void ResolveShadowProgramVariables();
#endif

		void BuildFrameLightLists();
		void SelectLightsForObject(iRenderable *apObject,
			cSelectedLight *apSelectedLights, int& alSelectedCount,
			cColor& aBoxAmbient);
		float CalculateLightScore(iLight *apLight,
			cBoundingVolume *apObjectBounds) const;
		float CalculateObjectLightLevel(iRenderable *apObject) const;
		void UploadObjectLights(const cSelectedLight *apSelectedLights,
			int alSelectedCount, const cColor& aBoxAmbient);

#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		bool CreateShadowResources();
		void DestroyShadowResources();
		void SelectFrameShadowLight();
		void RenderFrameShadowMap();
		void RenderShadowCastersToColor(cLightSpot *apLight);
		int FindSelectedShadowLight(const cSelectedLight *apSelectedLights,
			int alSelectedCount) const;
		iTexture *FindSelectedSpotGobo(
			const cSelectedLight *apSelectedLights, int alSelectedCount,
			int alShadowLightIndex, int& alGoboLightIndex) const;
		void UploadObjectSpotProjection(cLightSpot *apProjectionLight,
			int alLightIndex, bool abUseShadow);
#endif

		void ActivateForwardProgram(iGpuProgram *apProgram,
			cForwardProgramVars *apVars);
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
		bool MaterialUsesAuthoredCubeMap(cMaterial *apMaterial) const;
		void UploadMaterialCubeMap(cMaterial *apMaterial);
#endif
		void SetupForwardFog();
		void SetupTransFog();
		void SetupMaterialUv(cMaterial *apMaterial);
		void RenderSolidObjects();
		void RenderSkyBox();
		void RenderEmissionPass(iRenderable *apObject, cMaterial *apMaterial);
		void RenderLitDecal(iRenderable *apObject, cMaterial *apMaterial);
		void RenderDecals();
		void RenderTranslucent();
		void DrawFallbackObject(iRenderable *apObject, cMaterial *apMaterial,
			bool abUseObjectMatrix);

		bool CreateScenePostResources();
		void DestroyScenePostResources();
		bool BeginScenePostProcess();
		void RunScenePostProcess();
		bool SetScenePostFrameBuffer(iFrameBuffer *apFrameBuffer,
			bool abRequestedDisplayTarget);
		void SetupScenePostDraw(iGpuProgram *apProgram);
		void DrawSceneComposite(float afBloomIntensity,
			iTexture *apSceneTexture = NULL);
		void DrawSceneEffectsComposite(float afBloomIntensity,
			iTexture *apSceneTexture = NULL,
			bool abApplyDistortion = true);
		void DrawImageTrailAccumulation(float afBloomIntensity,
			float afSourceAlpha);
		bool HasVisibleSceneEffects() const;
		bool HasVisibleImageTrail() const;
		void InvalidateWorldCaches();
		void FailScenePostProcess(const char *apStage,
			bool abAttemptVisibleComposite);
		float GetSceneInverseGamma() const;

		iGpuProgram *mpForwardProgram;
		iGpuShader *mpForwardVertexShader;
		iGpuShader *mpForwardFragmentShader;
		cForwardProgramVars mForwardVars;
		iGpuProgram *mpActiveForwardProgram;
		cForwardProgramVars *mpActiveForwardVars;

		iGpuProgram *mpTransProgram;
		iGpuShader *mpTransVertexShader;
		iGpuShader *mpTransFragmentShader;
		cTransProgramVars mTransVars;

		iGpuProgram *mpSkyBoxProgram;
		iGpuShader *mpSkyBoxVertexShader;
		iGpuShader *mpSkyBoxFragmentShader;
		cSkyBoxProgramVars mSkyBoxVars;

		iGpuProgram *mpBloomThresholdProgram;
		iGpuShader *mpBloomThresholdVertexShader;
		iGpuShader *mpBloomThresholdFragmentShader;
		cBloomThresholdProgramVars mBloomThresholdVars;

		iGpuProgram *mpBloomBlurProgram;
		iGpuShader *mpBloomBlurVertexShader;
		iGpuShader *mpBloomBlurFragmentShader;
		cBloomBlurProgramVars mBloomBlurVars;

		iGpuProgram *mpSceneCompositeProgram;
		iGpuShader *mpSceneCompositeVertexShader;
		iGpuShader *mpSceneCompositeFragmentShader;
		cSceneCompositeProgramVars mSceneCompositeVars;

		iGpuProgram *mpSceneEffectsCompositeProgram;
		iGpuShader *mpSceneEffectsCompositeVertexShader;
		iGpuShader *mpSceneEffectsCompositeFragmentShader;
		cSceneEffectsCompositeProgramVars mSceneEffectsCompositeVars;

		iGpuProgram *mpImageTrailAccumProgram;
		iGpuShader *mpImageTrailAccumVertexShader;
		iGpuShader *mpImageTrailAccumFragmentShader;
		cImageTrailAccumProgramVars mImageTrailAccumVars;

		iTexture *mpInsanityAmpMap[2];
		iTexture *mpInsanityZoomMap;
		iTexture *mpSepiaColorMap;
		float mfInsanityTime;
		float mfInsanityAnimationBlend;
		float mfInsanityWaveAlpha;
		float mfInsanityZoomAlpha;
		float mfRadialBlurSize;
		float mfRadialBlurStartDistance;
		float mfSepiaAmount;
		float mfImageTrailAmount;
		float mfImageTrailPendingFrameTime;
		bool mbImageTrailHistoryNeedsClear;
		cWorld *mpImageTrailWorld;

		iTexture *mpSceneColorTexture;
		iFrameBuffer *mpSceneFrameBuffer;
		iDepthStencilBuffer *mpSceneDepthBuffer;
		iTexture *mpBloomTextures[2];
		iFrameBuffer *mpBloomFrameBuffers[2];
		iTexture *mpImageTrailHistoryTexture;
		iFrameBuffer *mpImageTrailHistoryFrameBuffer;
		iVertexBuffer *mpScenePostQuad;
		bool mbScenePostResourcesReady;
		bool mbScenePostFrameActive;
		bool mbLoggedScenePostFailure;
		bool mbSkipImageTrailAccumulationThisFrame;

#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		iGpuProgram *mpForwardShadowProgram;
		iGpuShader *mpForwardShadowVertexShader;
		iGpuShader *mpForwardShadowFragmentShader;
		cForwardProgramVars mForwardShadowVars;
		iGpuProgram *mpForwardShadowGoboProgram;
		iGpuShader *mpForwardShadowGoboVertexShader;
		iGpuShader *mpForwardShadowGoboFragmentShader;
		cForwardProgramVars mForwardShadowGoboVars;

		iGpuProgram *mpShadowProgram;
		iGpuShader *mpShadowVertexShader;
		iGpuShader *mpShadowFragmentShader;
		cShadowProgramVars mShadowVars;

		iTexture *mpShadowColorTexture;
		iFrameBuffer *mpShadowFrameBuffer;
		iDepthStencilBuffer *mpShadowDepthBuffer;
		cShadowMapData mShadowCache;
		cLightSpot *mpFrameShadowLight;
		cWorld *mpShadowWorld;
		int mlLastShadowRenderFrame;
		int mlShadowTransitionStartFrame;
		bool mbShadowResourcesReady;
		bool mbFrameShadowReady;
		bool mbShadowRefreshWonPreviousImageTrailFrame;
		cMatrixf mtxCapturedShadowViewProjection;
#endif

#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
		iGpuProgram *mpForwardCubeProgram;
		iGpuShader *mpForwardCubeVertexShader;
		iGpuShader *mpForwardCubeFragmentShader;
		cForwardProgramVars mForwardCubeVars;
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		iGpuProgram *mpForwardShadowCubeProgram;
		iGpuShader *mpForwardShadowCubeVertexShader;
		iGpuShader *mpForwardShadowCubeFragmentShader;
		cForwardProgramVars mForwardShadowCubeVars;
#endif
		bool mbCubeReflectionReady;
#endif

		std::vector<iLight*> mvFrameLocalLights;
		std::vector<cVitaForwardLightBroadPhaseEntry>
			mvFrameLocalLightBroadPhase;
		std::vector<const cVitaForwardLightBroadPhaseEntry*>
			mvLightBroadPhaseScratch;
		std::vector<cLightBox*> mvFrameBoxLights;
		std::vector<cLightSlotCandidate> mvLightSelectionScratch;
		tLightSlotCache mLightSlotCache;
		cWorld *mpLightSlotWorld;
		int mlLastLightSlotPruneFrame;

		bool mbForwardProgramReady;
		bool mbTransProgramReady;
		bool mbSkyBoxProgramReady;
		bool mbLoggedFallback;
		bool mbLoggedUnsupportedMaterials;
		bool mbLoggedFirstVisibleScene;
	};

}

#endif // HPL_RENDERER_VITA_FORWARD_H
