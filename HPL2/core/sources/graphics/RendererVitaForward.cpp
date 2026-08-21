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
#include "graphics/RenderList.h"
#include "graphics/Renderable.h"
#include "graphics/Texture.h"
#include "graphics/VitaForwardShadowPolicy.h"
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
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS) || \
	defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
		tString EnableVitaForwardFeatures(const char *apSource,
			bool abSpotShadow, bool abCubeMapReflection)
		{
			tString sSource(apSource ? apSource : "");
			const size_t lVersionStart = sSource.find("#version");
			if(lVersionStart == tString::npos) return sSource;
			const size_t lVersionEnd = sSource.find('\n', lVersionStart);
			if(lVersionEnd == tString::npos) return sSource;
			tString sDefines;
			if(abSpotShadow)
				sDefines += "#define HPL_VITA_SPOT_SHADOW 1\n";
			if(abCubeMapReflection)
				sDefines += "#define HPL_VITA_CUBEMAP_REFLECTION 1\n";
			sSource.insert(lVersionEnd + 1, sDefines);
			return sSource;
		}
#endif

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

#ifdef HPL_VITA_SPOT_SHADOW
varying vec4 vShadowCoord;
uniform mat4 uShadowViewProjection;
#endif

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
#ifdef HPL_VITA_SPOT_SHADOW
	vShadowCoord = uShadowViewProjection * viewPosition;
#endif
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

#ifdef HPL_VITA_CUBEMAP_REFLECTION
uniform samplerCube uCubeMap;
uniform sampler2D uCubeMapAlpha;
uniform float uHasCubeMap;
uniform float uHasCubeMapAlpha;
uniform vec2 uFresnelBiasPower;
uniform mat4 uInverseViewRotation;
#endif

#ifdef HPL_VITA_SPOT_SHADOW
varying vec4 vShadowCoord;
uniform sampler2D uShadowMap;
uniform float uShadowActive;
uniform float uShadowLightIndex;
#endif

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

#ifdef HPL_VITA_SPOT_SHADOW
float DecodeShadowDepth(vec2 encodedDepth)
{
	return dot(encodedDepth, vec2(1.0, 1.0 / 255.0));
}

float ShadowVisibility()
{
	if(uShadowActive < 0.5 || vShadowCoord.w <= 0.0) return 1.0;
	vec3 projected = vShadowCoord.xyz / vShadowCoord.w;
	if(projected.x <= 0.0 || projected.x >= 1.0 ||
		projected.y <= 0.0 || projected.y >= 1.0 ||
		projected.z <= 0.0 || projected.z >= 1.0)
		return 1.0;

	float storedDepth = DecodeShadowDepth(
		texture2D(uShadowMap, projected.xy).rg);
	// The caster pass uses HPL's authored polygon offset. Keep this receiver
	// allowance near RG8 packed-depth quantisation (1 / 65025) so contact
	// shadows are not detached across a spotlight's perspective depth range.
	return projected.z <= storedDepth + 0.00005 ? 1.0 : 0.0;
}
#endif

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

	vec3 surfaceDiffuse = diffuseSample.rgb;
	vec3 eyeDirection = normalize(-vViewPosition);
#ifdef HPL_VITA_CUBEMAP_REFLECTION
	if(uHasCubeMap > 0.5)
	{
		// Match SolidDiffuse's authored desktop environment-map semantics:
		// reflect the camera-to-fragment vector, rotate it back to world space,
		// apply optional UV-space alpha, then add Fresnel-weighted reflection to
		// the diffuse term before direct/ambient lighting.
		vec3 cameraSpaceEye = normalize(vViewPosition);
		vec3 envUv = reflect(cameraSpaceEye, normal);
		envUv = (uInverseViewRotation * vec4(envUv, 1.0)).xyz;
		vec3 reflectionColor = textureCube(uCubeMap, envUv).rgb;
		if(uHasCubeMapAlpha > 0.5)
			reflectionColor *= texture2D(uCubeMapAlpha, vUv).a;
		float eyeDotNormal = max(dot(-cameraSpaceEye, normal), 0.0);
		float facing = 1.0 - eyeDotNormal;
		float fresnel = max(uFresnelBiasPower.x +
			(1.0 - uFresnelBiasPower.x) * pow(facing,
				max(uFresnelBiasPower.y, 0.0001)), 0.0);
		surfaceDiffuse += reflectionColor * fresnel;
	}
