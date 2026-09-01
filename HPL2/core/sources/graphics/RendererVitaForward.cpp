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

#include "graphics/RendererVitaForward.h"

#include "graphics/GPUProgram.h"
#include "graphics/GPUShader.h"
#include "graphics/FrameBuffer.h"
#include "graphics/Graphics.h"
#include "graphics/LowLevelGraphics.h"
#include "graphics/Material.h"
#include "graphics/MaterialType.h"
#include "graphics/MaterialType_BasicSolid.h"
#include "graphics/MaterialType_BasicTranslucent.h"
#include "graphics/PostEffect_ImageTrail.h"
#include "graphics/RenderList.h"
#include "graphics/Renderable.h"
#include "graphics/Texture.h"
#include "graphics/VitaForwardDecalPolicy.h"
#include "graphics/VitaForwardShadowPolicy.h"
#include "graphics/VertexBuffer.h"
#include "impl/VitaGxmForwardProgramPolicy.h"

#if defined(HPL2_VITA)
#include "impl/LowLevelGraphicsVitaGxm.h"
#include "impl/TextureVitaGxm.h"
#include "impl/VitaGxmForwardShaderSources.h"
#endif

#include "math/BoundingVolume.h"
#include "math/Frustum.h"
#include "math/Math.h"

#include "scene/BillBoard.h"
#include "scene/Light.h"
#include "scene/LightBox.h"
#include "scene/LightSpot.h"
#include "scene/ParticleEmitter.h"
#include "scene/RenderableContainer.h"
#include "scene/World.h"

#include "system/LowLevelSystem.h"
#include "system/MemoryManager.h"
#include "system/String.h"

#include <algorithm>
#include <cmath>

#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
#include <psp2/kernel/threadmgr/thread.h>
#endif

namespace hpl {

	namespace
	{
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		unsigned int VitaForwardElapsedUs(SceUInt64 alStart)
		{
			const SceUInt64 end = sceKernelGetSystemTimeWide();
			const SceUInt64 elapsed = end >= alStart ? end - alStart : 0;
			return elapsed > 0xFFFFFFFFull
				? 0xFFFFFFFFu : static_cast<unsigned int>(elapsed);
		}

		unsigned int VitaForwardLapUs(SceUInt64& alStart)
		{
			const SceUInt64 end = sceKernelGetSystemTimeWide();
			const SceUInt64 elapsed = end >= alStart ? end - alStart : 0;
			alStart = end;
			return elapsed > 0xFFFFFFFFull
				? 0xFFFFFFFFu : static_cast<unsigned int>(elapsed);
		}
#endif

		float MaxLightChannel(const cColor& aColor)
		{
			return cMath::Max(aColor.r, cMath::Max(aColor.g, aColor.b));
		}

		float LightSelectionIntensity(iLight *apLight)
		{
			float fIntensity = MaxLightChannel(apLight->GetDiffuseColor());
			if(apLight->GetFlickerActive())
			{
				fIntensity = cMath::Max(fIntensity,
					MaxLightChannel(apLight->GetFlickerOnColor()));
				fIntensity = cMath::Max(fIntensity,
					MaxLightChannel(apLight->GetFlickerOffColor()));
			}
			return fIntensity;
		}

		float LightPotentialIntensity(iLight *apLight)
		{
			float fIntensity = LightSelectionIntensity(apLight);
			if(!apLight->GetFlickerActive() && apLight->IsFading())
			{
				fIntensity = cMath::Max(fIntensity,
					MaxLightChannel(apLight->GetDestColor()));
			}
			return fIntensity;
		}

		float LightSelectionRadius(iLight *apLight)
		{
			float fRadius = apLight->GetRadius();
			if(apLight->GetFlickerActive())
			{
				fRadius = cMath::Max(fRadius, apLight->GetFlickerOnRadius());
				fRadius = cMath::Max(fRadius, apLight->GetFlickerOffRadius());
			}
			return fRadius;
		}

		float LightPotentialRadius(iLight *apLight)
		{
			float fRadius = LightSelectionRadius(apLight);
			if(!apLight->GetFlickerActive() && apLight->IsFading())
				fRadius = cMath::Max(fRadius, apLight->GetDestRadius());
			return fRadius;
		}

		float LightRadialAttenuation(iLight *apLight, float afRadiusRatio)
		{
			const float fSquaredRadiusRatio = afRadiusRatio * afRadiusRatio;
#if defined(HPL2_VITA)
			return VitaForwardEvaluateFalloff(apLight->GetVitaFalloffMode(),
				fSquaredRadiusRatio);
#else
			(void)apLight;
			return cMath::Max(1.0f - fSquaredRadiusRatio, 0.0f);
#endif
		}

		float LightBoundsAttenuation(iLight *apLight,
			cBoundingVolume *apObjectBounds, float afRadius)
		{
			if(afRadius <= 0.0001f) return 0.0f;

			const cVector3f& vLightPosition = apLight->GetWorldPosition();
			const cVector3f& vObjectMin = apObjectBounds->GetMin();
			const cVector3f& vObjectMax = apObjectBounds->GetMax();
			const cVector3f& vObjectCenter = apObjectBounds->GetWorldCenter();
			const cVector3f vClosestPoint(
				cMath::Clamp(vLightPosition.x, vObjectMin.x, vObjectMax.x),
				cMath::Clamp(vLightPosition.y, vObjectMin.y, vObjectMax.y),
				cMath::Clamp(vLightPosition.z, vObjectMin.z, vObjectMax.z));

			const float fCenterRatio = cMath::Vector3Dist(vLightPosition,
				vObjectCenter) / afRadius;
			const float fClosestRatio = cMath::Vector3Dist(vLightPosition,
				vClosestPoint) / afRadius;
			const float fCenterAttenuation = LightRadialAttenuation(apLight,
				fCenterRatio);
			const float fClosestAttenuation = LightRadialAttenuation(apLight,
				fClosestRatio);
			// A fixed center sample differentiates lights inside a large AABB while
			// the nearest-surface term keeps edge-local torches useful. Neither term
			// depends on camera position or orientation.
			return fCenterAttenuation * 0.35f +
				fClosestAttenuation * 0.65f;
		}

		float LightCenterAttenuation(iLight *apLight,
			cBoundingVolume *apObjectBounds, float afRadius)
		{
			if(afRadius <= 0.0001f) return 0.0f;
			const float fRatio = cMath::Vector3Dist(apLight->GetWorldPosition(),
				apObjectBounds->GetWorldCenter()) / afRadius;
			return LightRadialAttenuation(apLight, fRatio);
		}

		bool PointEnvelopeIntersects(iLight *apLight,
			cBoundingVolume *apObjectBounds, float afRadius)
		{
			if(afRadius <= 0.0001f) return false;
			const cVector3f& vPosition = apLight->GetWorldPosition();
			const cVector3f& vMin = apObjectBounds->GetMin();
			const cVector3f& vMax = apObjectBounds->GetMax();
			const float fX = vPosition.x -
				cMath::Clamp(vPosition.x, vMin.x, vMax.x);
			const float fY = vPosition.y -
				cMath::Clamp(vPosition.y, vMin.y, vMax.y);
			const float fZ = vPosition.z -
				cMath::Clamp(vPosition.z, vMin.z, vMax.z);
			return fX * fX + fY * fY + fZ * fZ <= afRadius * afRadius;
		}

		bool BuildSpotSelectionEnvelopeFrustum(cLightSpot *apLight,
			float afRadius, cFrustum& aEnvelopeFrustum)
		{
			const float fNear = apLight->GetNearClipPlane();
			const float fAspect = apLight->GetAspect();
			if(afRadius <= fNear || fNear <= 0.0001f ||
				fAspect <= 0.0001f)
				return false;

			const float fTop = tan(apLight->GetFOV() * 0.5f) * fNear;
			const float fBottom = -fTop;
			const float fRight = fAspect * fTop;
			const float fLeft = -fRight;
			if(cMath::Abs(fRight - fLeft) <= 0.0001f ||
				cMath::Abs(fTop - fBottom) <= 0.0001f)
				return false;

			const float fA = (2.0f * fNear) / (fRight - fLeft);
			const float fB = (2.0f * fNear) / (fTop - fBottom);
			const float fC = -(2.0f * afRadius * fNear) /
				(afRadius - fNear);
			const float fZ = -(afRadius + fNear) /
				(afRadius - fNear);
			const cMatrixf mtxProjection(
				fA, 0, 0, 0,
				0, fB, 0, 0,
				0, 0, fZ, fC,
				0, 0, -1.0f, 0);
			const cMatrixf mtxView = cMath::MatrixInverse(
				apLight->GetWorldMatrix());
			aEnvelopeFrustum.SetupPerspectiveProj(mtxProjection, mtxView,
				afRadius, fNear, apLight->GetFOV(), fAspect,
				apLight->GetWorldPosition(), false);
			return true;
		}

		bool SpotEnvelopeIntersects(cLightSpot *apLight,
			cBoundingVolume *apObjectBounds, float afRadius)
		{
			cFrustum envelopeFrustum;
			if(!BuildSpotSelectionEnvelopeFrustum(apLight, afRadius,
				envelopeFrustum))
				return false;
			return envelopeFrustum.CollideBoundingVolume(apObjectBounds) !=
				eCollision_Outside;
		}

		bool LightSelectionIntersects(iLight *apLight,
			iRenderable *apObject, cFrustum *apCachedSpotEnvelope,
			bool abCachedSpotEnvelopePrepared,
			float afCachedSpotEnvelopeRadius)
		{
			cBoundingVolume *pBounds = apObject->GetBoundingVolume();
			const float fEnvelopeRadius = LightSelectionRadius(apLight);
			if(apLight->GetLightType() == eLightType_Point)
				return PointEnvelopeIntersects(apLight, pBounds,
					fEnvelopeRadius);
			if(apLight->GetLightType() == eLightType_Spot)
			{
				if(!VitaForwardSpotSelectionNeedsExpandedFrustum(
					fEnvelopeRadius, apLight->GetRadius()))
					return apLight->CheckObjectIntersection(apObject);
				if(abCachedSpotEnvelopePrepared &&
					fEnvelopeRadius == afCachedSpotEnvelopeRadius)
				{
					return apCachedSpotEnvelope != NULL &&
						apCachedSpotEnvelope->CollideBoundingVolume(pBounds) !=
							eCollision_Outside;
				}
				return SpotEnvelopeIntersects(
					static_cast<cLightSpot*>(apLight), pBounds,
					fEnvelopeRadius);
			}
			return false;
		}

		int GameplayLightPriority(iLight *apLight)
		{
			if(apLight == NULL) return 0;
			const tString& sName = apLight->GetName();
			// Desktop/Android shade every intersecting deferred light. Vita has four
			// forward slots, so preserve the camera-attached gameplay lights
			// before ranking authored room lights by strength. Otherwise their
			// authored fades stay invisible until they overtake slot four, which
			// presents as a delayed, abrupt lighting update. Dropping the darkness
			// helper also removes the game's intended minimum light in black rooms.
			// The retail visual lantern is PlayerHands_PointLight_1; PlayerLantern is
			// normally a near-zero-radius gameplay helper but can be made visible by
			// custom data. Both must enter immediately rather than waiting for their
			// authored fades to overtake an unrelated room light.
			if(sName == "PlayerLantern") return 3;
			if(sName == "PlayerHands_PointLight_1") return 2;
			if(sName == "PlayerDarknessAmbient") return 1;
			return 0;
		}

		cVitaForwardStaticLightState BuildStaticLightState(iLight *apLight,
			unsigned int alAuthoredOrder)
		{
			cVitaForwardStaticLightState state;
			state.mpStableId = apLight;
			state.mlUniqueId = apLight->GetUniqueID();
			state.mlType = static_cast<int>(apLight->GetLightType());
			state.mlAuthoredOrder = alAuthoredOrder;
			state.mlGameplayPriority = GameplayLightPriority(apLight);
			state.mfSelectionRadius = LightSelectionRadius(apLight);
			state.mfSelectionIntensity = LightSelectionIntensity(apLight);
			state.mfPotentialRadius = LightPotentialRadius(apLight);
			state.mfPotentialIntensity = LightPotentialIntensity(apLight);
			const cVector3f& position = apLight->GetWorldPosition();
			state.mvPosition[0] = position.x;
			state.mvPosition[1] = position.y;
			state.mvPosition[2] = position.z;
			const cMatrixf& worldMatrix = apLight->GetWorldMatrix();
			for(unsigned int i = 0; i < 16; ++i)
				state.mvWorldMatrix[i] = worldMatrix.v[i];
#if defined(HPL2_VITA)
			state.mlFalloffMode = static_cast<int>(apLight->GetVitaFalloffMode());
#endif
			if(apLight->GetLightType() == eLightType_Spot)
			{
				cLightSpot *pSpot = static_cast<cLightSpot*>(apLight);
				state.mlSpotUsesExpandedEnvelope =
					VitaForwardSpotSelectionNeedsExpandedFrustum(
						state.mfSelectionRadius, apLight->GetRadius()) ? 1 : 0;
				state.mfSpotFov = pSpot->GetFOV();
				state.mfSpotAspect = pSpot->GetAspect();
				state.mfSpotNear = pSpot->GetNearClipPlane();
			}
			else if(apLight->GetLightType() == eLightType_Box)
			{
				cLightBox *pBox = static_cast<cLightBox*>(apLight);
				state.mlBoxPriority = pBox->GetBoxLightPrio();
				const cVector3f& size = pBox->GetSize();
				state.mvBoxSize[0] = size.x;
				state.mvBoxSize[1] = size.y;
				state.mvBoxSize[2] = size.z;
			}
			return state;
		}

		cVitaForwardObjectBoundsState BuildObjectBoundsState(
			cBoundingVolume *apBounds)
		{
			cVitaForwardObjectBoundsState state;
			const cVector3f& minimum = apBounds->GetMin();
			const cVector3f& maximum = apBounds->GetMax();
			const cVector3f center = apBounds->GetWorldCenter();
			state.mfMinX = minimum.x;
			state.mfMaxX = maximum.x;
			state.mfMinY = minimum.y;
			state.mfMaxY = maximum.y;
			state.mfMinZ = minimum.z;
			state.mfMaxZ = maximum.z;
			state.mfCenterX = center.x;
			state.mfCenterY = center.y;
			state.mfCenterZ = center.z;
			return state;
		}
	}

	//////////////////////////////////////////////////////////////////////////
	// PROGRAM VARIABLE STRUCTS
	//////////////////////////////////////////////////////////////////////////

	cRendererVitaForward::cForwardProgramVars::cForwardProgramVars()
		: mlHasDiffuse(-1), mlHasNormal(-1), mlHasSpecular(-1),
		  mlAuxMode(-1), mlIlluminationAmount(-1),
		  mlCoverage(-1),
		  mlEmissionOnly(-1), mlUvMatrix(-1), mlBoxAmbient(-1),
		  mlFogEnabled(-1), mlFogStartLength(-1), mlFogColor(-1),
		  mlFogFalloff(-1), mlInverseGamma(-1), mlLightFalloffModes(-1),
		  mlActiveLightCount(-1)
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		  , mlShadowActive(-1), mlShadowLightIndex(-1),
		  mlShadowViewProjection(-1)
#endif
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
		  , mlHasCubeMap(-1), mlHasCubeMapAlpha(-1),
		  mlFresnelBiasPower(-1), mlInverseViewRotation(-1)
#endif
	{
		for(int i = 0; i < kMaxForwardLights; ++i)
		{
			mlLightPositionRadius[i] = -1;
			mlLightColor[i] = -1;
			mlLightDirectionCone[i] = -1;
		}
	}

	cRendererVitaForward::cTransProgramVars::cTransProgramVars()
		: mlHasDiffuse(-1), mlAlpha(-1), mlBlendMode(-1), mlCoverage(-1),
		  mlFogEnabled(-1), mlFogStartLength(-1), mlFogColor(-1),
		  mlFogFalloff(-1), mlInverseGamma(-1)
	{
	}

	cRendererVitaForward::cSkyBoxProgramVars::cSkyBoxProgramVars()
		: mlColor(-1), mlInverseGamma(-1)
	{
	}

	cRendererVitaForward::cBloomThresholdProgramVars::
		cBloomThresholdProgramVars()
		: mlSourceTexel(-1)
	{
	}

	cRendererVitaForward::cBloomBlurProgramVars::cBloomBlurProgramVars()
		: mlTexelStep(-1)
	{
	}

	cRendererVitaForward::cSceneCompositeProgramVars::
		cSceneCompositeProgramVars()
		: mlInverseGamma(-1)
	{
	}

	cRendererVitaForward::cSceneEffectsCompositeProgramVars::
		cSceneEffectsCompositeProgramVars()
		: mlInverseGamma(-1), mlSceneTexel(-1),
		  mlDistortionTimeBlend(-1), mlDistortionAlpha(-1),
		  mlRadialBlur(-1), mlSepiaAmount(-1)
	{
	}

	cRendererVitaForward::cImageTrailAccumProgramVars::
		cImageTrailAccumProgramVars()
		: mlSceneTexel(-1),
		  mlDistortionTimeBlend(-1), mlDistortionAlpha(-1),
		  mlSourceAlpha(-1)
	{
	}

#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
	cRendererVitaForward::cShadowProgramVars::cShadowProgramVars()
		: mlHasAlpha(-1), mlCoverage(-1), mlUvMatrix(-1)
	{
	}
#endif

	cRendererVitaForward::cSelectedLight::cSelectedLight()
		: mpLight(NULL), mlGameplayPriority(0), mfScore(0.0f),
		  mlStableOrder(0)
	{
	}

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTION
	//////////////////////////////////////////////////////////////////////////

	cRendererVitaForward::cRendererVitaForward(cGraphics *apGraphics,
		cResources *apResources)
		: iRenderer("VitaForward", apGraphics, apResources, 0),
		  mpForwardProgram(NULL), mpForwardVertexShader(NULL),
		  mpForwardFragmentShader(NULL),
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		  mpForwardFastLightMathProgram(NULL),
		  mpForwardFastLightMathVertexShader(NULL),
		  mpForwardFastLightMathFragmentShader(NULL),
#endif
		  mpForwardSharedDiffuseAlphaProgram(NULL),
		  mpForwardSharedDiffuseAlphaVertexShader(NULL),
		  mpForwardSharedDiffuseAlphaFragmentShader(NULL),
		  mpLitDecalProgram(NULL),
		  mpLitDecalVertexShader(NULL), mpLitDecalFragmentShader(NULL),
		  mpActiveForwardProgram(NULL),
		  mpActiveForwardVars(NULL), mpTransProgram(NULL),
		  mpTransVertexShader(NULL), mpTransFragmentShader(NULL),
		  mpTransAddProgram(NULL), mpTransAddVertexShader(NULL),
		  mpTransAddFragmentShader(NULL),
		  mpSkyBoxProgram(NULL), mpSkyBoxVertexShader(NULL),
		  mpSkyBoxFragmentShader(NULL),
		  mpBloomThresholdProgram(NULL),
		  mpBloomThresholdVertexShader(NULL),
		  mpBloomThresholdFragmentShader(NULL), mpBloomBlurProgram(NULL),
		  mpBloomBlurVertexShader(NULL), mpBloomBlurFragmentShader(NULL),
		  mpSceneCompositeProgram(NULL),
		  mpSceneCompositeVertexShader(NULL),
		  mpSceneCompositeFragmentShader(NULL),
		  mpSceneEffectsCompositeProgram(NULL),
		  mpSceneEffectsCompositeVertexShader(NULL),
		  mpSceneEffectsCompositeFragmentShader(NULL),
		  mpImageTrailAccumProgram(NULL),
		  mpImageTrailAccumVertexShader(NULL),
		  mpImageTrailAccumFragmentShader(NULL),
		  mpInsanityZoomMap(NULL), mpSepiaColorMap(NULL),
		  mfInsanityTime(0.0f),
		  mfInsanityAnimationBlend(0.0f), mfInsanityWaveAlpha(0.0f),
		  mfInsanityZoomAlpha(0.0f), mfRadialBlurSize(0.0f),
		  mfRadialBlurStartDistance(0.0f), mfSepiaAmount(0.0f),
		  mfImageTrailAmount(0.0f), mfImageTrailPendingFrameTime(0.0f),
		  mbImageTrailHistoryNeedsClear(true),
		  mpImageTrailWorld(NULL),
		  mpSceneColorTexture(NULL),
		  mpSceneFrameBuffer(NULL), mpSceneDepthBuffer(NULL),
		  mpScenePostQuad(NULL), mbScenePostResourcesReady(false),
		  mbScenePostFrameActive(false), mbLoggedScenePostFailure(false),
		  mbLoggedInternalEffectsResolveFailure(false),
		  mbSkipImageTrailAccumulationThisFrame(false),
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		  mbTranslucentRenderingEnabledForDiagnostics(true),
		  mbDirectLightEvaluationEnabledForDiagnostics(true),
		  mbFastLightMathEnabledForDiagnostics(false),
		  mbSelectiveLodEnabledForDiagnostics(false),
		  mbCompositeGammaEnabledForDiagnostics(true),
		  mbCompositeProbeEnabledForDiagnostics(false),
		  mbLastCompositeActiveForDiagnostics(false),
		  mbLastEffectsCompositeForDiagnostics(false),
		  mbLastInternalEffectsResolveForDiagnostics(false),
		  mlLastCompositePreFenceUsForDiagnostics(0),
		  mlLastCompositeFenceUsForDiagnostics(0),
		  mlLastSuppressedTranslucentObjectCount(0),
		  mlLastDirectLightObjectCount(0),
		  mlLastSuppressedDirectLightObjectCount(0),
		  mlLastFastLightMathObjectCount(0),
		  mlLastSelectiveLodDecalCandidateCount(0),
		  mlLastSelectiveLodDecalFadedCount(0),
		  mlLastSelectiveLodDecalCulledCount(0),
		  mlLastSelectiveLodParticleCandidateCount(0),
		  mlLastSelectiveLodParticleFadedCount(0),
		  mlLastSelectiveLodParticleCulledCount(0),
		  mlLastSelectiveLodPruneFrame(-1000),
#endif
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		  mpForwardShadowProgram(NULL), mpForwardShadowVertexShader(NULL),
		  mpForwardShadowFragmentShader(NULL),
		  mpForwardShadowGoboProgram(NULL),
		  mpForwardShadowGoboVertexShader(NULL),
		  mpForwardShadowGoboFragmentShader(NULL),
		  mpLitDecalShadowProgram(NULL), mpLitDecalShadowVertexShader(NULL),
		  mpLitDecalShadowFragmentShader(NULL),
		  mpLitDecalShadowGoboProgram(NULL),
		  mpLitDecalShadowGoboVertexShader(NULL),
		  mpLitDecalShadowGoboFragmentShader(NULL), mpShadowProgram(NULL),
		  mpShadowVertexShader(NULL), mpShadowFragmentShader(NULL),
		  mpShadowColorTexture(NULL), mpShadowFrameBuffer(NULL),
		  mpShadowDepthBuffer(NULL), mpFrameShadowLight(NULL),
		  mpShadowWorld(NULL), mlLastShadowRenderFrame(-1000),
		  mlShadowTransitionStartFrame(-1),
		  mbShadowResourcesReady(false), mbFrameShadowReady(false),
		  mbShadowRefreshWonPreviousImageTrailFrame(false),
#endif
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
		  mpForwardCubeProgram(NULL), mpForwardCubeVertexShader(NULL),
		  mpForwardCubeFragmentShader(NULL),
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		  mpForwardShadowCubeProgram(NULL),
		  mpForwardShadowCubeVertexShader(NULL),
		  mpForwardShadowCubeFragmentShader(NULL),
#endif
		  mbCubeReflectionReady(false),
#endif
		  mpLightSlotWorld(NULL), mlLastLightSlotPruneFrame(-1000),
		  mlFrameLightUploadGeneration(0), mlStaticLightRevision(0),
		  mbForwardProgramReady(false), mbTransProgramReady(false),
		  mbSkyBoxProgramReady(false),
		  mbLoggedFallback(false), mbLoggedUnsupportedMaterials(false),
		  mbLoggedFirstVisibleScene(false),
		  mlLastRenderListSetupUs(0), mlLastLightListBuildUs(0),
		  mlLastSolidPassUs(0), mlLastSolidMaterialUs(0),
		  mlLastSolidLightSelectionUs(0), mlLastSolidProgramChoiceUs(0),
		  mlLastSolidSetupUs(0), mlLastSolidLightUploadUs(0),
		  mlLastSolidDrawUs(0), mlLastSolidEmissionUs(0),
		  mlLastDecalPassUs(0),
		  mlLastTranslucentPassUs(0), mlLastPostProcessUs(0),
		  mlLastSolidObjectCount(0), mlLastTranslucentObjectCount(0),
		  mlLastVisibleLightCount(0),
		  mPerformanceSettings(VitaForwardPerformanceSettings())
	{
		mpInsanityAmpMap[0] = NULL;
		mpInsanityAmpMap[1] = NULL;
		mpBloomTextures[0] = NULL;
		mpBloomTextures[1] = NULL;
		mpBloomFrameBuffers[0] = NULL;
		mpBloomFrameBuffers[1] = NULL;
		mpImageTrailHistoryTexture = NULL;
		mpImageTrailHistoryFrameBuffer = NULL;
		mpSceneEffectsResolveTexture = NULL;
		mpSceneEffectsResolveFrameBuffer = NULL;
		m_mtxParticleInverseView = cMatrixf::Identity;
		m_mtxParticleIdentity = cMatrixf::Identity;
		mbParticleInverseViewReady = false;
		mpActiveForwardProgram = mpForwardProgram;
		mpActiveForwardVars = &mForwardVars;
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		mShadowCache.mpTempDiffTexture = NULL;
		mShadowCache.mpTexture = NULL;
		mShadowCache.mpBuffer = NULL;
		mShadowCache.mlFrameCount = -1;
		mtxCapturedShadowViewProjection = cMatrixf::Identity;
#endif
		mbSetFrameBufferAtBeginRendering = true;
		// BeginScenePostProcess selects and clears the real first target. Clearing
		// here would draw two full-screen 960x544 clear passes before immediately
		// replacing that display scene with the smaller scene-color target.
		mbClearFrameBufferAtBeginRendering = false;
		mbSetupOcclusionPlaneForFog = false;
	}

