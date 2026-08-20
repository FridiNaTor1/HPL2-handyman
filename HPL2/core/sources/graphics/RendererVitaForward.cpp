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
#include "graphics/Graphics.h"
#include "graphics/LowLevelGraphics.h"
#include "graphics/Material.h"
#include "graphics/MaterialType.h"
#include "graphics/MaterialType_BasicTranslucent.h"
#include "graphics/RenderList.h"
#include "graphics/Renderable.h"
#include "graphics/Texture.h"
#include "graphics/VertexBuffer.h"

#include "math/BoundingVolume.h"
#include "math/Frustum.h"
#include "math/Math.h"

#include "scene/BillBoard.h"
#include "scene/Light.h"
#include "scene/LightBox.h"
#include "scene/LightSpot.h"
#include "scene/RenderableContainer.h"
#include "scene/World.h"

#include "system/LowLevelSystem.h"
#include "system/MemoryManager.h"
#include "system/String.h"

#include <algorithm>

namespace hpl {

	namespace
	{
		// The shaders are part of the GPL engine binary rather than retail data.
		// This keeps the VPK self-contained and avoids replacing files in a user's
		// legally-owned game directory.
		const char *gVitaForwardVertexShader = R"GLSL(
#version 120

attribute vec4 aPosition;
attribute vec3 aNormal;
attribute vec4 aColor;
attribute vec3 aTexCoord0;
attribute vec4 aTangent;

varying vec2 vUv;
varying vec3 vViewPosition;
varying vec3 vViewNormal;
varying vec3 vViewTangent;
varying vec3 vViewBinormal;
varying vec4 vVertexColor;

uniform mat4 uUvMatrix;

void main()
{
	vec4 viewPosition = gl_ModelViewMatrix * aPosition;
	vec3 normal = normalize(gl_NormalMatrix * aNormal);
	vec3 tangent = normalize(gl_NormalMatrix * aTangent.xyz);
	vec3 binormal = normalize(cross(normal, tangent) * aTangent.w);

	gl_Position = gl_ModelViewProjectionMatrix * aPosition;
	vUv = (uUvMatrix * vec4(aTexCoord0, 1.0)).xy;
	vViewPosition = viewPosition.xyz;
	vViewNormal = normal;
	vViewTangent = tangent;
	vViewBinormal = binormal;
	vVertexColor = aColor;
}
)GLSL";