#endif

	vec3 light0 = EvaluateLight(uLightPositionRadius0, uLightColor0,
		uLightDirectionCone0, normal, eyeDirection, surfaceDiffuse,
		specularAmount, specularPower);
	vec3 light1 = EvaluateLight(uLightPositionRadius1, uLightColor1,
		uLightDirectionCone1, normal, eyeDirection, surfaceDiffuse,
		specularAmount, specularPower);
	vec3 light2 = EvaluateLight(uLightPositionRadius2, uLightColor2,
		uLightDirectionCone2, normal, eyeDirection, surfaceDiffuse,
		specularAmount, specularPower);
	vec3 light3 = EvaluateLight(uLightPositionRadius3, uLightColor3,
		uLightDirectionCone3, normal, eyeDirection, surfaceDiffuse,
		specularAmount, specularPower);

#ifdef HPL_VITA_SPOT_SHADOW
	float shadow = ShadowVisibility();
	if(uShadowLightIndex < 0.5) light0 *= shadow;
	else if(uShadowLightIndex < 1.5) light1 *= shadow;
	else if(uShadowLightIndex < 2.5) light2 *= shadow;
	else light3 *= shadow;
#endif

	vec3 litColor = surfaceDiffuse * uBoxAmbient;
	litColor += light0 + light1 + light2 + light3;
	litColor += emission;
	litColor = mix(litColor, uFogColor.rgb, fog);
	litColor = pow(max(litColor, vec3(0.0)), vec3(uInverseGamma));

	gl_FragColor = vec4(litColor, diffuseSample.a);
}
)GLSL";

#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		const char *gVitaShadowVertexShader = R"GLSL(
#version 120

attribute vec4 aPosition;
attribute vec3 aTexCoord0;

varying vec2 vUv;
uniform mat4 uUvMatrix;

void main()
{
	gl_Position = gl_ModelViewProjectionMatrix * aPosition;
	vUv = (uUvMatrix * vec4(aTexCoord0, 1.0)).xy;
}
)GLSL";

		const char *gVitaShadowFragmentShader = R"GLSL(
#version 120

varying vec2 vUv;
uniform sampler2D uAlphaMap;
uniform float uHasAlpha;
uniform float uCoverage;

vec2 EncodeShadowDepth(float depth)
{
	vec2 encoded = fract(vec2(1.0, 255.0) * depth);
	encoded.x -= encoded.y / 255.0;
	return encoded;
}