	cRendererVitaForward::~cRendererVitaForward()
	{
	}

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	bool cRendererVitaForward::LoadData()
	{
		CreatePrograms();
#if defined(HPL2_VITA)
		/* All runtime-Cg consumers are startup catalog programs. */
		static_cast<cLowLevelGraphicsVitaGxm *>(mpLowLevelGraphics)->
			FinalizeShaderCatalogStartup();
#endif
		mbForwardProgramReady = mpForwardProgram != NULL;
		mbTransProgramReady = mpTransProgram != NULL;
		mbSkyBoxProgramReady = mpSkyBoxProgram != NULL;
		mbScenePostResourcesReady =
			mpSceneCompositeProgram != NULL &&
			(!mPerformanceSettings.mbNativeBloom ||
				(mpBloomThresholdProgram != NULL && mpBloomBlurProgram != NULL)) &&
			CreateScenePostResources();

		if(!mbForwardProgramReady)
		{
			Warning("Vita forward shader unavailable; using visible unlit fallback. "
				"Save hpl.log and the preceding shader diagnostics.\n");
		}
		if(mpLitDecalProgram == NULL)
		{
			Warning("Vita lit-decal shader unavailable; decals will use the "
				"translucent fallback.\n");
		}
		if(!mbTransProgramReady)
		{
			Warning("Vita translucent shader unavailable; using fixed-function "
				"fallback for decals and particles.\n");
		}
		if(!mbSkyBoxProgramReady)
		{
			Warning("Vita skybox shader unavailable; skybox rendering is disabled.\n");
		}
		if(!mbScenePostResourcesReady)
		{
			Warning("Vita scene-color/effects pipeline is unavailable; rendering "
				"directly with per-object gamma. Save hpl.log and the preceding "
				"resource diagnostics.\n");
		}

#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		mbShadowResourcesReady = mPerformanceSettings.mbSpotShadows &&
			mpForwardShadowProgram != NULL &&
			mpShadowProgram != NULL && CreateShadowResources();
		if(mPerformanceSettings.mbSpotShadows && !mbShadowResourcesReady)
		{
			Warning("Vita spotlight shadows are unavailable; continuing with the "
				"unshadowed forward path.\n");
		}
#endif
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
		if(!mbCubeReflectionReady)
		{
			Warning("Vita authored SolidDiffuse cubemap reflections are "
				"unavailable; continuing with ordinary solid materials.\n");
		}
#endif

		Log("Vita forward renderer fixed policy: %dx%d internal 3D -> 960x544, "
			"%d FPS cap, %d direct light(s), bloom=%s, shadows=%s, gobos=%s, normal=%s, "
			"specular=%s, cubemaps=%s. Fused gameplay distortion, persistent "
			"image trails, radial-blur/sepia and final gamma remain active.\n",
			mPerformanceSettings.mlSceneWidth,
			mPerformanceSettings.mlSceneHeight,
			mPerformanceSettings.mlTargetRenderFPS,
			mPerformanceSettings.mlMaximumLights,
			mPerformanceSettings.mbNativeBloom ? "on" : "off",
			mPerformanceSettings.mbSpotShadows ? "on" : "off",
			mPerformanceSettings.mbSpotGobos ? "on" : "off",
			mPerformanceSettings.mbNormalMaps ? "on" : "off",
			mPerformanceSettings.mbSpecularMaps ? "on" : "off",
			mPerformanceSettings.mbAuthoredCubeReflections ? "on" : "off");
		Log("Vita forward lighting: stable strongest local lights, box-light ambient, "
			"texture-free authored light falloff, fixed diffuse/emissive materials, "
			"alpha/emissive "
			"materials and distance fog.\n");
		Log("Vita forward renderer omissions: SSAO, planar world reflections, "
			"material refraction/water distortion, parallax, point/cubemap "
			"light gobos, profile-disabled spot gobos, fog volumes and deferred object outline/flash "
			"highlights.\n");
		if(mpSceneEffectsCompositeProgram == NULL)
			Warning("Vita fused gameplay screen effects are unavailable; gamma "
				"remains active.\n");
		if(mpImageTrailAccumProgram == NULL ||
			mpImageTrailHistoryFrameBuffer == NULL)
			Warning("Vita temporal image trails are unavailable; other fused "
				"screen effects remain active.\n");
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		if(mbShadowResourcesReady)
			Log("Vita bounded forward spotlight shadows: one stable authored "
				"spotlight, "
				"256x256 RG depth, static/dynamic and alpha-tested casters.\n");
		if(mPerformanceSettings.mbSpotGobos &&
			mpForwardShadowGoboProgram != NULL)
			Log("Vita bounded spotlight gobos: static or animated 2D projection "
				"on the strongest selected light, sharing the selected shadow "
				"projection when both are active; reflective solids keep cubemap "
				"visuals and omit the gobo in this slice.\n");
#endif
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
		if(mbCubeReflectionReady)
			Log("Vita authored environment reflections: SolidDiffuse cubemaps, "
				"Fresnel response and optional cubemap-alpha masks.\n");
#endif
		return true;
	}

	void cRendererVitaForward::SetInsanityPostEffect(iTexture *apAmpMap0,
		iTexture *apAmpMap1, iTexture *apZoomMap, float afTime,
		float afAnimationBlend, float afWaveAlpha, float afZoomAlpha)
	{
		mpInsanityAmpMap[0] = apAmpMap0;
		mpInsanityAmpMap[1] = apAmpMap1;
		mpInsanityZoomMap = apZoomMap;
		mfInsanityTime = afTime;
		mfInsanityAnimationBlend = cMath::Clamp(afAnimationBlend, 0.0f, 1.0f);
		const bool bTexturesReady = apAmpMap0 != NULL && apAmpMap1 != NULL &&
			apZoomMap != NULL;
		mfInsanityWaveAlpha = bTexturesReady
			? cMath::Clamp(afWaveAlpha, 0.0f, 1.0f) : 0.0f;
		mfInsanityZoomAlpha = bTexturesReady
			? cMath::Clamp(afZoomAlpha, 0.0f, 1.0f) : 0.0f;
	}

	void cRendererVitaForward::SetRadialBlurPostEffect(float afSize,
		float afStartDistance)
	{
		mfRadialBlurSize = cMath::Clamp(afSize, 0.0f,
			kVitaForwardMaximumRadialBlurSize);
		mfRadialBlurStartDistance = cMath::Clamp(afStartDistance, 0.0f, 2.0f);
	}

	void cRendererVitaForward::SetImageTrailPostEffect(float afAmount)
	{
		mfImageTrailAmount = cMath::Max(afAmount, 0.0f);
	}

	void cRendererVitaForward::ResetImageTrailPostEffect()
	{
		mfImageTrailAmount = 0.0f;
		InvalidateImageTrailHistory();
	}

	void cRendererVitaForward::InvalidateImageTrailHistory()
	{
		mbImageTrailHistoryNeedsClear = true;
		mfImageTrailPendingFrameTime = 0.0f;
	}

	void cRendererVitaForward::InvalidateWorldCaches()
	{
		InvalidateImageTrailHistory();
		mpImageTrailWorld = NULL;
		mvFrameLocalLights.clear();
		mvFrameLightUploadPackets.clear();
		mvFrameLocalLightBroadPhaseStable.clear();
		mvFrameLocalLightBroadPhase.clear();
		mvFrameStaticLocalLightBroadPhaseStable.clear();
		mvFrameStaticLocalLightBroadPhase.clear();
		mvFrameDynamicLocalLightBroadPhaseStable.clear();
		mvFrameDynamicLocalLightBroadPhase.clear();
		mvFrameLocalLightStaticStateIndices.clear();
		mvFrameStaticLightLocalStableOrders.clear();
		mvLightBroadPhaseScratch.clear();
		mvFrameExpandedSpotEnvelopeRefs.clear();
		mvFrameExpandedSpotEnvelopes.clear();
		mvFrameBoxLights.clear();
		mvFrameBoxStaticStateIndices.clear();
		mvDynamicLightSelectionScratch.clear();
		mvStaticLightStateSnapshot.clear();
		mvStaticLightStateScratch.clear();
		mLightSlotCache.clear();
		mpLightSlotWorld = NULL;
		mlLastLightSlotPruneFrame = -1000;
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		mSelectiveLodHistory.clear();
		mlLastSelectiveLodPruneFrame = -1000;
#endif
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		mbFrameShadowReady = false;
		mpFrameShadowLight = NULL;
		mpShadowWorld = NULL;
		mShadowCache.mlFrameCount = -1;
		mShadowCache.mCache = cShadowMapLightCache();
		mlLastShadowRenderFrame = -1000;
		mlShadowTransitionStartFrame = -1;
		mbShadowRefreshWonPreviousImageTrailFrame = false;
		mtxCapturedShadowViewProjection = cMatrixf::Identity;
#endif
	}

	void cRendererVitaForward::OnWorldChanged()
	{
		InvalidateWorldCaches();
	}

#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
	void cRendererVitaForward::SetSelectiveLodEnabledForDiagnostics(
		bool abEnabled)
	{
		if(mbSelectiveLodEnabledForDiagnostics == abEnabled) return;
		mbSelectiveLodEnabledForDiagnostics = abEnabled;
		// Enabling an A/B run must never inherit a visibility decision from an
		// earlier run, and disabling it must immediately release opaque identities.
		mSelectiveLodHistory.clear();
		mlLastSelectiveLodPruneFrame = GetRenderFrameCount();
	}

	void cRendererVitaForward::PruneSelectiveLodHistoryForDiagnostics()
	{
		if(!mbSelectiveLodEnabledForDiagnostics)
		{
			if(!mSelectiveLodHistory.empty()) mSelectiveLodHistory.clear();
			return;
		}

		const int lRenderFrame = GetRenderFrameCount();
		if(lRenderFrame < mlLastSelectiveLodPruneFrame)
		{
			mSelectiveLodHistory.clear();
			mlLastSelectiveLodPruneFrame = lRenderFrame;
			return;
		}
		if(lRenderFrame - mlLastSelectiveLodPruneFrame < 120) return;

		tVitaSelectiveLodHistoryMap::iterator it =
			mSelectiveLodHistory.begin();
		while(it != mSelectiveLodHistory.end())
		{
			tVitaSelectiveLodHistoryMap::iterator current = it++;
			// The key is deliberately never dereferenced. Expiration relies only on
			// the copied frame/lifetime state and is therefore safe after destruction.
			if(VitaSelectiveLodHistoryExpired(current->second, lRenderFrame, 120))
				mSelectiveLodHistory.erase(current);
		}
		mlLastSelectiveLodPruneFrame = lRenderFrame;
	}

	cVitaSelectiveLodDecision
	cRendererVitaForward::EvaluateSelectiveLodForDiagnostics(
		iRenderable *apObject, eVitaSelectiveLodKind aKind)
	{
		cVitaSelectiveLodDecision decision;
		if(!mbSelectiveLodEnabledForDiagnostics || apObject == NULL ||
			mpCurrentFrustum == NULL ||
			mpCurrentFrustum->GetProjectionType() != eProjectionType_Perspective)
			return decision;

		// A decal-material submesh can also be a dynamic gameplay entity. The first
		// experiment is intentionally narrower: only static decal presentation and
		// particle emitters are eligible, never ordinary/interactable solid objects.
		if(aKind == eVitaSelectiveLodKind_Decal && !apObject->IsStatic())
			return decision;
		if(aKind == eVitaSelectiveLodKind_Particle &&
			apObject->GetRenderType() != eRenderableType_ParticleEmitter)
			return decision;
		if(aKind != eVitaSelectiveLodKind_Decal &&
			aKind != eVitaSelectiveLodKind_Particle)
			return decision;

		cBoundingVolume *pBounds = apObject->GetBoundingVolume();
		const unsigned int lLifetimeId = apObject->GetVitaRendererLifetimeId();
		const int lRenderFrame = GetRenderFrameCount();
		const int lViewportHeight = mbScenePostFrameActive
			? mPerformanceSettings.mlSceneHeight : mvRenderTargetSize.y;
		if(pBounds == NULL || lLifetimeId == 0 || lRenderFrame < 0 ||
			lViewportHeight <= 0)
			return decision;

		cVitaSelectiveLodHistory& history = mSelectiveLodHistory[apObject];
		cVitaSelectiveLodInput input;
		input.mKind = aKind;
		input.mfBoundingRadius = pBounds->GetRadius();
		const cVector3f vViewCenter = cMath::MatrixMul(
			mpCurrentFrustum->GetViewMatrix(), pBounds->GetWorldCenter());
		input.mfPositiveViewDepth = -vViewCenter.z;
		input.mfVerticalFovRadians = mpCurrentFrustum->GetFOV();
		input.mlViewportHeight = lViewportHeight;
		input.mbWasDrawnLastFrame =
			VitaSelectiveLodHistoryWasDrawnLastFrame(history, lLifetimeId,
				lRenderFrame);
		// Classification above admits no gameplay-bearing renderable. Authored
		// particle fades are rejected by the caller before reaching this helper.
		input.mbHasAuthoredDistanceFade = false;
		input.mbHasPhysics = false;
		input.mbIsInteractable = false;
		decision = VitaSelectiveLodEvaluate(input);
		VitaSelectiveLodCommitHistory(history, lLifetimeId, lRenderFrame,
			decision.mbDraw);
		return decision;
	}
#endif

	void cRendererVitaForward::SetSepiaPostEffect(iTexture *apColorMap,
		float afAmount)
	{
		mpSepiaColorMap = apColorMap;
		mfSepiaAmount = apColorMap != NULL
			? cMath::Clamp(afAmount, 0.0f, 1.0f) : 0.0f;
	}

	void cRendererVitaForward::DestroyData()
	{
		DestroyScenePostResources();
		DestroyInlineProgram(mpImageTrailAccumProgram,
			mpImageTrailAccumVertexShader,
			mpImageTrailAccumFragmentShader);
		DestroyInlineProgram(mpSceneEffectsCompositeProgram,
			mpSceneEffectsCompositeVertexShader,
			mpSceneEffectsCompositeFragmentShader);
		DestroyInlineProgram(mpSceneCompositeProgram,
			mpSceneCompositeVertexShader, mpSceneCompositeFragmentShader);
		DestroyInlineProgram(mpBloomBlurProgram, mpBloomBlurVertexShader,
			mpBloomBlurFragmentShader);
		DestroyInlineProgram(mpBloomThresholdProgram,
			mpBloomThresholdVertexShader, mpBloomThresholdFragmentShader);
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		DestroyShadowResources();
		DestroyInlineProgram(mpShadowProgram, mpShadowVertexShader,
			mpShadowFragmentShader);
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
		DestroyInlineProgram(mpForwardShadowCubeProgram,
			mpForwardShadowCubeVertexShader,
			mpForwardShadowCubeFragmentShader);
#endif
		DestroyInlineProgram(mpForwardShadowGoboProgram,
			mpForwardShadowGoboVertexShader,
			mpForwardShadowGoboFragmentShader);
		DestroyInlineProgram(mpLitDecalShadowGoboProgram,
			mpLitDecalShadowGoboVertexShader,
			mpLitDecalShadowGoboFragmentShader);
		DestroyInlineProgram(mpLitDecalShadowProgram,
			mpLitDecalShadowVertexShader, mpLitDecalShadowFragmentShader);
		DestroyInlineProgram(mpForwardShadowProgram,
			mpForwardShadowVertexShader, mpForwardShadowFragmentShader);
#endif
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
		DestroyInlineProgram(mpForwardCubeProgram, mpForwardCubeVertexShader,
			mpForwardCubeFragmentShader);
		mbCubeReflectionReady = false;
#endif
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		DestroyInlineProgram(mpForwardFastLightMathProgram,
			mpForwardFastLightMathVertexShader,
			mpForwardFastLightMathFragmentShader);
#endif
		DestroyInlineProgram(mpForwardSharedDiffuseAlphaProgram,
			mpForwardSharedDiffuseAlphaVertexShader,
			mpForwardSharedDiffuseAlphaFragmentShader);
		DestroyInlineProgram(mpForwardProgram, mpForwardVertexShader,
			mpForwardFragmentShader);
		DestroyInlineProgram(mpLitDecalProgram, mpLitDecalVertexShader,
			mpLitDecalFragmentShader);
		DestroyInlineProgram(mpTransProgram, mpTransVertexShader,
			mpTransFragmentShader);
		DestroyInlineProgram(mpTransAddProgram, mpTransAddVertexShader,
			mpTransAddFragmentShader);
		DestroyInlineProgram(mpSkyBoxProgram, mpSkyBoxVertexShader,
			mpSkyBoxFragmentShader);
		mbForwardProgramReady = false;
		mbTransProgramReady = false;
		mbSkyBoxProgramReady = false;
		mbScenePostFrameActive = false;
		mvFrameLocalLights.clear();
		mvFrameLightUploadPackets.clear();
		mvFrameLocalLightBroadPhaseStable.clear();
		mvFrameLocalLightBroadPhase.clear();
		mvFrameStaticLocalLightBroadPhaseStable.clear();
		mvFrameStaticLocalLightBroadPhase.clear();
		mvFrameDynamicLocalLightBroadPhaseStable.clear();
		mvFrameDynamicLocalLightBroadPhase.clear();
		mvFrameLocalLightStaticStateIndices.clear();
		mvFrameStaticLightLocalStableOrders.clear();
		mvLightBroadPhaseScratch.clear();
		mvFrameExpandedSpotEnvelopeRefs.clear();
		mvFrameExpandedSpotEnvelopes.clear();
		mvFrameBoxLights.clear();
		mvFrameBoxStaticStateIndices.clear();
		mvLightSelectionScratch.clear();
		mvDynamicLightSelectionScratch.clear();
		mvStaticLightStateSnapshot.clear();
		mvStaticLightStateScratch.clear();
		mLightSlotCache.clear();
		mpLightSlotWorld = NULL;
		mlLastLightSlotPruneFrame = -1000;
		mpActiveForwardProgram = NULL;
		mpActiveForwardVars = NULL;
	}

	//////////////////////////////////////////////////////////////////////////
	// PROGRAM CREATION
	//////////////////////////////////////////////////////////////////////////

	bool cRendererVitaForward::CreatePrograms()
	{
		mpForwardProgram = CreateInlineProgram("VitaForwardSolid",
			&mpForwardVertexShader, &mpForwardFragmentShader);
		if(mpForwardProgram)
		{
			mpForwardProgram->SetSamplerToUnit("uDiffuseMap", 0);
			mpForwardProgram->SetSamplerToUnit("uAuxMap", 3);
			ResolveForwardProgramVariables(mpForwardProgram, mForwardVars);
		}
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		mpForwardFastLightMathProgram = CreateInlineProgram(
			"VitaForwardSolidFastLightMath",
			&mpForwardFastLightMathVertexShader,
			&mpForwardFastLightMathFragmentShader);
		if(mpForwardFastLightMathProgram)
		{
			mpForwardFastLightMathProgram->SetSamplerToUnit("uDiffuseMap", 0);
			mpForwardFastLightMathProgram->SetSamplerToUnit("uAuxMap", 3);
			ResolveForwardProgramVariables(mpForwardFastLightMathProgram,
				mForwardFastLightMathVars);
		}
		else
		{
			Warning("Vita forward diagnostics: fast-light-math shader is "
				"unavailable; LIGHTMATH ON will be rejected.\n");
		}
#endif
		if(VitaGxmForwardSharedDiffuseAlphaEnabled())
		{
			mpForwardSharedDiffuseAlphaProgram = CreateInlineProgram(
				"VitaForwardSolidSharedDiffuseAlpha",
				&mpForwardSharedDiffuseAlphaVertexShader,
				&mpForwardSharedDiffuseAlphaFragmentShader);
		}
		if(mpForwardSharedDiffuseAlphaProgram)
		{
			/* The static specialization exposes only the shared texture once. */
			mpForwardSharedDiffuseAlphaProgram->SetSamplerToUnit(
				"uDiffuseMap", 0);
			ResolveForwardProgramVariables(mpForwardSharedDiffuseAlphaProgram,
				mForwardSharedDiffuseAlphaVars);
		}
		mpLitDecalProgram = CreateInlineProgram("VitaForwardLitDecal",
			&mpLitDecalVertexShader, &mpLitDecalFragmentShader);
		if(mpLitDecalProgram)
		{
			mpLitDecalProgram->SetSamplerToUnit("uDiffuseMap", 0);
			mpLitDecalProgram->SetSamplerToUnit("uAuxMap", 3);
			ResolveForwardProgramVariables(mpLitDecalProgram, mLitDecalVars);
		}

#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		mpForwardShadowProgram = CreateInlineProgram("VitaForwardSolidShadow",
			&mpForwardShadowVertexShader, &mpForwardShadowFragmentShader);
		if(mpForwardShadowProgram)
		{
			mpForwardShadowProgram->SetSamplerToUnit("uDiffuseMap", 0);
			mpForwardShadowProgram->SetSamplerToUnit("uNormalMap", 1);
			mpForwardShadowProgram->SetSamplerToUnit("uSpecularMap", 2);
			mpForwardShadowProgram->SetSamplerToUnit("uAuxMap", 3);
			// Keep every authored material map intact and dedicate unit four to
			// the bounded spotlight shadow map.
			mpForwardShadowProgram->SetSamplerToUnit("uShadowMap",
				kVitaForwardShadowTextureUnit);
			ResolveForwardProgramVariables(mpForwardShadowProgram,
				mForwardShadowVars);
		}
		mpLitDecalShadowProgram = CreateInlineProgram(
			"VitaForwardLitDecalShadow", &mpLitDecalShadowVertexShader,
			&mpLitDecalShadowFragmentShader);
		if(mpLitDecalShadowProgram)
		{
			mpLitDecalShadowProgram->SetSamplerToUnit("uDiffuseMap", 0);
			mpLitDecalShadowProgram->SetSamplerToUnit("uNormalMap", 1);
			mpLitDecalShadowProgram->SetSamplerToUnit("uSpecularMap", 2);
			mpLitDecalShadowProgram->SetSamplerToUnit("uAuxMap", 3);
			mpLitDecalShadowProgram->SetSamplerToUnit("uShadowMap",
				kVitaForwardShadowTextureUnit);
			ResolveForwardProgramVariables(mpLitDecalShadowProgram,
				mLitDecalShadowVars);
		}

		const int lFragmentTextureUnits =
			mpLowLevelGraphics->GetCaps(eGraphicCaps_MaxTextureImageUnits);
		if(mPerformanceSettings.mbSpotGobos &&
			VitaForwardGoboSupported(lFragmentTextureUnits))
		{
			mpForwardShadowGoboProgram = CreateInlineProgram(
				"VitaForwardSolidShadowGobo",
				&mpForwardShadowGoboVertexShader,
				&mpForwardShadowGoboFragmentShader);
			if(mPerformanceSettings.mbSpotGobos &&
				mpForwardShadowGoboProgram)
			{
				mpForwardShadowGoboProgram->SetSamplerToUnit("uDiffuseMap", 0);
				mpForwardShadowGoboProgram->SetSamplerToUnit("uNormalMap", 1);
				mpForwardShadowGoboProgram->SetSamplerToUnit("uSpecularMap", 2);
				mpForwardShadowGoboProgram->SetSamplerToUnit("uAuxMap", 3);
				mpForwardShadowGoboProgram->SetSamplerToUnit("uShadowMap",
					kVitaForwardShadowTextureUnit);
				mpForwardShadowGoboProgram->SetSamplerToUnit("uGoboMap",
					kVitaForwardGoboTextureUnit);
				ResolveForwardProgramVariables(mpForwardShadowGoboProgram,
					mForwardShadowGoboVars);
			}
			else
			{
				Warning("Vita forward: the spotlight-gobo shader is "
					"unavailable; continuing with ordinary spotlight shadows.\n");
			}

			mpLitDecalShadowGoboProgram = CreateInlineProgram(
				"VitaForwardLitDecalShadowGobo",
				&mpLitDecalShadowGoboVertexShader,
				&mpLitDecalShadowGoboFragmentShader);
			if(mpLitDecalShadowGoboProgram)
			{
				mpLitDecalShadowGoboProgram->SetSamplerToUnit("uDiffuseMap", 0);
				mpLitDecalShadowGoboProgram->SetSamplerToUnit("uNormalMap", 1);
				mpLitDecalShadowGoboProgram->SetSamplerToUnit("uSpecularMap", 2);
				mpLitDecalShadowGoboProgram->SetSamplerToUnit("uAuxMap", 3);
				mpLitDecalShadowGoboProgram->SetSamplerToUnit("uShadowMap",
					kVitaForwardShadowTextureUnit);
				mpLitDecalShadowGoboProgram->SetSamplerToUnit("uGoboMap",
					kVitaForwardGoboTextureUnit);
				ResolveForwardProgramVariables(mpLitDecalShadowGoboProgram,
					mLitDecalShadowGoboVars);
			}
			else
			{
				Warning("Vita forward: the lit-decal spotlight-gobo shader is "
					"unavailable; decals will retain lighting without the gobo.\n");
			}
		}
		else if(mPerformanceSettings.mbSpotGobos)
		{
			Warning("Vita forward: spotlight gobos require eight "
				"fragment texture units; this backend reports %d.\n",
				lFragmentTextureUnits);
		}