		const char *gVitaForwardFragmentShader = R"GLSL(
#version 120

varying vec2 vUv;
varying vec3 vViewPosition;
varying vec3 vViewNormal;
varying vec3 vViewTangent;
varying vec3 vViewBinormal;
varying vec4 vVertexColor;

uniform sampler2D uDiffuseMap;
uniform sampler2D uNormalMap;
uniform sampler2D uSpecularMap;
uniform sampler2D uAuxMap;

uniform float uHasDiffuse;
uniform float uHasNormal;
uniform float uHasSpecular;
// 0 = unused, 1 = alpha-test map, 2 = illumination map.
uniform float uAuxMode;
uniform float uIlluminationAmount;
uniform float uCoverage;
uniform float uEmissionOnly;
uniform vec3 uBoxAmbient;

// xyz = view-space position, w = inverse radius.
uniform vec4 uLightPositionRadius0;
uniform vec4 uLightPositionRadius1;
uniform vec4 uLightPositionRadius2;
uniform vec4 uLightPositionRadius3;
// rgb = diffuse colour, a = authored specular strength.
uniform vec4 uLightColor0;
uniform vec4 uLightColor1;
uniform vec4 uLightColor2;
uniform vec4 uLightColor3;
// xyz = the view-space surface-to-light cone axis (+Z in HPL light space).
// w < 0 denotes a point light; otherwise w is the cosine of the spotlight
// half FOV.
uniform vec4 uLightDirectionCone0;
uniform vec4 uLightDirectionCone1;
uniform vec4 uLightDirectionCone2;
uniform vec4 uLightDirectionCone3;

uniform float uFogEnabled;
uniform vec2 uFogStartLength;
uniform vec4 uFogColor;
uniform float uFogFalloff;
uniform float uInverseGamma;

vec3 EvaluateLight(vec4 positionRadius, vec4 lightColor,
	vec4 directionCone, vec3 normal, vec3 eyeDirection,
	vec3 diffuseColor, float specularAmount, float specularPower)
{
	vec3 delta = positionRadius.xyz - vViewPosition;
	float distanceToLight = length(delta);
	vec3 lightDirection = delta / max(distanceToLight, 0.0001);
	vec3 scaledDelta = delta * positionRadius.w;
	// HPL's authored falloff is sampled with squared normalized distance.  The
	// old (1-d/r)^2 approximation extinguished candles and room lights several
	// times too quickly, leaving only their emissive flame geometry visible.
	float attenuation = max(1.0 - dot(scaledDelta, scaledDelta), 0.0);

	if(directionCone.w >= 0.0)
	{
		float coneLength = max(1.0 - directionCone.w, 0.0001);
		float cone = clamp((dot(lightDirection,
			normalize(directionCone.xyz)) - directionCone.w) / coneLength,
			0.0, 1.0);
		attenuation *= cone * cone;
	}

	// A point-type sentinel below -1 is used only by the camera-attached
	// hand-lantern point light. Without shadow maps its near-camera light exposes
	// repeated tangent-normal tiles through nearby geometry; use the geometric
	// surface normal for this one deliberately shadowless approximation.
	vec3 lightingNormal = directionCone.w < -1.5
		? normalize(vViewNormal) : normal;
	float diffuseAmount = max(dot(lightingNormal, lightDirection), 0.0);
	vec3 result = diffuseColor * lightColor.rgb * diffuseAmount * attenuation;

	if(specularAmount > 0.0 && lightColor.a > 0.0 && diffuseAmount > 0.0)
	{
		vec3 halfDirection = normalize(lightDirection + eyeDirection);
		float highlight = pow(max(dot(lightingNormal, halfDirection), 0.0),
			specularPower);
		result += lightColor.rgb * lightColor.a * specularAmount *
			highlight * attenuation;
	}

	return result;
}

float FogAmount()
{
	if(uFogEnabled < 0.5) return 0.0;
	float linearFog = clamp((-vViewPosition.z - uFogStartLength.x) /
		max(uFogStartLength.y, 0.0001), 0.0, 1.0);
	return pow(linearFog, max(uFogFalloff, 0.0001)) * uFogColor.a;
}

void main()
{
	vec4 diffuseSample = uHasDiffuse > 0.5
		? texture2D(uDiffuseMap, vUv) : vec4(1.0);
	diffuseSample *= vVertexColor;

	if(uAuxMode > 0.5 && uAuxMode < 1.5 &&
		texture2D(uAuxMap, vUv).a < 0.5)
		discard;

	if(uCoverage < 0.999)
	{
		float dither = fract(gl_FragCoord.x * 0.754877666 +
			gl_FragCoord.y * 0.569840296);
		if(dither > uCoverage) discard;
	}

	vec3 emission = vec3(0.0);
	if(uAuxMode > 1.5)
		emission = texture2D(uAuxMap, vUv).rgb * uIlluminationAmount;

	float fog = FogAmount();
	if(uEmissionOnly > 0.5)
	{
		gl_FragColor = vec4(emission * (1.0 - fog), 1.0);
		return;
	}

	vec3 normal = normalize(vViewNormal);
	if(uHasNormal > 0.5)
	{
		vec3 tangentNormal = texture2D(uNormalMap, vUv).xyz * 2.0 - 1.0;
		normal = normalize(tangentNormal.x * vViewTangent +
			tangentNormal.y * vViewBinormal +
			tangentNormal.z * vViewNormal);
	}

	float specularAmount = 0.0;
	float specularPower = 1.0;
	if(uHasSpecular > 0.5)
	{
		vec2 specular = texture2D(uSpecularMap, vUv).rg;
		specularAmount = specular.r;
		// Match the desktop deferred renderer's authored 0..1024 range. The old
		// *8 scale made shiny lantern materials much broader and flatter.
		specularPower = exp2(specular.g * 10.0) + 1.0;
	}

	vec3 eyeDirection = normalize(-vViewPosition);
	vec3 litColor = diffuseSample.rgb * uBoxAmbient;
	litColor += EvaluateLight(uLightPositionRadius0, uLightColor0,
		uLightDirectionCone0, normal, eyeDirection, diffuseSample.rgb,
		specularAmount, specularPower);
	litColor += EvaluateLight(uLightPositionRadius1, uLightColor1,
		uLightDirectionCone1, normal, eyeDirection, diffuseSample.rgb,
		specularAmount, specularPower);
	litColor += EvaluateLight(uLightPositionRadius2, uLightColor2,
		uLightDirectionCone2, normal, eyeDirection, diffuseSample.rgb,
		specularAmount, specularPower);
	litColor += EvaluateLight(uLightPositionRadius3, uLightColor3,
		uLightDirectionCone3, normal, eyeDirection, diffuseSample.rgb,
		specularAmount, specularPower);
	litColor += emission;
	litColor = mix(litColor, uFogColor.rgb, fog);
	litColor = pow(max(litColor, vec3(0.0)), vec3(uInverseGamma));

	gl_FragColor = vec4(litColor, diffuseSample.a);
}
)GLSL";

		const char *gVitaTransVertexShader = R"GLSL(
#version 120

attribute vec4 aPosition;
attribute vec4 aColor;
attribute vec3 aTexCoord0;

varying vec2 vUv;
varying vec3 vViewPosition;
varying vec4 vVertexColor;

void main()
{
	vec4 viewPosition = gl_ModelViewMatrix * aPosition;
	gl_Position = gl_ModelViewProjectionMatrix * aPosition;
	vUv = aTexCoord0.xy;
	vViewPosition = viewPosition.xyz;
	vVertexColor = aColor;
}
)GLSL";

		const char *gVitaTransFragmentShader = R"GLSL(
#version 120

varying vec2 vUv;
varying vec3 vViewPosition;
varying vec4 vVertexColor;

