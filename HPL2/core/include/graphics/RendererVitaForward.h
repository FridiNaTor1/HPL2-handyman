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
#include "graphics/VitaForwardLightUploadPolicy.h"
#include "graphics/VitaForwardLightSlotPolicy.h"
#include "graphics/VitaForwardPerformancePolicy.h"
#include "graphics/VitaForwardPostPolicy.h"
#include "math/Frustum.h"
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
#include "graphics/VitaForwardSolidTimingPolicy.h"
#include "graphics/VitaSelectiveLodPolicy.h"
#endif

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
	 * each solid object once with the strongest local point/spot light selected
	 * by the fixed hardware policy.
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
		 * out of the Vita path so the fixed renderer can bound its scene count and
		 * memory traffic.
		 */
		void SetInsanityPostEffect(iTexture *apAmpMap0, iTexture *apAmpMap1,
			iTexture *apZoomMap, float afTime, float afAnimationBlend,
			float afWaveAlpha, float afZoomAlpha);
		void SetImageTrailPostEffect(float afAmount);
		void ResetImageTrailPostEffect();
		void InvalidateImageTrailHistory();
		void SetRadialBlurPostEffect(float afSize, float afStartDistance);
		void SetSepiaPostEffect(iTexture *apColorMap, float afAmount);

#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		// DevLink A/B controls live only in diagnostics builds. They default to the
		// normal renderer behavior and are applied on the game/render thread.
		void SetTranslucentRenderingEnabledForDiagnostics(bool abEnabled)
		{
			mbTranslucentRenderingEnabledForDiagnostics = abEnabled;
		}
		bool GetTranslucentRenderingEnabledForDiagnostics() const
		{
			return mbTranslucentRenderingEnabledForDiagnostics;
		}
		void SetDirectLightEvaluationEnabledForDiagnostics(bool abEnabled)
		{
			mbDirectLightEvaluationEnabledForDiagnostics = abEnabled;
		}
		bool GetDirectLightEvaluationEnabledForDiagnostics() const
		{
			return mbDirectLightEvaluationEnabledForDiagnostics;
		}
		bool SetFastLightMathEnabledForDiagnostics(bool abEnabled)
		{
			if(abEnabled && mpForwardFastLightMathProgram == NULL) return false;
			mbFastLightMathEnabledForDiagnostics = abEnabled;
			return true;
		}
		bool GetFastLightMathEnabledForDiagnostics() const
		{
			return mbFastLightMathEnabledForDiagnostics;
		}
		bool GetFastLightMathAvailableForDiagnostics() const
		{
			return mpForwardFastLightMathProgram != NULL;
		}
		void SetSelectiveLodEnabledForDiagnostics(bool abEnabled);
		bool GetSelectiveLodEnabledForDiagnostics() const
		{
			return mbSelectiveLodEnabledForDiagnostics;
		}
		void SetCompositeGammaEnabledForDiagnostics(bool abEnabled)
		{
			mbCompositeGammaEnabledForDiagnostics = abEnabled;
		}
		bool GetCompositeGammaEnabledForDiagnostics() const
		{
			return mbCompositeGammaEnabledForDiagnostics;
		}
		void SetCompositeProbeEnabledForDiagnostics(bool abEnabled)
		{
			mbCompositeProbeEnabledForDiagnostics = abEnabled;
		}
		bool GetCompositeProbeEnabledForDiagnostics() const
		{
			return mbCompositeProbeEnabledForDiagnostics;
		}
		bool GetLastCompositeActiveForDiagnostics() const
		{
			return mbLastCompositeActiveForDiagnostics;
		}
		bool GetLastEffectsCompositeForDiagnostics() const
		{
			return mbLastEffectsCompositeForDiagnostics;
		}
		bool GetLastInternalEffectsResolveForDiagnostics() const
		{
			return mbLastInternalEffectsResolveForDiagnostics;
		}
		unsigned int GetLastCompositePreFenceUsForDiagnostics() const
		{
			return mlLastCompositePreFenceUsForDiagnostics;
		}
		unsigned int GetLastCompositeFenceUsForDiagnostics() const
		{
			return mlLastCompositeFenceUsForDiagnostics;
		}
		float GetRadialBlurSizeForDiagnostics() const
		{
			return mfRadialBlurSize;
		}
		float GetInsanityWaveAlphaForDiagnostics() const
		{
			return mfInsanityWaveAlpha;
		}
		float GetInsanityZoomAlphaForDiagnostics() const
		{
			return mfInsanityZoomAlpha;
		}
		float GetSepiaAmountForDiagnostics() const
		{
			return mfSepiaAmount;
		}
		float GetImageTrailAmountForDiagnostics() const
		{
			return mfImageTrailAmount;
		}
		bool GetImageTrailActiveForDiagnostics() const
		{
			return mpImageTrailAccumProgram != NULL &&
				mpImageTrailHistoryTexture != NULL &&
				mpImageTrailHistoryFrameBuffer != NULL &&
				mfImageTrailAmount > 0.0001f;
		}
		bool GetImageTrailHistoryReadyForDiagnostics() const
		{
			return GetImageTrailActiveForDiagnostics() &&
				!mbImageTrailHistoryNeedsClear;
		}
		bool GetImageTrailHistoryNeedsClearForDiagnostics() const
		{
			return mbImageTrailHistoryNeedsClear;
		}
		unsigned int GetSceneWidthForDiagnostics() const
		{
			return static_cast<unsigned int>(mPerformanceSettings.mlSceneWidth);
		}
		unsigned int GetSceneHeightForDiagnostics() const
		{
			return static_cast<unsigned int>(mPerformanceSettings.mlSceneHeight);
		}
		unsigned int GetLastSuppressedTranslucentObjectCountForDiagnostics() const
		{
			return mlLastSuppressedTranslucentObjectCount;
		}
		unsigned int GetLastDirectLightObjectCountForDiagnostics() const
		{
			return mlLastDirectLightObjectCount;
		}
		unsigned int GetLastSuppressedDirectLightObjectCountForDiagnostics() const
		{
			return mlLastSuppressedDirectLightObjectCount;
		}
		unsigned int GetLastFastLightMathObjectCountForDiagnostics() const
		{
			return mlLastFastLightMathObjectCount;
		}
		unsigned int GetLastSelectiveLodDecalCandidateCountForDiagnostics() const
		{
			return mlLastSelectiveLodDecalCandidateCount;
		}
		unsigned int GetLastSelectiveLodDecalFadedCountForDiagnostics() const
		{
			return mlLastSelectiveLodDecalFadedCount;
		}
		unsigned int GetLastSelectiveLodDecalCulledCountForDiagnostics() const
		{
			return mlLastSelectiveLodDecalCulledCount;
		}
		unsigned int GetLastSelectiveLodParticleCandidateCountForDiagnostics() const
		{
			return mlLastSelectiveLodParticleCandidateCount;
		}
		unsigned int GetLastSelectiveLodParticleFadedCountForDiagnostics() const
		{
			return mlLastSelectiveLodParticleFadedCount;
		}
		unsigned int GetLastSelectiveLodParticleCulledCountForDiagnostics() const
		{
			return mlLastSelectiveLodParticleCulledCount;
		}