		mpShadowProgram = CreateInlineProgram("VitaForwardShadowCaster",
			&mpShadowVertexShader, &mpShadowFragmentShader);
		if(mpShadowProgram)
		{
			mpShadowProgram->SetSamplerToUnit("uAlphaMap", 0);
			ResolveShadowProgramVariables();
		}
#endif

#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
		const bool bCubeMapUnitsAvailable = VitaForwardCubeMapSupported(
			mpLowLevelGraphics->GetCaps(eGraphicCaps_MaxTextureImageUnits));
		if(bCubeMapUnitsAvailable)
		{
			mpForwardCubeProgram = CreateInlineProgram("VitaForwardSolidCube",
				&mpForwardCubeVertexShader, &mpForwardCubeFragmentShader);
			if(mpForwardCubeProgram)
			{
				mpForwardCubeProgram->SetSamplerToUnit("uDiffuseMap", 0);
				mpForwardCubeProgram->SetSamplerToUnit("uNormalMap", 1);
				mpForwardCubeProgram->SetSamplerToUnit("uSpecularMap", 2);
				mpForwardCubeProgram->SetSamplerToUnit("uAuxMap", 3);
				mpForwardCubeProgram->SetSamplerToUnit("uCubeMap",
					kVitaForwardCubeMapTextureUnit);
				ResolveForwardProgramVariables(mpForwardCubeProgram,
					mForwardCubeVars);
			}

#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
			mpForwardShadowCubeProgram = CreateInlineProgram(
				"VitaForwardSolidShadowCube",
				&mpForwardShadowCubeVertexShader,
				&mpForwardShadowCubeFragmentShader);
			if(mpForwardShadowCubeProgram)
			{
				mpForwardShadowCubeProgram->SetSamplerToUnit("uDiffuseMap", 0);
				mpForwardShadowCubeProgram->SetSamplerToUnit("uNormalMap", 1);
				mpForwardShadowCubeProgram->SetSamplerToUnit("uSpecularMap", 2);
				mpForwardShadowCubeProgram->SetSamplerToUnit("uAuxMap", 3);
				mpForwardShadowCubeProgram->SetSamplerToUnit("uShadowMap",
					kVitaForwardShadowTextureUnit);
				mpForwardShadowCubeProgram->SetSamplerToUnit("uCubeMap",
					kVitaForwardCubeMapTextureUnit);
				ResolveForwardProgramVariables(mpForwardShadowCubeProgram,
					mForwardShadowCubeVars);
			}
#endif
		}
		else
		{
			Warning("Vita forward: authored cubemap reflections require six "
				"fragment texture units; this backend reports fewer.\n");
		}
		mbCubeReflectionReady = mpForwardCubeProgram != NULL;
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		if(mpForwardShadowProgram != NULL && mbCubeReflectionReady &&
			mpForwardShadowCubeProgram == NULL)
		{
			Warning("Vita forward: the combined shadow/cubemap shader is "
				"unavailable; shadowed reflective solids will use the bounded "
				"shadow variant without environment reflection.\n");
		}
#endif
#endif

		mpTransProgram = CreateInlineProgram("VitaForwardTranslucent",
			&mpTransVertexShader, &mpTransFragmentShader);
		if(mpTransProgram)
		{
			mpTransProgram->SetSamplerToUnit("uDiffuseMap", 0);
			ResolveTransProgramVariables(mpTransProgram, mTransVars);
		}
		if(VitaGxmForwardTranslucentAddEnabled())
		{
			mpTransAddProgram = CreateInlineProgram("VitaForwardTranslucentAdd",
				&mpTransAddVertexShader, &mpTransAddFragmentShader);
		}
		if(mpTransAddProgram)
		{
			mpTransAddProgram->SetSamplerToUnit("uDiffuseMap", 0);
			ResolveTransProgramVariables(mpTransAddProgram, mTransAddVars);
		}

		mpSkyBoxProgram = CreateInlineProgram("VitaForwardSkyBox",
			&mpSkyBoxVertexShader, &mpSkyBoxFragmentShader);
		if(mpSkyBoxProgram)
		{
			mpSkyBoxProgram->SetSamplerToUnit("uSkyBoxMap", 0);
			ResolveSkyBoxProgramVariables();
		}

		if(mPerformanceSettings.mbNativeBloom)
		{
			mpBloomThresholdProgram = CreateInlineProgram(
				"VitaForwardBloomThreshold", &mpBloomThresholdVertexShader,
				&mpBloomThresholdFragmentShader);
			if(mpBloomThresholdProgram)
				mpBloomThresholdProgram->SetSamplerToUnit("uSceneMap", 0);

			mpBloomBlurProgram = CreateInlineProgram("VitaForwardBloomBlur",
				&mpBloomBlurVertexShader, &mpBloomBlurFragmentShader);
			if(mpBloomBlurProgram)
				mpBloomBlurProgram->SetSamplerToUnit("uBlurMap", 0);
		}

		mpSceneCompositeProgram = CreateInlineProgram(
			"VitaForwardSceneComposite", &mpSceneCompositeVertexShader,
			&mpSceneCompositeFragmentShader);
		if(mpSceneCompositeProgram)
		{
			mpSceneCompositeProgram->SetSamplerToUnit("uSceneMap", 0);
		}

		mpSceneEffectsCompositeProgram = CreateInlineProgram(
			"VitaForwardSceneEffectsComposite",
			&mpSceneEffectsCompositeVertexShader,
			&mpSceneEffectsCompositeFragmentShader);
		if(mpSceneEffectsCompositeProgram)
		{
			mpSceneEffectsCompositeProgram->SetSamplerToUnit("uSceneMap", 0);
			mpSceneEffectsCompositeProgram->SetSamplerToUnit("uAmpMap0", 1);
			mpSceneEffectsCompositeProgram->SetSamplerToUnit("uAmpMap1", 2);
			mpSceneEffectsCompositeProgram->SetSamplerToUnit("uZoomMap", 3);
			mpSceneEffectsCompositeProgram->SetSamplerToUnit("uSepiaMap", 4);
		}

		mpImageTrailAccumProgram = CreateInlineProgram(
			"VitaForwardImageTrailAccum",
			&mpImageTrailAccumVertexShader,
			&mpImageTrailAccumFragmentShader);
		if(mpImageTrailAccumProgram)
		{
			mpImageTrailAccumProgram->SetSamplerToUnit("uSceneMap", 0);
			mpImageTrailAccumProgram->SetSamplerToUnit("uAmpMap0", 1);
			mpImageTrailAccumProgram->SetSamplerToUnit("uAmpMap1", 2);
			mpImageTrailAccumProgram->SetSamplerToUnit("uZoomMap", 3);
		}
		ResolvePostProgramVariables();

		return mpForwardProgram != NULL && mpTransProgram != NULL;
	}

	iGpuProgram *cRendererVitaForward::CreateInlineProgram(
		const tString& asName, iGpuShader **appVertexShader,
		iGpuShader **appFragmentShader)
	{
		*appVertexShader = NULL;
		*appFragmentShader = NULL;

#if !defined(HPL2_VITA)
		(void)asName;
		return NULL;
#else
		const cVitaGxmForwardProgramContract *pContract =
			VitaGxmFindForwardProgramContract(asName.c_str());
		cVitaGxmForwardShaderSourceView vertexSource;
		cVitaGxmForwardShaderSourceView fragmentSource;
		if(pContract == NULL ||
			!VitaGxmGetForwardShaderSource(pContract->mProgram,
				eVitaGxmForwardStage_Vertex, vertexSource) ||
			!VitaGxmGetForwardShaderSource(pContract->mProgram,
				eVitaGxmForwardStage_Fragment, fragmentSource))
		{
			Error("Could not resolve native Cg sources for '%s'.\n",
				asName.c_str());
			return NULL;
		}
		iGpuShader *pVertexShader = mpLowLevelGraphics->CreateGpuShader(
			asName + "Vertex", eGpuShaderType_Vertex);
		if(pVertexShader == NULL ||
			!pVertexShader->CreateFromString(vertexSource.mpSource, "main", true))
		{
			Error("Could not compile inline vertex shader '%s'.\n", asName.c_str());
			if(pVertexShader) hplDelete(pVertexShader);
			return NULL;
		}

		iGpuShader *pFragmentShader = mpLowLevelGraphics->CreateGpuShader(
			asName + "Fragment", eGpuShaderType_Fragment);
		if(pFragmentShader == NULL ||
			!pFragmentShader->CreateFromString(fragmentSource.mpSource, "main", true))
		{
			Error("Could not compile inline fragment shader '%s'.\n", asName.c_str());
			if(pFragmentShader) hplDelete(pFragmentShader);
			hplDelete(pVertexShader);
			return NULL;
		}

		iGpuProgram *pProgram = mpGraphics->CreateGpuProgram(asName);
		if(pProgram == NULL)
		{
			Error("Could not allocate inline program '%s'.\n", asName.c_str());
			hplDelete(pFragmentShader);
			hplDelete(pVertexShader);
			return NULL;
		}
		pProgram->SetAutoDestroyShaders(false);
		pProgram->SetShader(eGpuShaderType_Vertex, pVertexShader);
		pProgram->SetShader(eGpuShaderType_Fragment, pFragmentShader);
		if(!pProgram->Link())
		{
			Error("Could not link inline program '%s'.\n", asName.c_str());
			mpGraphics->DestroyGpuProgram(pProgram);
			hplDelete(pFragmentShader);
			hplDelete(pVertexShader);
			return NULL;
		}

		*appVertexShader = pVertexShader;
		*appFragmentShader = pFragmentShader;
		return pProgram;
#endif
	}

	void cRendererVitaForward::DestroyInlineProgram(iGpuProgram *&apProgram,
		iGpuShader *&apVertexShader, iGpuShader *&apFragmentShader)
	{
		// The program destructor detaches shaders, so it must run first.
		if(apProgram)
		{
			mpGraphics->DestroyGpuProgram(apProgram);
			apProgram = NULL;
		}
		if(apFragmentShader)
		{
			hplDelete(apFragmentShader);
			apFragmentShader = NULL;
		}
		if(apVertexShader)
		{
			hplDelete(apVertexShader);
			apVertexShader = NULL;
		}
	}

	void cRendererVitaForward::ResolveForwardProgramVariables(
		iGpuProgram *apProgram, cForwardProgramVars& aVars)
	{
		aVars.mlHasDiffuse = apProgram->GetVariableId("uHasDiffuse");
		aVars.mlHasNormal = apProgram->GetVariableId("uHasNormal");
		aVars.mlHasSpecular = apProgram->GetVariableId("uHasSpecular");
		aVars.mlAuxMode = apProgram->GetVariableId("uAuxMode");
		aVars.mlIlluminationAmount =
			apProgram->GetVariableId("uIlluminationAmount");
		aVars.mlCoverage = apProgram->GetVariableId("uCoverage");
		aVars.mlEmissionOnly = apProgram->GetVariableId("uEmissionOnly");
		aVars.mlUvMatrix = apProgram->GetVariableId("uUvMatrix");
		aVars.mlBoxAmbient = apProgram->GetVariableId("uBoxAmbient");
		aVars.mlFogEnabled = apProgram->GetVariableId("uFogEnabled");
		aVars.mlFogStartLength = apProgram->GetVariableId("uFogStartLength");
		aVars.mlFogColor = apProgram->GetVariableId("uFogColor");
		aVars.mlFogFalloff = apProgram->GetVariableId("uFogFalloff");
		aVars.mlInverseGamma = apProgram->GetVariableId("uInverseGamma");
		aVars.mlLightFalloffModes =
			apProgram->GetVariableId("uLightFalloffModes");
		aVars.mlActiveLightCount =
			apProgram->GetVariableId("uActiveLightCount");
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		aVars.mlShadowActive = apProgram->GetVariableId("uShadowActive");
		aVars.mlShadowLightIndex = apProgram->GetVariableId("uShadowLightIndex");
		aVars.mlShadowViewProjection =
			apProgram->GetVariableId("uShadowViewProjection");
#endif
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
		aVars.mlHasCubeMap = apProgram->GetVariableId("uHasCubeMap");
		aVars.mlHasCubeMapAlpha =
			apProgram->GetVariableId("uHasCubeMapAlpha");
		aVars.mlFresnelBiasPower =
			apProgram->GetVariableId("uFresnelBiasPower");
		aVars.mlInverseViewRotation =
			apProgram->GetVariableId("uInverseViewRotation");
#endif

		for(int i = 0; i < kMaxForwardLights; ++i)
		{
			const tString sIndex = cString::ToString(i);
			aVars.mlLightPositionRadius[i] = apProgram->GetVariableId(
				"uLightPositionRadius" + sIndex);
			aVars.mlLightColor[i] = apProgram->GetVariableId(
				"uLightColor" + sIndex);
			aVars.mlLightDirectionCone[i] = apProgram->GetVariableId(
				"uLightDirectionCone" + sIndex);
		}
	}

#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
	void cRendererVitaForward::ResolveShadowProgramVariables()
	{
		mShadowVars.mlHasAlpha = mpShadowProgram->GetVariableId("uHasAlpha");
		mShadowVars.mlCoverage = mpShadowProgram->GetVariableId("uCoverage");
		mShadowVars.mlUvMatrix = mpShadowProgram->GetVariableId("uUvMatrix");
	}