uniform sampler2D uDiffuseMap;
uniform float uHasDiffuse;
uniform float uAlpha;
// Matches eMaterialBlendMode: Add=1, Mul=2, MulX2=3, Alpha=4,
// PremulAlpha=5. Decals use fog-disabled Alpha semantics.
uniform float uBlendMode;
uniform float uCoverage;
uniform float uFogEnabled;
uniform vec2 uFogStartLength;
uniform vec4 uFogColor;
uniform float uFogFalloff;
uniform float uInverseGamma;

void main()
{
	vec4 color = uHasDiffuse > 0.5
		? texture2D(uDiffuseMap, vUv) : vec4(1.0);
	color *= vVertexColor;
	// Apply the provisional object-pass gamma before blend neutralization. Doing
	// this afterward turns MulX2's neutral 0.5 (and Mul's neutral white) into a
	// visible full-quad tint whenever gamma is not 1.
	color.rgb = pow(max(color.rgb, vec3(0.0)), vec3(uInverseGamma));

	if(uCoverage < 0.999)
	{
		float dither = fract(gl_FragCoord.x * 0.754877666 +
			gl_FragCoord.y * 0.569840296);
		if(dither > uCoverage) discard;
	}

	float visibility = 1.0;
	if(uFogEnabled > 0.5)
	{
		float linearFog = clamp((-vViewPosition.z - uFogStartLength.x) /
			max(uFogStartLength.y, 0.0001), 0.0, 1.0);
		float fog = pow(linearFog, max(uFogFalloff, 0.0001)) *
			uFogColor.a;
		visibility = 1.0 - fog;
	}

	// Translucent fog is visibility, not an RGB fog-colour mix. Mixing a
	// non-zero fog colour into additive texture-black pixels exposes the whole
	// particle/billboard quad. These are the same per-blend adjustments used by
	// HPL's desktop transparent shader.
	float finalAlpha = uAlpha * visibility;
	if(uBlendMode < 1.5) // Add
	{
		color.rgb *= finalAlpha;
	}
	else if(uBlendMode < 2.5) // Mul
	{
		color.rgb += (vec3(1.0) - color.rgb) * (1.0 - finalAlpha);
	}
	else if(uBlendMode < 3.5) // MulX2
	{
		color.rgb = color.rgb * finalAlpha +
			vec3(0.5) * (1.0 - finalAlpha);
	}
	else if(uBlendMode < 4.5) // Alpha
	{
		color.a *= finalAlpha;
	}
	else // PremulAlpha
	{
		color *= finalAlpha;
	}
	gl_FragColor = color;
}
)GLSL";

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
			const float fCenterAttenuation = cMath::Max(
				1.0f - fCenterRatio * fCenterRatio, 0.0f);
			const float fClosestAttenuation = cMath::Max(
				1.0f - fClosestRatio * fClosestRatio, 0.0f);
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
			return cMath::Max(1.0f - fRatio * fRatio, 0.0f);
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

		bool SpotEnvelopeIntersects(cLightSpot *apLight,
			cBoundingVolume *apObjectBounds, float afRadius)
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
			cFrustum envelopeFrustum;
			envelopeFrustum.SetupPerspectiveProj(mtxProjection, mtxView,
				afRadius, fNear, apLight->GetFOV(), fAspect,
				apLight->GetWorldPosition(), false);
			return envelopeFrustum.CollideBoundingVolume(apObjectBounds) !=
				eCollision_Outside;
		}

		bool LightSelectionIntersects(iLight *apLight,
			iRenderable *apObject)
		{
			cBoundingVolume *pBounds = apObject->GetBoundingVolume();
			const float fEnvelopeRadius = LightSelectionRadius(apLight);
			if(apLight->GetLightType() == eLightType_Point)
				return PointEnvelopeIntersects(apLight, pBounds,
					fEnvelopeRadius);
			if(apLight->GetLightType() == eLightType_Spot)
			{
				if(cMath::Abs(fEnvelopeRadius - apLight->GetRadius()) <=
					0.0001f)
					return apLight->CheckObjectIntersection(apObject);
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
	}

	//////////////////////////////////////////////////////////////////////////
	// PROGRAM VARIABLE STRUCTS
	//////////////////////////////////////////////////////////////////////////

	cRendererVitaForward::cForwardProgramVars::cForwardProgramVars()
		: mlHasDiffuse(-1), mlHasNormal(-1), mlHasSpecular(-1),
		  mlAuxMode(-1), mlIlluminationAmount(-1), mlCoverage(-1),
		  mlEmissionOnly(-1), mlUvMatrix(-1), mlBoxAmbient(-1),
		  mlFogEnabled(-1), mlFogStartLength(-1), mlFogColor(-1),
		  mlFogFalloff(-1), mlInverseGamma(-1)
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
		  mpForwardFragmentShader(NULL), mpTransProgram(NULL),
		  mpTransVertexShader(NULL), mpTransFragmentShader(NULL),
		  mbForwardProgramReady(false), mbTransProgramReady(false),
		  mbLoggedFallback(false), mbLoggedUnsupportedMaterials(false),
		  mbLoggedFirstVisibleScene(false)
	{
		mbSetFrameBufferAtBeginRendering = true;
		mbClearFrameBufferAtBeginRendering = true;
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
		mbForwardProgramReady = mpForwardProgram != NULL;
		mbTransProgramReady = mpTransProgram != NULL;

		if(!mbForwardProgramReady)
		{
			Warning("Vita forward shader unavailable; using visible unlit fallback. "
				"Capture hpl.log and the preceding shader diagnostics.\n");
		}
		if(!mbTransProgramReady)
		{
			Warning("Vita translucent shader unavailable; using fixed-function "
				"fallback for decals and particles.\n");
		}

		Log("Vita forward renderer: native single target, four strongest local "
			"lights per object, box-light ambient, normal/specular/alpha/emissive "
			"materials and distance fog.\n");
		Log("Vita forward renderer first-pass omissions: shadow maps, SSAO, world "
			"reflections, refraction/water distortion, parallax, light gobos and "
			"authored falloff maps, fog volumes and deferred-only outline effects.\n");
		return true;
	}

	void cRendererVitaForward::DestroyData()
	{
		DestroyInlineProgram(mpForwardProgram, mpForwardVertexShader,
			mpForwardFragmentShader);
		DestroyInlineProgram(mpTransProgram, mpTransVertexShader,
			mpTransFragmentShader);
		mbForwardProgramReady = false;
		mbTransProgramReady = false;
		mvFrameLocalLights.clear();
		mvFrameBoxLights.clear();
	}

	//////////////////////////////////////////////////////////////////////////
	// PROGRAM CREATION
	//////////////////////////////////////////////////////////////////////////

	bool cRendererVitaForward::CreatePrograms()
	{
		mpForwardProgram = CreateInlineProgram("VitaForwardSolid",
			gVitaForwardVertexShader, gVitaForwardFragmentShader,
			&mpForwardVertexShader, &mpForwardFragmentShader);
		if(mpForwardProgram)
		{
			mpForwardProgram->SetSamplerToUnit("uDiffuseMap", 0);
			mpForwardProgram->SetSamplerToUnit("uNormalMap", 1);
			mpForwardProgram->SetSamplerToUnit("uSpecularMap", 2);
			mpForwardProgram->SetSamplerToUnit("uAuxMap", 3);
			ResolveForwardProgramVariables();
		}

		mpTransProgram = CreateInlineProgram("VitaForwardTranslucent",
			gVitaTransVertexShader, gVitaTransFragmentShader,
			&mpTransVertexShader, &mpTransFragmentShader);
		if(mpTransProgram)
		{
			mpTransProgram->SetSamplerToUnit("uDiffuseMap", 0);
			ResolveTransProgramVariables();
		}

		return mpForwardProgram != NULL && mpTransProgram != NULL;
	}

	iGpuProgram *cRendererVitaForward::CreateInlineProgram(
		const tString& asName, const char *apVertexSource,
		const char *apFragmentSource, iGpuShader **appVertexShader,
		iGpuShader **appFragmentShader)
	{
		*appVertexShader = NULL;
		*appFragmentShader = NULL;

		iGpuShader *pVertexShader = mpLowLevelGraphics->CreateGpuShader(
			asName + "Vertex", eGpuShaderType_Vertex);
		if(pVertexShader == NULL ||
			!pVertexShader->CreateFromString(apVertexSource, "main", true))
		{
			Error("Could not compile inline vertex shader '%s'.\n", asName.c_str());
			if(pVertexShader) hplDelete(pVertexShader);
			return NULL;
		}

		iGpuShader *pFragmentShader = mpLowLevelGraphics->CreateGpuShader(
			asName + "Fragment", eGpuShaderType_Fragment);
		if(pFragmentShader == NULL ||
			!pFragmentShader->CreateFromString(apFragmentSource, "main", true))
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

	void cRendererVitaForward::ResolveForwardProgramVariables()
	{
		mForwardVars.mlHasDiffuse = mpForwardProgram->GetVariableId("uHasDiffuse");
		mForwardVars.mlHasNormal = mpForwardProgram->GetVariableId("uHasNormal");
		mForwardVars.mlHasSpecular = mpForwardProgram->GetVariableId("uHasSpecular");
		mForwardVars.mlAuxMode = mpForwardProgram->GetVariableId("uAuxMode");
		mForwardVars.mlIlluminationAmount =
			mpForwardProgram->GetVariableId("uIlluminationAmount");
		mForwardVars.mlCoverage = mpForwardProgram->GetVariableId("uCoverage");
		mForwardVars.mlEmissionOnly = mpForwardProgram->GetVariableId("uEmissionOnly");
		mForwardVars.mlUvMatrix = mpForwardProgram->GetVariableId("uUvMatrix");
		mForwardVars.mlBoxAmbient = mpForwardProgram->GetVariableId("uBoxAmbient");
		mForwardVars.mlFogEnabled = mpForwardProgram->GetVariableId("uFogEnabled");
		mForwardVars.mlFogStartLength = mpForwardProgram->GetVariableId("uFogStartLength");
		mForwardVars.mlFogColor = mpForwardProgram->GetVariableId("uFogColor");
		mForwardVars.mlFogFalloff = mpForwardProgram->GetVariableId("uFogFalloff");
		mForwardVars.mlInverseGamma =
			mpForwardProgram->GetVariableId("uInverseGamma");

		for(int i = 0; i < kMaxForwardLights; ++i)
		{
			const tString sIndex = cString::ToString(i);
			mForwardVars.mlLightPositionRadius[i] = mpForwardProgram->GetVariableId(
				"uLightPositionRadius" + sIndex);
			mForwardVars.mlLightColor[i] = mpForwardProgram->GetVariableId(
				"uLightColor" + sIndex);
			mForwardVars.mlLightDirectionCone[i] = mpForwardProgram->GetVariableId(
				"uLightDirectionCone" + sIndex);
		}
	}

	void cRendererVitaForward::ResolveTransProgramVariables()
	{
		mTransVars.mlHasDiffuse = mpTransProgram->GetVariableId("uHasDiffuse");
		mTransVars.mlAlpha = mpTransProgram->GetVariableId("uAlpha");
		mTransVars.mlBlendMode = mpTransProgram->GetVariableId("uBlendMode");
		mTransVars.mlCoverage = mpTransProgram->GetVariableId("uCoverage");
		mTransVars.mlFogEnabled = mpTransProgram->GetVariableId("uFogEnabled");
		mTransVars.mlFogStartLength = mpTransProgram->GetVariableId("uFogStartLength");
		mTransVars.mlFogColor = mpTransProgram->GetVariableId("uFogColor");
		mTransVars.mlFogFalloff = mpTransProgram->GetVariableId("uFogFalloff");
		mTransVars.mlInverseGamma =
			mpTransProgram->GetVariableId("uInverseGamma");
	}

	//////////////////////////////////////////////////////////////////////////
	// RENDER PIPELINE
	//////////////////////////////////////////////////////////////////////////

	void cRendererVitaForward::CopyToFrameBuffer()
	{
		// The first forward milestone renders directly to the requested target.
	}

	void cRendererVitaForward::SetupRenderList()
	{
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
	}

	void cRendererVitaForward::RenderObjects()
	{
		BuildFrameLightLists();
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
		RenderSolidObjects();

		// Register halo sources for backends that can answer non-blocking queries.
		// The translucent pass uses a depth-tested fallback when Vita cannot.
		AssignAndRenderOcclusionQueryObjects(false, NULL, true);

		RenderDecals();
		RunCallback(eRendererMessage_PostGBuffer);
		RenderBasicSkyBox();
		RunCallback(eRendererMessage_PostSolid);
		RenderTranslucent();
		RunCallback(eRendererMessage_PostTranslucent);
	}

	//////////////////////////////////////////////////////////////////////////
	// LIGHT SELECTION
	//////////////////////////////////////////////////////////////////////////

	void cRendererVitaForward::BuildFrameLightLists()
	{
		mvFrameLocalLights.resize(0);
		mvFrameBoxLights.resize(0);
		const int lLightCount = (int)mpCurrentWorld->GetLightList()->size();
		mvFrameLocalLights.reserve(lLightCount);
		mvFrameBoxLights.reserve(lLightCount);

		// Use the world's stable light order rather than the camera-frustum light
		// list. Rotating the camera must not replace a light across an entire
		// combined static mesh merely because its volume left the render list.
		cLightListIterator lightIt = mpCurrentWorld->GetLightIterator();
		while(lightIt.HasNext())
		{
			iLight *pLight = lightIt.Next();
			if(pLight == NULL || !pLight->GetVisibleVar() ||
				LightPotentialIntensity(pLight) <= 0.0001f)
				continue;

			if(pLight->GetLightType() == eLightType_Box)
				mvFrameBoxLights.push_back(static_cast<cLightBox*>(pLight));
			else if((pLight->GetLightType() == eLightType_Point ||
				pLight->GetLightType() == eLightType_Spot) &&
				LightPotentialRadius(pLight) > 0.0001f)
				mvFrameLocalLights.push_back(pLight);
		}

		std::stable_sort(mvFrameBoxLights.begin(), mvFrameBoxLights.end(),
			[](const cLightBox *apA, const cLightBox *apB)
			{
				return apA->GetBoxLightPrio() < apB->GetBoxLightPrio();
			});

		mpCurrentSettings->mlNumberOfLightsRendered =
			(int)(mvFrameLocalLights.size() + mvFrameBoxLights.size());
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

	void cRendererVitaForward::SelectLightsForObject(iRenderable *apObject,
		cSelectedLight *apSelectedLights, int& alSelectedCount,
		cColor& aBoxAmbient)
	{
		alSelectedCount = 0;
		aBoxAmbient = cColor(0.0f, 0.0f, 0.0f, 1.0f);

		for(size_t i = 0; i < mvFrameBoxLights.size(); ++i)
		{
			cLightBox *pBoxLight = mvFrameBoxLights[i];
			if(!pBoxLight->CheckObjectIntersection(apObject)) continue;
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

		cBoundingVolume *pObjectBounds = apObject->GetBoundingVolume();
		cColor omittedPointAmbient(0.0f, 0.0f, 0.0f, 1.0f);
		for(size_t i = 0; i < mvFrameLocalLights.size(); ++i)
		{
			iLight *pLight = mvFrameLocalLights[i];
			if(!LightSelectionIntersects(pLight, apObject)) continue;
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

			cSelectedLight candidate;
			candidate.mpLight = pLight;
			candidate.mlGameplayPriority = GameplayLightPriority(pLight);
			candidate.mfScore = CalculateLightScore(pLight, pObjectBounds);
			candidate.mlStableOrder = (int)i;
			// Intersection can cover a distant part of a large combined mesh even
			// when its camera-nearest focus lies outside this light. Keep zero-score
			// candidates available for otherwise-unused slots in stable order.

			int lInsert = alSelectedCount;
			while(lInsert > 0 &&
				(candidate.mlGameplayPriority >
					apSelectedLights[lInsert - 1].mlGameplayPriority ||
				 (candidate.mlGameplayPriority ==
					apSelectedLights[lInsert - 1].mlGameplayPriority &&
				  candidate.mfScore >
					apSelectedLights[lInsert - 1].mfScore)))
			{
				--lInsert;
			}

			if(lInsert >= kMaxForwardLights) continue;
			const int lLast = cMath::Min(alSelectedCount,
				(int)kMaxForwardLights - 1);
			for(int j = lLast; j > lInsert; --j)
				apSelectedLights[j] = apSelectedLights[j - 1];
			apSelectedLights[lInsert] = candidate;
			if(alSelectedCount < kMaxForwardLights) ++alSelectedCount;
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
		mpForwardProgram->SetColor3f(mForwardVars.mlBoxAmbient, aBoxAmbient);
		const cMatrixf& mtxView = mpCurrentFrustum->GetViewMatrix();

		for(int i = 0; i < kMaxForwardLights; ++i)
		{
			if(i >= alSelectedCount || apSelectedLights[i].mpLight == NULL)
			{
				mpForwardProgram->SetVec4f(
					mForwardVars.mlLightPositionRadius[i], 0, 0, 0, 1);
				mpForwardProgram->SetVec4f(
					mForwardVars.mlLightColor[i], 0, 0, 0, 0);
				mpForwardProgram->SetVec4f(
					mForwardVars.mlLightDirectionCone[i], 0, 0, 1, -1);
				continue;
			}

			iLight *pLight = apSelectedLights[i].mpLight;
			const bool bHandLanternLight =
				pLight->GetName() == "PlayerHands_PointLight_1";
			const cVector3f vViewPosition = cMath::MatrixMul(mtxView,
				pLight->GetWorldPosition());
			const float fInvRadius = 1.0f / cMath::Max(pLight->GetRadius(),
				0.0001f);
			mpForwardProgram->SetVec4f(
				mForwardVars.mlLightPositionRadius[i], vViewPosition.x,
				vViewPosition.y, vViewPosition.z, fInvRadius);
			cColor lightColor = pLight->GetDiffuseColor();
			if(bHandLanternLight) lightColor.a = 0.0f;
			mpForwardProgram->SetColor4f(mForwardVars.mlLightColor[i],
				lightColor);

			if(pLight->GetLightType() == eLightType_Spot)
			{
				cLightSpot *pSpotLight = static_cast<cLightSpot*>(pLight);
				const cMatrixf mtxViewLight = cMath::MatrixMul(mtxView,
					pLight->GetWorldMatrix());
				const cVector3f vDirection = cMath::MatrixMul3x3(
					mtxViewLight, cVector3f(0, 0, 1));
				mpForwardProgram->SetVec4f(
					mForwardVars.mlLightDirectionCone[i], vDirection.x,
					vDirection.y, vDirection.z, pSpotLight->GetCosHalfFOV());
			}
			else
			{
				mpForwardProgram->SetVec4f(
					mForwardVars.mlLightDirectionCone[i], 0, 0, 1,
					bHandLanternLight ? -2.0f : -1.0f);
			}
		}
	}

	//////////////////////////////////////////////////////////////////////////
	// OBJECT RENDERING
	//////////////////////////////////////////////////////////////////////////

	void cRendererVitaForward::SetupForwardFog()
	{
		const bool bFog = mpCurrentWorld->GetFogActive();
		mpForwardProgram->SetFloat(mForwardVars.mlFogEnabled, bFog ? 1.0f : 0.0f);
		mpForwardProgram->SetVec2f(mForwardVars.mlFogStartLength,
			mpCurrentWorld->GetFogStart(),
			mpCurrentWorld->GetFogEnd() - mpCurrentWorld->GetFogStart());
		mpForwardProgram->SetColor4f(mForwardVars.mlFogColor,
			mpCurrentWorld->GetFogColor());
		mpForwardProgram->SetFloat(mForwardVars.mlFogFalloff,
			mpCurrentWorld->GetFogFalloffExp());
		mpForwardProgram->SetFloat(mForwardVars.mlInverseGamma,
			1.0f / cMath::Max(mpLowLevelGraphics->GetGammaCorrection(), 0.01f));
	}

	void cRendererVitaForward::SetupTransFog()
	{
		const bool bFog = mpCurrentWorld->GetFogActive();
		mpTransProgram->SetFloat(mTransVars.mlFogEnabled, bFog ? 1.0f : 0.0f);
		mpTransProgram->SetVec2f(mTransVars.mlFogStartLength,
			mpCurrentWorld->GetFogStart(),
			mpCurrentWorld->GetFogEnd() - mpCurrentWorld->GetFogStart());
		mpTransProgram->SetColor4f(mTransVars.mlFogColor,
			mpCurrentWorld->GetFogColor());
		mpTransProgram->SetFloat(mTransVars.mlFogFalloff,
			mpCurrentWorld->GetFogFalloffExp());
		mpTransProgram->SetFloat(mTransVars.mlInverseGamma,
			1.0f / cMath::Max(mpLowLevelGraphics->GetGammaCorrection(), 0.01f));
	}

	void cRendererVitaForward::SetupMaterialUv(cMaterial *apMaterial)
	{
		if(apMaterial->HasUvAnimation())
			mpForwardProgram->SetMatrixf(mForwardVars.mlUvMatrix,
				apMaterial->GetUvMatrix());
		else
			mpForwardProgram->SetMatrixf(mForwardVars.mlUvMatrix,
				cMatrixf::Identity);
	}

	void cRendererVitaForward::RenderSolidObjects()
	{
		START_RENDER_PASS(VitaForwardSolid);

		SetDepthTest(true);
		SetDepthWrite(true);
		SetDepthTestFunc(eDepthTestFunc_LessOrEqual);
		SetBlendMode(eMaterialBlendMode_None);
		SetAlphaMode(eMaterialAlphaMode_Solid);
		SetChannelMode(eMaterialChannelMode_RGBA);

		if(mbForwardProgramReady)
		{
			SetProgram(mpForwardProgram);
			SetupForwardFog();
		}

		cRenderableVecIterator objectIt =
			mpCurrentRenderList->GetArrayIterator(eRenderListType_Diffuse);
		while(objectIt.HasNext())
		{
			iRenderable *pObject = objectIt.Next();
			cMaterial *pMaterial = pObject->GetMaterial();
			if(pMaterial == NULL) continue;

			if(!mbForwardProgramReady)
			{
				DrawFallbackObject(pObject, pMaterial, true);
				continue;
			}

			iTexture *pDiffuse = pMaterial->GetTexture(eMaterialTexture_Diffuse);
			iTexture *pNormal = pMaterial->GetTexture(eMaterialTexture_NMap);
			iTexture *pSpecular = pMaterial->GetTexture(eMaterialTexture_Specular);
			iTexture *pAlpha = pMaterial->GetTexture(eMaterialTexture_Alpha);
			iTexture *pIllumination =
				pMaterial->GetTexture(eMaterialTexture_Illumination);
			const bool bUseIllumination = pIllumination != NULL &&
				pObject->GetIlluminationAmount() > 0.0f;
			iTexture *pAux = pAlpha ? pAlpha :
				(bUseIllumination ? pIllumination : NULL);

			SetTexture(0, pDiffuse);
			SetTexture(1, pNormal);
			SetTexture(2, pSpecular);
			SetTexture(3, pAux);
			SetTextureRange(NULL, 4);

			mpForwardProgram->SetFloat(mForwardVars.mlHasDiffuse,
				pDiffuse ? 1.0f : 0.0f);
			mpForwardProgram->SetFloat(mForwardVars.mlHasNormal,
				pNormal ? 1.0f : 0.0f);
			mpForwardProgram->SetFloat(mForwardVars.mlHasSpecular,
				pSpecular ? 1.0f : 0.0f);
			mpForwardProgram->SetFloat(mForwardVars.mlAuxMode,
				pAlpha ? 1.0f : (bUseIllumination ? 2.0f : 0.0f));
			mpForwardProgram->SetFloat(mForwardVars.mlIlluminationAmount,
				pObject->GetIlluminationAmount());
			mpForwardProgram->SetFloat(mForwardVars.mlCoverage,
				cMath::Clamp(pObject->GetCoverageAmount(), 0.0f, 1.0f));
			mpForwardProgram->SetFloat(mForwardVars.mlEmissionOnly, 0.0f);
			SetupMaterialUv(pMaterial);

			cSelectedLight selectedLights[kMaxForwardLights];
			int lSelectedLightCount = 0;
			cColor boxAmbient;
			SelectLightsForObject(pObject, selectedLights,
				lSelectedLightCount, boxAmbient);
			UploadObjectLights(selectedLights, lSelectedLightCount, boxAmbient);

			SetMatrix(pObject->GetModelMatrixPtr());
			SetVertexBuffer(pObject->GetVertexBuffer());
			DrawCurrent();

			// Four texture units are exposed by the Vita policy.  An object which
			// needs both an independent alpha map and illumination uses one extra
			// depth-equal pass; all other solid objects remain one draw.
			if(pAlpha && bUseIllumination)
				RenderEmissionPass(pObject, pMaterial);
		}

		END_RENDER_PASS();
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
		SetTextureRange(NULL, 0);
		SetTexture(3, pIllumination);

		mpForwardProgram->SetFloat(mForwardVars.mlHasDiffuse, 0.0f);
		mpForwardProgram->SetFloat(mForwardVars.mlHasNormal, 0.0f);
		mpForwardProgram->SetFloat(mForwardVars.mlHasSpecular, 0.0f);
		mpForwardProgram->SetFloat(mForwardVars.mlAuxMode, 2.0f);
		mpForwardProgram->SetFloat(mForwardVars.mlIlluminationAmount,
			apObject->GetIlluminationAmount());
		mpForwardProgram->SetFloat(mForwardVars.mlCoverage, 1.0f);
		mpForwardProgram->SetFloat(mForwardVars.mlEmissionOnly, 1.0f);
		cSelectedLight noLights[kMaxForwardLights];
		UploadObjectLights(noLights, 0, cColor(0.0f, 0.0f, 0.0f, 1.0f));

		SetMatrix(apObject->GetModelMatrixPtr());
		SetVertexBuffer(apObject->GetVertexBuffer());
		DrawCurrent();

		SetDepthWrite(true);
		SetDepthTestFunc(eDepthTestFunc_LessOrEqual);
		SetBlendMode(eMaterialBlendMode_None);
		mpForwardProgram->SetFloat(mForwardVars.mlEmissionOnly, 0.0f);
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
			SetupTransFog();
			// Desktop decals are not distance-fogged in the transparent shader.
			mpTransProgram->SetFloat(mTransVars.mlFogEnabled, 0.0f);
		}

		cRenderableVecIterator objectIt =
			mpCurrentRenderList->GetArrayIterator(eRenderListType_Decal);
		while(objectIt.HasNext())
		{
			iRenderable *pObject = objectIt.Next();
			cMaterial *pMaterial = pObject->GetMaterial();
			if(pMaterial == NULL) continue;
			SetBlendMode(pMaterial->GetBlendMode());

			if(!mbTransProgramReady)
			{
				DrawFallbackObject(pObject, pMaterial, true);
				continue;
			}

			iTexture *pDiffuse = pMaterial->GetTexture(eMaterialTexture_Diffuse);
			SetTexture(0, pDiffuse);
			SetTextureRange(NULL, 1);
			mpTransProgram->SetFloat(mTransVars.mlHasDiffuse,
				pDiffuse ? 1.0f : 0.0f);
			const float fDecalLightLevel =
				pMaterial->GetBlendMode() == eMaterialBlendMode_Add
					? CalculateObjectLightLevel(pObject) : 1.0f;
			mpTransProgram->SetFloat(mTransVars.mlAlpha, fDecalLightLevel);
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
		if(!mpCurrentRenderList->ArrayHasObjects(eRenderListType_Translucent)) return;
		START_RENDER_PASS(VitaForwardTranslucent);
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
			SetupTransFog();
		}

		cRenderableVecIterator objectIt =
			mpCurrentRenderList->GetArrayIterator(eRenderListType_Translucent);
		while(objectIt.HasNext())
		{
			iRenderable *pObject = objectIt.Next();
			cMaterial *pMaterial = pObject->GetMaterial();
			if(pMaterial == NULL) continue;

			if(!pObject->UpdateGraphicsForViewport(mpCurrentFrustum,
				mfCurrentFrameTime))
				continue;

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
			iTexture *pDiffuse = bNeutralMulRefraction ? NULL :
				pMaterial->GetTexture(eMaterialTexture_Diffuse);
			SetTexture(0, pDiffuse);
			SetTextureRange(NULL, 1);
			mpTransProgram->SetFloat(mTransVars.mlFogEnabled,
				mpCurrentWorld->GetFogActive() && pMaterial->GetAffectedByFog()
					? 1.0f : 0.0f);
			mpTransProgram->SetFloat(mTransVars.mlHasDiffuse,
				pDiffuse ? 1.0f : 0.0f);
			mpTransProgram->SetFloat(mTransVars.mlAlpha, 1.0f);
			mpTransProgram->SetFloat(mTransVars.mlBlendMode,
				(float)pMaterial->GetBlendMode());
			mpTransProgram->SetFloat(mTransVars.mlCoverage,
				cMath::Clamp(pObject->GetCoverageAmount(), 0.0f, 1.0f));
			SetMatrix(pObject->GetModelMatrix(mpCurrentFrustum));
			SetVertexBuffer(pObject->GetVertexBuffer());
			DrawCurrent();
		}

		END_RENDER_PASS();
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
			apObject->GetModelMatrix(mpCurrentFrustum));
		SetVertexBuffer(apObject->GetVertexBuffer());
		DrawCurrent();
	}

}
