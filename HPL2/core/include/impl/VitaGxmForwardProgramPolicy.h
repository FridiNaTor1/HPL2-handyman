/*
 * Copyright © 2026 HPL2-handyman contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HPL_VITA_GXM_FORWARD_PROGRAM_POLICY_H
#define HPL_VITA_GXM_FORWARD_PROGRAM_POLICY_H

#include "graphics/VitaForwardGoboPolicy.h"
#include "graphics/VitaForwardShadowPolicy.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace hpl {

	/*
	 * Portable description of the RendererVitaForward shader programs. The
	 * first six values are the original captured forward permutations; SkyBox
	 * and the renderer-owned post passes are directly authored native-Cg
	 * programs. The numeric values in these enums deliberately do not
	 * alias VitaSDK enums: a native adapter must translate the values returned
	 * by sceGxmProgramParameterGet* into this representation.  Keeping this
	 * header free of <psp2/gxm.h> makes the interface contract host-testable.
	 */
	enum eVitaGxmForwardProgram
	{
		eVitaGxmForwardProgram_Solid,
		eVitaGxmForwardProgram_SolidShadow,
		eVitaGxmForwardProgram_ShadowCaster,
		eVitaGxmForwardProgram_SolidCube,
		eVitaGxmForwardProgram_SolidShadowCube,
		eVitaGxmForwardProgram_Translucent,
		eVitaGxmForwardProgram_SkyBox,
		eVitaGxmForwardProgram_BloomThreshold,
		eVitaGxmForwardProgram_BloomBlur,
		eVitaGxmForwardProgram_SceneComposite,
		/* Appended so existing persistent-cache program identifiers stay stable. */
		eVitaGxmForwardProgram_SolidShadowGobo,
		eVitaGxmForwardProgram_SceneEffectsComposite,
		eVitaGxmForwardProgram_ImageTrailAccum,
		eVitaGxmForwardProgram_Count
	};

	enum eVitaGxmForwardStage
	{
		eVitaGxmForwardStage_Vertex,
		eVitaGxmForwardStage_Fragment
	};

	enum eVitaGxmForwardParameterCategory
	{
		eVitaGxmForwardParameterCategory_Attribute,
		eVitaGxmForwardParameterCategory_Uniform,
		eVitaGxmForwardParameterCategory_Sampler
	};

	enum eVitaGxmForwardScalarType
	{
		eVitaGxmForwardScalarType_F32
	};

	enum eVitaGxmForwardVertexSemantic
	{
		eVitaGxmForwardVertexSemantic_None,
		eVitaGxmForwardVertexSemantic_Position,
		eVitaGxmForwardVertexSemantic_Normal,
		eVitaGxmForwardVertexSemantic_Color,
		eVitaGxmForwardVertexSemantic_TexCoord,
		eVitaGxmForwardVertexSemantic_Tangent
	};

	enum eVitaGxmForwardValueShape
	{
		eVitaGxmForwardValueShape_Float,
		eVitaGxmForwardValueShape_Float2,
		eVitaGxmForwardValueShape_Float3,
		eVitaGxmForwardValueShape_Float4,
		eVitaGxmForwardValueShape_Float3x3,
		eVitaGxmForwardValueShape_Float4x4
	};

	enum eVitaGxmForwardSamplerDimension
	{
		eVitaGxmForwardSamplerDimension_2D,
		eVitaGxmForwardSamplerDimension_Cube
	};

	struct cVitaGxmForwardProgramContract
	{
		eVitaGxmForwardProgram mProgram;
		const char *mpName;
		bool mbSpotShadow;
		bool mbCubeReflection;
	};

	struct cVitaGxmForwardAttributeContract
	{
		const char *mpName;
		eVitaGxmForwardVertexSemantic mSemantic;
		uint32_t mlSemanticIndex;
		uint32_t mlStreamComponentCount;
		uint32_t mlProgramMask;
	};

	struct cVitaGxmForwardUniformContract
	{
		const char *mpName;
		eVitaGxmForwardStage mStage;
		eVitaGxmForwardValueShape mShape;
		uint32_t mlProgramMask;
	};

	struct cVitaGxmForwardSamplerContract
	{
		const char *mpName;
		uint32_t mlTextureUnit;
		eVitaGxmForwardSamplerDimension mDimension;
		uint32_t mlProgramMask;
	};

	/*
	 * This is the small, platform-neutral snapshot a future GXM adapter must
	 * populate from sceGxmProgramGetParameterCount/GetParameter and the
	 * sceGxmProgramParameterGet* accessors.  Resource indices are compiler
	 * assigned for attributes and uniforms, so only sampler resource indices
	 * are constrained: they are the RendererVitaForward texture units.
	 */
	struct cVitaGxmForwardReflectedParameter
	{
		const char *mpName;
		eVitaGxmForwardStage mStage;
		eVitaGxmForwardParameterCategory mCategory;
		eVitaGxmForwardScalarType mScalarType;
		uint32_t mlComponentCount;
		uint32_t mlArraySize;
		uint32_t mlResourceIndex;
		eVitaGxmForwardVertexSemantic mSemantic;
		uint32_t mlSemanticIndex;
		bool mbSamplerCube;
	};

	enum eVitaGxmForwardInterfaceError
	{
		eVitaGxmForwardInterfaceError_None,
		eVitaGxmForwardInterfaceError_InvalidArgument,
		eVitaGxmForwardInterfaceError_InvalidContract,
		eVitaGxmForwardInterfaceError_MissingParameter,
		eVitaGxmForwardInterfaceError_DuplicateParameter,
		eVitaGxmForwardInterfaceError_CategoryMismatch,
		eVitaGxmForwardInterfaceError_TypeMismatch,
		eVitaGxmForwardInterfaceError_ShapeMismatch,
		eVitaGxmForwardInterfaceError_SemanticMismatch,
		eVitaGxmForwardInterfaceError_SamplerUnitMismatch,
		eVitaGxmForwardInterfaceError_SamplerDimensionMismatch
	};

	struct cVitaGxmForwardInterfaceValidation
	{
		cVitaGxmForwardInterfaceValidation()
			: mError(eVitaGxmForwardInterfaceError_None), mpParameterName(NULL),
			  mStage(eVitaGxmForwardStage_Vertex)
		{
		}

		eVitaGxmForwardInterfaceError mError;
		const char *mpParameterName;
		eVitaGxmForwardStage mStage;
	};

	static const uint32_t kVitaGxmForwardMaximumVertexAttributes = 16;
	static const uint32_t kVitaGxmForwardMaximumTextureUnits = 16;

	static const uint32_t kVitaGxmForwardSolidMask =
		static_cast<uint32_t>(1) << eVitaGxmForwardProgram_Solid;
	static const uint32_t kVitaGxmForwardSolidShadowMask =
		static_cast<uint32_t>(1) << eVitaGxmForwardProgram_SolidShadow;
	static const uint32_t kVitaGxmForwardShadowCasterMask =
		static_cast<uint32_t>(1) << eVitaGxmForwardProgram_ShadowCaster;
	static const uint32_t kVitaGxmForwardSolidCubeMask =
		static_cast<uint32_t>(1) << eVitaGxmForwardProgram_SolidCube;
	static const uint32_t kVitaGxmForwardSolidShadowCubeMask =
		static_cast<uint32_t>(1) << eVitaGxmForwardProgram_SolidShadowCube;
	static const uint32_t kVitaGxmForwardTranslucentMask =
		static_cast<uint32_t>(1) << eVitaGxmForwardProgram_Translucent;
	static const uint32_t kVitaGxmForwardSkyBoxMask =
		static_cast<uint32_t>(1) << eVitaGxmForwardProgram_SkyBox;
	static const uint32_t kVitaGxmForwardBloomThresholdMask =
		static_cast<uint32_t>(1) << eVitaGxmForwardProgram_BloomThreshold;
	static const uint32_t kVitaGxmForwardBloomBlurMask =
		static_cast<uint32_t>(1) << eVitaGxmForwardProgram_BloomBlur;
	static const uint32_t kVitaGxmForwardSceneCompositeMask =
		static_cast<uint32_t>(1) << eVitaGxmForwardProgram_SceneComposite;
	static const uint32_t kVitaGxmForwardSolidShadowGoboMask =
		static_cast<uint32_t>(1) << eVitaGxmForwardProgram_SolidShadowGobo;
	static const uint32_t kVitaGxmForwardSceneEffectsCompositeMask =
		static_cast<uint32_t>(1) <<
			eVitaGxmForwardProgram_SceneEffectsComposite;
	static const uint32_t kVitaGxmForwardImageTrailAccumMask =
		static_cast<uint32_t>(1) <<
			eVitaGxmForwardProgram_ImageTrailAccum;
	static const uint32_t kVitaGxmForwardPostMask =
		kVitaGxmForwardBloomThresholdMask |
		kVitaGxmForwardBloomBlurMask |
		kVitaGxmForwardSceneCompositeMask |
		kVitaGxmForwardSceneEffectsCompositeMask |
		kVitaGxmForwardImageTrailAccumMask;

	static const uint32_t kVitaGxmForwardSolidFamilyMask =
		kVitaGxmForwardSolidMask | kVitaGxmForwardSolidShadowMask |
		kVitaGxmForwardSolidCubeMask |
		kVitaGxmForwardSolidShadowCubeMask |
		kVitaGxmForwardSolidShadowGoboMask;
	static const uint32_t kVitaGxmForwardShadowReceiverMask =
		kVitaGxmForwardSolidShadowMask |
		kVitaGxmForwardSolidShadowCubeMask |
		kVitaGxmForwardSolidShadowGoboMask;
	static const uint32_t kVitaGxmForwardCubeMask =
		kVitaGxmForwardSolidCubeMask |
		kVitaGxmForwardSolidShadowCubeMask;
	static const uint32_t kVitaGxmForwardAllProgramsMask =
		(static_cast<uint32_t>(1) << eVitaGxmForwardProgram_Count) -
		static_cast<uint32_t>(1);

	static const cVitaGxmForwardProgramContract
		gvVitaGxmForwardProgramContracts[] = {
		{ eVitaGxmForwardProgram_Solid, "VitaForwardSolid", false, false },
		{ eVitaGxmForwardProgram_SolidShadow, "VitaForwardSolidShadow",
			true, false },
		{ eVitaGxmForwardProgram_ShadowCaster, "VitaForwardShadowCaster",
			true, false },
		{ eVitaGxmForwardProgram_SolidCube, "VitaForwardSolidCube", false,
			true },
		{ eVitaGxmForwardProgram_SolidShadowCube,
			"VitaForwardSolidShadowCube", true, true },
		{ eVitaGxmForwardProgram_Translucent, "VitaForwardTranslucent",
			false, false },
		{ eVitaGxmForwardProgram_SkyBox, "VitaForwardSkyBox", false, false },
		{ eVitaGxmForwardProgram_BloomThreshold,
			"VitaForwardBloomThreshold", false, false },
		{ eVitaGxmForwardProgram_BloomBlur,
			"VitaForwardBloomBlur", false, false },
		{ eVitaGxmForwardProgram_SceneComposite,
			"VitaForwardSceneComposite", false, false },
		{ eVitaGxmForwardProgram_SolidShadowGobo,
			"VitaForwardSolidShadowGobo", true, false },
		{ eVitaGxmForwardProgram_SceneEffectsComposite,
			"VitaForwardSceneEffectsComposite", false, false },
		{ eVitaGxmForwardProgram_ImageTrailAccum,
			"VitaForwardImageTrailAccum", false, false }
	};

	/*
	 * mlStreamComponentCount is the actual cVitaGxmForwardVertex input width.
	 * VitaShaRK-produced GXP metadata can expose a full four-component register
	 * for a float3 input; interface validation accepts either the authored
	 * stream width or four for those two inputs, but never fewer components.
	 */
	static const cVitaGxmForwardAttributeContract
		gvVitaGxmForwardAttributeContracts[] = {
		{ "aPosition", eVitaGxmForwardVertexSemantic_Position, 0, 4,
			kVitaGxmForwardAllProgramsMask },
		{ "aNormal", eVitaGxmForwardVertexSemantic_Normal, 0, 3,
			kVitaGxmForwardSolidFamilyMask },
		{ "aColor", eVitaGxmForwardVertexSemantic_Color, 0, 4,
			kVitaGxmForwardSolidFamilyMask | kVitaGxmForwardTranslucentMask },
		{ "aTexCoord0", eVitaGxmForwardVertexSemantic_TexCoord, 0, 3,
			kVitaGxmForwardAllProgramsMask },
		{ "aTangent", eVitaGxmForwardVertexSemantic_Tangent, 0, 4,
			kVitaGxmForwardSolidFamilyMask }
	};

	static const cVitaGxmForwardUniformContract
		gvVitaGxmForwardUniformContracts[] = {
		/* Vertex-stage matrices used by HPL's current GLSL interface. */
		{ "gl_ModelViewProjectionMatrix", eVitaGxmForwardStage_Vertex,
			eVitaGxmForwardValueShape_Float4x4,
			kVitaGxmForwardAllProgramsMask },
		{ "gl_ModelViewMatrix", eVitaGxmForwardStage_Vertex,
			eVitaGxmForwardValueShape_Float4x4,
			kVitaGxmForwardSolidFamilyMask | kVitaGxmForwardTranslucentMask },
		{ "gl_NormalMatrix", eVitaGxmForwardStage_Vertex,
			eVitaGxmForwardValueShape_Float3x3,
			kVitaGxmForwardSolidFamilyMask },
		{ "uUvMatrix", eVitaGxmForwardStage_Vertex,
			eVitaGxmForwardValueShape_Float4x4,
			kVitaGxmForwardSolidFamilyMask | kVitaGxmForwardShadowCasterMask },
		{ "uShadowViewProjection", eVitaGxmForwardStage_Vertex,
			eVitaGxmForwardValueShape_Float4x4,
			kVitaGxmForwardShadowReceiverMask },

		/* Solid-family fragment interface. */
		{ "uHasDiffuse", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float,
			kVitaGxmForwardSolidFamilyMask | kVitaGxmForwardTranslucentMask },
		{ "uHasNormal", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float, kVitaGxmForwardSolidFamilyMask },
		{ "uHasSpecular", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float, kVitaGxmForwardSolidFamilyMask },
		{ "uAuxMode", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float, kVitaGxmForwardSolidFamilyMask },
		{ "uAlphaLimit", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float,
			kVitaGxmForwardSolidFamilyMask |
			kVitaGxmForwardTranslucentMask },
		{ "uIlluminationAmount", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float, kVitaGxmForwardSolidFamilyMask },
		{ "uCoverage", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float,
			kVitaGxmForwardSolidFamilyMask |
			kVitaGxmForwardShadowCasterMask |
			kVitaGxmForwardTranslucentMask },
		{ "uEmissionOnly", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float, kVitaGxmForwardSolidFamilyMask },
		{ "uBoxAmbient", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float3, kVitaGxmForwardSolidFamilyMask },
		{ "uLightPositionRadius0", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float4, kVitaGxmForwardSolidFamilyMask },
		{ "uLightPositionRadius1", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float4, kVitaGxmForwardSolidFamilyMask },
		{ "uLightPositionRadius2", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float4, kVitaGxmForwardSolidFamilyMask },
		{ "uLightPositionRadius3", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float4, kVitaGxmForwardSolidFamilyMask },
		{ "uLightColor0", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float4, kVitaGxmForwardSolidFamilyMask },
		{ "uLightColor1", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float4, kVitaGxmForwardSolidFamilyMask },
		{ "uLightColor2", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float4, kVitaGxmForwardSolidFamilyMask },
		{ "uLightColor3", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float4, kVitaGxmForwardSolidFamilyMask },
		{ "uLightDirectionCone0", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float4, kVitaGxmForwardSolidFamilyMask },
		{ "uLightDirectionCone1", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float4, kVitaGxmForwardSolidFamilyMask },
		{ "uLightDirectionCone2", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float4, kVitaGxmForwardSolidFamilyMask },
		{ "uLightDirectionCone3", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float4, kVitaGxmForwardSolidFamilyMask },
		{ "uLightFalloffModes", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float4, kVitaGxmForwardSolidFamilyMask },
		{ "uFogEnabled", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float,
			kVitaGxmForwardSolidFamilyMask | kVitaGxmForwardTranslucentMask },
		{ "uFogStartLength", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float2,
			kVitaGxmForwardSolidFamilyMask | kVitaGxmForwardTranslucentMask },
		{ "uFogColor", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float4,
			kVitaGxmForwardSolidFamilyMask | kVitaGxmForwardTranslucentMask },
		{ "uFogFalloff", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float,
			kVitaGxmForwardSolidFamilyMask | kVitaGxmForwardTranslucentMask },
		{ "uInverseGamma", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float,
			kVitaGxmForwardSolidFamilyMask | kVitaGxmForwardTranslucentMask |
			kVitaGxmForwardSkyBoxMask |
			kVitaGxmForwardSceneCompositeMask |
			kVitaGxmForwardSceneEffectsCompositeMask },
		{ "uSkyBoxColor", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float4, kVitaGxmForwardSkyBoxMask },

		/* Renderer-owned scene-color, bloom and final gamma passes. */
		{ "uSourceTexel", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float2,
			kVitaGxmForwardBloomThresholdMask },
		{ "uTexelStep", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float2,
			kVitaGxmForwardBloomBlurMask },
		{ "uBloomIntensity", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float,
			kVitaGxmForwardSceneCompositeMask |
			kVitaGxmForwardSceneEffectsCompositeMask |
			kVitaGxmForwardImageTrailAccumMask },
		{ "uSceneTexel", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float2,
			kVitaGxmForwardSceneEffectsCompositeMask |
			kVitaGxmForwardImageTrailAccumMask },
		{ "uDistortionTimeBlend", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float2,
			kVitaGxmForwardSceneEffectsCompositeMask |
			kVitaGxmForwardImageTrailAccumMask },
		{ "uDistortionAlpha", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float2,
			kVitaGxmForwardSceneEffectsCompositeMask |
			kVitaGxmForwardImageTrailAccumMask },
		{ "uSourceAlpha", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float,
			kVitaGxmForwardImageTrailAccumMask },
		{ "uRadialBlur", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float2,
			kVitaGxmForwardSceneEffectsCompositeMask },
		{ "uSepiaAmount", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float,
			kVitaGxmForwardSceneEffectsCompositeMask },

		/* Optional forward-family features. */
		{ "uShadowActive", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float,
			kVitaGxmForwardShadowReceiverMask },
		{ "uShadowLightIndex", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float,
			kVitaGxmForwardShadowReceiverMask },
		{ "uHasCubeMap", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float, kVitaGxmForwardCubeMask },
		{ "uHasCubeMapAlpha", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float, kVitaGxmForwardCubeMask },
		{ "uFresnelBiasPower", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float2, kVitaGxmForwardCubeMask },
		{ "uInverseViewRotation", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float4x4, kVitaGxmForwardCubeMask },

		/* Shadow-caster and translucent-only values. */
		{ "uHasAlpha", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float, kVitaGxmForwardShadowCasterMask },
		{ "uAlpha", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float, kVitaGxmForwardTranslucentMask },
		{ "uBlendMode", eVitaGxmForwardStage_Fragment,
			eVitaGxmForwardValueShape_Float, kVitaGxmForwardTranslucentMask }
	};

	static const cVitaGxmForwardSamplerContract
		gvVitaGxmForwardSamplerContracts[] = {
		/*
		 * GXM sampler resource indices are fixed by Cg compilation and cannot be
		 * remapped by SetSamplerToUnit. The native catalog therefore pins every
		 * non-dense shadow/cubemap slot with the matching TEXUNIT semantic.
		 */
		{ "uDiffuseMap", 0, eVitaGxmForwardSamplerDimension_2D,
			kVitaGxmForwardSolidFamilyMask | kVitaGxmForwardTranslucentMask },
		{ "uNormalMap", 1, eVitaGxmForwardSamplerDimension_2D,
			kVitaGxmForwardSolidFamilyMask },
		{ "uSpecularMap", 2, eVitaGxmForwardSamplerDimension_2D,
			kVitaGxmForwardSolidFamilyMask },
		{ "uAuxMap", 3, eVitaGxmForwardSamplerDimension_2D,
			kVitaGxmForwardSolidFamilyMask },
		{ "uShadowMap", kVitaForwardShadowTextureUnit,
			eVitaGxmForwardSamplerDimension_2D,
			kVitaGxmForwardShadowReceiverMask },
		{ "uCubeMap", kVitaForwardCubeMapTextureUnit,
			eVitaGxmForwardSamplerDimension_Cube, kVitaGxmForwardCubeMask },
		{ "uAlphaMap", 0, eVitaGxmForwardSamplerDimension_2D,
			kVitaGxmForwardShadowCasterMask },
		{ "uSkyBoxMap", 0, eVitaGxmForwardSamplerDimension_Cube,
			kVitaGxmForwardSkyBoxMask },
		{ "uSceneMap", 0, eVitaGxmForwardSamplerDimension_2D,
			kVitaGxmForwardBloomThresholdMask |
			kVitaGxmForwardSceneCompositeMask |
			kVitaGxmForwardSceneEffectsCompositeMask |
			kVitaGxmForwardImageTrailAccumMask },
		{ "uBlurMap", 0, eVitaGxmForwardSamplerDimension_2D,
			kVitaGxmForwardBloomBlurMask },
		{ "uBloomMap", 1, eVitaGxmForwardSamplerDimension_2D,
			kVitaGxmForwardSceneCompositeMask |
			kVitaGxmForwardSceneEffectsCompositeMask |
			kVitaGxmForwardImageTrailAccumMask },
		{ "uAmpMap0", 2, eVitaGxmForwardSamplerDimension_2D,
			kVitaGxmForwardSceneEffectsCompositeMask |
			kVitaGxmForwardImageTrailAccumMask },
		{ "uAmpMap1", 3, eVitaGxmForwardSamplerDimension_2D,
			kVitaGxmForwardSceneEffectsCompositeMask |
			kVitaGxmForwardImageTrailAccumMask },
		{ "uZoomMap", 4, eVitaGxmForwardSamplerDimension_2D,
			kVitaGxmForwardSceneEffectsCompositeMask |
			kVitaGxmForwardImageTrailAccumMask },
		{ "uSepiaMap", 5, eVitaGxmForwardSamplerDimension_2D,
			kVitaGxmForwardSceneEffectsCompositeMask },
		{ "uGoboMap", kVitaForwardGoboTextureUnit,
			eVitaGxmForwardSamplerDimension_2D,
			kVitaGxmForwardSolidShadowGoboMask }
	};

	inline bool VitaGxmForwardNameEquals(const char *apLeft,
		const char *apRight)
	{
		return apLeft != NULL && apRight != NULL &&
			strcmp(apLeft, apRight) == 0;
	}

	inline uint32_t VitaGxmForwardProgramMask(eVitaGxmForwardProgram aProgram)
	{
		if(aProgram < eVitaGxmForwardProgram_Solid ||
			aProgram >= eVitaGxmForwardProgram_Count)
			return 0;
		return static_cast<uint32_t>(1) <<
			static_cast<uint32_t>(aProgram);
	}

	inline const cVitaGxmForwardProgramContract *
	VitaGxmGetForwardProgramContract(eVitaGxmForwardProgram aProgram)
	{
		if(VitaGxmForwardProgramMask(aProgram) == 0) return NULL;
		return &gvVitaGxmForwardProgramContracts[
			static_cast<uint32_t>(aProgram)];
	}

	inline const cVitaGxmForwardProgramContract *
	VitaGxmFindForwardProgramContract(const char *apName)
	{
		for(uint32_t i = 0; i < eVitaGxmForwardProgram_Count; ++i)
		{
			if(VitaGxmForwardNameEquals(
				gvVitaGxmForwardProgramContracts[i].mpName, apName))
				return &gvVitaGxmForwardProgramContracts[i];
		}
		return NULL;
	}

	inline bool VitaGxmForwardShapeLayout(eVitaGxmForwardValueShape aShape,
		uint32_t& alComponentCount, uint32_t& alArraySize)
	{
		switch(aShape)
		{
		case eVitaGxmForwardValueShape_Float:
			alComponentCount = 1;
			alArraySize = 1;
			return true;
		case eVitaGxmForwardValueShape_Float2:
			alComponentCount = 2;
			alArraySize = 1;
			return true;
		case eVitaGxmForwardValueShape_Float3:
			alComponentCount = 3;
			alArraySize = 1;
			return true;
		case eVitaGxmForwardValueShape_Float4:
			alComponentCount = 4;
			alArraySize = 1;
			return true;
		case eVitaGxmForwardValueShape_Float3x3:
			alComponentCount = 3;
			alArraySize = 3;
			return true;
		case eVitaGxmForwardValueShape_Float4x4:
			alComponentCount = 4;
			alArraySize = 4;
			return true;
		default:
			return false;
		}
	}

	inline bool VitaGxmForwardProgramIncludes(uint32_t alProgramMask,
		eVitaGxmForwardProgram aProgram)
	{
		return (alProgramMask & VitaGxmForwardProgramMask(aProgram)) != 0;
	}

	inline uint32_t VitaGxmGetForwardAttributeCount(
		eVitaGxmForwardProgram aProgram)
	{
		uint32_t count = 0;
		for(uint32_t i = 0; i < sizeof(gvVitaGxmForwardAttributeContracts) /
			sizeof(gvVitaGxmForwardAttributeContracts[0]); ++i)
		{
			if(VitaGxmForwardProgramIncludes(
				gvVitaGxmForwardAttributeContracts[i].mlProgramMask, aProgram))
				++count;
		}
		return count;
	}

	inline uint32_t VitaGxmGetForwardUniformCount(
		eVitaGxmForwardProgram aProgram, eVitaGxmForwardStage aStage)
	{
		uint32_t count = 0;
		for(uint32_t i = 0; i < sizeof(gvVitaGxmForwardUniformContracts) /
			sizeof(gvVitaGxmForwardUniformContracts[0]); ++i)
		{
			const cVitaGxmForwardUniformContract& uniform =
				gvVitaGxmForwardUniformContracts[i];
			if(uniform.mStage == aStage && VitaGxmForwardProgramIncludes(
				uniform.mlProgramMask, aProgram))
				++count;
		}
		return count;
	}

	inline uint32_t VitaGxmGetForwardSamplerCount(
		eVitaGxmForwardProgram aProgram)
	{
		uint32_t count = 0;
		for(uint32_t i = 0; i < sizeof(gvVitaGxmForwardSamplerContracts) /
			sizeof(gvVitaGxmForwardSamplerContracts[0]); ++i)
		{
			if(VitaGxmForwardProgramIncludes(
				gvVitaGxmForwardSamplerContracts[i].mlProgramMask, aProgram))
				++count;
		}
		return count;
	}

	inline uint32_t VitaGxmGetForwardReflectedParameterCount(
		eVitaGxmForwardProgram aProgram, eVitaGxmForwardStage aStage)
	{
		if(aStage == eVitaGxmForwardStage_Vertex)
			return VitaGxmGetForwardAttributeCount(aProgram) +
				VitaGxmGetForwardUniformCount(aProgram, aStage);
		if(aStage == eVitaGxmForwardStage_Fragment)
			return VitaGxmGetForwardUniformCount(aProgram, aStage) +
				VitaGxmGetForwardSamplerCount(aProgram);
		return 0;
	}

	inline const cVitaGxmForwardAttributeContract *
	VitaGxmGetForwardAttribute(eVitaGxmForwardProgram aProgram,
		uint32_t alSelectedIndex)
	{
		for(uint32_t i = 0; i < sizeof(gvVitaGxmForwardAttributeContracts) /
			sizeof(gvVitaGxmForwardAttributeContracts[0]); ++i)
		{
			const cVitaGxmForwardAttributeContract& attribute =
				gvVitaGxmForwardAttributeContracts[i];
			if(!VitaGxmForwardProgramIncludes(attribute.mlProgramMask, aProgram))
				continue;
			if(alSelectedIndex == 0) return &attribute;
			--alSelectedIndex;
		}
		return NULL;
	}

	inline const cVitaGxmForwardUniformContract *
	VitaGxmGetForwardUniform(eVitaGxmForwardProgram aProgram,
		eVitaGxmForwardStage aStage, uint32_t alSelectedIndex)
	{
		for(uint32_t i = 0; i < sizeof(gvVitaGxmForwardUniformContracts) /
			sizeof(gvVitaGxmForwardUniformContracts[0]); ++i)
		{
			const cVitaGxmForwardUniformContract& uniform =
				gvVitaGxmForwardUniformContracts[i];
			if(uniform.mStage != aStage ||
				!VitaGxmForwardProgramIncludes(uniform.mlProgramMask, aProgram))
				continue;
			if(alSelectedIndex == 0) return &uniform;
			--alSelectedIndex;
		}
		return NULL;
	}

	inline const cVitaGxmForwardSamplerContract *
	VitaGxmGetForwardSampler(eVitaGxmForwardProgram aProgram,
		uint32_t alSelectedIndex)
	{
		for(uint32_t i = 0; i < sizeof(gvVitaGxmForwardSamplerContracts) /
			sizeof(gvVitaGxmForwardSamplerContracts[0]); ++i)
		{
			const cVitaGxmForwardSamplerContract& sampler =
				gvVitaGxmForwardSamplerContracts[i];
			if(!VitaGxmForwardProgramIncludes(sampler.mlProgramMask, aProgram))
				continue;
			if(alSelectedIndex == 0) return &sampler;
			--alSelectedIndex;
		}
		return NULL;
	}

	inline bool VitaGxmFindForwardAttribute(eVitaGxmForwardProgram aProgram,
		const char *apName, const cVitaGxmForwardAttributeContract *&apAttribute)
	{
		apAttribute = NULL;
		const uint32_t count = VitaGxmGetForwardAttributeCount(aProgram);
		for(uint32_t i = 0; i < count; ++i)
		{
			const cVitaGxmForwardAttributeContract *pAttribute =
				VitaGxmGetForwardAttribute(aProgram, i);
			if(VitaGxmForwardNameEquals(pAttribute->mpName, apName))
			{
				apAttribute = pAttribute;
				return true;
			}
		}
		return false;
	}

	inline bool VitaGxmFindForwardUniform(eVitaGxmForwardProgram aProgram,
		eVitaGxmForwardStage aStage, const char *apName,
		const cVitaGxmForwardUniformContract *&apUniform)
	{
		apUniform = NULL;
		const uint32_t count = VitaGxmGetForwardUniformCount(aProgram, aStage);
		for(uint32_t i = 0; i < count; ++i)
		{
			const cVitaGxmForwardUniformContract *pUniform =
				VitaGxmGetForwardUniform(aProgram, aStage, i);
			if(VitaGxmForwardNameEquals(pUniform->mpName, apName))
			{
				apUniform = pUniform;
				return true;
			}
		}
		return false;
	}

	inline bool VitaGxmFindForwardSampler(eVitaGxmForwardProgram aProgram,
		const char *apName, const cVitaGxmForwardSamplerContract *&apSampler)
	{
		apSampler = NULL;
		const uint32_t count = VitaGxmGetForwardSamplerCount(aProgram);
		for(uint32_t i = 0; i < count; ++i)
		{
			const cVitaGxmForwardSamplerContract *pSampler =
				VitaGxmGetForwardSampler(aProgram, i);
			if(VitaGxmForwardNameEquals(pSampler->mpName, apName))
			{
				apSampler = pSampler;
				return true;
			}
		}
		return false;
	}

	inline bool VitaGxmForwardAttributeReflectionComponentsCompatible(
		const cVitaGxmForwardAttributeContract& aAttribute,
		uint32_t alReflectedComponentCount)
	{
		return alReflectedComponentCount == aAttribute.mlStreamComponentCount ||
			(aAttribute.mlStreamComponentCount == 3 &&
				alReflectedComponentCount == 4);
	}

	inline void VitaGxmSetForwardValidationError(
		cVitaGxmForwardInterfaceValidation& aValidation,
		eVitaGxmForwardInterfaceError aError, const char *apParameterName,
		eVitaGxmForwardStage aStage)
	{
		aValidation.mError = aError;
		aValidation.mpParameterName = apParameterName;
		aValidation.mStage = aStage;
	}

	inline const cVitaGxmForwardReflectedParameter *
	VitaGxmFindForwardReflectedParameter(
		const cVitaGxmForwardReflectedParameter *apParameters,
		uint32_t alParameterCount, const char *apName,
		eVitaGxmForwardStage aStage, uint32_t& alMatchCount)
	{
		const cVitaGxmForwardReflectedParameter *pMatch = NULL;
		alMatchCount = 0;
		for(uint32_t i = 0; i < alParameterCount; ++i)
		{
			if(apParameters[i].mStage == aStage &&
				VitaGxmForwardNameEquals(apParameters[i].mpName, apName))
			{
				pMatch = &apParameters[i];
				++alMatchCount;
			}
		}
		return pMatch;
	}

	inline bool VitaGxmValidateForwardProgramContract(
		eVitaGxmForwardProgram aProgram)
	{
		const cVitaGxmForwardProgramContract *pProgram =
			VitaGxmGetForwardProgramContract(aProgram);
		if(pProgram == NULL || pProgram->mpName == NULL ||
			pProgram->mpName[0] == 0)
			return false;

		const uint32_t attributeCount =
			VitaGxmGetForwardAttributeCount(aProgram);
		const uint32_t samplerCount = VitaGxmGetForwardSamplerCount(aProgram);
		if(attributeCount == 0 ||
			attributeCount > kVitaGxmForwardMaximumVertexAttributes ||
			samplerCount > kVitaGxmForwardMaximumTextureUnits)
			return false;

		for(uint32_t i = 0; i < attributeCount; ++i)
		{
			const cVitaGxmForwardAttributeContract *pLeft =
				VitaGxmGetForwardAttribute(aProgram, i);
			if(pLeft == NULL || pLeft->mpName == NULL || pLeft->mpName[0] == 0 ||
				pLeft->mlStreamComponentCount == 0 ||
				pLeft->mlStreamComponentCount > 4 ||
				pLeft->mSemantic == eVitaGxmForwardVertexSemantic_None)
				return false;
			for(uint32_t j = i + 1; j < attributeCount; ++j)
			{
				const cVitaGxmForwardAttributeContract *pRight =
					VitaGxmGetForwardAttribute(aProgram, j);
				if(VitaGxmForwardNameEquals(pLeft->mpName, pRight->mpName) ||
					(pLeft->mSemantic == pRight->mSemantic &&
						pLeft->mlSemanticIndex == pRight->mlSemanticIndex))
					return false;
			}
		}

		for(uint32_t stage = eVitaGxmForwardStage_Vertex;
			stage <= eVitaGxmForwardStage_Fragment; ++stage)
		{
			const eVitaGxmForwardStage shaderStage =
				static_cast<eVitaGxmForwardStage>(stage);
			const uint32_t uniformCount =
				VitaGxmGetForwardUniformCount(aProgram, shaderStage);
			for(uint32_t i = 0; i < uniformCount; ++i)
			{
				const cVitaGxmForwardUniformContract *pLeft =
					VitaGxmGetForwardUniform(aProgram, shaderStage, i);
				uint32_t components = 0;
				uint32_t arraySize = 0;
				if(pLeft == NULL || pLeft->mpName == NULL ||
					pLeft->mpName[0] == 0 ||
					!VitaGxmForwardShapeLayout(pLeft->mShape, components,
						arraySize))
					return false;
				for(uint32_t j = i + 1; j < uniformCount; ++j)
				{
					const cVitaGxmForwardUniformContract *pRight =
						VitaGxmGetForwardUniform(aProgram, shaderStage, j);
					if(VitaGxmForwardNameEquals(pLeft->mpName, pRight->mpName))
						return false;
				}
			}
		}

		for(uint32_t i = 0; i < samplerCount; ++i)
		{
			const cVitaGxmForwardSamplerContract *pLeft =
				VitaGxmGetForwardSampler(aProgram, i);
			if(pLeft == NULL || pLeft->mpName == NULL || pLeft->mpName[0] == 0 ||
				pLeft->mlTextureUnit >= kVitaGxmForwardMaximumTextureUnits)
				return false;
			for(uint32_t j = i + 1; j < samplerCount; ++j)
			{
				const cVitaGxmForwardSamplerContract *pRight =
					VitaGxmGetForwardSampler(aProgram, j);
				if(VitaGxmForwardNameEquals(pLeft->mpName, pRight->mpName) ||
					pLeft->mlTextureUnit == pRight->mlTextureUnit)
					return false;
			}
			const cVitaGxmForwardUniformContract *pUniform = NULL;
			if(VitaGxmFindForwardUniform(aProgram,
				eVitaGxmForwardStage_Fragment, pLeft->mpName, pUniform))
				return false;
		}
		return true;
	}

	inline bool VitaGxmValidateForwardProgramInterface(
		eVitaGxmForwardProgram aProgram,
		const cVitaGxmForwardReflectedParameter *apParameters,
		uint32_t alParameterCount,
		cVitaGxmForwardInterfaceValidation& aValidation)
	{
		aValidation = cVitaGxmForwardInterfaceValidation();
		if(VitaGxmGetForwardProgramContract(aProgram) == NULL ||
			(apParameters == NULL && alParameterCount != 0))
		{
			VitaGxmSetForwardValidationError(aValidation,
				eVitaGxmForwardInterfaceError_InvalidArgument, NULL,
				eVitaGxmForwardStage_Vertex);
			return false;
		}
		if(!VitaGxmValidateForwardProgramContract(aProgram))
		{
			VitaGxmSetForwardValidationError(aValidation,
				eVitaGxmForwardInterfaceError_InvalidContract, NULL,
				eVitaGxmForwardStage_Vertex);
			return false;
		}

		const uint32_t attributeCount =
			VitaGxmGetForwardAttributeCount(aProgram);
		for(uint32_t i = 0; i < attributeCount; ++i)
		{
			const cVitaGxmForwardAttributeContract *pExpected =
				VitaGxmGetForwardAttribute(aProgram, i);
			uint32_t matches = 0;
			const cVitaGxmForwardReflectedParameter *pActual =
				VitaGxmFindForwardReflectedParameter(apParameters,
					alParameterCount, pExpected->mpName,
					eVitaGxmForwardStage_Vertex, matches);
			if(matches == 0)
			{
				VitaGxmSetForwardValidationError(aValidation,
					eVitaGxmForwardInterfaceError_MissingParameter,
					pExpected->mpName, eVitaGxmForwardStage_Vertex);
				return false;
			}
			if(matches != 1)
			{
				VitaGxmSetForwardValidationError(aValidation,
					eVitaGxmForwardInterfaceError_DuplicateParameter,
					pExpected->mpName, eVitaGxmForwardStage_Vertex);
				return false;
			}
			if(pActual->mCategory !=
				eVitaGxmForwardParameterCategory_Attribute)
			{
				VitaGxmSetForwardValidationError(aValidation,
					eVitaGxmForwardInterfaceError_CategoryMismatch,
					pExpected->mpName, eVitaGxmForwardStage_Vertex);
				return false;
			}
			if(pActual->mScalarType != eVitaGxmForwardScalarType_F32)
			{
				VitaGxmSetForwardValidationError(aValidation,
					eVitaGxmForwardInterfaceError_TypeMismatch,
					pExpected->mpName, eVitaGxmForwardStage_Vertex);
				return false;
			}
			if(pActual->mlArraySize != 1 ||
				!VitaGxmForwardAttributeReflectionComponentsCompatible(
					*pExpected, pActual->mlComponentCount))
			{
				VitaGxmSetForwardValidationError(aValidation,
					eVitaGxmForwardInterfaceError_ShapeMismatch,
					pExpected->mpName, eVitaGxmForwardStage_Vertex);
				return false;
			}
			/*
			 * GLSL-derived captures report SEMANTIC_NONE.  Direct Cg shaders may
			 * expose the stronger semantic; accept NONE for capture compatibility,
			 * but reject a conflicting declared semantic.
			 */
			if(pActual->mSemantic != eVitaGxmForwardVertexSemantic_None &&
				(pActual->mSemantic != pExpected->mSemantic ||
					pActual->mlSemanticIndex != pExpected->mlSemanticIndex))
			{
				VitaGxmSetForwardValidationError(aValidation,
					eVitaGxmForwardInterfaceError_SemanticMismatch,
					pExpected->mpName, eVitaGxmForwardStage_Vertex);
				return false;
			}
		}

		for(uint32_t stage = eVitaGxmForwardStage_Vertex;
			stage <= eVitaGxmForwardStage_Fragment; ++stage)
		{
			const eVitaGxmForwardStage shaderStage =
				static_cast<eVitaGxmForwardStage>(stage);
			const uint32_t uniformCount =
				VitaGxmGetForwardUniformCount(aProgram, shaderStage);
			for(uint32_t i = 0; i < uniformCount; ++i)
			{
				const cVitaGxmForwardUniformContract *pExpected =
					VitaGxmGetForwardUniform(aProgram, shaderStage, i);
				uint32_t matches = 0;
				const cVitaGxmForwardReflectedParameter *pActual =
					VitaGxmFindForwardReflectedParameter(apParameters,
						alParameterCount, pExpected->mpName, shaderStage,
						matches);
				if(matches == 0)
				{
					VitaGxmSetForwardValidationError(aValidation,
						eVitaGxmForwardInterfaceError_MissingParameter,
						pExpected->mpName, shaderStage);
					return false;
				}
				if(matches != 1)
				{
					VitaGxmSetForwardValidationError(aValidation,
						eVitaGxmForwardInterfaceError_DuplicateParameter,
						pExpected->mpName, shaderStage);
					return false;
				}
				if(pActual->mCategory !=
					eVitaGxmForwardParameterCategory_Uniform)
				{
					VitaGxmSetForwardValidationError(aValidation,
						eVitaGxmForwardInterfaceError_CategoryMismatch,
						pExpected->mpName, shaderStage);
					return false;
				}
				if(pActual->mScalarType != eVitaGxmForwardScalarType_F32)
				{
					VitaGxmSetForwardValidationError(aValidation,
						eVitaGxmForwardInterfaceError_TypeMismatch,
						pExpected->mpName, shaderStage);
					return false;
				}
				uint32_t components = 0;
				uint32_t arraySize = 0;
				if(!VitaGxmForwardShapeLayout(pExpected->mShape, components,
					arraySize) || pActual->mlComponentCount != components ||
					pActual->mlArraySize != arraySize)
				{
					VitaGxmSetForwardValidationError(aValidation,
						eVitaGxmForwardInterfaceError_ShapeMismatch,
						pExpected->mpName, shaderStage);
					return false;
				}
			}
		}

		const uint32_t samplerCount = VitaGxmGetForwardSamplerCount(aProgram);
		for(uint32_t i = 0; i < samplerCount; ++i)
		{
			const cVitaGxmForwardSamplerContract *pExpected =
				VitaGxmGetForwardSampler(aProgram, i);
			uint32_t matches = 0;
			const cVitaGxmForwardReflectedParameter *pActual =
				VitaGxmFindForwardReflectedParameter(apParameters,
					alParameterCount, pExpected->mpName,
					eVitaGxmForwardStage_Fragment, matches);
			if(matches == 0)
			{
				VitaGxmSetForwardValidationError(aValidation,
					eVitaGxmForwardInterfaceError_MissingParameter,
					pExpected->mpName, eVitaGxmForwardStage_Fragment);
				return false;
			}
			if(matches != 1)
			{
				VitaGxmSetForwardValidationError(aValidation,
					eVitaGxmForwardInterfaceError_DuplicateParameter,
					pExpected->mpName, eVitaGxmForwardStage_Fragment);
				return false;
			}
			if(pActual->mCategory !=
				eVitaGxmForwardParameterCategory_Sampler)
			{
				VitaGxmSetForwardValidationError(aValidation,
					eVitaGxmForwardInterfaceError_CategoryMismatch,
					pExpected->mpName, eVitaGxmForwardStage_Fragment);
				return false;
			}
			if(pActual->mScalarType != eVitaGxmForwardScalarType_F32)
			{
				VitaGxmSetForwardValidationError(aValidation,
					eVitaGxmForwardInterfaceError_TypeMismatch,
					pExpected->mpName, eVitaGxmForwardStage_Fragment);
				return false;
			}
			if(pActual->mlComponentCount != 4 || pActual->mlArraySize != 1)
			{
				VitaGxmSetForwardValidationError(aValidation,
					eVitaGxmForwardInterfaceError_ShapeMismatch,
					pExpected->mpName, eVitaGxmForwardStage_Fragment);
				return false;
			}
			if(pActual->mlResourceIndex != pExpected->mlTextureUnit)
			{
				VitaGxmSetForwardValidationError(aValidation,
					eVitaGxmForwardInterfaceError_SamplerUnitMismatch,
					pExpected->mpName, eVitaGxmForwardStage_Fragment);
				return false;
			}
			const bool expectedCube = pExpected->mDimension ==
				eVitaGxmForwardSamplerDimension_Cube;
			if(pActual->mbSamplerCube != expectedCube)
			{
				VitaGxmSetForwardValidationError(aValidation,
					eVitaGxmForwardInterfaceError_SamplerDimensionMismatch,
					pExpected->mpName, eVitaGxmForwardStage_Fragment);
				return false;
			}
		}
		return true;
	}
}

#endif // HPL_VITA_GXM_FORWARD_PROGRAM_POLICY_H