#endif

	void cRendererVitaForward::ResolveTransProgramVariables(
		iGpuProgram *apProgram, cTransProgramVars& aVars)
	{
		aVars.mlHasDiffuse = apProgram->GetVariableId("uHasDiffuse");
		aVars.mlAlpha = apProgram->GetVariableId("uAlpha");
		aVars.mlBlendMode = apProgram->GetVariableId("uBlendMode");
		aVars.mlCoverage = apProgram->GetVariableId("uCoverage");
		aVars.mlFogEnabled = apProgram->GetVariableId("uFogEnabled");
		aVars.mlFogStartLength = apProgram->GetVariableId("uFogStartLength");
		aVars.mlFogColor = apProgram->GetVariableId("uFogColor");
		aVars.mlFogFalloff = apProgram->GetVariableId("uFogFalloff");
		aVars.mlInverseGamma = apProgram->GetVariableId("uInverseGamma");
	}

	void cRendererVitaForward::ResolveSkyBoxProgramVariables()
	{
		mSkyBoxVars.mlColor = mpSkyBoxProgram->GetVariableId("uSkyBoxColor");
		mSkyBoxVars.mlInverseGamma =
			mpSkyBoxProgram->GetVariableId("uInverseGamma");
	}

	void cRendererVitaForward::ResolvePostProgramVariables()
	{
		if(mpBloomThresholdProgram)
		{
			mBloomThresholdVars.mlSourceTexel =
				mpBloomThresholdProgram->GetVariableId("uSourceTexel");
		}
		if(mpBloomBlurProgram)
		{
			mBloomBlurVars.mlTexelStep =
				mpBloomBlurProgram->GetVariableId("uTexelStep");
		}
		if(mpSceneCompositeProgram)
		{
			mSceneCompositeVars.mlInverseGamma =
				mpSceneCompositeProgram->GetVariableId("uInverseGamma");
		}
		if(mpSceneEffectsCompositeProgram)
		{
			mSceneEffectsCompositeVars.mlInverseGamma =
				mpSceneEffectsCompositeProgram->GetVariableId("uInverseGamma");
			mSceneEffectsCompositeVars.mlSceneTexel =
				mpSceneEffectsCompositeProgram->GetVariableId("uSceneTexel");
			mSceneEffectsCompositeVars.mlDistortionTimeBlend =
				mpSceneEffectsCompositeProgram->GetVariableId(
					"uDistortionTimeBlend");
			mSceneEffectsCompositeVars.mlDistortionAlpha =
				mpSceneEffectsCompositeProgram->GetVariableId("uDistortionAlpha");
			mSceneEffectsCompositeVars.mlRadialBlur =
				mpSceneEffectsCompositeProgram->GetVariableId("uRadialBlur");
			mSceneEffectsCompositeVars.mlSepiaAmount =
				mpSceneEffectsCompositeProgram->GetVariableId("uSepiaAmount");
		}
		if(mpImageTrailAccumProgram)
		{
			mImageTrailAccumVars.mlSceneTexel =
				mpImageTrailAccumProgram->GetVariableId("uSceneTexel");
			mImageTrailAccumVars.mlDistortionTimeBlend =
				mpImageTrailAccumProgram->GetVariableId(
					"uDistortionTimeBlend");
			mImageTrailAccumVars.mlDistortionAlpha =
				mpImageTrailAccumProgram->GetVariableId("uDistortionAlpha");
			mImageTrailAccumVars.mlSourceAlpha =
				mpImageTrailAccumProgram->GetVariableId("uSourceAlpha");
		}
	}

	//////////////////////////////////////////////////////////////////////////
	// RENDER PIPELINE
	//////////////////////////////////////////////////////////////////////////

	bool cRendererVitaForward::CreateScenePostResources()
	{
		DestroyScenePostResources();
		if(mpLowLevelGraphics->GetCaps(eGraphicCaps_MaxTextureImageUnits) <=
			kVitaForwardPostMaximumTextureUnit)
		{
			Error("Vita scene post: fragment texture units zero through four are "
				"required.\n");
			return false;
		}

		mpSceneColorTexture = mpGraphics->CreateTexture(
			"VitaForwardSceneColor", eTextureType_2D,
			eTextureUsage_RenderTarget);
		if(mpSceneColorTexture == NULL)
		{
			Error("Vita scene post: could not create the scene-color texture.\n");
			DestroyScenePostResources();
			return false;
		}
#if defined(HPL2_VITA) && defined(HPL2_VITA_DEBUG_DIAGNOSTICS) && \
	(defined(HPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT) || \
	 defined(HPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT))
		cTextureVitaGxm *pVitaSceneColor =
			dynamic_cast<cTextureVitaGxm*>(mpSceneColorTexture);
		if(pVitaSceneColor == NULL ||
			!pVitaSceneColor->RequestDedicatedCdramForDiagnostics())
		{
			Error("Vita scene post: could not request dedicated CDRAM for the "
				"scene-color texture.\n");
			DestroyScenePostResources();
			return false;
		}
#endif
		if(!mpSceneColorTexture->CreateFromRawData(
				cVector3l(mPerformanceSettings.mlSceneWidth,
					mPerformanceSettings.mlSceneHeight, 1),
				ePixelFormat_RGBA, NULL))
		{
			Error("Vita scene post: could not allocate the %dx%d RGBA8 scene "
				"texture.\n", mPerformanceSettings.mlSceneWidth,
				mPerformanceSettings.mlSceneHeight);
			DestroyScenePostResources();
			return false;
		}
#if defined(HPL2_VITA) && defined(HPL2_VITA_DEBUG_DIAGNOSTICS) && \
	(defined(HPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT) || \
	 defined(HPL2_VITA_FORWARD_SCENE_COLOR_CDRAM_EXPERIMENT))
		Log("[vita-gxm-cdram] scene-color requested=%s actual=%s fallback=%u\n",
			VitaGxmMemoryDomainName(eVitaGxmMemoryDomain_DedicatedCdram),
			VitaGxmMemoryDomainName(
				pVitaSceneColor->GetActualMemoryDomainForDiagnostics()),
			pVitaSceneColor->UsedMemoryDomainFallbackForDiagnostics()
				? 1u : 0u);
#endif
		mpSceneColorTexture->SetFilter(eTextureFilter_Bilinear);
		mpSceneColorTexture->SetWrapSTR(eTextureWrap_ClampToEdge);

		const cVector2l vSceneSize(mPerformanceSettings.mlSceneWidth,
			mPerformanceSettings.mlSceneHeight);
#if defined(HPL2_VITA) && defined(HPL2_VITA_DEBUG_DIAGNOSTICS) && \
	(defined(HPL2_VITA_FORWARD_SCENE_CDRAM_EXPERIMENT) || \
	 defined(HPL2_VITA_FORWARD_SCENE_DEPTH_CDRAM_EXPERIMENT))
		mpSceneDepthBuffer =
			mpGraphics->CreateVitaForwardSceneDepthInCdramForDiagnostics(
				vSceneSize);
#else
		mpSceneDepthBuffer = mpGraphics->CreateDepthStencilBuffer(
			vSceneSize, 16, 0, false);
#endif
		mpSceneFrameBuffer = mpGraphics->CreateFrameBuffer(
			"VitaForwardSceneBuffer");
		if(mpSceneDepthBuffer == NULL || mpSceneFrameBuffer == NULL)
		{
			Error("Vita scene post: could not allocate the scene D16/framebuffer.\n");
			DestroyScenePostResources();
			return false;
		}
		mpSceneFrameBuffer->SetTexture2D(0, mpSceneColorTexture);
		mpSceneFrameBuffer->SetDepthStencilBuffer(mpSceneDepthBuffer);
		if(!mpSceneFrameBuffer->CompileAndValidate())
		{
			Error("Vita scene post: the RGBA8+D16 scene framebuffer did not "
				"validate.\n");
			DestroyScenePostResources();
			return false;
		}

		/*
		 * The scene itself is already rendered at this resolution. Keep the
		 * expensive distortion/radial/sepia shader here too, then let the cheap
		 * one-sample composite perform the 960x544 upscale and final gamma. This
		 * cuts effect-fragment coverage by four without changing world projection,
		 * temporal-trail order, or the authored effect math.
		 */
		if(mpSceneEffectsCompositeProgram != NULL)
		{
			mpSceneEffectsResolveTexture = mpGraphics->CreateTexture(
				"VitaForwardSceneEffectsResolve", eTextureType_2D,
				eTextureUsage_RenderTarget);
			if(mpSceneEffectsResolveTexture != NULL &&
				mpSceneEffectsResolveTexture->CreateFromRawData(
					cVector3l(VitaForwardInternalEffectsResolveDimension(
							mPerformanceSettings.mlSceneWidth),
						VitaForwardInternalEffectsResolveDimension(
							mPerformanceSettings.mlSceneHeight), 1),
					ePixelFormat_RGBA, NULL))
			{
				mpSceneEffectsResolveTexture->SetFilter(eTextureFilter_Bilinear);
				mpSceneEffectsResolveTexture->SetWrapSTR(
					eTextureWrap_ClampToEdge);
				mpSceneEffectsResolveFrameBuffer = mpGraphics->CreateFrameBuffer(
					"VitaForwardSceneEffectsResolveBuffer");
				if(mpSceneEffectsResolveFrameBuffer != NULL)
				{
					mpSceneEffectsResolveFrameBuffer->SetTexture2D(0,
						mpSceneEffectsResolveTexture);
					if(!mpSceneEffectsResolveFrameBuffer->CompileAndValidate())
					{
						mpGraphics->DestroyFrameBuffer(
							mpSceneEffectsResolveFrameBuffer);
						mpSceneEffectsResolveFrameBuffer = NULL;
					}
				}
			}
			if(mpSceneEffectsResolveTexture == NULL ||
				mpSceneEffectsResolveFrameBuffer == NULL)
			{
				if(mpSceneEffectsResolveFrameBuffer)
					mpGraphics->DestroyFrameBuffer(
						mpSceneEffectsResolveFrameBuffer);
				if(mpSceneEffectsResolveTexture)
					mpGraphics->DestroyTexture(mpSceneEffectsResolveTexture);
				mpSceneEffectsResolveFrameBuffer = NULL;
				mpSceneEffectsResolveTexture = NULL;
				Warning("Vita scene post: internal effects resolve allocation "
					"failed; effects will use the full-display fallback.\n");
			}
			else
			{
				Log("Vita screen effects resolve: %dx%d linear target before "
					"the final 960x544 gamma/upscale.\n",
					mPerformanceSettings.mlSceneWidth,
					mPerformanceSettings.mlSceneHeight);
			}
		}

		for(int i = 0; mPerformanceSettings.mbNativeBloom && i < 2; ++i)
		{
			const tString sIndex = cString::ToString(i);
			mpBloomTextures[i] = mpGraphics->CreateTexture(
				"VitaForwardBloomColor" + sIndex, eTextureType_2D,
				eTextureUsage_RenderTarget);
			if(mpBloomTextures[i] == NULL ||
				!mpBloomTextures[i]->CreateFromRawData(
					cVector3l(mPerformanceSettings.mlBloomWidth,
						mPerformanceSettings.mlBloomHeight, 1),
					ePixelFormat_RGBA, NULL))
			{
				Error("Vita scene post: could not allocate quarter-resolution "
					"RGBA8 bloom texture %d.\n", i);
				DestroyScenePostResources();
				return false;
			}
			mpBloomTextures[i]->SetFilter(eTextureFilter_Bilinear);
			mpBloomTextures[i]->SetWrapSTR(eTextureWrap_ClampToEdge);
			mpBloomFrameBuffers[i] = mpGraphics->CreateFrameBuffer(
				"VitaForwardBloomBuffer" + sIndex);
			if(mpBloomFrameBuffers[i] == NULL)
			{
				Error("Vita scene post: could not allocate bloom framebuffer %d.\n",
					i);
				DestroyScenePostResources();
				return false;
			}
			mpBloomFrameBuffers[i]->SetTexture2D(0, mpBloomTextures[i]);
			if(!mpBloomFrameBuffers[i]->CompileAndValidate())
			{
				Error("Vita scene post: depthless bloom framebuffer %d did not "
					"validate.\n", i);
				DestroyScenePostResources();
				return false;
			}
		}

		mpImageTrailHistoryTexture = mpGraphics->CreateTexture(
			"VitaForwardImageTrailHistory", eTextureType_2D,
			eTextureUsage_RenderTarget);
		if(mpImageTrailHistoryTexture != NULL &&
			mpImageTrailHistoryTexture->CreateFromRawData(
				cVector3l(VitaForwardImageTrailHistoryDimension(
						mPerformanceSettings.mlSceneWidth),
					VitaForwardImageTrailHistoryDimension(
						mPerformanceSettings.mlSceneHeight), 1),
				ePixelFormat_RGBA, NULL))
		{
			mpImageTrailHistoryTexture->SetFilter(eTextureFilter_Bilinear);
			mpImageTrailHistoryTexture->SetWrapSTR(eTextureWrap_ClampToEdge);
			mpImageTrailHistoryFrameBuffer = mpGraphics->CreateFrameBuffer(
				"VitaForwardImageTrailHistoryBuffer");
			if(mpImageTrailHistoryFrameBuffer != NULL)
			{
				mpImageTrailHistoryFrameBuffer->SetTexture2D(0,
					mpImageTrailHistoryTexture);
				if(!mpImageTrailHistoryFrameBuffer->CompileAndValidate())
				{
					mpGraphics->DestroyFrameBuffer(
						mpImageTrailHistoryFrameBuffer);
					mpImageTrailHistoryFrameBuffer = NULL;
				}
			}
		}
		if(mpImageTrailHistoryTexture == NULL ||
			mpImageTrailHistoryFrameBuffer == NULL)
		{
			if(mpImageTrailHistoryFrameBuffer)
				mpGraphics->DestroyFrameBuffer(
					mpImageTrailHistoryFrameBuffer);
			if(mpImageTrailHistoryTexture)
				mpGraphics->DestroyTexture(mpImageTrailHistoryTexture);
			mpImageTrailHistoryFrameBuffer = NULL;
			mpImageTrailHistoryTexture = NULL;
			Warning("Vita scene post: image-trail history allocation failed; "
				"temporal trails are disabled.\n");
		}
		InvalidateImageTrailHistory();

		mpScenePostQuad = mpLowLevelGraphics->CreateVertexBuffer(
			eVertexBufferType_Hardware, eVertexBufferDrawType_Quad,
			eVertexBufferUsageType_Static);
		if(mpScenePostQuad == NULL)
		{
			Error("Vita scene post: could not allocate the full-screen quad.\n");
			DestroyScenePostResources();
			return false;
		}
		mpScenePostQuad->CreateElementArray(eVertexBufferElement_Position,
			eVertexBufferElementFormat_Float, 4);
		mpScenePostQuad->CreateElementArray(eVertexBufferElement_Texture0,
			eVertexBufferElementFormat_Float, 3);
		for(int i = 0; i < 4; ++i) mpScenePostQuad->AddIndex(i);
		mpScenePostQuad->AddVertexVec3f(eVertexBufferElement_Texture0,
			cVector3f(0.0f, 0.0f, 0.0f));
		mpScenePostQuad->AddVertexVec3f(eVertexBufferElement_Position,
			cVector3f(0.0f, 0.0f, 0.0f));
		mpScenePostQuad->AddVertexVec3f(eVertexBufferElement_Texture0,
			cVector3f(1.0f, 0.0f, 0.0f));
		mpScenePostQuad->AddVertexVec3f(eVertexBufferElement_Position,
			cVector3f(1.0f, 0.0f, 0.0f));
		mpScenePostQuad->AddVertexVec3f(eVertexBufferElement_Texture0,
			cVector3f(1.0f, 1.0f, 0.0f));
		mpScenePostQuad->AddVertexVec3f(eVertexBufferElement_Position,
			cVector3f(1.0f, 1.0f, 0.0f));
		mpScenePostQuad->AddVertexVec3f(eVertexBufferElement_Texture0,
			cVector3f(0.0f, 1.0f, 0.0f));
		mpScenePostQuad->AddVertexVec3f(eVertexBufferElement_Position,
			cVector3f(0.0f, 1.0f, 0.0f));
		if(!mpScenePostQuad->Compile(0))
		{
			Error("Vita scene post: the full-screen quad did not validate.\n");
			DestroyScenePostResources();
			return false;
		}

		return true;
	}

	void cRendererVitaForward::DestroyScenePostResources()
	{
		mbScenePostFrameActive = false;
		mbScenePostResourcesReady = false;
		InvalidateImageTrailHistory();
		mpImageTrailWorld = NULL;
		if(mpScenePostQuad) hplDelete(mpScenePostQuad);
		mpScenePostQuad = NULL;
		for(int i = 0; i < 2; ++i)
		{
			if(mpBloomFrameBuffers[i])
				mpGraphics->DestroyFrameBuffer(mpBloomFrameBuffers[i]);
			if(mpBloomTextures[i])
				mpGraphics->DestroyTexture(mpBloomTextures[i]);
			mpBloomFrameBuffers[i] = NULL;
			mpBloomTextures[i] = NULL;
		}
		if(mpImageTrailHistoryFrameBuffer)
			mpGraphics->DestroyFrameBuffer(mpImageTrailHistoryFrameBuffer);
		if(mpImageTrailHistoryTexture)
			mpGraphics->DestroyTexture(mpImageTrailHistoryTexture);
		if(mpSceneEffectsResolveFrameBuffer)
			mpGraphics->DestroyFrameBuffer(mpSceneEffectsResolveFrameBuffer);
		if(mpSceneEffectsResolveTexture)
			mpGraphics->DestroyTexture(mpSceneEffectsResolveTexture);
		if(mpSceneFrameBuffer)
			mpGraphics->DestroyFrameBuffer(mpSceneFrameBuffer);
		if(mpSceneDepthBuffer)
			mpGraphics->DestoroyDepthStencilBuffer(mpSceneDepthBuffer);
		if(mpSceneColorTexture)
			mpGraphics->DestroyTexture(mpSceneColorTexture);
		mpSceneFrameBuffer = NULL;
		mpSceneDepthBuffer = NULL;
		mpSceneColorTexture = NULL;
		mpImageTrailHistoryFrameBuffer = NULL;
		mpImageTrailHistoryTexture = NULL;
		mpSceneEffectsResolveFrameBuffer = NULL;
		mpSceneEffectsResolveTexture = NULL;
	}

	bool cRendererVitaForward::SetScenePostFrameBuffer(
		iFrameBuffer *apFrameBuffer, bool abRequestedDisplayTarget)
	{
		SetFrameBuffer(apFrameBuffer, abRequestedDisplayTarget, false);
		return mpLowLevelGraphics->GetCurrentFrameBuffer() == apFrameBuffer;
	}

	bool cRendererVitaForward::BeginScenePostProcess()
	{
		mbScenePostFrameActive = false;
		mbSkipImageTrailAccumulationThisFrame = false;
		if(mpImageTrailWorld != mpCurrentWorld)
		{
			mpImageTrailWorld = mpCurrentWorld;
			InvalidateImageTrailHistory();
		}
		if(!mbScenePostResourcesReady || mpCurrentRenderTarget == NULL ||
			mpCurrentSettings == NULL)
			return false;

		cVitaForwardPostInputs inputs;
		inputs.mlTargetX = mpCurrentRenderTarget->mvPos.x;
		inputs.mlTargetY = mpCurrentRenderTarget->mvPos.y;
		inputs.mlTargetWidth = mvRenderTargetSize.x;
		inputs.mlTargetHeight = mvRenderTargetSize.y;
		inputs.mlMaximumTextureUnits =
			mpLowLevelGraphics->GetCaps(eGraphicCaps_MaxTextureImageUnits);
		inputs.mbRequestedTargetIsDisplay =
			mpCurrentRenderTarget->mpFrameBuffer == NULL;
		inputs.mbReflectionView = mpCurrentSettings->mbIsReflection;
		inputs.mbStandardPostChainActive = mbSendFrameBufferToPostEffects;
		cVitaForwardPostPlan plan;
		if(!VitaForwardBuildPostPlan(inputs, mPerformanceSettings, plan))
			return false;

		if(!SetScenePostFrameBuffer(mpSceneFrameBuffer, false))
		{
			FailScenePostProcess("scene-color begin", false);
			return false;
		}
		mbScenePostFrameActive = true;
		mpLowLevelGraphics->SetClearColor(mpCurrentSettings->mClearColor);
		mpLowLevelGraphics->SetClearDepth(1.0f);
		ClearFrameBuffer(eClearFrameBufferFlag_Color |
			eClearFrameBufferFlag_Depth, false);
		return true;
	}

	void cRendererVitaForward::SetupScenePostDraw(iGpuProgram *apProgram)
	{
		SetDepthTest(false);
		SetDepthWrite(false);
		SetCullActive(false);
		SetScissorActive(false);
		SetBlendMode(eMaterialBlendMode_None);
		SetAlphaMode(eMaterialAlphaMode_Solid);
		SetChannelMode(eMaterialChannelMode_RGBA);
		SetFlatProjection(cVector2f(1.0f, 1.0f), -1.0f, 1.0f);
		SetProgram(apProgram);
		SetVertexBuffer(mpScenePostQuad);
	}

	void cRendererVitaForward::DrawSceneComposite(iTexture *apSceneTexture,
		bool abRecordDiagnostics)
	{
#if !defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		(void)abRecordDiagnostics;
#endif
		iTexture *pSceneTexture = apSceneTexture != NULL
			? apSceneTexture : mpSceneColorTexture;
		SetupScenePostDraw(mpSceneCompositeProgram);
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		const float fInverseGamma = VitaForwardCompositeAbInverseGamma(
			mpLowLevelGraphics->GetGammaCorrection(),
			mbCompositeGammaEnabledForDiagnostics);
		if(abRecordDiagnostics)
		{
			mbLastCompositeActiveForDiagnostics = true;
			mbLastEffectsCompositeForDiagnostics = false;
		}
		mpSceneCompositeProgram->SetFloat(mSceneCompositeVars.mlInverseGamma,
			fInverseGamma);
#else
		mpSceneCompositeProgram->SetFloat(mSceneCompositeVars.mlInverseGamma,
			VitaForwardCompositeInverseGamma(
				mpLowLevelGraphics->GetGammaCorrection()));
#endif
		SetTexture(0, pSceneTexture);
		SetTextureRange(NULL, 1);
		DrawCurrent();
		SetTextureRange(NULL, 0);
		SetVertexBuffer(NULL);
		SetProgram(NULL);
		SetCullActive(true);
		SetDepthTest(true);
		SetDepthWrite(true);
		SetNormalFrustumProjection();
	}

	bool cRendererVitaForward::HasVisibleSceneEffects() const
	{
		return mpSceneEffectsCompositeProgram != NULL &&
			(mfInsanityWaveAlpha > 0.0001f ||
			 mfInsanityZoomAlpha > 0.0001f ||
			 mfRadialBlurSize > 0.0001f || mfSepiaAmount > 0.0001f);
	}

	bool cRendererVitaForward::HasVisibleImageTrail() const
	{
		return mpImageTrailAccumProgram != NULL &&
			mpImageTrailHistoryTexture != NULL &&
			mpImageTrailHistoryFrameBuffer != NULL &&
			mfImageTrailAmount > 0.0001f;
	}

	void cRendererVitaForward::DrawSceneEffectsComposite(
		iTexture *apSceneTexture,
		bool abApplyDistortion,
		bool abApplyFinalGamma)
	{
		iTexture *pSceneTexture = apSceneTexture != NULL
			? apSceneTexture : mpSceneColorTexture;
		SetupScenePostDraw(mpSceneEffectsCompositeProgram);
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		const float fInverseGamma = abApplyFinalGamma
			? VitaForwardCompositeAbInverseGamma(
				mpLowLevelGraphics->GetGammaCorrection(),
				mbCompositeGammaEnabledForDiagnostics)
			: VitaForwardInternalEffectsInverseGamma();
		mbLastCompositeActiveForDiagnostics = true;
		mbLastEffectsCompositeForDiagnostics = true;
		mpSceneEffectsCompositeProgram->SetFloat(
			mSceneEffectsCompositeVars.mlInverseGamma, fInverseGamma);
#else
		mpSceneEffectsCompositeProgram->SetFloat(
			mSceneEffectsCompositeVars.mlInverseGamma,
			abApplyFinalGamma
				? VitaForwardCompositeInverseGamma(
					mpLowLevelGraphics->GetGammaCorrection())
				: VitaForwardInternalEffectsInverseGamma());
#endif
		mpSceneEffectsCompositeProgram->SetVec2f(
			mSceneEffectsCompositeVars.mlSceneTexel,
			1.0f / (float)mPerformanceSettings.mlSceneWidth,
			1.0f / (float)mPerformanceSettings.mlSceneHeight);
		mpSceneEffectsCompositeProgram->SetVec2f(
			mSceneEffectsCompositeVars.mlDistortionTimeBlend,
			mfInsanityTime, mfInsanityAnimationBlend);
		mpSceneEffectsCompositeProgram->SetVec2f(
			mSceneEffectsCompositeVars.mlDistortionAlpha,
			abApplyDistortion ? mfInsanityWaveAlpha : 0.0f,
			abApplyDistortion ? mfInsanityZoomAlpha : 0.0f);
		mpSceneEffectsCompositeProgram->SetVec2f(
			mSceneEffectsCompositeVars.mlRadialBlur,
			mfRadialBlurSize, mfRadialBlurStartDistance);
		mpSceneEffectsCompositeProgram->SetFloat(
			mSceneEffectsCompositeVars.mlSepiaAmount, mfSepiaAmount);
		SetTexture(0, pSceneTexture);
		// GXM fragment samplers must always reference valid storage even when a
		// uniform branch makes the authored distortion maps unnecessary.  Missing
		// game data already forces both distortion alphas to zero in the setter;
		// the resolved scene is therefore a safe, deterministic fallback.
		SetTexture(1, mpInsanityAmpMap[0] != NULL ? mpInsanityAmpMap[0] :
			mpSceneColorTexture);
		SetTexture(2, mpInsanityAmpMap[1] != NULL ? mpInsanityAmpMap[1] :
			mpSceneColorTexture);
		SetTexture(3, mpInsanityZoomMap != NULL ? mpInsanityZoomMap :
			mpSceneColorTexture);
		SetTexture(4, mpSepiaColorMap != NULL ? mpSepiaColorMap :
			mpSceneColorTexture);
		SetTextureRange(NULL, 5);
		DrawCurrent();
		SetTextureRange(NULL, 0);
		SetVertexBuffer(NULL);
		SetProgram(NULL);
		SetCullActive(true);
		SetDepthTest(true);
		SetDepthWrite(true);
		SetNormalFrustumProjection();
	}

	void cRendererVitaForward::DrawImageTrailAccumulation(float afSourceAlpha)
	{
		SetupScenePostDraw(mpImageTrailAccumProgram);
		mpImageTrailAccumProgram->SetVec2f(
			mImageTrailAccumVars.mlSceneTexel,
			1.0f / (float)mPerformanceSettings.mlSceneWidth,
			1.0f / (float)mPerformanceSettings.mlSceneHeight);
		mpImageTrailAccumProgram->SetVec2f(
			mImageTrailAccumVars.mlDistortionTimeBlend,
			mfInsanityTime, mfInsanityAnimationBlend);
		mpImageTrailAccumProgram->SetVec2f(
			mImageTrailAccumVars.mlDistortionAlpha,
			mfInsanityWaveAlpha, mfInsanityZoomAlpha);
		mpImageTrailAccumProgram->SetFloat(
			mImageTrailAccumVars.mlSourceAlpha,
			cMath::Clamp(afSourceAlpha, 0.0f, 1.0f));
		SetTexture(0, mpSceneColorTexture);
		SetTexture(1, mpInsanityAmpMap[0] != NULL ? mpInsanityAmpMap[0] :
			mpSceneColorTexture);
		SetTexture(2, mpInsanityAmpMap[1] != NULL ? mpInsanityAmpMap[1] :
			mpSceneColorTexture);
		SetTexture(3, mpInsanityZoomMap != NULL ? mpInsanityZoomMap :
			mpSceneColorTexture);
		SetTextureRange(NULL, 4);
		SetBlendMode(eMaterialBlendMode_Alpha);
		DrawCurrent();
		SetBlendMode(eMaterialBlendMode_None);
		SetTextureRange(NULL, 0);
		SetVertexBuffer(NULL);
		SetProgram(NULL);
		SetCullActive(true);
		SetDepthTest(true);
		SetDepthWrite(true);
		SetNormalFrustumProjection();
	}

	void cRendererVitaForward::FailScenePostProcess(const char *apStage,
		bool abAttemptVisibleComposite)
	{
		mbScenePostFrameActive = false;
		mbScenePostResourcesReady = false;
		if(!mbLoggedScenePostFailure)
		{
			Warning("Vita scene post failed during %s; disabling it and using "
				"the visible direct-render path on later frames.\n", apStage);
			mbLoggedScenePostFailure = true;
		}
		if(!abAttemptVisibleComposite || mpCurrentRenderTarget == NULL ||
			mpCurrentRenderTarget->mpFrameBuffer != NULL)
			return;
		if(SetScenePostFrameBuffer(NULL, true))
			DrawSceneComposite();
	}

	void cRendererVitaForward::RunScenePostProcess()
	{
		if(!mbScenePostFrameActive) return;
		if(mPerformanceSettings.mbNativeBloom)
		{
			if(!SetScenePostFrameBuffer(mpBloomFrameBuffers[0], false))
			{
				FailScenePostProcess("bloom downsample", true);
				return;
			}
			SetupScenePostDraw(mpBloomThresholdProgram);
			mpBloomThresholdProgram->SetVec2f(
				mBloomThresholdVars.mlSourceTexel,
				1.0f / (float)mPerformanceSettings.mlSceneWidth,
				1.0f / (float)mPerformanceSettings.mlSceneHeight);
			SetTexture(0, mpSceneColorTexture);
			SetTextureRange(NULL, 1);
			DrawCurrent();

			if(!SetScenePostFrameBuffer(mpBloomFrameBuffers[1], false))
			{
				FailScenePostProcess("horizontal bloom blur", true);
				return;
			}
			SetupScenePostDraw(mpBloomBlurProgram);
			mpBloomBlurProgram->SetVec2f(mBloomBlurVars.mlTexelStep,
				1.0f / (float)mPerformanceSettings.mlBloomWidth, 0.0f);
			SetTexture(0, mpBloomTextures[0]);
			SetTextureRange(NULL, 1);
			DrawCurrent();

			if(!SetScenePostFrameBuffer(mpBloomFrameBuffers[0], false))
			{
				FailScenePostProcess("vertical bloom blur", true);
				return;
			}
			SetupScenePostDraw(mpBloomBlurProgram);
			mpBloomBlurProgram->SetVec2f(mBloomBlurVars.mlTexelStep,
				0.0f, 1.0f / (float)mPerformanceSettings.mlBloomHeight);
			SetTexture(0, mpBloomTextures[1]);
			SetTextureRange(NULL, 1);
			DrawCurrent();
		}

		const bool bImageTrail = mbScenePostFrameActive &&
			HasVisibleImageTrail();
		if(bImageTrail)
			mfImageTrailPendingFrameTime += cMath::Max(mfCurrentFrameTime, 0.0f);
		else
			mfImageTrailPendingFrameTime = 0.0f;
		const bool bAccumulateImageTrail = bImageTrail &&
			!mbSkipImageTrailAccumulationThisFrame;
		if(bAccumulateImageTrail)
		{
			if(!SetScenePostFrameBuffer(mpImageTrailHistoryFrameBuffer, false))
			{
				InvalidateImageTrailHistory();
				FailScenePostProcess("image-trail accumulation", true);
				return;
			}
			const bool bClearHistory = mbImageTrailHistoryNeedsClear;
			if(bClearHistory)
			{
				mpLowLevelGraphics->SetClearColor(cColor(0.0f, 0.0f,
					0.0f, 0.0f));
				ClearFrameBuffer(eClearFrameBufferFlag_Color, false);
			}
			const float fSourceAlpha = bClearHistory ? 1.0f :
				PostEffectImageTrailSourceAlpha(mfImageTrailAmount,
					mfImageTrailPendingFrameTime);
			DrawImageTrailAccumulation(fSourceAlpha);
			mbImageTrailHistoryNeedsClear = false;
			mfImageTrailPendingFrameTime = 0.0f;
		}
		const bool bImageTrailHistoryReady = bImageTrail &&
			!mbImageTrailHistoryNeedsClear;

#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		if(mbCompositeProbeEnabledForDiagnostics)
		{
			const SceUInt64 probeStart = sceKernelGetSystemTimeWide();
			mpLowLevelGraphics->WaitAndFinishRendering();
			mlLastCompositePreFenceUsForDiagnostics =
				VitaForwardElapsedUs(probeStart);
		}
#endif
		// Distortion is already baked into persistent trail history. Radial blur and
		// sepia remain after the recurrence, matching the desktop effect order.
		const bool bHistoryNeedsFinalEffects =
			mpSceneEffectsCompositeProgram != NULL &&
			(mfRadialBlurSize > 0.0001f || mfSepiaAmount > 0.0001f);
		const bool bNeedsFinalEffects = bImageTrailHistoryReady
			? bHistoryNeedsFinalEffects : HasVisibleSceneEffects();
		iTexture *pFinalSceneTexture = bImageTrailHistoryReady
			? mpImageTrailHistoryTexture : mpSceneColorTexture;
		const bool bApplyFinalDistortion = !bImageTrailHistoryReady;
		bool bInternalEffectsResolved = false;
		if(bNeedsFinalEffects && mpSceneEffectsResolveTexture != NULL &&
			mpSceneEffectsResolveFrameBuffer != NULL)
		{
			if(SetScenePostFrameBuffer(mpSceneEffectsResolveFrameBuffer, false))
			{
				DrawSceneEffectsComposite(pFinalSceneTexture,
					bApplyFinalDistortion, false);
				bInternalEffectsResolved = true;
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
				mbLastInternalEffectsResolveForDiagnostics = true;
#endif
			}
			else if(!mbLoggedInternalEffectsResolveFailure)
			{
				Warning("Vita scene post: internal effects target selection "
					"failed; using the full-display fallback.\n");
				mbLoggedInternalEffectsResolveFailure = true;
			}
		}

		if(!SetScenePostFrameBuffer(NULL, true))
		{
			FailScenePostProcess("final display composite", false);
			return;
		}
		if(bInternalEffectsResolved)
		{
			// The effect target remains linear; final gamma is applied exactly once
			// here. Do not overwrite the per-frame effects diagnostic bit.
			DrawSceneComposite(mpSceneEffectsResolveTexture, false);
		}
		else if(bNeedsFinalEffects)
		{
			// Allocation or target selection failure retains the old visible path.
			DrawSceneEffectsComposite(pFinalSceneTexture,
				bApplyFinalDistortion, true);
		}
		else
			DrawSceneComposite(pFinalSceneTexture);
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		if(mbCompositeProbeEnabledForDiagnostics)
		{
			const SceUInt64 probeStart = sceKernelGetSystemTimeWide();
			mpLowLevelGraphics->WaitAndFinishRendering();
			mlLastCompositeFenceUsForDiagnostics =
				VitaForwardElapsedUs(probeStart);
		}
#endif
		mbScenePostFrameActive = false;
	}

	float cRendererVitaForward::GetSceneInverseGamma() const
	{
		return VitaForwardSceneInverseGamma(mbScenePostFrameActive,
			mpLowLevelGraphics->GetGammaCorrection());
	}

	void cRendererVitaForward::CopyToFrameBuffer()
	{
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		mbLastCompositeActiveForDiagnostics = false;
		mbLastEffectsCompositeForDiagnostics = false;
		mbLastInternalEffectsResolveForDiagnostics = false;
		mlLastCompositePreFenceUsForDiagnostics = 0;
		mlLastCompositeFenceUsForDiagnostics = 0;
		const SceUInt64 start = sceKernelGetSystemTimeWide();
#endif
		RunScenePostProcess();
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		mlLastPostProcessUs = VitaForwardElapsedUs(start);
#endif
	}

	void cRendererVitaForward::SetupRenderList()
	{
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		const SceUInt64 start = sceKernelGetSystemTimeWide();
#endif
		mpCurrentRenderList->Setup(mfCurrentFrameTime, mpCurrentFrustum);
		CheckForVisibleAndAddToList(
			mpCurrentWorld->GetRenderableContainer(eWorldContainerType_Static),
			eRenderableFlag_VisibleInNonReflection);
		CheckForVisibleAndAddToList(
			mpCurrentWorld->GetRenderableContainer(eWorldContainerType_Dynamic),
			eRenderableFlag_VisibleInNonReflection);

		mpCurrentRenderList->Compile(eRenderListCompileFlag_Diffuse |
			eRenderListCompileFlag_Decal |
			eRenderListCompileFlag_Translucent);
		mlLastSolidObjectCount = static_cast<unsigned int>(
			cMath::Max(mpCurrentRenderList->GetSolidObjectNum(), 0));
		mlLastTranslucentObjectCount = static_cast<unsigned int>(
			cMath::Max(mpCurrentRenderList->GetTransObjectNum(), 0));
		mlLastVisibleLightCount = static_cast<unsigned int>(
			cMath::Max(mpCurrentRenderList->GetLightNum(), 0));
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		mlLastRenderListSetupUs = VitaForwardElapsedUs(start);
#endif
	}

	void cRendererVitaForward::RenderObjects()
	{
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		mlLastSuppressedTranslucentObjectCount = 0;
		mlLastDirectLightObjectCount = 0;
		mlLastSuppressedDirectLightObjectCount = 0;
		mlLastFastLightMathObjectCount = 0;
		mlLastSelectiveLodDecalCandidateCount = 0;
		mlLastSelectiveLodDecalFadedCount = 0;
		mlLastSelectiveLodDecalCulledCount = 0;
		mlLastSelectiveLodParticleCandidateCount = 0;
		mlLastSelectiveLodParticleFadedCount = 0;
		mlLastSelectiveLodParticleCulledCount = 0;
		PruneSelectiveLodHistoryForDiagnostics();
#endif
		if(!BeginScenePostProcess())
		{
			// Reflection/sub-viewport renders and a failed post resource path still
			// need the base renderer's ordinary clear, which the Vita fast path
			// deliberately defers until the actual first target is known.
			SetFrameBuffer(mpCurrentRenderTarget->mpFrameBuffer, true, true);
			mpLowLevelGraphics->SetClearColor(mpCurrentSettings->mClearColor);
			mpLowLevelGraphics->SetClearDepth(1.0f);
			ClearFrameBuffer(eClearFrameBufferFlag_Color |
				eClearFrameBufferFlag_Depth, false);
		}
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		SceUInt64 phaseStart = sceKernelGetSystemTimeWide();
#endif
		BuildFrameLightLists();
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		mlLastLightListBuildUs = VitaForwardElapsedUs(phaseStart);
#endif
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		RenderFrameShadowMap();
#endif
		if(!mbLoggedFirstVisibleScene &&
			mpCurrentRenderList->GetSolidObjectNum() > 0)
		{
			Log("Vita forward first visible scene: solids=%d translucent=%d "
				"lights=%d (local=%d box=%d).\n",
				mpCurrentRenderList->GetSolidObjectNum(),
				mpCurrentRenderList->GetTransObjectNum(),
				mpCurrentRenderList->GetLightNum(),
				(int)mvFrameLocalLights.size(),
				(int)mvFrameBoxLights.size());
			mbLoggedFirstVisibleScene = true;
		}
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		phaseStart = sceKernelGetSystemTimeWide();
#endif
		RenderSolidObjects();
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		mlLastSolidPassUs = VitaForwardElapsedUs(phaseStart);
#endif

		// Register halo sources for backends that can answer non-blocking queries.
		// The translucent pass uses a depth-tested fallback when Vita cannot.
		AssignAndRenderOcclusionQueryObjects(false, NULL, true);

#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		phaseStart = sceKernelGetSystemTimeWide();
#endif
		RenderDecals();
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		mlLastDecalPassUs = VitaForwardElapsedUs(phaseStart);
#endif
		RunCallback(eRendererMessage_PostGBuffer);
		RenderSkyBox();
		RunCallback(eRendererMessage_PostSolid);
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		phaseStart = sceKernelGetSystemTimeWide();
#endif
		RenderTranslucent();
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		mlLastTranslucentPassUs = VitaForwardElapsedUs(phaseStart);
#endif
		RunCallback(eRendererMessage_PostTranslucent);
	}

	void cRendererVitaForward::RenderSkyBox()
	{
		if(mpCurrentWorld == NULL || !mpCurrentWorld->GetSkyBoxActive() ||
			!mbSkyBoxProgramReady || mpSkyBoxProgram == NULL ||
			mpCurrentWorld->GetSkyBoxTexture() == NULL ||
			mpCurrentWorld->GetSkyBoxVertexBuffer() == NULL)
			return;

		START_RENDER_PASS(VitaSkyBox);

		SetDepthTest(true);
		SetDepthWrite(false);
		SetBlendMode(eMaterialBlendMode_None);
		SetAlphaMode(eMaterialAlphaMode_Solid);
		SetChannelMode(eMaterialChannelMode_RGBA);

		m_mtxSkyBox = cMatrixf::Identity;
		const float fFarClip = mpCurrentFrustum->GetFarPlane();
		const float fSide = std::sqrt((fFarClip * fFarClip) / 3.0f) * 0.95f;
		m_mtxSkyBox.m[0][0] = fSide;
		m_mtxSkyBox.m[1][1] = fSide;
		m_mtxSkyBox.m[2][2] = fSide;
		m_mtxSkyBox.SetTranslation(mpCurrentFrustum->GetOrigin());
		SetMatrix(&m_mtxSkyBox);

		SetProgram(mpSkyBoxProgram);
		mpSkyBoxProgram->SetColor4f(mSkyBoxVars.mlColor,
			mpCurrentWorld->GetSkyBoxColor());
		mpSkyBoxProgram->SetFloat(mSkyBoxVars.mlInverseGamma,
			GetSceneInverseGamma());
		SetTexture(0, mpCurrentWorld->GetSkyBoxTexture());
		SetTextureRange(NULL, 1);
		SetVertexBuffer(mpCurrentWorld->GetSkyBoxVertexBuffer());
		DrawCurrent();

		END_RENDER_PASS();
	}

	//////////////////////////////////////////////////////////////////////////
	// LIGHT SELECTION
	//////////////////////////////////////////////////////////////////////////

	void cRendererVitaForward::BuildFrameLightLists()
	{
		// This token also distinguishes multiple render views within one engine
		// frame. Zero remains the never-built value after construction.
		++mlFrameLightUploadGeneration;
		if(mlFrameLightUploadGeneration == 0)
			++mlFrameLightUploadGeneration;

		const int lRenderFrame = GetRenderFrameCount();
		if(mpLightSlotWorld != mpCurrentWorld)
		{
			// A map transition destroys both renderables and lights. Never retain
			// opaque selection identities across that lifetime boundary.
			mLightSlotCache.clear();
			mvStaticLightStateSnapshot.clear();
			mpLightSlotWorld = mpCurrentWorld;
			mlLastLightSlotPruneFrame = lRenderFrame;
		}
		else if(lRenderFrame < mlLastLightSlotPruneFrame)
		{
			// Loading a save or resetting renderer state can rewind the frame
			// counter. Avoid retaining cache ages from the previous timeline.
			mLightSlotCache.clear();
			mlLastLightSlotPruneFrame = lRenderFrame;
		}
		else if(lRenderFrame - mlLastLightSlotPruneFrame >= 120)
		{
			// Renderables with transform-stable bounds retain exact static-light
			// influence and optional slot state while they are drawn. Remove entries
			// not touched for two seconds at 60 Hz so hidden or destroyed objects
			// cannot grow this bounded cache forever.
			tLightSlotCache::iterator it = mLightSlotCache.begin();
			while(it != mLightSlotCache.end())
			{
				tLightSlotCache::iterator current = it++;
				if(current->second.mlLastTouchedFrame > lRenderFrame ||
					lRenderFrame - current->second.mlLastTouchedFrame >= 120)
					mLightSlotCache.erase(current);
			}
			mlLastLightSlotPruneFrame = lRenderFrame;
		}

		mvFrameLocalLights.resize(0);
		mvFrameLightUploadPackets.resize(0);
		mvFrameLocalLightBroadPhaseStable.resize(0);
		mvFrameLocalLightBroadPhase.resize(0);
		mvFrameStaticLocalLightBroadPhaseStable.resize(0);
		mvFrameStaticLocalLightBroadPhase.resize(0);
		mvFrameDynamicLocalLightBroadPhaseStable.resize(0);
		mvFrameDynamicLocalLightBroadPhase.resize(0);
		mvFrameLocalLightStaticStateIndices.resize(0);
		mvFrameStaticLightLocalStableOrders.resize(0);
		mvFrameExpandedSpotEnvelopeRefs.resize(0);
		mvFrameExpandedSpotEnvelopes.resize(0);
		mvFrameBoxLights.resize(0);
		mvFrameBoxStaticStateIndices.resize(0);
		mvStaticLightStateScratch.resize(0);
		const int lLightCount = (int)mpCurrentWorld->GetLightList()->size();
		mvFrameLocalLights.reserve(lLightCount);
		mvFrameLightUploadPackets.reserve(lLightCount);
		mvFrameLocalLightBroadPhaseStable.reserve(lLightCount);
		mvFrameLocalLightBroadPhase.reserve(lLightCount);
		mvFrameStaticLocalLightBroadPhaseStable.reserve(lLightCount);
		mvFrameStaticLocalLightBroadPhase.reserve(lLightCount);
		mvFrameDynamicLocalLightBroadPhaseStable.reserve(lLightCount);
		mvFrameDynamicLocalLightBroadPhase.reserve(lLightCount);
		mvFrameLocalLightStaticStateIndices.reserve(lLightCount);
		mvFrameStaticLightLocalStableOrders.reserve(lLightCount);
		mvFrameExpandedSpotEnvelopeRefs.reserve(lLightCount);
		mvFrameExpandedSpotEnvelopes.reserve(lLightCount);
		mvFrameBoxLights.reserve(lLightCount);
		mvFrameBoxStaticStateIndices.reserve(lLightCount);
		mvStaticLightStateScratch.reserve(lLightCount);
		// Capacity is established once per frame, before any renderable enters the
		// per-object selection hot path. Every object's crowded candidate list can
		// therefore reuse this storage without allocating.
		mvLightSelectionScratch.reserve(lLightCount);
		mvDynamicLightSelectionScratch.reserve(lLightCount);
		mvLightBroadPhaseScratch.reserve(lLightCount);

		// Use the world's stable light order rather than the camera-frustum light
		// list. Rotating the camera must not replace a light across an entire
		// combined static mesh merely because its volume left the render list.
		cLightListIterator lightIt = mpCurrentWorld->GetLightIterator();
		unsigned int lAuthoredOrder = 0;
		while(lightIt.HasNext())
		{
			iLight *pLight = lightIt.Next();
			const unsigned int lThisAuthoredOrder = lAuthoredOrder++;
			if(pLight == NULL || !pLight->GetVisibleVar() ||
				LightPotentialIntensity(pLight) <= 0.0001f)
				continue;

			if(pLight->GetLightType() == eLightType_Box)
			{
				mvFrameBoxLights.push_back(static_cast<cLightBox*>(pLight));
				if(pLight->IsStatic())
				{
					mvStaticLightStateScratch.push_back(
						BuildStaticLightState(pLight, lThisAuthoredOrder));
					mvFrameStaticLightLocalStableOrders.push_back(0xFFFFFFFFu);
				}
			}
			else if(pLight->GetLightType() == eLightType_Point ||
				pLight->GetLightType() == eLightType_Spot)
			{
				const float fPotentialRadius = LightPotentialRadius(pLight);
				if(fPotentialRadius <= 0.0001f) continue;
				const unsigned int lStableOrder =
					static_cast<unsigned int>(mvFrameLocalLights.size());
				unsigned int lStaticStateIndex = 0xFFFFFFFFu;
				if(pLight->IsStatic())
				{
					lStaticStateIndex = static_cast<unsigned int>(
						mvStaticLightStateScratch.size());
					mvStaticLightStateScratch.push_back(
						BuildStaticLightState(pLight, lThisAuthoredOrder));
					mvFrameStaticLightLocalStableOrders.push_back(lStableOrder);
				}
				mvFrameLocalLights.push_back(pLight);
				mvFrameLocalLightStaticStateIndices.push_back(
					lStaticStateIndex);
				cVitaForwardFrameLightUploadPacket uploadPacket;
				BuildFrameLightUploadPacket(pLight, lStableOrder, uploadPacket);
				mvFrameLightUploadPackets.push_back(uploadPacket);
				const cVector3f& vPosition = pLight->GetWorldPosition();
				const cVitaForwardLightBroadPhaseEntry broadPhaseEntry =
					VitaForwardMakeLightBroadPhaseEntry(pLight,
						vPosition.x, vPosition.y, vPosition.z,
						fPotentialRadius, lStableOrder);
				mvFrameLocalLightBroadPhaseStable.push_back(broadPhaseEntry);
				if(lStaticStateIndex != 0xFFFFFFFFu)
				{
					mvFrameStaticLocalLightBroadPhaseStable.push_back(
						broadPhaseEntry);
				}
				else
				{
					mvFrameDynamicLocalLightBroadPhaseStable.push_back(
						broadPhaseEntry);
				}

				cFrameExpandedSpotEnvelopeRef envelopeRef;
				if(pLight->GetLightType() == eLightType_Spot)
				{
					const float fSelectionRadius =
						LightSelectionRadius(pLight);
					if(VitaForwardSpotSelectionNeedsExpandedFrustum(
						fSelectionRadius, pLight->GetRadius()))
					{
						envelopeRef.mfSelectionRadius = fSelectionRadius;
						envelopeRef.mbPrepared = true;
						cFrustum envelopeFrustum;
						if(BuildSpotSelectionEnvelopeFrustum(
							static_cast<cLightSpot*>(pLight),
							fSelectionRadius, envelopeFrustum))
						{
							envelopeRef.mlFrustumIndex = static_cast<int>(
								mvFrameExpandedSpotEnvelopes.size());
							mvFrameExpandedSpotEnvelopes.push_back(
								envelopeFrustum);
						}
					}
				}
				mvFrameExpandedSpotEnvelopeRefs.push_back(envelopeRef);
			}
		}

		// Selection visits modest light lists directly in authored order. Build
		// and sort the duplicate Min-X arrays only when their corresponding path
		// will consume them; this leaves candidate membership and order unchanged.
		if(!VitaForwardLightBroadPhaseUsesStableLinearScan(
			static_cast<unsigned int>(
				mvFrameLocalLightBroadPhaseStable.size())))
		{
			mvFrameLocalLightBroadPhase =
				mvFrameLocalLightBroadPhaseStable;
			std::sort(mvFrameLocalLightBroadPhase.begin(),
				mvFrameLocalLightBroadPhase.end(),
				cVitaForwardLightBroadPhaseMinXLess());
		}
		if(!VitaForwardLightBroadPhaseUsesStableLinearScan(
			static_cast<unsigned int>(
				mvFrameStaticLocalLightBroadPhaseStable.size())))
		{
			mvFrameStaticLocalLightBroadPhase =
				mvFrameStaticLocalLightBroadPhaseStable;
			std::sort(mvFrameStaticLocalLightBroadPhase.begin(),
				mvFrameStaticLocalLightBroadPhase.end(),
				cVitaForwardLightBroadPhaseMinXLess());
		}
		if(!VitaForwardLightBroadPhaseUsesStableLinearScan(
			static_cast<unsigned int>(
				mvFrameDynamicLocalLightBroadPhaseStable.size())))
		{
			mvFrameDynamicLocalLightBroadPhase =
				mvFrameDynamicLocalLightBroadPhaseStable;
			std::sort(mvFrameDynamicLocalLightBroadPhase.begin(),
				mvFrameDynamicLocalLightBroadPhase.end(),
				cVitaForwardLightBroadPhaseMinXLess());
		}

		std::stable_sort(mvFrameBoxLights.begin(), mvFrameBoxLights.end(),
			[](const cLightBox *apA, const cLightBox *apB)
			{
				return apA->GetBoxLightPrio() < apB->GetBoxLightPrio();
			});

		// Box lights are sorted after the world walk. Resolve their exact static
		// state indices once so per-object ambient accumulation can merge cached
		// and live intersections in the unchanged sorted order.
		for(size_t i = 0; i < mvFrameBoxLights.size(); ++i)
		{
			cLightBox *pBox = mvFrameBoxLights[i];
			unsigned int lStaticStateIndex = 0xFFFFFFFFu;
			if(pBox->IsStatic())
			{
				for(size_t j = 0; j < mvStaticLightStateScratch.size(); ++j)
				{
					if(mvStaticLightStateScratch[j].mpStableId != pBox) continue;
					lStaticStateIndex = static_cast<unsigned int>(j);
					break;
				}
			}
			mvFrameBoxStaticStateIndices.push_back(lStaticStateIndex);
		}

		const cVitaForwardStaticLightState *pCurrentStates =
			mvStaticLightStateScratch.empty()
				? NULL : &mvStaticLightStateScratch[0];
		const cVitaForwardStaticLightState *pPreviousStates =
			mvStaticLightStateSnapshot.empty()
				? NULL : &mvStaticLightStateSnapshot[0];
		if(!VitaForwardStaticLightStateListsMatch(pCurrentStates,
			mvStaticLightStateScratch.size(), pPreviousStates,
			mvStaticLightStateSnapshot.size()))
		{
			mlStaticLightRevision = VitaForwardNextStaticLightRevision(
				mlStaticLightRevision);
			mvStaticLightStateSnapshot.swap(mvStaticLightStateScratch);
		}

		mpCurrentSettings->mlNumberOfLightsRendered =
			(int)(mvFrameLocalLights.size() + mvFrameBoxLights.size());
	}

	void cRendererVitaForward::BuildFrameLightUploadPacket(iLight *apLight,
		unsigned int alStableOrder,
		cVitaForwardFrameLightUploadPacket& aPacket)
	{
		aPacket.mpStableId = apLight;
		aPacket.mpViewIdentity = mpCurrentFrustum;
		aPacket.mlStableOrder = alStableOrder;
		aPacket.mlGeneration = mlFrameLightUploadGeneration;
		aPacket.mlRenderFrame = GetRenderFrameCount();

		const cMatrixf& mtxView = mpCurrentFrustum->GetViewMatrix();
#if defined(HPL2_VITA)
		eVitaForwardFalloffMode spotFalloffMode =
			eVitaForwardFalloffMode_Core;
		if(apLight->GetLightType() == eLightType_Spot)
			spotFalloffMode = static_cast<cLightSpot*>(apLight)->
				GetVitaSpotFalloffMode();
		aPacket.mfPackedFalloffMode = static_cast<float>(
			VitaForwardPackFalloffModes(apLight->GetVitaFalloffMode(),
				spotFalloffMode));
#endif
		const bool bHandLanternLight =
			apLight->GetName() == "PlayerHands_PointLight_1";
		const cVector3f vViewPosition = cMath::MatrixMul(mtxView,
			apLight->GetWorldPosition());
		aPacket.mfPositionX = vViewPosition.x;
		aPacket.mfPositionY = vViewPosition.y;
		aPacket.mfPositionZ = vViewPosition.z;
		aPacket.mfInverseRadius = 1.0f / cMath::Max(apLight->GetRadius(),
			0.0001f);

		cColor lightColor = apLight->GetDiffuseColor();
		if(bHandLanternLight) lightColor.a = 0.0f;
		aPacket.mfColorR = lightColor.r;
		aPacket.mfColorG = lightColor.g;
		aPacket.mfColorB = lightColor.b;
		aPacket.mfColorA = lightColor.a;

		if(apLight->GetLightType() == eLightType_Spot)
		{
			cLightSpot *pSpotLight = static_cast<cLightSpot*>(apLight);
			const cMatrixf mtxViewLight = cMath::MatrixMul(mtxView,
				apLight->GetWorldMatrix());
			const cVector3f vDirection = cMath::MatrixMul3x3(
				mtxViewLight, cVector3f(0, 0, 1));
			aPacket.mfDirectionX = vDirection.x;
			aPacket.mfDirectionY = vDirection.y;
			aPacket.mfDirectionZ = vDirection.z;
			aPacket.mfCone = pSpotLight->GetCosHalfFOV();
		}
		else
		{
			aPacket.mfDirectionX = 0.0f;
			aPacket.mfDirectionY = 0.0f;
			aPacket.mfDirectionZ = 1.0f;
			aPacket.mfCone = bHandLanternLight ? -2.0f : -1.0f;
		}
	}

	float cRendererVitaForward::CalculateLightScore(iLight *apLight,
		cBoundingVolume *apObjectBounds) const
	{
		const float fRadius = LightSelectionRadius(apLight);
		if(fRadius <= 0.0001f) return 0.0f;

		// Rank an authored flicker by its on/off envelope while the shader still
		// uploads the live colour and radius. This separates which four lights own
		// the finite Vita slots from their intentional animation, so a small
		// flicker cannot evict an unrelated room light every other frame. Ordinary
		// scripted fades keep their live score and therefore enter smoothly rather
		// than displacing a bright light at the first zero-intensity fade frame.
		return LightSelectionIntensity(apLight) *
			LightBoundsAttenuation(apLight, apObjectBounds, fRadius);
	}

	float cRendererVitaForward::CalculateObjectLightLevel(
		iRenderable *apObject) const
	{
		float fLightAmount = 0.0f;
		const cVector3f& vCenter =
			apObject->GetBoundingVolume()->GetWorldCenter();

		// This mirrors BasicTranslucent's AffectedByLightLevel calculation.
		// Deferred decals enter the albedo buffer before these lights are applied;
		// Vita draws decals over an already-lit scene, so additive decals need this
		// narrow CPU approximation to avoid appearing fully self-illuminated.
		for(size_t i = 0; i < mvFrameBoxLights.size(); ++i)
		{
			cLightBox *pLight = mvFrameBoxLights[i];
			if(!pLight->CheckObjectIntersection(apObject)) continue;
			fLightAmount += MaxLightChannel(pLight->GetDiffuseColor());
			if(fLightAmount >= 1.0f) return 1.0f;
		}

		for(size_t i = 0; i < mvFrameLocalLights.size(); ++i)
		{
			iLight *pLight = mvFrameLocalLights[i];
			if(!pLight->CheckObjectIntersection(apObject)) continue;
			const float fRadius = pLight->GetRadius();
			if(fRadius <= 0.0001f) continue;
			const float fAttenuation = cMath::Max(1.0f -
				cMath::Vector3Dist(pLight->GetWorldPosition(), vCenter) /
				fRadius, 0.0f);
			fLightAmount += MaxLightChannel(pLight->GetDiffuseColor()) *
				fAttenuation;
			if(fLightAmount >= 1.0f) return 1.0f;
		}

		return cMath::Clamp(fLightAmount, 0.0f, 1.0f);
	}

	void cRendererVitaForward::PrepareLightCacheEntry(iRenderable *apObject,
		const cVitaForwardObjectBoundsState& aObjectBounds,
		cLightSlotCacheEntry& aCache)
	{
		cVitaForwardRenderableCacheIdentity objectIdentity;
#if defined(HPL2_VITA)
		objectIdentity.mlLifetimeId = apObject->GetVitaRendererLifetimeId();
#endif
		objectIdentity.mlUniqueId = apObject->GetUniqueID();
		objectIdentity.mlRenderType =
			static_cast<int>(apObject->GetRenderType());
		objectIdentity.mpVertexBuffer = apObject->GetVertexBuffer();
		if(!aCache.mbObjectSignatureSet ||
			!VitaForwardRenderableCacheIdentityMatches(
				aCache.mObjectIdentity, objectIdentity))
		{
			// Allocators may reuse a renderable address within the stale-entry
			// window. The per-construction lifetime ID proves that boundary even
			// for transient objects with the same -1 authored ID and shared mesh.
			// Neither retained slots nor static-light identities may cross it.
			aCache.mPolicy.Reset();
			aCache.mvStaticCandidates.clear();
			aCache.mvStaticBoxStateIndices.clear();
			aCache.mObjectIdentity = objectIdentity;
			aCache.mlStaticLightRevision = 0;
			aCache.mbObjectSignatureSet = true;
			aCache.mbObjectBoundsSet = false;
			aCache.mbStaticInfluenceReady = false;
		}
		if(!aCache.mbObjectBoundsSet ||
			!VitaForwardObjectBoundsStateMatches(aCache.mObjectBounds,
				aObjectBounds))
		{
			// Geometry motion invalidates influence without changing the existing
			// light-slot hysteresis policy.
			aCache.mObjectBounds = aObjectBounds;
			aCache.mbObjectBoundsSet = true;
			aCache.mbStaticInfluenceReady = false;
		}
		aCache.mlLastTouchedFrame = GetRenderFrameCount();
	}

	bool cRendererVitaForward::FrameLightEntryIntersectsObject(
		const cVitaForwardLightBroadPhaseEntry& aEntry,
		iRenderable *apObject)
	{
		iLight *pLight = static_cast<iLight*>(aEntry.mpStableId);
		cFrustum *pCachedSpotEnvelope = NULL;
		bool bCachedSpotEnvelopePrepared = false;
		float fCachedSpotEnvelopeRadius = 0.0f;
		if(pLight->GetLightType() == eLightType_Spot &&
			aEntry.mlStableOrder < mvFrameExpandedSpotEnvelopeRefs.size())
		{
			const cFrameExpandedSpotEnvelopeRef& envelopeRef =
				mvFrameExpandedSpotEnvelopeRefs[aEntry.mlStableOrder];
			bCachedSpotEnvelopePrepared = envelopeRef.mbPrepared;
			fCachedSpotEnvelopeRadius = envelopeRef.mfSelectionRadius;
			if(envelopeRef.mlFrustumIndex >= 0 &&
				static_cast<size_t>(envelopeRef.mlFrustumIndex) <
					mvFrameExpandedSpotEnvelopes.size())
			{
				pCachedSpotEnvelope = &mvFrameExpandedSpotEnvelopes[
					static_cast<size_t>(envelopeRef.mlFrustumIndex)];
			}
		}
		return LightSelectionIntersects(pLight, apObject,
			pCachedSpotEnvelope, bCachedSpotEnvelopePrepared,
			fCachedSpotEnvelopeRadius);
	}

	void cRendererVitaForward::CacheStaticLightCandidate(
		const cVitaForwardLightBroadPhaseEntry& aEntry,
		iRenderable *apObject, cBoundingVolume *apObjectBounds,
		cLightSlotCacheEntry& aCache)
	{
		if(!FrameLightEntryIntersectsObject(aEntry, apObject) ||
			aEntry.mlStableOrder >= mvFrameLocalLightStaticStateIndices.size())
			return;
		const unsigned int lStaticStateIndex =
			mvFrameLocalLightStaticStateIndices[aEntry.mlStableOrder];
		if(lStaticStateIndex == 0xFFFFFFFFu) return;
		iLight *pLight = static_cast<iLight*>(aEntry.mpStableId);
		cLightSlotCacheEntry::cCachedStaticCandidate candidate;
		candidate.mlStaticStateIndex = lStaticStateIndex;
		candidate.mlGameplayPriority = GameplayLightPriority(pLight);
		candidate.mfScore = CalculateLightScore(pLight, apObjectBounds);
		aCache.mvStaticCandidates.push_back(candidate);
	}

	void cRendererVitaForward::RebuildStaticLightInfluence(
		iRenderable *apObject, cBoundingVolume *apObjectBounds,
		const cVitaForwardObjectBoundsState& aObjectBoundsState,
		cLightSlotCacheEntry& aCache)
	{
		aCache.mvStaticCandidates.clear();
		aCache.mvStaticBoxStateIndices.clear();
		for(size_t i = 0; i < mvFrameBoxLights.size(); ++i)
		{
			const unsigned int lStaticStateIndex =
				mvFrameBoxStaticStateIndices[i];
			if(lStaticStateIndex == 0xFFFFFFFFu) continue;
			if(mvFrameBoxLights[i]->CheckObjectIntersection(apObject))
				aCache.mvStaticBoxStateIndices.push_back(lStaticStateIndex);
		}

		if(VitaForwardLightBroadPhaseUsesStableLinearScan(
			static_cast<unsigned int>(
				mvFrameStaticLocalLightBroadPhaseStable.size())))
		{
			for(size_t i = 0;
				i < mvFrameStaticLocalLightBroadPhaseStable.size(); ++i)
			{
				const cVitaForwardLightBroadPhaseEntry& entry =
					mvFrameStaticLocalLightBroadPhaseStable[i];
				if(VitaForwardLightBroadPhaseMayIntersectObject(entry,
					aObjectBoundsState.mfMinX, aObjectBoundsState.mfMaxX,
					aObjectBoundsState.mfMinY, aObjectBoundsState.mfMaxY,
					aObjectBoundsState.mfMinZ, aObjectBoundsState.mfMaxZ))
					CacheStaticLightCandidate(entry, apObject, apObjectBounds,
						aCache);
			}
		}
		else
		{
			mvLightBroadPhaseScratch.clear();
			for(size_t i = 0;
				i < mvFrameStaticLocalLightBroadPhase.size(); ++i)
			{
				const cVitaForwardLightBroadPhaseEntry& entry =
					mvFrameStaticLocalLightBroadPhase[i];
				if(VitaForwardLightBroadPhaseStartsAfterObject(entry,
					aObjectBoundsState.mfMaxX))
					break;
				if(VitaForwardLightBroadPhaseMayIntersectObject(entry,
					aObjectBoundsState.mfMinX, aObjectBoundsState.mfMaxX,
					aObjectBoundsState.mfMinY, aObjectBoundsState.mfMaxY,
					aObjectBoundsState.mfMinZ, aObjectBoundsState.mfMaxZ))
					mvLightBroadPhaseScratch.push_back(&entry);
			}
			std::sort(mvLightBroadPhaseScratch.begin(),
				mvLightBroadPhaseScratch.end(),
				cVitaForwardLightBroadPhaseStableOrderLess());
			for(size_t i = 0; i < mvLightBroadPhaseScratch.size(); ++i)
				CacheStaticLightCandidate(*mvLightBroadPhaseScratch[i],
					apObject, apObjectBounds, aCache);
		}
		aCache.mlStaticLightRevision = mlStaticLightRevision;
		aCache.mbStaticInfluenceReady = true;
	}

	void cRendererVitaForward::GatherLiveLightCandidates(
		iRenderable *apObject, cBoundingVolume *apObjectBounds,
		const cVitaForwardObjectBoundsState& aObjectBoundsState,
		bool abDynamicOnly)
	{
		mvDynamicLightSelectionScratch.clear();
		const std::vector<cVitaForwardLightBroadPhaseEntry>& stableEntries =
			abDynamicOnly ? mvFrameDynamicLocalLightBroadPhaseStable
				: mvFrameLocalLightBroadPhaseStable;
		const std::vector<cVitaForwardLightBroadPhaseEntry>& sortedEntries =
			abDynamicOnly ? mvFrameDynamicLocalLightBroadPhase
				: mvFrameLocalLightBroadPhase;
		if(VitaForwardLightBroadPhaseUsesStableLinearScan(
			static_cast<unsigned int>(stableEntries.size())))
		{
			for(size_t i = 0; i < stableEntries.size(); ++i)
			{
				const cVitaForwardLightBroadPhaseEntry& entry = stableEntries[i];
				if(!VitaForwardLightBroadPhaseMayIntersectObject(entry,
					aObjectBoundsState.mfMinX, aObjectBoundsState.mfMaxX,
					aObjectBoundsState.mfMinY, aObjectBoundsState.mfMaxY,
					aObjectBoundsState.mfMinZ, aObjectBoundsState.mfMaxZ) ||
					!FrameLightEntryIntersectsObject(entry, apObject))
					continue;
				iLight *pLight = static_cast<iLight*>(entry.mpStableId);
				mvDynamicLightSelectionScratch.push_back(
					cLightSlotCandidate(pLight, GameplayLightPriority(pLight),
						CalculateLightScore(pLight, apObjectBounds),
						entry.mlStableOrder));
			}
			return;
		}

		mvLightBroadPhaseScratch.clear();
		for(size_t i = 0; i < sortedEntries.size(); ++i)
		{
			const cVitaForwardLightBroadPhaseEntry& entry = sortedEntries[i];
			if(VitaForwardLightBroadPhaseStartsAfterObject(entry,
				aObjectBoundsState.mfMaxX))
				break;
			if(VitaForwardLightBroadPhaseMayIntersectObject(entry,
				aObjectBoundsState.mfMinX, aObjectBoundsState.mfMaxX,
				aObjectBoundsState.mfMinY, aObjectBoundsState.mfMaxY,
				aObjectBoundsState.mfMinZ, aObjectBoundsState.mfMaxZ))
				mvLightBroadPhaseScratch.push_back(&entry);
		}
		std::sort(mvLightBroadPhaseScratch.begin(),
			mvLightBroadPhaseScratch.end(),
			cVitaForwardLightBroadPhaseStableOrderLess());
		for(size_t i = 0; i < mvLightBroadPhaseScratch.size(); ++i)
		{
			const cVitaForwardLightBroadPhaseEntry& entry =
				*mvLightBroadPhaseScratch[i];
			if(!FrameLightEntryIntersectsObject(entry, apObject)) continue;
			iLight *pLight = static_cast<iLight*>(entry.mpStableId);
			mvDynamicLightSelectionScratch.push_back(cLightSlotCandidate(pLight,
				GameplayLightPriority(pLight),
				CalculateLightScore(pLight, apObjectBounds),
				entry.mlStableOrder));
		}
	}

	int cRendererVitaForward::GetMaximumActiveLights() const
	{
		return cMath::Clamp(mPerformanceSettings.mlMaximumLights, 1,
			static_cast<int>(kMaxForwardLights));
	}

	void cRendererVitaForward::SelectLightsForObject(iRenderable *apObject,
		cSelectedLight *apSelectedLights, int& alSelectedCount,
		cColor& aBoxAmbient)
	{
		alSelectedCount = 0;
		aBoxAmbient = cColor(0.0f, 0.0f, 0.0f, 1.0f);
		cBoundingVolume *pObjectBounds = apObject->GetBoundingVolume();
		const cVitaForwardObjectBoundsState objectBoundsState =
			BuildObjectBoundsState(pObjectBounds);
		cLightSlotCacheEntry *pObjectCache = NULL;

		// Every exact influence predicate and score below is a function of this
		// bounds snapshot plus the revisioned static-light snapshot. Reuse is
		// therefore exact for any renderable whose bounds remain unchanged, not
		// only objects carrying the authored static flag. Moving/deforming objects
		// invalidate in PrepareLightCacheEntry and rebuild on the same selection.
		const bool bUseStaticInfluenceCache =
			!mvStaticLightStateSnapshot.empty();
		if(bUseStaticInfluenceCache)
		{
			pObjectCache = &mLightSlotCache[apObject];
			PrepareLightCacheEntry(apObject, objectBoundsState, *pObjectCache);
			if(!pObjectCache->mbStaticInfluenceReady ||
				pObjectCache->mlStaticLightRevision != mlStaticLightRevision)
				RebuildStaticLightInfluence(apObject, pObjectBounds,
					objectBoundsState, *pObjectCache);
		}

		// Preserve the stable priority order and exact floating accumulation of
		// box ambient. Only the static intersection predicate is reused.
		size_t lCachedBoxIndex = 0;
		for(size_t i = 0; i < mvFrameBoxLights.size(); ++i)
		{
			cLightBox *pBoxLight = mvFrameBoxLights[i];
			bool bIntersects = false;
			const unsigned int lStaticStateIndex =
				mvFrameBoxStaticStateIndices[i];
			if(bUseStaticInfluenceCache && lStaticStateIndex != 0xFFFFFFFFu)
			{
				if(lCachedBoxIndex <
					pObjectCache->mvStaticBoxStateIndices.size() &&
					pObjectCache->mvStaticBoxStateIndices[lCachedBoxIndex] ==
						lStaticStateIndex)
				{
					bIntersects = true;
					++lCachedBoxIndex;
				}
			}
			else
			{
				bIntersects = pBoxLight->CheckObjectIntersection(apObject);
			}
			if(!bIntersects) continue;
			const cColor& color = pBoxLight->GetDiffuseColor();
			if(pBoxLight->GetBlendFunc() == eLightBoxBlendFunc_Replace)
			{
				aBoxAmbient.r = color.r;
				aBoxAmbient.g = color.g;
				aBoxAmbient.b = color.b;
			}
			else
			{
				aBoxAmbient.r += color.r;
				aBoxAmbient.g += color.g;
				aBoxAmbient.b += color.b;
			}
		}

		cColor omittedPointAmbient(0.0f, 0.0f, 0.0f, 1.0f);
		const unsigned int lSlotLimit = static_cast<unsigned int>(
			GetMaximumActiveLights());
		cLightSlotCandidate directCandidates[kMaxForwardLights];
		unsigned int lCandidateCount = 0;
		mvLightSelectionScratch.clear();
		GatherLiveLightCandidates(apObject, pObjectBounds,
			objectBoundsState, bUseStaticInfluenceCache);

		const auto emitCandidate = [&](const cLightSlotCandidate& candidate)
		{
			iLight *pLight = const_cast<iLight*>(
				static_cast<const iLight*>(candidate.mpStableId));
			if(pLight->GetLightType() == eLightType_Point &&
				pLight->IsVisible())
			{
				const float fAttenuation = LightCenterAttenuation(pLight,
					pObjectBounds, pLight->GetRadius());
				const cColor& color = pLight->GetDiffuseColor();
				const float fAmbientScale = fAttenuation * 0.25f;
				omittedPointAmbient.r += color.r * fAmbientScale;
				omittedPointAmbient.g += color.g * fAmbientScale;
				omittedPointAmbient.b += color.b * fAmbientScale;
			}
			if(lCandidateCount < lSlotLimit)
			{
				directCandidates[lCandidateCount] = candidate;
			}
			else
			{
				if(mvLightSelectionScratch.empty())
				{
					for(unsigned int j = 0; j < lSlotLimit; ++j)
						mvLightSelectionScratch.push_back(directCandidates[j]);
				}
				mvLightSelectionScratch.push_back(candidate);
			}
			++lCandidateCount;
			// Intersection can cover a distant part of a large combined mesh even
			// when its camera-nearest focus lies outside this light. Keep zero-score
			// candidates available for otherwise-unused slots in stable order.
		};

		size_t lStaticCandidateIndex = 0;
		size_t lLiveCandidateIndex = 0;
		while((bUseStaticInfluenceCache && lStaticCandidateIndex <
			pObjectCache->mvStaticCandidates.size()) ||
			lLiveCandidateIndex < mvDynamicLightSelectionScratch.size())
		{
			cLightSlotCandidate staticCandidate;
			bool bStaticCandidateValid = false;
			const bool bHasStaticCandidate = bUseStaticInfluenceCache &&
				lStaticCandidateIndex <
					pObjectCache->mvStaticCandidates.size();
			if(bHasStaticCandidate)
			{
				const cLightSlotCacheEntry::cCachedStaticCandidate& cached =
					pObjectCache->mvStaticCandidates[lStaticCandidateIndex];
				if(cached.mlStaticStateIndex <
					mvStaticLightStateSnapshot.size() &&
					cached.mlStaticStateIndex <
						mvFrameStaticLightLocalStableOrders.size())
				{
					const unsigned int lStableOrder =
						mvFrameStaticLightLocalStableOrders[
							cached.mlStaticStateIndex];
					if(lStableOrder != 0xFFFFFFFFu)
					{
						staticCandidate = cLightSlotCandidate(
							mvStaticLightStateSnapshot[
								cached.mlStaticStateIndex].mpStableId,
							cached.mlGameplayPriority, cached.mfScore,
							lStableOrder);
						bStaticCandidateValid = true;
					}
				}
			}

			if(bHasStaticCandidate && !bStaticCandidateValid)
			{
				++lStaticCandidateIndex;
				continue;
			}

			const bool bHasLiveCandidate = lLiveCandidateIndex <
				mvDynamicLightSelectionScratch.size();
			const bool bTakeStatic =
				VitaForwardCachedStaticCandidatePrecedesLive(
					bHasStaticCandidate, staticCandidate.mlStableOrder,
					bHasLiveCandidate, bHasLiveCandidate
						? mvDynamicLightSelectionScratch[
							lLiveCandidateIndex].mlStableOrder : 0);
			if(bTakeStatic)
			{
				emitCandidate(staticCandidate);
				++lStaticCandidateIndex;
			}
			else
			{
				emitCandidate(
					mvDynamicLightSelectionScratch[lLiveCandidateIndex]);
				++lLiveCandidateIndex;
			}
		}

		cLightSlotCandidate selected[kMaxForwardLights];
		unsigned int lSelectedCount = lCandidateCount;
		if(lCandidateCount <= lSlotLimit)
		{
			// With no contention every light is emitted. A persistent static
			// influence entry stays alive, while its slot policy is reset exactly
			// as erasing the old slot-only entry did.
			if(pObjectCache != NULL)
				pObjectCache->mPolicy.Reset();
			else
				mLightSlotCache.erase(apObject);
			for(unsigned int i = 0; i < lCandidateCount; ++i)
				selected[i] = directCandidates[i];
		}
		else
		{
			if(pObjectCache == NULL)
			{
				pObjectCache = &mLightSlotCache[apObject];
				PrepareLightCacheEntry(apObject, objectBoundsState,
					*pObjectCache);
			}
			cLightSlotCacheEntry& slotCache = *pObjectCache;
			slotCache.mPolicy.SetSlotLimit(lSlotLimit);
			lSelectedCount = slotCache.mPolicy.Select(
				&mvLightSelectionScratch[0],
				static_cast<unsigned int>(mvLightSelectionScratch.size()),
				selected);
		}
		alSelectedCount = static_cast<int>(lSelectedCount);
		for(unsigned int i = 0; i < lSelectedCount; ++i)
		{
			apSelectedLights[i].mpLight = const_cast<iLight*>(
				static_cast<const iLight*>(selected[i].mpStableId));
			apSelectedLights[i].mlGameplayPriority =
				selected[i].mlGameplayPriority;
			apSelectedLights[i].mfScore = selected[i].mfScore;
			apSelectedLights[i].mlStableOrder =
				static_cast<int>(selected[i].mlStableOrder);
		}

		// Desktop and Android accumulate every intersecting deferred light. A
		// combined Vita static mesh can intersect more than the four direct-light
		// slots, and dropping the remaining low-energy point lights entirely makes
		// authored fill lighting become pure black. Fold only those real, currently
		// active point lights into the per-object ambient term. 0.25 is the mean of
		// max(dot(normal, light), 0) over uniformly oriented surface normals; it
		// preserves average Lambert energy without inventing a global brightness
		// floor. The fill uses only the object-center attenuation: a closest-surface
		// term is useful for direct-light ranking but would spread an edge-local
		// light uniformly across a large combined mesh. Spotlights remain direct-only
		// so their cone cannot bleed across such a mesh.
		for(int i = 0; i < alSelectedCount; ++i)
		{
			iLight *pLight = apSelectedLights[i].mpLight;
			if(pLight->GetLightType() != eLightType_Point ||
				!pLight->IsVisible())
				continue;

			const float fAttenuation = LightCenterAttenuation(pLight,
				pObjectBounds, pLight->GetRadius());
			const cColor& color = pLight->GetDiffuseColor();
			const float fAmbientScale = fAttenuation * 0.25f;
			omittedPointAmbient.r -= color.r * fAmbientScale;
			omittedPointAmbient.g -= color.g * fAmbientScale;
			omittedPointAmbient.b -= color.b * fAmbientScale;
		}
		aBoxAmbient.r += cMath::Max(omittedPointAmbient.r, 0.0f);
		aBoxAmbient.g += cMath::Max(omittedPointAmbient.g, 0.0f);
		aBoxAmbient.b += cMath::Max(omittedPointAmbient.b, 0.0f);
	}

	void cRendererVitaForward::UploadObjectLights(
		const cSelectedLight *apSelectedLights, int alSelectedCount,
		const cColor& aBoxAmbient)
	{
		if(mpActiveForwardProgram == NULL || mpActiveForwardVars == NULL) return;

		iGpuProgram *pProgram = mpActiveForwardProgram;
		cForwardProgramVars& vars = *mpActiveForwardVars;
		const int lMaximumActiveLights = GetMaximumActiveLights();
		int lActiveLightCount = cMath::Clamp(alSelectedCount, 0,
			lMaximumActiveLights);
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		if(lActiveLightCount > 0)
		{
			if(mbDirectLightEvaluationEnabledForDiagnostics)
			{
				if(mlLastDirectLightObjectCount != 0xFFFFFFFFu)
					++mlLastDirectLightObjectCount;
			}
			else
			{
				if(mlLastSuppressedDirectLightObjectCount != 0xFFFFFFFFu)
					++mlLastSuppressedDirectLightObjectCount;
				lActiveLightCount = 0;
			}
		}
#endif
		pProgram->SetColor3f(vars.mlBoxAmbient, aBoxAmbient);
		pProgram->SetFloat(vars.mlActiveLightCount,
			static_cast<float>(lActiveLightCount));
		float vPackedFalloffModes[kMaxForwardLights] = {
			0.0f, 0.0f, 0.0f, 0.0f
		};

		const int lUniformWriteSlotCount =
			VitaForwardLightUniformWriteSlotCount(lMaximumActiveLights,
				kMaxForwardLights);
		for(int i = 0; i < lUniformWriteSlotCount; ++i)
		{
			if(i >= lActiveLightCount || apSelectedLights[i].mpLight == NULL)
			{
				pProgram->SetVec4f(
					vars.mlLightPositionRadius[i], 0, 0, 0, 1);
				pProgram->SetVec4f(
					vars.mlLightColor[i], 0, 0, 0, 0);
				pProgram->SetVec4f(
					vars.mlLightDirectionCone[i], 0, 0, 1, -1);
				continue;
			}

			iLight *pLight = apSelectedLights[i].mpLight;
			const int lStableOrder = apSelectedLights[i].mlStableOrder;
			const cVitaForwardFrameLightUploadPacket *pPacket = NULL;
			if(lStableOrder >= 0 && static_cast<size_t>(lStableOrder) <
				mvFrameLightUploadPackets.size())
			{
				const cVitaForwardFrameLightUploadPacket& candidate =
					mvFrameLightUploadPackets[static_cast<size_t>(lStableOrder)];
				if(VitaForwardFrameLightUploadPacketMatches(candidate, pLight,
					mpCurrentFrustum, static_cast<unsigned int>(lStableOrder),
					mlFrameLightUploadGeneration, GetRenderFrameCount()))
					pPacket = &candidate;
			}

			// Stable identities can be invalidated by a map/view transition or by a
			// future selection path which does not originate in the frame list. Keep
			// that case correct by using the same packet builder as the cached path.
			cVitaForwardFrameLightUploadPacket fallbackPacket;
			if(pPacket == NULL)
			{
				BuildFrameLightUploadPacket(pLight,
					lStableOrder >= 0 ? static_cast<unsigned int>(lStableOrder) : 0,
					fallbackPacket);
				pPacket = &fallbackPacket;
			}
			vPackedFalloffModes[i] = pPacket->mfPackedFalloffMode;
			pProgram->SetVec4f(
				vars.mlLightPositionRadius[i], pPacket->mfPositionX,
				pPacket->mfPositionY, pPacket->mfPositionZ,
				pPacket->mfInverseRadius);
			pProgram->SetVec4f(vars.mlLightColor[i], pPacket->mfColorR,
				pPacket->mfColorG, pPacket->mfColorB, pPacket->mfColorA);
			pProgram->SetVec4f(vars.mlLightDirectionCone[i],
				pPacket->mfDirectionX, pPacket->mfDirectionY,
				pPacket->mfDirectionZ, pPacket->mfCone);
		}
		pProgram->SetVec4f(vars.mlLightFalloffModes,
			vPackedFalloffModes[0], vPackedFalloffModes[1],
			vPackedFalloffModes[2], vPackedFalloffModes[3]);
	}