void main()
{
	if(uHasAlpha > 0.5 && texture2D(uAlphaMap, vUv).a < 0.5)
		discard;
	if(uCoverage < 0.999)
	{
		float dither = fract(gl_FragCoord.x * 0.754877666 +
			gl_FragCoord.y * 0.569840296);
		if(dither > uCoverage) discard;
	}
	gl_FragColor = vec4(EncodeShadowDepth(
		min(gl_FragCoord.z, 0.999999)), 0.0, 1.0);
}
)GLSL";
#endif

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
		  mpForwardFragmentShader(NULL), mpActiveForwardProgram(NULL),
		  mpActiveForwardVars(NULL), mpTransProgram(NULL),
		  mpTransVertexShader(NULL), mpTransFragmentShader(NULL),
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		  mpForwardShadowProgram(NULL), mpForwardShadowVertexShader(NULL),
		  mpForwardShadowFragmentShader(NULL), mpShadowProgram(NULL),
		  mpShadowVertexShader(NULL), mpShadowFragmentShader(NULL),
		  mpShadowColorTexture(NULL), mpShadowFrameBuffer(NULL),
		  mpShadowDepthBuffer(NULL), mpFrameShadowLight(NULL),
		  mpShadowWorld(NULL), mlLastShadowRenderFrame(-1000),
		  mbShadowResourcesReady(false), mbFrameShadowReady(false),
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
		  mbForwardProgramReady(false), mbTransProgramReady(false),
		  mbLoggedFallback(false), mbLoggedUnsupportedMaterials(false),
		  mbLoggedFirstVisibleScene(false)
	{
		mpActiveForwardProgram = mpForwardProgram;
		mpActiveForwardVars = &mForwardVars;
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		mShadowCache.mpTempDiffTexture = NULL;
		mShadowCache.mpTexture = NULL;
		mShadowCache.mpBuffer = NULL;
		mShadowCache.mlFrameCount = -1;
#endif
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

#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		mbShadowResourcesReady = mpForwardShadowProgram != NULL &&
			mpShadowProgram != NULL && CreateShadowResources();
		if(!mbShadowResourcesReady)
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

		Log("Vita forward renderer: native single target, four strongest local "
			"lights per object, box-light ambient, normal/specular/alpha/emissive "
			"materials and distance fog.\n");
		Log("Vita forward renderer omissions: SSAO, planar world reflections, "
			"refraction/water distortion, parallax, light gobos and "
			"authored falloff maps, fog volumes and deferred-only outline effects.\n");
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		if(mbShadowResourcesReady)
			Log("Vita bounded forward spotlight shadows: one stable authored "
				"spotlight, "
				"256x256 RG depth, static/dynamic and alpha-tested casters.\n");
#endif
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
		if(mbCubeReflectionReady)
			Log("Vita authored environment reflections: SolidDiffuse cubemaps, "
				"Fresnel response and optional cubemap-alpha masks.\n");
#endif
		return true;
	}

	void cRendererVitaForward::DestroyData()
	{
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		DestroyShadowResources();
		DestroyInlineProgram(mpShadowProgram, mpShadowVertexShader,
			mpShadowFragmentShader);
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
		DestroyInlineProgram(mpForwardShadowCubeProgram,
			mpForwardShadowCubeVertexShader,
			mpForwardShadowCubeFragmentShader);
#endif
		DestroyInlineProgram(mpForwardShadowProgram,
			mpForwardShadowVertexShader, mpForwardShadowFragmentShader);
#endif
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
		DestroyInlineProgram(mpForwardCubeProgram, mpForwardCubeVertexShader,
			mpForwardCubeFragmentShader);
		mbCubeReflectionReady = false;
#endif
		DestroyInlineProgram(mpForwardProgram, mpForwardVertexShader,
			mpForwardFragmentShader);
		DestroyInlineProgram(mpTransProgram, mpTransVertexShader,
			mpTransFragmentShader);
		mbForwardProgramReady = false;
		mbTransProgramReady = false;
		mvFrameLocalLights.clear();
		mvFrameBoxLights.clear();
		mpActiveForwardProgram = NULL;
		mpActiveForwardVars = NULL;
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
			ResolveForwardProgramVariables(mpForwardProgram, mForwardVars);
		}

