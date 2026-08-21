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

	/**
	 * Single-target forward renderer for the PS Vita.
	 *
	 * vitaGL does not expose the multiple draw buffers required by the HPL2
	 * deferred renderer.  Rendering each G-buffer attachment as a separate pass
	 * would multiply geometry and bandwidth costs on an already constrained GPU,
	 * so this path shades each solid object once with its four strongest local
	 * point/spot lights.  Intersecting box lights are folded into a per-object
	 * ambient term in their authored priority order.
	 */
	class cRendererVitaForward : public iRenderer
	{
	public:
		cRendererVitaForward(cGraphics *apGraphics, cResources *apResources);
		~cRendererVitaForward();

		bool LoadData();
		void DestroyData();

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

		void CopyToFrameBuffer();
		void SetupRenderList();
		void RenderObjects();

		bool CreatePrograms();
		iGpuProgram *CreateInlineProgram(const tString& asName,
			const char *apVertexSource, const char *apFragmentSource,
			iGpuShader **appVertexShader, iGpuShader **appFragmentShader);
		void DestroyInlineProgram(iGpuProgram *&apProgram,
			iGpuShader *&apVertexShader, iGpuShader *&apFragmentShader);
		void ResolveForwardProgramVariables(iGpuProgram *apProgram,
			cForwardProgramVars& aVars);
		void ResolveTransProgramVariables();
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
		void UploadObjectShadow(int alLightIndex);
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
		void RenderEmissionPass(iRenderable *apObject, cMaterial *apMaterial);
		void RenderDecals();
		void RenderTranslucent();
		void DrawFallbackObject(iRenderable *apObject, cMaterial *apMaterial,
			bool abUseObjectMatrix);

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

#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		iGpuProgram *mpForwardShadowProgram;
		iGpuShader *mpForwardShadowVertexShader;
		iGpuShader *mpForwardShadowFragmentShader;
		cForwardProgramVars mForwardShadowVars;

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
		bool mbShadowResourcesReady;
		bool mbFrameShadowReady;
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
		std::vector<cLightBox*> mvFrameBoxLights;

		bool mbForwardProgramReady;
		bool mbTransProgramReady;
		bool mbLoggedFallback;
		bool mbLoggedUnsupportedMaterials;
		bool mbLoggedFirstVisibleScene;
	};

}

#endif // HPL_RENDERER_VITA_FORWARD_H