#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
	bool cRendererVitaForward::CreateShadowResources()
	{
		DestroyShadowResources();
		if(!VitaForwardSpotShadowSupported(mpLowLevelGraphics->GetCaps(
			eGraphicCaps_MaxTextureImageUnits)))
		{
			Warning("Vita forward: bounded spotlight shadows require five "
				"fragment texture units; this backend reports fewer.\n");
			return false;
		}

		mpShadowColorTexture = mpGraphics->CreateTexture(
			"VitaForwardSpotShadowColor", eTextureType_2D,
			eTextureUsage_RenderTarget);
		if(mpShadowColorTexture == NULL ||
			!mpShadowColorTexture->CreateFromRawData(
				cVector3l(kVitaForwardShadowMapSize,
					kVitaForwardShadowMapSize, 1),
				ePixelFormat_RGBA, NULL))
		{
			Error("Vita forward: could not allocate the spotlight shadow color "
				"texture.\n");
			DestroyShadowResources();
			return false;
		}
		mpShadowColorTexture->SetFilter(eTextureFilter_Nearest);
		mpShadowColorTexture->SetWrapSTR(eTextureWrap_ClampToEdge);

		mpShadowDepthBuffer = mpGraphics->CreateDepthStencilBuffer(
			cVector2l(kVitaForwardShadowMapSize,
				kVitaForwardShadowMapSize), 16, 0, false);
		mpShadowFrameBuffer = mpGraphics->CreateFrameBuffer(
			"VitaForwardSpotShadowBuffer");
		if(mpShadowDepthBuffer == NULL || mpShadowFrameBuffer == NULL)
		{
			Error("Vita forward: could not allocate the spotlight shadow "
				"frame buffer.\n");
			DestroyShadowResources();
			return false;
		}

		mpShadowFrameBuffer->SetTexture2D(0, mpShadowColorTexture);
		mpShadowFrameBuffer->SetDepthStencilBuffer(mpShadowDepthBuffer);
		if(!mpShadowFrameBuffer->CompileAndValidate())
		{
			Error("Vita forward: the spotlight shadow frame buffer is not "
				"supported by this graphics backend.\n");
			DestroyShadowResources();
			return false;
		}

		mShadowCache.mpTempDiffTexture = NULL;
		mShadowCache.mpTexture = mpShadowColorTexture;
		mShadowCache.mpBuffer = mpShadowFrameBuffer;
		mShadowCache.mlFrameCount = -1;
		mShadowCache.mCache = cShadowMapLightCache();
		mlLastShadowRenderFrame = -1000;
		mlShadowTransitionStartFrame = -1;
		return true;
	}

	void cRendererVitaForward::DestroyShadowResources()
	{
		mbFrameShadowReady = false;
		mbShadowResourcesReady = false;
		mpFrameShadowLight = NULL;
		mpShadowWorld = NULL;

		if(mpShadowFrameBuffer)
			mpGraphics->DestroyFrameBuffer(mpShadowFrameBuffer);
		if(mpShadowDepthBuffer)
			mpGraphics->DestoroyDepthStencilBuffer(mpShadowDepthBuffer);
		if(mpShadowColorTexture)
			mpGraphics->DestroyTexture(mpShadowColorTexture);

		mpShadowFrameBuffer = NULL;
		mpShadowDepthBuffer = NULL;
		mpShadowColorTexture = NULL;
		mlShadowTransitionStartFrame = -1;
		mShadowCache.mpTempDiffTexture = NULL;
		mShadowCache.mpTexture = NULL;
		mShadowCache.mpBuffer = NULL;
		mShadowCache.mlFrameCount = -1;
		mShadowCache.mCache = cShadowMapLightCache();
		mbShadowRefreshWonPreviousImageTrailFrame = false;
		mtxCapturedShadowViewProjection = cMatrixf::Identity;
	}

	void cRendererVitaForward::SelectFrameShadowLight()
	{
		mbFrameShadowReady = false;
		if(mpShadowWorld != mpCurrentWorld)
		{
			// A world transition destroys its lights. Never inspect the previous
			// pointer after observing the world change.
			mpShadowWorld = mpCurrentWorld;
			mpFrameShadowLight = NULL;
			mShadowCache.mCache = cShadowMapLightCache();
			mlLastShadowRenderFrame = -1000;
			mlShadowTransitionStartFrame = -1;
		}

		if(!mbShadowResourcesReady || mpCurrentSettings == NULL ||
			!mpCurrentSettings->mbRenderShadows)
		{
			mpFrameShadowLight = NULL;
			return;
		}

		cLightSpot *pBestLight = NULL;
		float fBestScore = -1.0f;
		int lBestOrder = 0;
		cLightSpot *pPreviousLight = NULL;
		float fPreviousScore = -1.0f;
		const cVector3f& vCamera = mpCurrentFrustum->GetOrigin();

		for(size_t i = 0; i < mvFrameLocalLights.size(); ++i)
		{
			iLight *pLight = mvFrameLocalLights[i];
			if(pLight->GetLightType() != eLightType_Spot ||
				!pLight->GetCastShadows())
				continue;

			cLightSpot *pSpot = static_cast<cLightSpot*>(pLight);
			if(!pSpot->CollidesWithFrustum(mpCurrentFrustum)) continue;
			const float fRadius = LightSelectionRadius(pSpot);
			if(fRadius <= 0.0001f) continue;
			const float fDistanceRatio = cMath::Vector3Dist(
				pSpot->GetWorldPosition(), vCamera) / fRadius;
			const float fCameraWeight = cMath::Max(
				1.0f - fDistanceRatio * fDistanceRatio, 0.05f);
			const float fScore = LightSelectionIntensity(pSpot) * fCameraWeight;

			if(pSpot == mpFrameShadowLight)
			{
				pPreviousLight = pSpot;
				fPreviousScore = fScore;
			}
			if(pBestLight == NULL || fScore > fBestScore)
			{
				pBestLight = pSpot;
				fBestScore = fScore;
				lBestOrder = (int)i;
			}
			else if(fScore == fBestScore && (int)i < lBestOrder)
			{
				pBestLight = pSpot;
				lBestOrder = (int)i;
			}
		}

		// Keep the previous valid light until another candidate is decisively
		// stronger. This prevents two similar torches from exchanging the one
		// bounded shadow slot as the camera moves by a few pixels.
		if(pPreviousLight && pBestLight != pPreviousLight &&
			fBestScore <= fPreviousScore * 1.5f)
			pBestLight = pPreviousLight;

		if(mpFrameShadowLight != pBestLight)
			mlShadowTransitionStartFrame = GetRenderFrameCount();
		mpFrameShadowLight = pBestLight;
	}

	void cRendererVitaForward::RenderFrameShadowMap()
	{
		SelectFrameShadowLight();
		if(mpFrameShadowLight == NULL)
		{
			mbShadowRefreshWonPreviousImageTrailFrame = false;
			return;
		}
		const bool bImageTrail = mbScenePostFrameActive &&
			HasVisibleImageTrail();
		if(!bImageTrail)
			mbShadowRefreshWonPreviousImageTrailFrame = false;
		if(bImageTrail && !VitaForwardShadowRefreshWinsTrailFrame(
			mbShadowRefreshWonPreviousImageTrailFrame))
		{
			// The immediately following frame always belongs to the trail
			// recurrence, even for a caster whose authored animation would make a
			// refresh due every frame. Check shadow invalidation again next frame;
			// do not let its cache observe changes that have not been rendered yet.
			mbShadowRefreshWonPreviousImageTrailFrame = false;
			mbFrameShadowReady = mShadowCache.mlFrameCount >= 0 &&
				mShadowCache.mCache.mpLight == mpFrameShadowLight;
			return;
		}

		// SetupShadowMapRendering normally fills this vector. Clearing first also
		// makes the unsupported occlusion-query shortcut fail closed rather than
		// accidentally reusing another light's caster list.
		mvShadowCasters.resize(0);
		if(!SetupShadowMapRendering(mpFrameShadowLight)) return;

		const int lFrame = GetRenderFrameCount();
		const bool bCacheChanged = ShadowMapNeedsUpdate(mpFrameShadowLight,
			&mShadowCache);
		int lRefreshFrames = kVitaForwardShadowRefreshFrames;
		for(size_t i = 0; i < mvShadowCasters.size(); ++i)
		{
			iRenderable *pCaster = mvShadowCasters[i];
			cMaterial *pMaterial = pCaster->GetMaterial();
			if(pMaterial == NULL) continue;
			iTexture *pAlpha = pMaterial->GetTexture(eMaterialTexture_Alpha);
			const float fCoverage = pCaster->GetCoverageAmount();
			if(pMaterial->HasUvAnimation() ||
				(pAlpha && pAlpha->HasAnimation()) ||
				(fCoverage > 0.0f && fCoverage < 1.0f))
			{
				// Texture frames, UV transforms and dissolve coverage do not
				// increment an entity transform counter. Refresh them every frame.
				lRefreshFrames = VitaForwardSpotShadowRefreshCadence(true);
				break;
			}
			if(!pCaster->IsStatic())
			{
				lRefreshFrames = VitaForwardSpotShadowRefreshCadence(true);
				break;
			}
		}
		const bool bBoundedRefresh =
			VitaForwardSpotShadowRefreshDue(lFrame,
				mlLastShadowRenderFrame, lRefreshFrames);
		const bool bRefreshDue = bCacheChanged || bBoundedRefresh;
		if(bRefreshDue)
		{
			// A refresh already consumes scenes seven and eight. Preserve the
			// previous trail history on this frame, then resume accumulation on the
			// next one. This updates dynamic shadows throughout long trail effects
			// without ever opening a ninth GXM scene.
			if(bImageTrail)
				mbSkipImageTrailAccumulationThisFrame = true;
			mbShadowRefreshWonPreviousImageTrailFrame = bImageTrail;
			RenderShadowCastersToColor(mpFrameShadowLight);
			if(!mbShadowResourcesReady)
			{
				mbShadowRefreshWonPreviousImageTrailFrame = false;
				return;
			}
			mlLastShadowRenderFrame = lFrame;
			mShadowCache.mlFrameCount = lFrame;
			mtxCapturedShadowViewProjection =
				mpFrameShadowLight->GetViewProjMatrix();
		}
		else
		{
			mbShadowRefreshWonPreviousImageTrailFrame = false;
		}
		mbFrameShadowReady = true;
	}

	void cRendererVitaForward::RenderShadowCastersToColor(cLightSpot *apLight)
	{
		cFrustum *pViewFrustum = mpCurrentFrustum;
		cFrustum *pLightFrustum = apLight->GetFrustum();

		SetDepthTest(true);
		SetDepthWrite(true);
		SetDepthTestFunc(eDepthTestFunc_LessOrEqual);
		SetBlendMode(eMaterialBlendMode_None);
		SetAlphaMode(eMaterialAlphaMode_Solid);
		SetChannelMode(eMaterialChannelMode_RGBA);
		SetTextureRange(NULL, 0);
		SetOcclusionPlanesActive(false);
		mpLowLevelGraphics->SetPolygonOffsetActive(true);
		mpLowLevelGraphics->SetPolygonOffset(
			mpCurrentSettings->mfShadowMapBias * apLight->GetShadowMapBiasMul(),
			mpCurrentSettings->mfShadowMapSlopeScaleBias *
				apLight->GetShadowMapSlopeScaleBiasMul());

		SetFrameBuffer(mpShadowFrameBuffer, false, false);
		if(mpLowLevelGraphics->GetCurrentFrameBuffer() != mpShadowFrameBuffer)
		{
			Warning("Vita forward: spotlight shadow target transition failed; "
				"disabling shadows for a visible scene fallback.\n");
			mbShadowResourcesReady = false;
			mbFrameShadowReady = false;
			mpLowLevelGraphics->SetPolygonOffsetActive(false);
			SetOcclusionPlanesActive(true);
			mpLowLevelGraphics->SetClearColor(mpCurrentSettings->mClearColor);
			return;
		}
		mpLowLevelGraphics->SetClearColor(cColor(1.0f, 1.0f, 1.0f, 1.0f));
		mpLowLevelGraphics->SetClearDepth(1.0f);
		ClearFrameBuffer(eClearFrameBufferFlag_Color |
			eClearFrameBufferFlag_Depth, false);

		mpCurrentFrustum = pLightFrustum;
		SetFrustumProjection(pLightFrustum);
		SetProgram(mpShadowProgram);
		for(size_t i = 0; i < mvShadowCasters.size(); ++i)
		{
			iRenderable *pObject = mvShadowCasters[i];
			cMaterial *pMaterial = pObject->GetMaterial();
			if(pMaterial == NULL || pMaterial->GetType()->IsTranslucent())
				continue;

			iTexture *pAlpha =
				pMaterial->GetTexture(eMaterialTexture_Alpha);
			SetTexture(0, pAlpha);
			mpShadowProgram->SetFloat(mShadowVars.mlHasAlpha,
				pAlpha ? 1.0f : 0.0f);
			mpShadowProgram->SetFloat(mShadowVars.mlCoverage,
				cMath::Clamp(pObject->GetCoverageAmount(), 0.0f, 1.0f));
			mpShadowProgram->SetMatrixf(mShadowVars.mlUvMatrix,
				pMaterial->HasUvAnimation() ? pMaterial->GetUvMatrix() :
				cMatrixf::Identity);

			SetMatrix(pObject->GetModelMatrix(pLightFrustum));
			SetVertexBuffer(pObject->GetVertexBuffer());
			DrawCurrent();
		}

		SetTextureRange(NULL, 0);
		mpLowLevelGraphics->SetPolygonOffsetActive(false);
		SetOcclusionPlanesActive(true);
		mpCurrentFrustum = pViewFrustum;
		if(mbScenePostFrameActive)
		{
			SetFrameBuffer(mpSceneFrameBuffer, false, false);
			if(mpLowLevelGraphics->GetCurrentFrameBuffer() != mpSceneFrameBuffer)
			{
				FailScenePostProcess("shadow scene-color restore", false);
				SetFrameBuffer(mpCurrentRenderTarget->mpFrameBuffer, true, false);
			}
		}
		else
			SetFrameBuffer(mpCurrentRenderTarget->mpFrameBuffer, true, true);
		mpLowLevelGraphics->SetClearColor(mpCurrentSettings->mClearColor);
		SetFrustumProjection(pViewFrustum);
	}

	int cRendererVitaForward::FindSelectedShadowLight(
		const cSelectedLight *apSelectedLights, int alSelectedCount) const
	{
		if(!mbFrameShadowReady || mpFrameShadowLight == NULL) return -1;
		for(int i = 0; i < alSelectedCount; ++i)
			if(apSelectedLights[i].mpLight == mpFrameShadowLight) return i;
		return -1;
	}

	iTexture *cRendererVitaForward::FindSelectedSpotGobo(
		const cSelectedLight *apSelectedLights, int alSelectedCount,
		int alShadowLightIndex, int& alGoboLightIndex) const
	{
		alGoboLightIndex = -1;
		if(!mPerformanceSettings.mbSpotGobos || apSelectedLights == NULL ||
			alSelectedCount <= 0 ||
			alSelectedCount > kMaxForwardLights)
			return NULL;

		bool eligible[kMaxForwardLights] = { false, false, false, false };
		iTexture *gobos[kMaxForwardLights] = { NULL, NULL, NULL, NULL };
		for(int i = 0; i < alSelectedCount; ++i)
		{
			iLight *pLight = apSelectedLights[i].mpLight;
			iTexture *pGobo = pLight != NULL ? pLight->GetGoboTexture() : NULL;
			gobos[i] = pGobo;
			cVitaForwardGoboEligibilityMetadata metadata;
			if(pLight != NULL)
			{
				metadata.mLightKind = pLight->GetLightType() == eLightType_Spot
					? eVitaForwardGoboLightKind_Spot
					: (pLight->GetLightType() == eLightType_Point
						? eVitaForwardGoboLightKind_Point
						: eVitaForwardGoboLightKind_Invalid);
				metadata.mbLightVisible = pLight->IsVisible();
				metadata.mbSelectedForObject =
					apSelectedLights[i].mpLight == pLight;
			}
			if(pGobo != NULL)
			{
				metadata.mTextureKind = pGobo->GetType() == eTextureType_2D
					? eVitaForwardGoboTextureKind_2D
					: (pGobo->GetType() == eTextureType_CubeMap
						? eVitaForwardGoboTextureKind_Cube
						: eVitaForwardGoboTextureKind_Invalid);
#if defined(HPL2_VITA)
				cTextureVitaGxm *pNativeGobo =
					dynamic_cast<cTextureVitaGxm *>(pGobo);
				metadata.mbTextureReady = pNativeGobo != NULL &&
					pNativeGobo->IsValidForPreview();
#endif
			}
			metadata.mbProjectionReady = mpCurrentFrustum != NULL &&
				mForwardShadowGoboVars.mlShadowViewProjection >= 0 &&
				mForwardShadowGoboVars.mlShadowActive >= 0 &&
				mForwardShadowGoboVars.mlShadowLightIndex >= 0;
			metadata.mbProgramReady = mpForwardShadowGoboProgram != NULL;
			eligible[i] = VitaForwardSpotGoboEligible(metadata,
				mpLowLevelGraphics->GetCaps(
					eGraphicCaps_MaxTextureImageUnits));
		}

		alGoboLightIndex = VitaForwardChooseSpotGoboIndex(eligible,
			alSelectedCount, alShadowLightIndex);
		return alGoboLightIndex >= 0 ? gobos[alGoboLightIndex] : NULL;
	}

	void cRendererVitaForward::UploadObjectSpotProjection(
		cLightSpot *apProjectionLight, int alLightIndex, bool abUseShadow)
	{
		if(mpActiveForwardProgram == NULL || mpActiveForwardVars == NULL ||
			mpActiveForwardVars->mlShadowActive < 0 ||
			apProjectionLight == NULL)
			return;

		const bool bShadowProjection = abUseShadow && mbFrameShadowReady &&
			apProjectionLight == mpFrameShadowLight;
		const cMatrixf mtxInverseView = cMath::MatrixInverse(
			mpCurrentFrustum->GetViewMatrix());
		// GetViewProjMatrix already includes LightSpot's texture-unit fix
		// (clip xyz * 0.5 + 0.5). The vertex shader starts from camera-view
		// coordinates, hence only the inverse camera view is appended here.
		const cMatrixf mtxShadowViewProjection = cMath::MatrixMul(
			bShadowProjection ? mtxCapturedShadowViewProjection :
				apProjectionLight->GetViewProjMatrix(), mtxInverseView);
		mpActiveForwardProgram->SetFloat(mpActiveForwardVars->mlShadowActive,
			bShadowProjection ? VitaForwardSpotShadowTransitionStrength(
				GetRenderFrameCount(), mlShadowTransitionStartFrame) : 0.0f);
		mpActiveForwardProgram->SetFloat(
			mpActiveForwardVars->mlShadowLightIndex, (float)alLightIndex);
		mpActiveForwardProgram->SetMatrixf(
			mpActiveForwardVars->mlShadowViewProjection,
			mtxShadowViewProjection);
		if(bShadowProjection)
			SetTexture(kVitaForwardShadowTextureUnit, mpShadowColorTexture);
	}