#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
		const tString sShadowVertex =
			EnableVitaForwardFeatures(gVitaForwardVertexShader, true, false);
		const tString sShadowFragment =
			EnableVitaForwardFeatures(gVitaForwardFragmentShader, true, false);
		mpForwardShadowProgram = CreateInlineProgram("VitaForwardSolidShadow",
			sShadowVertex.c_str(), sShadowFragment.c_str(),
			&mpForwardShadowVertexShader, &mpForwardShadowFragmentShader);
		if(mpForwardShadowProgram)
		{
			mpForwardShadowProgram->SetSamplerToUnit("uDiffuseMap", 0);
			mpForwardShadowProgram->SetSamplerToUnit("uNormalMap", 1);
			mpForwardShadowProgram->SetSamplerToUnit("uSpecularMap", 2);
			mpForwardShadowProgram->SetSamplerToUnit("uAuxMap", 3);
			// HPL exposes eight texture units and pinned vitaGL exposes sixteen;
			// keep every authored material map intact and dedicate unit four to
			// the bounded spotlight shadow map.
			mpForwardShadowProgram->SetSamplerToUnit("uShadowMap",
				kVitaForwardShadowTextureUnit);
			ResolveForwardProgramVariables(mpForwardShadowProgram,
				mForwardShadowVars);
		}

		mpShadowProgram = CreateInlineProgram("VitaForwardShadowCaster",
			gVitaShadowVertexShader, gVitaShadowFragmentShader,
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
			const tString sCubeVertex = EnableVitaForwardFeatures(
				gVitaForwardVertexShader, false, true);
			const tString sCubeFragment = EnableVitaForwardFeatures(
				gVitaForwardFragmentShader, false, true);
			mpForwardCubeProgram = CreateInlineProgram("VitaForwardSolidCube",
				sCubeVertex.c_str(), sCubeFragment.c_str(),
				&mpForwardCubeVertexShader, &mpForwardCubeFragmentShader);
			if(mpForwardCubeProgram)
			{
				mpForwardCubeProgram->SetSamplerToUnit("uDiffuseMap", 0);
				mpForwardCubeProgram->SetSamplerToUnit("uNormalMap", 1);
				mpForwardCubeProgram->SetSamplerToUnit("uSpecularMap", 2);
				mpForwardCubeProgram->SetSamplerToUnit("uAuxMap", 3);
				mpForwardCubeProgram->SetSamplerToUnit("uCubeMap",
					kVitaForwardCubeMapTextureUnit);
				mpForwardCubeProgram->SetSamplerToUnit("uCubeMapAlpha",
					kVitaForwardCubeMapAlphaTextureUnit);
				ResolveForwardProgramVariables(mpForwardCubeProgram,
					mForwardCubeVars);
			}

#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
			const tString sShadowCubeVertex = EnableVitaForwardFeatures(
				gVitaForwardVertexShader, true, true);
			const tString sShadowCubeFragment = EnableVitaForwardFeatures(
				gVitaForwardFragmentShader, true, true);
			mpForwardShadowCubeProgram = CreateInlineProgram(
				"VitaForwardSolidShadowCube", sShadowCubeVertex.c_str(),
				sShadowCubeFragment.c_str(),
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
				mpForwardShadowCubeProgram->SetSamplerToUnit("uCubeMapAlpha",
					kVitaForwardCubeMapAlphaTextureUnit);
				ResolveForwardProgramVariables(mpForwardShadowCubeProgram,
					mForwardShadowCubeVars);
			}
#endif
		}
		else
		{
			Warning("Vita forward: authored cubemap reflections require seven "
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
		if(mpActiveForwardProgram == NULL || mpActiveForwardVars == NULL) return;

		iGpuProgram *pProgram = mpActiveForwardProgram;
		cForwardProgramVars& vars = *mpActiveForwardVars;
		pProgram->SetColor3f(vars.mlBoxAmbient, aBoxAmbient);
		const cMatrixf& mtxView = mpCurrentFrustum->GetViewMatrix();

		for(int i = 0; i < kMaxForwardLights; ++i)
		{
			if(i >= alSelectedCount || apSelectedLights[i].mpLight == NULL)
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
			const bool bHandLanternLight =
				pLight->GetName() == "PlayerHands_PointLight_1";
			const cVector3f vViewPosition = cMath::MatrixMul(mtxView,
				pLight->GetWorldPosition());
			const float fInvRadius = 1.0f / cMath::Max(pLight->GetRadius(),
				0.0001f);
			pProgram->SetVec4f(
				vars.mlLightPositionRadius[i], vViewPosition.x,
				vViewPosition.y, vViewPosition.z, fInvRadius);
			cColor lightColor = pLight->GetDiffuseColor();
			if(bHandLanternLight) lightColor.a = 0.0f;
			pProgram->SetColor4f(vars.mlLightColor[i],
				lightColor);

			if(pLight->GetLightType() == eLightType_Spot)
			{
				cLightSpot *pSpotLight = static_cast<cLightSpot*>(pLight);
				const cMatrixf mtxViewLight = cMath::MatrixMul(mtxView,
					pLight->GetWorldMatrix());
				const cVector3f vDirection = cMath::MatrixMul3x3(
					mtxViewLight, cVector3f(0, 0, 1));
				pProgram->SetVec4f(
					vars.mlLightDirectionCone[i], vDirection.x,
					vDirection.y, vDirection.z, pSpotLight->GetCosHalfFOV());
			}
			else
			{
				pProgram->SetVec4f(
					vars.mlLightDirectionCone[i], 0, 0, 1,
					bHandLanternLight ? -2.0f : -1.0f);
			}
		}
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
		mShadowCache.mpTempDiffTexture = NULL;
		mShadowCache.mpTexture = NULL;
		mShadowCache.mpBuffer = NULL;
		mShadowCache.mlFrameCount = -1;
		mShadowCache.mCache = cShadowMapLightCache();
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

		mpFrameShadowLight = pBestLight;
	}

	void cRendererVitaForward::RenderFrameShadowMap()
	{
		SelectFrameShadowLight();
		if(mpFrameShadowLight == NULL) return;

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
				lRefreshFrames = 1;
				break;
			}
			if(!pCaster->IsStatic())
				lRefreshFrames = cMath::Min(lRefreshFrames,
					(int)kVitaForwardDynamicShadowRefreshFrames);
		}
		const bool bBoundedRefresh =
			VitaForwardSpotShadowRefreshDue(lFrame,
				mlLastShadowRenderFrame, lRefreshFrames);
		if(bCacheChanged || bBoundedRefresh)
		{
			RenderShadowCastersToColor(mpFrameShadowLight);
			mlLastShadowRenderFrame = lFrame;
			mShadowCache.mlFrameCount = lFrame;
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

	void cRendererVitaForward::UploadObjectShadow(int alLightIndex)
	{
		if(mpActiveForwardProgram == NULL || mpActiveForwardVars == NULL ||
			mpActiveForwardVars->mlShadowActive < 0 ||
			mpFrameShadowLight == NULL)
			return;

		const cMatrixf mtxInverseView = cMath::MatrixInverse(
			mpCurrentFrustum->GetViewMatrix());
		// GetViewProjMatrix already includes LightSpot's texture-unit fix
		// (clip xyz * 0.5 + 0.5). The vertex shader starts from camera-view
		// coordinates, hence only the inverse camera view is appended here.
		const cMatrixf mtxShadowViewProjection = cMath::MatrixMul(
			mpFrameShadowLight->GetViewProjMatrix(), mtxInverseView);
		mpActiveForwardProgram->SetFloat(mpActiveForwardVars->mlShadowActive,
			1.0f);
		mpActiveForwardProgram->SetFloat(
			mpActiveForwardVars->mlShadowLightIndex, (float)alLightIndex);
		mpActiveForwardProgram->SetMatrixf(
			mpActiveForwardVars->mlShadowViewProjection,
			mtxShadowViewProjection);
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
		return mbCubeReflectionReady && apMaterial != NULL &&
			apMaterial->GetType() != NULL &&
			cString::ToLowerCase(apMaterial->GetType()->GetName()) ==
				"soliddiffuse" &&
			apMaterial->GetTexture(eMaterialTexture_CubeMap) != NULL;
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
		SetTexture(kVitaForwardCubeMapAlphaTextureUnit, pCubeMapAlpha);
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
		pProgram->SetFloat(vars.mlInverseGamma,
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
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
			if(mbShadowResourcesReady && mpForwardShadowProgram)
			{
				ActivateForwardProgram(mpForwardShadowProgram,
					&mForwardShadowVars);
				SetupForwardFog();
				ActivateForwardProgram(mpForwardProgram, &mForwardVars);
			}
#endif
#if defined(HPL2_VITA_FORWARD_CUBEMAP_REFLECTIONS)
			if(mbCubeReflectionReady && mpForwardCubeProgram)
			{
				ActivateForwardProgram(mpForwardCubeProgram,
					&mForwardCubeVars);
				SetupForwardFog();
				ActivateForwardProgram(mpForwardProgram, &mForwardVars);
			}
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
			if(mbShadowResourcesReady && mbCubeReflectionReady &&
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

			cSelectedLight selectedLights[kMaxForwardLights];
			int lSelectedLightCount = 0;
			cColor boxAmbient;
			SelectLightsForObject(pObject, selectedLights,
				lSelectedLightCount, boxAmbient);

			iGpuProgram *pSolidProgram = mpForwardProgram;
			cForwardProgramVars *pSolidVars = &mForwardVars;
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
			int lShadowLightIndex = -1;
			bool bUseShadow = false;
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
			ActivateForwardProgram(pSolidProgram, pSolidVars);

			SetTexture(0, pDiffuse);
			SetTexture(1, pNormal);
			SetTexture(2, pSpecular);
			SetTexture(3, pAux);
			SetTextureRange(NULL, 4);
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
			if(bUseShadow) SetTexture(kVitaForwardShadowTextureUnit,
				mpShadowColorTexture);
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
			pProgram->SetFloat(vars.mlAuxMode,
				pAlpha ? 1.0f : (bUseIllumination ? 2.0f : 0.0f));
			pProgram->SetFloat(vars.mlIlluminationAmount,
				pObject->GetIlluminationAmount());
			pProgram->SetFloat(vars.mlCoverage,
				cMath::Clamp(pObject->GetCoverageAmount(), 0.0f, 1.0f));
			pProgram->SetFloat(vars.mlEmissionOnly, 0.0f);
			SetupMaterialUv(pMaterial);

			UploadObjectLights(selectedLights, lSelectedLightCount, boxAmbient);
#if defined(HPL2_VITA_FORWARD_SPOT_SHADOWS)
			if(bUseShadow) UploadObjectShadow(lShadowLightIndex);
#endif

			SetMatrix(pObject->GetModelMatrixPtr());
			SetVertexBuffer(pObject->GetVertexBuffer());
			DrawCurrent();

			// The base material layout reserves units zero through three. An object
			// which needs both an independent alpha map and illumination uses one
			// extra depth-equal pass; all other solid objects remain one draw.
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
