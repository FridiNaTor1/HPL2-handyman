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
	class cLightBox;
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
		void ResolveForwardProgramVariables();
		void ResolveTransProgramVariables();

		void BuildFrameLightLists();
		void SelectLightsForObject(iRenderable *apObject,
			cSelectedLight *apSelectedLights, int& alSelectedCount,
			cColor& aBoxAmbient);
		float CalculateLightScore(iLight *apLight,
			cBoundingVolume *apObjectBounds) const;
		float CalculateObjectLightLevel(iRenderable *apObject) const;
		void UploadObjectLights(const cSelectedLight *apSelectedLights,
			int alSelectedCount, const cColor& aBoxAmbient);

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

		iGpuProgram *mpTransProgram;
		iGpuShader *mpTransVertexShader;
		iGpuShader *mpTransFragmentShader;
		cTransProgramVars mTransVars;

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