#endif

	//////////////////////////////////////////////////////////////////////////
	// OBJECT RENDERING
	//////////////////////////////////////////////////////////////////////////

	void cRendererVitaForward::ActivateForwardProgram(iGpuProgram *apProgram,
		cForwardProgramVars *apVars)
	{
		mpActiveForwardProgram = apProgram;
		mpActiveForwardVars = apVars;
		SetProgram(apProgram);
	}

#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
	bool cRendererVitaForward::MaterialUsesAuthoredCubeMap(
		cMaterial *apMaterial) const
	{
		if(!mPerformanceSettings.mbAuthoredCubeReflections ||
			!mbCubeReflectionReady || apMaterial == NULL ||
			apMaterial->GetType() == NULL ||
			cString::ToLowerCase(apMaterial->GetType()->GetName()) !=
				"soliddiffuse" ||
			apMaterial->GetTexture(eMaterialTexture_CubeMap) == NULL)
			return false;

		const bool bHasCubeAlpha =
			apMaterial->GetTexture(eMaterialTexture_CubeMapAlpha) != NULL;
		const bool bHasIndependentAux =
			apMaterial->GetTexture(eMaterialTexture_Alpha) != NULL ||
			apMaterial->GetTexture(eMaterialTexture_Illumination) != NULL;
		if(bHasCubeAlpha && bHasIndependentAux)
		{
			static bool bLoggedSharedAuxConflict = false;
			if(!bLoggedSharedAuxConflict)
			{
				Warning("Vita forward: a custom cubemap material combines a "
					"cubemap-alpha mask with alpha-test or illumination; omitting "
					"its reflection so both authored auxiliary inputs remain "
					"unambiguous.\n");
				bLoggedSharedAuxConflict = true;
			}
			return false;
		}

		return true;
	}

	void cRendererVitaForward::UploadMaterialCubeMap(cMaterial *apMaterial)
	{
		if(mpActiveForwardProgram == NULL || mpActiveForwardVars == NULL ||
			mpActiveForwardVars->mlHasCubeMap < 0 || apMaterial == NULL)
			return;

		iTexture *pCubeMap =
			apMaterial->GetTexture(eMaterialTexture_CubeMap);
		iTexture *pCubeMapAlpha =
			apMaterial->GetTexture(eMaterialTexture_CubeMapAlpha);
		mpActiveForwardProgram->SetFloat(mpActiveForwardVars->mlHasCubeMap,
			pCubeMap ? 1.0f : 0.0f);
		mpActiveForwardProgram->SetFloat(
			mpActiveForwardVars->mlHasCubeMapAlpha,
			pCubeMapAlpha ? 1.0f : 0.0f);
		if(pCubeMap == NULL) return;

		float fFresnelBias = 0.2f;
		float fFresnelPower = 8.0f;
		if(apMaterial->GetType() != NULL &&
			cString::ToLowerCase(apMaterial->GetType()->GetName()) ==
				"soliddiffuse")
		{
			const cMaterialType_SolidDiffuse_Vars *pVars =
				static_cast<cMaterialType_SolidDiffuse_Vars*>(
					apMaterial->GetVars());
			if(pVars != NULL)
			{
				fFresnelBias = pVars->mfFrenselBias;
				fFresnelPower = pVars->mfFrenselPow;
			}
		}

		mpActiveForwardProgram->SetVec2f(
			mpActiveForwardVars->mlFresnelBiasPower,
			cMath::Clamp(fFresnelBias, 0.0f, 1.0f),
			cMath::Max(fFresnelPower, 0.0001f));
		const cMatrixf mtxInverseView =
			mpCurrentFrustum->GetViewMatrix().GetTranspose();
		mpActiveForwardProgram->SetMatrixf(
			mpActiveForwardVars->mlInverseViewRotation,
			mtxInverseView.GetRotation());
		SetTexture(kVitaForwardCubeMapTextureUnit, pCubeMap);
	}