#endif

		// Main-thread diagnostics sampled by the optional Vita DevLink. Solid-pass
		// subphases are rotating sparse estimates; the full-pass counter is direct.
		// All counters remain plain because the renderer and sampler run on the same
		// game thread, and release builds pay no timer cost.
		unsigned int GetLastRenderListSetupUsForPreview() const
		{
			return mlLastRenderListSetupUs;
		}
		unsigned int GetLastLightListBuildUsForPreview() const
		{
			return mlLastLightListBuildUs;
		}
		unsigned int GetLastSolidPassUsForPreview() const
		{
			return mlLastSolidPassUs;
		}
		unsigned int GetLastSolidMaterialUsForPreview() const
		{
			return mlLastSolidMaterialUs;
		}
		unsigned int GetLastSolidLightSelectionUsForPreview() const
		{
			return mlLastSolidLightSelectionUs;
		}
		unsigned int GetLastSolidProgramChoiceUsForPreview() const
		{
			return mlLastSolidProgramChoiceUs;
		}
		unsigned int GetLastSolidSetupUsForPreview() const
		{
			return mlLastSolidSetupUs;
		}
		unsigned int GetLastSolidLightUploadUsForPreview() const
		{
			return mlLastSolidLightUploadUs;
		}
		unsigned int GetLastSolidDrawUsForPreview() const
		{
			return mlLastSolidDrawUs;
		}
		unsigned int GetLastSolidEmissionUsForPreview() const
		{
			return mlLastSolidEmissionUs;
		}
		unsigned int GetLastDecalPassUsForPreview() const
		{
			return mlLastDecalPassUs;
		}
		unsigned int GetLastTranslucentPassUsForPreview() const
		{
			return mlLastTranslucentPassUs;
		}
		unsigned int GetLastPostProcessUsForPreview() const
		{
			return mlLastPostProcessUs;
		}
		unsigned int GetLastSolidObjectCountForPreview() const
		{
			return mlLastSolidObjectCount;
		}
		unsigned int GetLastTranslucentObjectCountForPreview() const
		{
			return mlLastTranslucentObjectCount;
		}
		unsigned int GetLastVisibleLightCountForPreview() const
		{
			return mlLastVisibleLightCount;
		}

	private:
		enum { kMaxForwardLights = 4 };

		struct cForwardProgramVars
		{
			cForwardProgramVars();

			int mlHasDiffuse;
			int mlHasNormal;
			int mlHasSpecular;
			int mlAuxMode;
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
			int mlActiveLightCount;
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

			int mlInverseGamma;
		};

		struct cSceneEffectsCompositeProgramVars
		{
			cSceneEffectsCompositeProgramVars();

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

		struct cFrameExpandedSpotEnvelopeRef
		{
			cFrameExpandedSpotEnvelopeRef()
				: mfSelectionRadius(0.0f), mlFrustumIndex(-1),
				  mbPrepared(false)
			{
			}

			float mfSelectionRadius;
			int mlFrustumIndex;
			bool mbPrepared;
		};

		struct cLightSlotCacheEntry
		{
			struct cCachedStaticCandidate
			{
				cCachedStaticCandidate()
					: mlStaticStateIndex(0), mlGameplayPriority(0),
					  mfScore(0.0f)
				{
				}

				unsigned int mlStaticStateIndex;
				int mlGameplayPriority;
				float mfScore;
			};

			cLightSlotCacheEntry()
				: mlLastTouchedFrame(-1), mlStaticLightRevision(0),
				  mbObjectSignatureSet(false),
				  mbObjectBoundsSet(false), mbStaticInfluenceReady(false)
			{
			}

			cVitaForwardLightSlotPolicy mPolicy;
			std::vector<cCachedStaticCandidate> mvStaticCandidates;
			std::vector<unsigned int> mvStaticBoxStateIndices;
			cVitaForwardObjectBoundsState mObjectBounds;
			cVitaForwardRenderableCacheIdentity mObjectIdentity;
			int mlLastTouchedFrame;
			unsigned int mlStaticLightRevision;
			bool mbObjectSignatureSet;
			bool mbObjectBoundsSet;
			bool mbStaticInfluenceReady;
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
		void ResolveTransProgramVariables(iGpuProgram *apProgram,
			cTransProgramVars& aVars);
		void ResolveSkyBoxProgramVariables();
		void ResolvePostProgramVariables();
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		void ResolveShadowProgramVariables();
#endif

		void BuildFrameLightLists();
		void BuildFrameLightUploadPacket(iLight *apLight,
			unsigned int alStableOrder,
			cVitaForwardFrameLightUploadPacket& aPacket);
		void PrepareLightCacheEntry(iRenderable *apObject,
			const cVitaForwardObjectBoundsState& aObjectBounds,
			cLightSlotCacheEntry& aCache);
		bool FrameLightEntryIntersectsObject(
			const cVitaForwardLightBroadPhaseEntry& aEntry,
			iRenderable *apObject);
		void CacheStaticLightCandidate(
			const cVitaForwardLightBroadPhaseEntry& aEntry,
			iRenderable *apObject, cBoundingVolume *apObjectBounds,
			cLightSlotCacheEntry& aCache);
		void RebuildStaticLightInfluence(iRenderable *apObject,
			cBoundingVolume *apObjectBounds,
			const cVitaForwardObjectBoundsState& aObjectBoundsState,
			cLightSlotCacheEntry& aCache);
		void GatherLiveLightCandidates(iRenderable *apObject,
			cBoundingVolume *apObjectBounds,
			const cVitaForwardObjectBoundsState& aObjectBoundsState,
			bool abDynamicOnly);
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
		void SetupTransFog(iGpuProgram *apProgram,
			const cTransProgramVars& aVars);
		void SetupMaterialUv(cMaterial *apMaterial);
		void RenderSolidObjects();
		void RenderSkyBox();
		void RenderEmissionPass(iRenderable *apObject, cMaterial *apMaterial);
		void RenderLitDecal(iRenderable *apObject, cMaterial *apMaterial,
			float afPresentationOpacity);
		void RenderDecals();
		void RenderTranslucent();
		cMatrixf *GetTranslucentObjectMatrix(iRenderable *apObject);
		void DrawFallbackObject(iRenderable *apObject, cMaterial *apMaterial,
			bool abUseObjectMatrix);

		bool CreateScenePostResources();
		void DestroyScenePostResources();
		bool BeginScenePostProcess();
		void RunScenePostProcess();
		bool SetScenePostFrameBuffer(iFrameBuffer *apFrameBuffer,
			bool abRequestedDisplayTarget);
		void SetupScenePostDraw(iGpuProgram *apProgram);
		void DrawSceneComposite(iTexture *apSceneTexture = NULL,
			bool abRecordDiagnostics = true);
		void DrawSceneEffectsComposite(iTexture *apSceneTexture = NULL,
			bool abApplyDistortion = true,
			bool abApplyFinalGamma = true);
		void DrawImageTrailAccumulation(float afSourceAlpha);
		bool HasVisibleSceneEffects() const;
		bool HasVisibleImageTrail() const;
		void InvalidateWorldCaches();
		void FailScenePostProcess(const char *apStage,
			bool abAttemptVisibleComposite);
		float GetSceneInverseGamma() const;
		int GetMaximumActiveLights() const;

		iGpuProgram *mpForwardProgram;
		iGpuShader *mpForwardVertexShader;
		iGpuShader *mpForwardFragmentShader;
		cForwardProgramVars mForwardVars;
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		iGpuProgram *mpForwardFastLightMathProgram;
		iGpuShader *mpForwardFastLightMathVertexShader;
		iGpuShader *mpForwardFastLightMathFragmentShader;
		cForwardProgramVars mForwardFastLightMathVars;
#endif
		iGpuProgram *mpForwardSharedDiffuseAlphaProgram;
		iGpuShader *mpForwardSharedDiffuseAlphaVertexShader;
		iGpuShader *mpForwardSharedDiffuseAlphaFragmentShader;
		cForwardProgramVars mForwardSharedDiffuseAlphaVars;
		iGpuProgram *mpLitDecalProgram;
		iGpuShader *mpLitDecalVertexShader;
		iGpuShader *mpLitDecalFragmentShader;
		cForwardProgramVars mLitDecalVars;
		iGpuProgram *mpActiveForwardProgram;
		cForwardProgramVars *mpActiveForwardVars;

		iGpuProgram *mpTransProgram;
		iGpuShader *mpTransVertexShader;
		iGpuShader *mpTransFragmentShader;
		cTransProgramVars mTransVars;
		iGpuProgram *mpTransAddProgram;
		iGpuShader *mpTransAddVertexShader;
		iGpuShader *mpTransAddFragmentShader;
		cTransProgramVars mTransAddVars;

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
		iTexture *mpSceneEffectsResolveTexture;
		iFrameBuffer *mpSceneEffectsResolveFrameBuffer;
		iVertexBuffer *mpScenePostQuad;
		bool mbScenePostResourcesReady;
		bool mbScenePostFrameActive;
		bool mbLoggedScenePostFailure;
		bool mbLoggedInternalEffectsResolveFailure;
		bool mbSkipImageTrailAccumulationThisFrame;
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		cVitaSelectiveLodDecision EvaluateSelectiveLodForDiagnostics(
			iRenderable *apObject, eVitaSelectiveLodKind aKind);
		void PruneSelectiveLodHistoryForDiagnostics();
		typedef std::map<iRenderable*, cVitaSelectiveLodHistory>
			tVitaSelectiveLodHistoryMap;

		bool mbTranslucentRenderingEnabledForDiagnostics;
		bool mbDirectLightEvaluationEnabledForDiagnostics;
		bool mbFastLightMathEnabledForDiagnostics;
		bool mbSelectiveLodEnabledForDiagnostics;
		bool mbCompositeGammaEnabledForDiagnostics;
		bool mbCompositeProbeEnabledForDiagnostics;
		bool mbLastCompositeActiveForDiagnostics;
		bool mbLastEffectsCompositeForDiagnostics;
		bool mbLastInternalEffectsResolveForDiagnostics;
		unsigned int mlLastCompositePreFenceUsForDiagnostics;
		unsigned int mlLastCompositeFenceUsForDiagnostics;
		unsigned int mlLastSuppressedTranslucentObjectCount;
		unsigned int mlLastDirectLightObjectCount;
		unsigned int mlLastSuppressedDirectLightObjectCount;
		unsigned int mlLastFastLightMathObjectCount;
		unsigned int mlLastSelectiveLodDecalCandidateCount;
		unsigned int mlLastSelectiveLodDecalFadedCount;
		unsigned int mlLastSelectiveLodDecalCulledCount;
		unsigned int mlLastSelectiveLodParticleCandidateCount;
		unsigned int mlLastSelectiveLodParticleFadedCount;
		unsigned int mlLastSelectiveLodParticleCulledCount;
		tVitaSelectiveLodHistoryMap mSelectiveLodHistory;
		int mlLastSelectiveLodPruneFrame;
#endif

#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		iGpuProgram *mpForwardShadowProgram;
		iGpuShader *mpForwardShadowVertexShader;
		iGpuShader *mpForwardShadowFragmentShader;
		cForwardProgramVars mForwardShadowVars;
		iGpuProgram *mpForwardShadowGoboProgram;
		iGpuShader *mpForwardShadowGoboVertexShader;
		iGpuShader *mpForwardShadowGoboFragmentShader;
		cForwardProgramVars mForwardShadowGoboVars;
		iGpuProgram *mpLitDecalShadowProgram;
		iGpuShader *mpLitDecalShadowVertexShader;
		iGpuShader *mpLitDecalShadowFragmentShader;
		cForwardProgramVars mLitDecalShadowVars;
		iGpuProgram *mpLitDecalShadowGoboProgram;
		iGpuShader *mpLitDecalShadowGoboVertexShader;
		iGpuShader *mpLitDecalShadowGoboFragmentShader;
		cForwardProgramVars mLitDecalShadowGoboVars;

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
		std::vector<cVitaForwardFrameLightUploadPacket>
			mvFrameLightUploadPackets;
		std::vector<cVitaForwardLightBroadPhaseEntry>
			mvFrameLocalLightBroadPhaseStable;
		std::vector<cVitaForwardLightBroadPhaseEntry>
			mvFrameLocalLightBroadPhase;
		std::vector<cVitaForwardLightBroadPhaseEntry>
			mvFrameStaticLocalLightBroadPhaseStable;
		std::vector<cVitaForwardLightBroadPhaseEntry>
			mvFrameStaticLocalLightBroadPhase;
		std::vector<cVitaForwardLightBroadPhaseEntry>
			mvFrameDynamicLocalLightBroadPhaseStable;
		std::vector<cVitaForwardLightBroadPhaseEntry>
			mvFrameDynamicLocalLightBroadPhase;
		std::vector<unsigned int> mvFrameLocalLightStaticStateIndices;
		std::vector<unsigned int> mvFrameStaticLightLocalStableOrders;
		std::vector<const cVitaForwardLightBroadPhaseEntry*>
			mvLightBroadPhaseScratch;
		std::vector<cFrameExpandedSpotEnvelopeRef>
			mvFrameExpandedSpotEnvelopeRefs;
		std::vector<cFrustum> mvFrameExpandedSpotEnvelopes;
		std::vector<cLightBox*> mvFrameBoxLights;
		std::vector<unsigned int> mvFrameBoxStaticStateIndices;
		std::vector<cLightSlotCandidate> mvLightSelectionScratch;
		std::vector<cLightSlotCandidate> mvDynamicLightSelectionScratch;
		std::vector<cVitaForwardStaticLightState> mvStaticLightStateSnapshot;
		std::vector<cVitaForwardStaticLightState> mvStaticLightStateScratch;
		tLightSlotCache mLightSlotCache;
		cWorld *mpLightSlotWorld;
		int mlLastLightSlotPruneFrame;
		unsigned int mlFrameLightUploadGeneration;
		unsigned int mlStaticLightRevision;

		bool mbForwardProgramReady;
		bool mbTransProgramReady;
		bool mbSkyBoxProgramReady;
		bool mbLoggedFallback;
		bool mbLoggedUnsupportedMaterials;
		bool mbLoggedFirstVisibleScene;
		unsigned int mlLastRenderListSetupUs;
		unsigned int mlLastLightListBuildUs;
		unsigned int mlLastSolidPassUs;
		unsigned int mlLastSolidMaterialUs;
		unsigned int mlLastSolidLightSelectionUs;
		unsigned int mlLastSolidProgramChoiceUs;
		unsigned int mlLastSolidSetupUs;
		unsigned int mlLastSolidLightUploadUs;
		unsigned int mlLastSolidDrawUs;
		unsigned int mlLastSolidEmissionUs;
		unsigned int mlLastDecalPassUs;
		unsigned int mlLastTranslucentPassUs;
		unsigned int mlLastPostProcessUs;
		unsigned int mlLastSolidObjectCount;
		unsigned int mlLastTranslucentObjectCount;
		unsigned int mlLastVisibleLightCount;
		cMatrixf m_mtxParticleInverseView;
		cMatrixf m_mtxParticleIdentity;
		bool mbParticleInverseViewReady;

		cVitaForwardPerformanceSettings mPerformanceSettings;
	};

}

#endif // HPL_RENDERER_VITA_FORWARD_H