#endif

	void cRendererVitaForward::SetupForwardFog()
	{
		if(mpActiveForwardProgram == NULL || mpActiveForwardVars == NULL) return;
		iGpuProgram *pProgram = mpActiveForwardProgram;
		cForwardProgramVars& vars = *mpActiveForwardVars;
		const bool bFog = mpCurrentWorld->GetFogActive();
		pProgram->SetFloat(vars.mlFogEnabled, bFog ? 1.0f : 0.0f);
		pProgram->SetVec2f(vars.mlFogStartLength,
			mpCurrentWorld->GetFogStart(),
			mpCurrentWorld->GetFogEnd() - mpCurrentWorld->GetFogStart());
		pProgram->SetColor4f(vars.mlFogColor,
			mpCurrentWorld->GetFogColor());
		pProgram->SetFloat(vars.mlFogFalloff,
			mpCurrentWorld->GetFogFalloffExp());
		pProgram->SetFloat(vars.mlInverseGamma, GetSceneInverseGamma());
	}

	void cRendererVitaForward::SetupTransFog(iGpuProgram *apProgram,
		const cTransProgramVars& aVars)
	{
		const bool bFog = mpCurrentWorld->GetFogActive();
		apProgram->SetFloat(aVars.mlFogEnabled, bFog ? 1.0f : 0.0f);
		apProgram->SetVec2f(aVars.mlFogStartLength,
			mpCurrentWorld->GetFogStart(),
			mpCurrentWorld->GetFogEnd() - mpCurrentWorld->GetFogStart());
		apProgram->SetColor4f(aVars.mlFogColor,
			mpCurrentWorld->GetFogColor());
		apProgram->SetFloat(aVars.mlFogFalloff,
			mpCurrentWorld->GetFogFalloffExp());
		apProgram->SetFloat(aVars.mlInverseGamma,
			GetSceneInverseGamma());
	}

	void cRendererVitaForward::SetupMaterialUv(cMaterial *apMaterial)
	{
		if(mpActiveForwardProgram == NULL || mpActiveForwardVars == NULL) return;
		if(apMaterial->HasUvAnimation())
			mpActiveForwardProgram->SetMatrixf(mpActiveForwardVars->mlUvMatrix,
				apMaterial->GetUvMatrix());
		else
			mpActiveForwardProgram->SetMatrixf(mpActiveForwardVars->mlUvMatrix,
				cMatrixf::Identity);
	}

	void cRendererVitaForward::RenderSolidObjects()
	{
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		uint64_t lMaterialUs = 0;
		uint64_t lLightSelectionUs = 0;
		uint64_t lProgramChoiceUs = 0;
		uint64_t lSetupUs = 0;
		uint64_t lLightUploadUs = 0;
		uint64_t lDrawUs = 0;
		uint64_t lEmissionUs = 0;
		unsigned int lObjectIndex = 0;
		unsigned int lSampledObjectCount = 0;
		const unsigned int lExpectedObjectCount = static_cast<unsigned int>(
			cMath::Max(mpCurrentRenderList->GetSolidObjectNum(), 0));
		const cVitaForwardSolidTimingSamplePlan lSamplePlan =
			cVitaForwardSolidTimingSamplePolicy::BuildPlan(
				lExpectedObjectCount,
				static_cast<unsigned int>(GetRenderFrameCount()));
		unsigned int lNextSampleObjectIndex = lSamplePlan.mlLane;
#endif

		START_RENDER_PASS(VitaForwardSolid);

		SetDepthTest(true);
		SetDepthWrite(true);
		SetDepthTestFunc(eDepthTestFunc_LessOrEqual);
		SetBlendMode(eMaterialBlendMode_None);
		SetAlphaMode(eMaterialAlphaMode_Solid);
		SetChannelMode(eMaterialChannelMode_RGBA);

		if(mbForwardProgramReady)
		{
			ActivateForwardProgram(mpForwardProgram, &mForwardVars);
			SetupForwardFog();
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
			if(mbFastLightMathEnabledForDiagnostics &&
				mpForwardFastLightMathProgram)
			{
				ActivateForwardProgram(mpForwardFastLightMathProgram,
					&mForwardFastLightMathVars);
				SetupForwardFog();
				ActivateForwardProgram(mpForwardProgram, &mForwardVars);
			}
#endif
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
			if(mbShadowResourcesReady && mpForwardShadowProgram)
			{
				ActivateForwardProgram(mpForwardShadowProgram,
					&mForwardShadowVars);
				SetupForwardFog();
				ActivateForwardProgram(mpForwardProgram, &mForwardVars);
			}
			if(mpForwardShadowGoboProgram)
			{
				ActivateForwardProgram(mpForwardShadowGoboProgram,
					&mForwardShadowGoboVars);
				SetupForwardFog();
				ActivateForwardProgram(mpForwardProgram, &mForwardVars);
			}
#endif
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
			if(mPerformanceSettings.mbAuthoredCubeReflections &&
				mbCubeReflectionReady && mpForwardCubeProgram)
			{
				ActivateForwardProgram(mpForwardCubeProgram,
					&mForwardCubeVars);
				SetupForwardFog();
				ActivateForwardProgram(mpForwardProgram, &mForwardVars);
			}
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
			if(mPerformanceSettings.mbAuthoredCubeReflections &&
				mbShadowResourcesReady && mbCubeReflectionReady &&
				mpForwardShadowCubeProgram)
			{
				ActivateForwardProgram(mpForwardShadowCubeProgram,
					&mForwardShadowCubeVars);
				SetupForwardFog();
				ActivateForwardProgram(mpForwardProgram, &mForwardVars);
			}
#endif
#endif
		}

		cRenderableVecIterator objectIt =
			mpCurrentRenderList->GetArrayIterator(eRenderListType_Diffuse);
		while(objectIt.HasNext())
		{
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
			const bool bSampleObject = lSamplePlan.mlStride > 0 &&
				lNextSampleObjectIndex < lExpectedObjectCount &&
				lObjectIndex == lNextSampleObjectIndex;
			++lObjectIndex;
			if(bSampleObject)
			{
				++lSampledObjectCount;
				lNextSampleObjectIndex =
					cVitaForwardSolidTimingSamplePolicy::NextSampleIndex(
						lNextSampleObjectIndex, lExpectedObjectCount,
						lSamplePlan);
			}
			SceUInt64 phaseStart = bSampleObject
				? sceKernelGetSystemTimeWide() : 0;
#endif
			iRenderable *pObject = objectIt.Next();
			cMaterial *pMaterial = pObject->GetMaterial();
			if(pMaterial == NULL)
			{
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
				if(bSampleObject)
					lMaterialUs += VitaForwardElapsedUs(phaseStart);
#endif
				continue;
			}

			if(!mbForwardProgramReady)
			{
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
				if(bSampleObject)
				{
					lMaterialUs += VitaForwardLapUs(phaseStart);
				}
#endif
				DrawFallbackObject(pObject, pMaterial, true);
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
				if(bSampleObject)
					lDrawUs += VitaForwardElapsedUs(phaseStart);
#endif
				continue;
			}

			iTexture *pDiffuse = pMaterial->GetTexture(eMaterialTexture_Diffuse);
			iTexture *pNormal = mPerformanceSettings.mbNormalMaps
				? pMaterial->GetTexture(eMaterialTexture_NMap) : NULL;
			iTexture *pSpecular = mPerformanceSettings.mbSpecularMaps
				? pMaterial->GetTexture(eMaterialTexture_Specular) : NULL;
			iTexture *pAlpha = pMaterial->GetTexture(eMaterialTexture_Alpha);
			iTexture *pIllumination =
				pMaterial->GetTexture(eMaterialTexture_Illumination);
			const bool bUseIllumination = pIllumination != NULL &&
				pObject->GetIlluminationAmount() > 0.0f;
			iTexture *pAux = pAlpha ? pAlpha :
				(bUseIllumination ? pIllumination : NULL);
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
			if(bSampleObject)
			{
				lMaterialUs += VitaForwardLapUs(phaseStart);
			}
#endif

			cSelectedLight selectedLights[kMaxForwardLights];
			int lSelectedLightCount = 0;
			cColor boxAmbient;
			SelectLightsForObject(pObject, selectedLights,
				lSelectedLightCount, boxAmbient);
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
			if(bSampleObject)
			{
				lLightSelectionUs += VitaForwardLapUs(phaseStart);
			}
#endif

			iGpuProgram *pSolidProgram = mpForwardProgram;
			cForwardProgramVars *pSolidVars = &mForwardVars;
			bool bSharedDiffuseAlpha = false;
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
			int lShadowLightIndex = -1;
			int lGoboLightIndex = -1;
			bool bUseShadow = false;
			bool bUseGobo = false;
			iTexture *pProjectedGobo = NULL;
#endif
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
			bool bUseCubeMap = false;
#endif
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
			lShadowLightIndex = FindSelectedShadowLight(
				selectedLights, lSelectedLightCount);
			bUseShadow = lShadowLightIndex >= 0 &&
				mpForwardShadowProgram != NULL;
			if(bUseShadow)
			{
				pSolidProgram = mpForwardShadowProgram;
				pSolidVars = &mForwardShadowVars;
			}
#endif
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
			const bool bWantsCubeMap =
				MaterialUsesAuthoredCubeMap(pMaterial);
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
			if(bWantsCubeMap && bUseShadow && mpForwardShadowCubeProgram)
			{
				pSolidProgram = mpForwardShadowCubeProgram;
				pSolidVars = &mForwardShadowCubeVars;
				bUseCubeMap = true;
			}
			else if(bWantsCubeMap && !bUseShadow && mpForwardCubeProgram)
#else
			if(bWantsCubeMap && mpForwardCubeProgram)
#endif
			{
				pSolidProgram = mpForwardCubeProgram;
				pSolidVars = &mForwardCubeVars;
				bUseCubeMap = true;
			}
#endif
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
			/* Cubemap materials deliberately keep the existing combined
			 * shadow/reflection permutation. A shadow+cube+gobo permutation is
			 * outside this bounded first gobo slice. */
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
			if(!bWantsCubeMap)
#endif
			{
				pProjectedGobo = FindSelectedSpotGobo(selectedLights,
					lSelectedLightCount,
					bUseShadow ? lShadowLightIndex : -1, lGoboLightIndex);
				bUseGobo = pProjectedGobo != NULL;
				if(bUseGobo)
				{
					pSolidProgram = mpForwardShadowGoboProgram;
					pSolidVars = &mForwardShadowGoboVars;
				}
			}
#endif
			/* Diagnostics can replace only an ordinary directly-lit base-solid
			 * draw. Shadow, gobo, cubemap, decal and emission paths keep their
			 * existing programs so the A/B isolates the one-light fragment math. */
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
			if(mbFastLightMathEnabledForDiagnostics &&
				lSelectedLightCount > 0 && pSolidProgram == mpForwardProgram &&
				mpForwardFastLightMathProgram != NULL)
			{
				pSolidProgram = mpForwardFastLightMathProgram;
				pSolidVars = &mForwardFastLightMathVars;
				if(mlLastFastLightMathObjectCount != 0xFFFFFFFFu)
					++mlLastFastLightMathObjectCount;
			}
#endif
			/* A separate native permutation guarantees that the compiler sees only
			 * one texture fetch. Pointer equality is deliberately strict: matching
			 * names or files would not prove identical runtime sampler storage. Keep
			 * shadow, gobo and cubemap variants on their existing exact paths. */
			if(VitaGxmForwardSharedDiffuseAlphaEnabled() &&
				pSolidProgram == mpForwardProgram && pDiffuse != NULL &&
				pAlpha == pDiffuse && mpForwardSharedDiffuseAlphaProgram != NULL)
			{
				pSolidProgram = mpForwardSharedDiffuseAlphaProgram;
				pSolidVars = &mForwardSharedDiffuseAlphaVars;
				bSharedDiffuseAlpha = true;
			}
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
			if(bSampleObject)
			{
				lProgramChoiceUs += VitaForwardLapUs(phaseStart);
			}
#endif
			ActivateForwardProgram(pSolidProgram, pSolidVars);

			SetTexture(0, pDiffuse);
			SetTexture(1, pNormal);
			SetTexture(2, pSpecular);
			iTexture *pSharedAux = pAux;
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
			if(pSharedAux == NULL && bUseCubeMap)
				pSharedAux = pMaterial->GetTexture(
					eMaterialTexture_CubeMapAlpha);
#endif
			/* The cube-alpha mask shares unit three with the mutually-exclusive
			 * alpha/illumination maps. A diffuse alias gives the GXM sampler a valid
			 * backing texture when both branches are inactive. */
			if(pSharedAux == NULL) pSharedAux = pDiffuse;
			SetTexture(3, pSharedAux);
			SetTextureRange(NULL, bSharedDiffuseAlpha ? 1 : 4);
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
			if(bUseShadow) SetTexture(kVitaForwardShadowTextureUnit,
				mpShadowColorTexture);
			if(bUseGobo)
				SetTexture(kVitaForwardGoboTextureUnit, pProjectedGobo);
#endif
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
			if(bUseCubeMap) UploadMaterialCubeMap(pMaterial);
#endif

			iGpuProgram *pProgram = mpActiveForwardProgram;
			cForwardProgramVars& vars = *mpActiveForwardVars;
			pProgram->SetFloat(vars.mlHasDiffuse,
				pDiffuse ? 1.0f : 0.0f);
			pProgram->SetFloat(vars.mlHasNormal,
				pNormal ? 1.0f : 0.0f);
			pProgram->SetFloat(vars.mlHasSpecular,
				pSpecular ? 1.0f : 0.0f);
			if(!bSharedDiffuseAlpha)
			{
				pProgram->SetFloat(vars.mlAuxMode,
					pAlpha ? 1.0f : (bUseIllumination ? 2.0f : 0.0f));
				pProgram->SetFloat(vars.mlIlluminationAmount,
					pObject->GetIlluminationAmount());
			}
			pProgram->SetFloat(vars.mlCoverage,
				cMath::Clamp(pObject->GetCoverageAmount(), 0.0f, 1.0f));
			if(!bSharedDiffuseAlpha)
				pProgram->SetFloat(vars.mlEmissionOnly, 0.0f);
			SetupMaterialUv(pMaterial);
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
			if(bSampleObject)
			{
				lSetupUs += VitaForwardLapUs(phaseStart);
			}
#endif

			UploadObjectLights(selectedLights, lSelectedLightCount, boxAmbient);
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
			if(bUseGobo)
			{
				cLightSpot *pProjectionLight = static_cast<cLightSpot *>(
					selectedLights[lGoboLightIndex].mpLight);
				UploadObjectSpotProjection(pProjectionLight, lGoboLightIndex,
					bUseShadow);
			}
			else if(bUseShadow)
				UploadObjectSpotProjection(mpFrameShadowLight,
					lShadowLightIndex, true);
#endif
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
			if(bSampleObject)
			{
				lLightUploadUs += VitaForwardLapUs(phaseStart);
			}
#endif

			SetMatrix(pObject->GetModelMatrixPtr());
			SetVertexBuffer(pObject->GetVertexBuffer());
			DrawCurrent();
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
			if(bSampleObject)
				lDrawUs += VitaForwardElapsedUs(phaseStart);
#endif

			// The base material layout reserves units zero through three. An object
			// which needs both an independent alpha map and illumination uses one
			// extra depth-equal pass; all other solid objects remain one draw.
			if(pAlpha && bUseIllumination)
			{
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
				if(bSampleObject)
					phaseStart = sceKernelGetSystemTimeWide();
#endif
				RenderEmissionPass(pObject, pMaterial);
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
				if(bSampleObject)
					lEmissionUs += VitaForwardElapsedUs(phaseStart);
#endif
			}
		}

		END_RENDER_PASS();

#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		mlLastSolidMaterialUs =
			cVitaForwardSolidTimingSamplePolicy::ScaleToObjectCount(
				lMaterialUs, lObjectIndex, lSampledObjectCount);
		mlLastSolidLightSelectionUs =
			cVitaForwardSolidTimingSamplePolicy::ScaleToObjectCount(
				lLightSelectionUs, lObjectIndex, lSampledObjectCount);
		mlLastSolidProgramChoiceUs =
			cVitaForwardSolidTimingSamplePolicy::ScaleToObjectCount(
				lProgramChoiceUs, lObjectIndex, lSampledObjectCount);
		mlLastSolidSetupUs =
			cVitaForwardSolidTimingSamplePolicy::ScaleToObjectCount(
				lSetupUs, lObjectIndex, lSampledObjectCount);
		mlLastSolidLightUploadUs =
			cVitaForwardSolidTimingSamplePolicy::ScaleToObjectCount(
				lLightUploadUs, lObjectIndex, lSampledObjectCount);
		mlLastSolidDrawUs =
			cVitaForwardSolidTimingSamplePolicy::ScaleToObjectCount(
				lDrawUs, lObjectIndex, lSampledObjectCount);
		mlLastSolidEmissionUs =
			cVitaForwardSolidTimingSamplePolicy::ScaleToObjectCount(
				lEmissionUs, lObjectIndex, lSampledObjectCount);
#endif
	}

	void cRendererVitaForward::RenderEmissionPass(iRenderable *apObject,
		cMaterial *apMaterial)
	{
		iTexture *pIllumination =
			apMaterial->GetTexture(eMaterialTexture_Illumination);
		if(pIllumination == NULL) return;

		SetDepthTest(true);
		SetDepthWrite(false);
		SetDepthTestFunc(eDepthTestFunc_Equal);
		SetBlendMode(eMaterialBlendMode_Add);
		ActivateForwardProgram(mpForwardProgram, &mForwardVars);
		SetTextureRange(NULL, 0);
		SetTexture(3, pIllumination);

		mpActiveForwardProgram->SetFloat(mpActiveForwardVars->mlHasDiffuse,
			0.0f);
		mpActiveForwardProgram->SetFloat(mpActiveForwardVars->mlHasNormal,
			0.0f);
		mpActiveForwardProgram->SetFloat(mpActiveForwardVars->mlHasSpecular,
			0.0f);
		mpActiveForwardProgram->SetFloat(mpActiveForwardVars->mlAuxMode, 2.0f);
		mpActiveForwardProgram->SetFloat(
			mpActiveForwardVars->mlIlluminationAmount,
			apObject->GetIlluminationAmount());
		mpActiveForwardProgram->SetFloat(mpActiveForwardVars->mlCoverage,
			1.0f);
		mpActiveForwardProgram->SetFloat(mpActiveForwardVars->mlEmissionOnly,
			1.0f);
		SetupMaterialUv(apMaterial);
		cSelectedLight noLights[kMaxForwardLights];
		UploadObjectLights(noLights, 0, cColor(0.0f, 0.0f, 0.0f, 1.0f));

		SetMatrix(apObject->GetModelMatrixPtr());
		SetVertexBuffer(apObject->GetVertexBuffer());
		DrawCurrent();

		SetDepthWrite(true);
		SetDepthTestFunc(eDepthTestFunc_LessOrEqual);
		SetBlendMode(eMaterialBlendMode_None);
		mpActiveForwardProgram->SetFloat(mpActiveForwardVars->mlEmissionOnly,
			0.0f);
	}

	void cRendererVitaForward::RenderLitDecal(iRenderable *apObject,
		cMaterial *apMaterial, float afPresentationOpacity)
	{
		cSelectedLight selectedLights[kMaxForwardLights];
		int lSelectedLightCount = 0;
		cColor boxAmbient;
		SelectLightsForObject(apObject, selectedLights,
			lSelectedLightCount, boxAmbient);

		iGpuProgram *pProgram = mpLitDecalProgram;
		cForwardProgramVars *pVars = &mLitDecalVars;
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		const int lShadowLightIndex = FindSelectedShadowLight(
			selectedLights, lSelectedLightCount);
		const bool bUseShadow = lShadowLightIndex >= 0 &&
			mpLitDecalShadowProgram != NULL;
		int lGoboLightIndex = -1;
		iTexture *pProjectedGobo = FindSelectedSpotGobo(selectedLights,
			lSelectedLightCount, bUseShadow ? lShadowLightIndex : -1,
			lGoboLightIndex);
		const bool bUseGobo = pProjectedGobo != NULL &&
			mpLitDecalShadowGoboProgram != NULL;
		if(bUseGobo)
		{
			pProgram = mpLitDecalShadowGoboProgram;
			pVars = &mLitDecalShadowGoboVars;
		}
		else if(bUseShadow)
		{
			pProgram = mpLitDecalShadowProgram;
			pVars = &mLitDecalShadowVars;
		}
#endif

		ActivateForwardProgram(pProgram, pVars);
		// Desktop/Android fog the combined albedo and lighting after decals.
		// Fogging both the forward-lit destination and source before alpha
		// composition is algebraically equivalent and prevents distant blood from
		// floating above the room fog.
		SetupForwardFog();
		const eVitaForwardDecalBlendBehavior blendBehavior =
			VitaForwardDecalBlendBehaviorFromMaterialBlendMode(
				apMaterial->GetBlendMode());
		if(blendBehavior == eVitaForwardDecalBlendBehavior_Add ||
			blendBehavior ==
				eVitaForwardDecalBlendBehavior_PremultipliedAlpha)
		{
			// An additive source must fade toward zero, not add a second copy of
			// the fog colour already present in the destination. The same
			// conservative rule avoids a bright fog halo for the uncommon
			// premultiplied decal case.
			pProgram->SetColor4f(pVars->mlFogColor,
				cColor(0.0f, 0.0f, 0.0f,
					mpCurrentWorld->GetFogColor().a));
		}

		iTexture *pDiffuse =
			apMaterial->GetTexture(eMaterialTexture_Diffuse);
		SetTexture(0, pDiffuse);
		SetTexture(1, NULL);
		SetTexture(2, NULL);
		SetTexture(3, NULL);
		SetTextureRange(NULL, 4);
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		if(bUseShadow)
			SetTexture(kVitaForwardShadowTextureUnit, mpShadowColorTexture);
		if(bUseGobo)
			SetTexture(kVitaForwardGoboTextureUnit, pProjectedGobo);
#endif

		pProgram->SetFloat(pVars->mlHasDiffuse, pDiffuse ? 1.0f : 0.0f);
		pProgram->SetFloat(pVars->mlHasNormal, 0.0f);
		pProgram->SetFloat(pVars->mlHasSpecular, 0.0f);
		pProgram->SetFloat(pVars->mlAuxMode, 0.0f);
		pProgram->SetFloat(pVars->mlIlluminationAmount, 0.0f);
		pProgram->SetFloat(pVars->mlCoverage, cMath::Clamp(
			apObject->GetCoverageAmount() * afPresentationOpacity, 0.0f, 1.0f));
		pProgram->SetFloat(pVars->mlEmissionOnly, 0.0f);
		SetupMaterialUv(apMaterial);
		UploadObjectLights(selectedLights, lSelectedLightCount, boxAmbient);
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		if(bUseGobo)
		{
			cLightSpot *pProjectionLight = static_cast<cLightSpot *>(
				selectedLights[lGoboLightIndex].mpLight);
			UploadObjectSpotProjection(pProjectionLight, lGoboLightIndex,
				bUseShadow);
		}
		else if(bUseShadow)
			UploadObjectSpotProjection(mpFrameShadowLight,
				lShadowLightIndex, true);
#endif

		SetMatrix(apObject->GetModelMatrixPtr());
		SetVertexBuffer(apObject->GetVertexBuffer());
		DrawCurrent();
	}

	void cRendererVitaForward::RenderDecals()
	{
		if(!mpCurrentRenderList->ArrayHasObjects(eRenderListType_Decal)) return;
		START_RENDER_PASS(VitaForwardDecals);

		SetDepthTest(true);
		SetDepthWrite(false);
		SetDepthTestFunc(eDepthTestFunc_LessOrEqual);
		SetAlphaMode(eMaterialAlphaMode_Solid);
		SetChannelMode(eMaterialChannelMode_RGBA);
		if(mbTransProgramReady)
		{
			SetProgram(mpTransProgram);
			SetupTransFog(mpTransProgram, mTransVars);
		}

		cRenderableVecIterator objectIt =
			mpCurrentRenderList->GetArrayIterator(eRenderListType_Decal);
		while(objectIt.HasNext())
		{
			iRenderable *pObject = objectIt.Next();
			cMaterial *pMaterial = pObject->GetMaterial();
			if(pMaterial == NULL) continue;
			float fPresentationOpacity = 1.0f;
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
			if(mbSelectiveLodEnabledForDiagnostics && pObject->IsStatic())
			{
				++mlLastSelectiveLodDecalCandidateCount;
				const cVitaSelectiveLodDecision lodDecision =
					EvaluateSelectiveLodForDiagnostics(pObject,
						eVitaSelectiveLodKind_Decal);
				if(!lodDecision.mbDraw)
				{
					++mlLastSelectiveLodDecalCulledCount;
					continue;
				}
				fPresentationOpacity = cMath::Clamp(
					lodDecision.mfOpacityMultiplier, 0.0f, 1.0f);
				if(lodDecision.mbUseFallbackOpacity &&
					fPresentationOpacity < 0.999f)
					++mlLastSelectiveLodDecalFadedCount;
			}
#endif
			SetBlendMode(pMaterial->GetBlendMode());
			if(mpLitDecalProgram != NULL &&
				VitaForwardDecalUsesExplicitLighting(
					VitaForwardDecalBlendBehaviorFromMaterialBlendMode(
						pMaterial->GetBlendMode())))
			{
				RenderLitDecal(pObject, pMaterial, fPresentationOpacity);
				continue;
			}

			if(!mbTransProgramReady)
			{
				DrawFallbackObject(pObject, pMaterial, true);
				continue;
			}

			// RenderLitDecal may have selected its base, shadow, or gobo program
			// for the preceding object. Multiplicative decals inherit lighting from
			// the destination, so restore their translucent program before updating
			// its uniforms and drawing. SetTextureRange below also clears any stale
			// shadow/gobo bindings left by the lit path.
			SetProgram(mpTransProgram);
			iTexture *pDiffuse = pMaterial->GetTexture(eMaterialTexture_Diffuse);
			SetTexture(0, pDiffuse);
			SetTextureRange(NULL, 1);
			mpTransProgram->SetFloat(mTransVars.mlHasDiffuse,
				pDiffuse ? 1.0f : 0.0f);
			const float fDecalLightLevel =
				pMaterial->GetBlendMode() == eMaterialBlendMode_Add
					? CalculateObjectLightLevel(pObject) : 1.0f;
			mpTransProgram->SetFloat(mTransVars.mlAlpha,
				fDecalLightLevel * fPresentationOpacity);
			mpTransProgram->SetFloat(mTransVars.mlBlendMode,
				(float)pMaterial->GetBlendMode());
			mpTransProgram->SetFloat(mTransVars.mlCoverage,
				cMath::Clamp(pObject->GetCoverageAmount(), 0.0f, 1.0f));
			SetMatrix(pObject->GetModelMatrixPtr());
			SetVertexBuffer(pObject->GetVertexBuffer());
			DrawCurrent();
		}

		END_RENDER_PASS();
	}

	void cRendererVitaForward::RenderTranslucent()
	{
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
		if(!mbTranslucentRenderingEnabledForDiagnostics)
		{
			mlLastSuppressedTranslucentObjectCount =
				static_cast<unsigned int>(cMath::Max(
					mpCurrentRenderList->GetTransObjectNum(), 0));
			return;
		}
#endif
		if(!mpCurrentRenderList->ArrayHasObjects(eRenderListType_Translucent)) return;
		START_RENDER_PASS(VitaForwardTranslucent);
		// FixedPoint, DynamicPoint and Line particle vertices are generated in
		// view space for both World and Local emitter coordinates. Their model
		// matrix is therefore the inverse view matrix, which is identical for
		// every such emitter in this pass. Axis particles generate world-space
		// vertices and continue to use identity. Lazily cache both renderer-owned
		// matrix paths so a particle-free translucent pass pays no inversion cost.
		mbParticleInverseViewReady = false;
		const bool bCanUseOcclusionQueries =
			mpLowLevelGraphics->GetCaps(
				eGraphicCaps_NonBlockingOcclusionQueries) != 0;
		iMaterialType *pBasicTranslucentType =
			mpGraphics->GetMaterialType("translucent");

		SetDepthWrite(false);
		SetDepthTestFunc(eDepthTestFunc_LessOrEqual);
		SetAlphaMode(eMaterialAlphaMode_Solid);
		SetChannelMode(eMaterialChannelMode_RGBA);
		if(mbTransProgramReady)
		{
			SetProgram(mpTransProgram);
			SetupTransFog(mpTransProgram, mTransVars);
			if(mpTransAddProgram)
			{
				SetProgram(mpTransAddProgram);
				SetupTransFog(mpTransAddProgram, mTransAddVars);
				SetProgram(mpTransProgram);
			}
		}

		cRenderableVecIterator objectIt =
			mpCurrentRenderList->GetArrayIterator(eRenderListType_Translucent);
		while(objectIt.HasNext())
		{
			iRenderable *pObject = objectIt.Next();
			cMaterial *pMaterial = pObject->GetMaterial();
			if(pMaterial == NULL) continue;

			const bool bViewportAccepted = pObject->UpdateGraphicsForViewport(
				mpCurrentFrustum, mfCurrentFrameTime);
			if(!bViewportAccepted)
				continue;

			float fPresentationOpacity = 1.0f;
			float fPresentationCoverage = cMath::Clamp(
				pObject->GetCoverageAmount(), 0.0f, 1.0f);
#if defined(HPL2_VITA_DEBUG_DIAGNOSTICS)
			if(mbSelectiveLodEnabledForDiagnostics &&
				pObject->GetRenderType() == eRenderableType_ParticleEmitter)
			{
				iParticleEmitter *pEmitter =
					static_cast<iParticleEmitter*>(pObject);
				++mlLastSelectiveLodParticleCandidateCount;
				bool bPresentationReduced = false;
				// Preserve the engine-authored near/far fade as the sole authority. This
				// check intentionally follows UpdateGraphicsForViewport so LOD never
				// changes particle simulation or the existing Vita sleep bookkeeping.
				if(!pEmitter->HasAuthoredDistanceFade())
				{
					const cVitaSelectiveLodDecision lodDecision =
						EvaluateSelectiveLodForDiagnostics(pObject,
							eVitaSelectiveLodKind_Particle);
					if(!lodDecision.mbDraw)
					{
						++mlLastSelectiveLodParticleCulledCount;
						continue;
					}
					fPresentationOpacity = cMath::Clamp(
						lodDecision.mfOpacityMultiplier, 0.0f, 1.0f);
					if(lodDecision.mbUseFallbackOpacity &&
						fPresentationOpacity < 0.999f)
						bPresentationReduced = true;
				}

				cVitaSparseParticleCoverageInput sparseInput;
				sparseInput.mbDynamicPoint =
					pEmitter->UsesDynamicPointDrawMode();
				sparseInput.mbAlphaBlend =
					pMaterial->GetBlendMode() == eMaterialBlendMode_Alpha;
				sparseInput.mlMaximumParticles =
					pEmitter->GetMaximumParticleCount();
				sparseInput.mfMaximumHalfExtent =
					pEmitter->GetMaximumDrawHalfExtent();
				const float fSparseCoverage =
					VitaSelectiveLodSparseParticleCoverage(sparseInput);
				if(fSparseCoverage < 0.999f)
				{
					fPresentationCoverage *= fSparseCoverage;
					bPresentationReduced = true;
				}
				if(bPresentationReduced)
					++mlLastSelectiveLodParticleFadedCount;
			}
#endif

			// Halo materials deliberately disable depth testing on the desktop and
			// use a pair of occlusion queries to fade when their light source is
			// hidden. Vita has no usable non-blocking query path, so keep the glow
			// visible and let the already-populated scene depth buffer hide it
			// behind walls instead.
			const bool bHaloDepthFallback = !bCanUseOcclusionQueries &&
				pObject->GetRenderType() == eRenderableType_Billboard &&
				pObject->UsesOcclusionQuery();
			if(bHaloDepthFallback)
			{
				static_cast<cBillboard*>(pObject)->SetHaloAlpha(1.0f);
			}
			else if(!pObject->RetrieveOcculsionQuery(this))
			{
				continue;
			}

			// Keep the authored refraction intent even when the global refraction
			// option is disabled. cMaterial::HasRefraction() is the runtime-enabled
			// flag, so it is false on Vita and cannot identify distortion textures.
			const cMaterialType_Translucent_Vars *pTranslucentVars =
				pMaterial->GetType() == pBasicTranslucentType
					? static_cast<cMaterialType_Translucent_Vars*>(
						pMaterial->GetVars()) : NULL;
			const bool bAuthoredRefraction = pTranslucentVars != NULL &&
				pTranslucentVars->mbRefraction;

			if(!mbLoggedUnsupportedMaterials &&
				(bAuthoredRefraction || pMaterial->HasWorldReflection()))
			{
				Warning("Vita forward renderer substitutes basic translucent "
					"blending for refraction/world-reflection materials.\n");
				mbLoggedUnsupportedMaterials = true;
			}

			SetDepthTest(bHaloDepthFallback ? true : pMaterial->GetDepthTest());
			SetBlendMode(pMaterial->GetBlendMode());
			if(!mbTransProgramReady)
			{
				DrawFallbackObject(pObject, pMaterial, false);
				continue;
			}

			// A multiplicative refraction texture stores distortion/tint vectors,
			// not display colour. Desktop and Android combine it with a copied scene
			// buffer; Vita's direct forward path has no such input. Bind neutral white
			// so these glass shells disappear instead of becoming purple geometry,
			// while their separate solid detail submeshes remain visible.
			const bool bNeutralMulRefraction = bAuthoredRefraction &&
				pMaterial->GetBlendMode() == eMaterialBlendMode_Mul;
			// White multiplied into the destination is an exact no-op. Avoid the
			// otherwise fill-rate-heavy glass shell while retaining its solid detail
			// submeshes and every non-multiplicative translucent material.
			if(bNeutralMulRefraction) continue;
			const bool bUseAddProgram =
				VitaGxmForwardTranslucentAddEnabled() &&
				pMaterial->GetBlendMode() == eMaterialBlendMode_Add &&
				mpTransAddProgram != NULL;
			iGpuProgram *pTransProgram = bUseAddProgram
				? mpTransAddProgram : mpTransProgram;
			cTransProgramVars& transVars = bUseAddProgram
				? mTransAddVars : mTransVars;
			SetProgram(pTransProgram);
			iTexture *pDiffuse =
				pMaterial->GetTexture(eMaterialTexture_Diffuse);
			SetTexture(0, pDiffuse);
			SetTextureRange(NULL, 1);
			pTransProgram->SetFloat(transVars.mlFogEnabled,
				mpCurrentWorld->GetFogActive() && pMaterial->GetAffectedByFog()
					? 1.0f : 0.0f);
			pTransProgram->SetFloat(transVars.mlHasDiffuse,
				pDiffuse ? 1.0f : 0.0f);
			pTransProgram->SetFloat(transVars.mlAlpha, fPresentationOpacity);
			if(!bUseAddProgram)
				pTransProgram->SetFloat(transVars.mlBlendMode,
					(float)pMaterial->GetBlendMode());
			pTransProgram->SetFloat(transVars.mlCoverage,
				fPresentationCoverage);
			SetMatrix(GetTranslucentObjectMatrix(pObject));
			SetVertexBuffer(pObject->GetVertexBuffer());
			DrawCurrent();
		}

		END_RENDER_PASS();
	}

	cMatrixf *cRendererVitaForward::GetTranslucentObjectMatrix(
		iRenderable *apObject)
	{
		if(apObject->GetRenderType() != eRenderableType_ParticleEmitter)
			return apObject->GetModelMatrix(mpCurrentFrustum);

		iParticleEmitter *pEmitter = static_cast<iParticleEmitter*>(apObject);
		if(pEmitter->UsesAxisDrawMode()) return &m_mtxParticleIdentity;

		if(!mbParticleInverseViewReady)
		{
			m_mtxParticleInverseView =
				cMath::MatrixInverse(mpCurrentFrustum->GetViewMatrix());
			mbParticleInverseViewReady = true;
		}
		return &m_mtxParticleInverseView;
	}

	void cRendererVitaForward::DrawFallbackObject(iRenderable *apObject,
		cMaterial *apMaterial, bool abUseObjectMatrix)
	{
		if(!mbLoggedFallback)
		{
			Warning("Vita renderer is drawing the unlit fallback; lighting fidelity "
				"is disabled until inline shader compilation succeeds.\n");
			mbLoggedFallback = true;
		}
		SetProgram(NULL);
		SetTexture(0, apMaterial->GetTexture(eMaterialTexture_Diffuse));
		SetTextureRange(NULL, 1);
		mpLowLevelGraphics->SetColor(cColor(1.0f));
		SetMatrix(abUseObjectMatrix ? apObject->GetModelMatrixPtr() :
			GetTranslucentObjectMatrix(apObject));
		SetVertexBuffer(apObject->GetVertexBuffer());
		DrawCurrent();
	}

}
