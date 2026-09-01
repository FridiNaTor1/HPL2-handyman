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

#include "impl/GpuProgramVitaGxm.h"

#if defined(HPL2_VITA)

#include "impl/GpuShaderVitaGxm.h"
#include "impl/VitaGxmContext.h"
#include "impl/VitaGxmForwardMeshPolicy.h"

#include "system/LowLevelSystem.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

namespace hpl
{
	namespace
	{
		static const uint32_t kMaximumReflectedParameters = 128;
		static const size_t kMaximumFragmentVariants = 64;
		static const int kMaximumRequestedVariableId = 1024;

		uint64_t NextNativeProgramGeneration()
		{
			static uint64_t nextGeneration = 1;
			const uint64_t generation = nextGeneration++;
			// Zero is reserved for an invalid cache identity. A 64-bit wrap would
			// require more successful links than the process can practically make.
			if(nextGeneration == 0) nextGeneration = 1;
			return generation;
		}

		bool IsOutputFormatValid(SceGxmOutputRegisterFormat aFormat)
		{
			switch(aFormat)
			{
			case SCE_GXM_OUTPUT_REGISTER_FORMAT_DECLARED:
			case SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4:
			case SCE_GXM_OUTPUT_REGISTER_FORMAT_CHAR4:
			case SCE_GXM_OUTPUT_REGISTER_FORMAT_USHORT2:
			case SCE_GXM_OUTPUT_REGISTER_FORMAT_SHORT2:
			case SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4:
			case SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF2:
			case SCE_GXM_OUTPUT_REGISTER_FORMAT_FLOAT2:
			case SCE_GXM_OUTPUT_REGISTER_FORMAT_FLOAT:
				return true;
			default:
				return false;
			}
		}

		bool IsMultisampleModeValid(SceGxmMultisampleMode aMode)
		{
			return aMode == SCE_GXM_MULTISAMPLE_NONE ||
				aMode == SCE_GXM_MULTISAMPLE_2X ||
				aMode == SCE_GXM_MULTISAMPLE_4X;
		}

		bool IsBlendFunctionValid(SceGxmBlendFunc aFunction)
		{
			switch(aFunction)
			{
			case SCE_GXM_BLEND_FUNC_NONE:
			case SCE_GXM_BLEND_FUNC_ADD:
			case SCE_GXM_BLEND_FUNC_SUBTRACT:
			case SCE_GXM_BLEND_FUNC_REVERSE_SUBTRACT:
			case SCE_GXM_BLEND_FUNC_MIN:
			case SCE_GXM_BLEND_FUNC_MAX:
				return true;
			default:
				return false;
			}
		}

		bool IsBlendFactorValid(SceGxmBlendFactor aFactor)
		{
			switch(aFactor)
			{
			case SCE_GXM_BLEND_FACTOR_ZERO:
			case SCE_GXM_BLEND_FACTOR_ONE:
			case SCE_GXM_BLEND_FACTOR_SRC_COLOR:
			case SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_COLOR:
			case SCE_GXM_BLEND_FACTOR_SRC_ALPHA:
			case SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA:
			case SCE_GXM_BLEND_FACTOR_DST_COLOR:
			case SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_COLOR:
			case SCE_GXM_BLEND_FACTOR_DST_ALPHA:
			case SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA:
			case SCE_GXM_BLEND_FACTOR_SRC_ALPHA_SATURATE:
			case SCE_GXM_BLEND_FACTOR_DST_ALPHA_SATURATE:
				return true;
			default:
				return false;
			}
		}

		eVitaGxmForwardParameterCategory ToForwardCategory(
			SceGxmParameterCategory aCategory)
		{
			switch(aCategory)
			{
			case SCE_GXM_PARAMETER_CATEGORY_ATTRIBUTE:
				return eVitaGxmForwardParameterCategory_Attribute;
			case SCE_GXM_PARAMETER_CATEGORY_UNIFORM:
				return eVitaGxmForwardParameterCategory_Uniform;
			case SCE_GXM_PARAMETER_CATEGORY_SAMPLER:
				return eVitaGxmForwardParameterCategory_Sampler;
			default:
				return static_cast<eVitaGxmForwardParameterCategory>(-1);
			}
		}

		eVitaGxmForwardVertexSemantic ToForwardSemantic(
			SceGxmParameterSemantic aSemantic)
		{
			switch(aSemantic)
			{
			case SCE_GXM_PARAMETER_SEMANTIC_NONE:
				return eVitaGxmForwardVertexSemantic_None;
			case SCE_GXM_PARAMETER_SEMANTIC_POSITION:
				return eVitaGxmForwardVertexSemantic_Position;
			case SCE_GXM_PARAMETER_SEMANTIC_NORMAL:
				return eVitaGxmForwardVertexSemantic_Normal;
			case SCE_GXM_PARAMETER_SEMANTIC_COLOR:
				return eVitaGxmForwardVertexSemantic_Color;
			case SCE_GXM_PARAMETER_SEMANTIC_TEXCOORD:
				return eVitaGxmForwardVertexSemantic_TexCoord;
			case SCE_GXM_PARAMETER_SEMANTIC_TANGENT:
				return eVitaGxmForwardVertexSemantic_Tangent;
			default:
				return static_cast<eVitaGxmForwardVertexSemantic>(-1);
			}
		}

		uint32_t ForwardAttributeOffset(
			eVitaGxmForwardVertexSemantic aSemantic)
		{
			switch(aSemantic)
			{
			case eVitaGxmForwardVertexSemantic_Position:
				return kVitaGxmForwardPositionOffset;
			case eVitaGxmForwardVertexSemantic_Normal:
				return kVitaGxmForwardNormalOffset;
			case eVitaGxmForwardVertexSemantic_Color:
				return kVitaGxmForwardColorOffset;
			case eVitaGxmForwardVertexSemantic_TexCoord:
				return kVitaGxmForwardTexCoordOffset;
			case eVitaGxmForwardVertexSemantic_Tangent:
				return kVitaGxmForwardTangentOffset;
			default:
				return UINT32_MAX;
			}
		}

		bool AppendReflection(const SceGxmProgram *apProgram,
			eVitaGxmForwardStage aStage,
			std::vector<cVitaGxmForwardReflectedParameter>& avReflection)
		{
			if(apProgram == NULL) return false;
			const uint32_t count = sceGxmProgramGetParameterCount(apProgram);
			if(count > kMaximumReflectedParameters ||
				avReflection.size() >
					kMaximumReflectedParameters - static_cast<size_t>(count))
				return false;

			for(uint32_t i = 0; i < count; ++i)
			{
				const SceGxmProgramParameter *pParameter =
					sceGxmProgramGetParameter(apProgram, i);
				if(pParameter == NULL ||
					sceGxmProgramParameterGetName(pParameter) == NULL)
					return false;

				cVitaGxmForwardReflectedParameter reflected;
				reflected.mpName = sceGxmProgramParameterGetName(pParameter);
				reflected.mStage = aStage;
				reflected.mCategory = ToForwardCategory(
					sceGxmProgramParameterGetCategory(pParameter));
				reflected.mScalarType =
					sceGxmProgramParameterGetType(pParameter) ==
						SCE_GXM_PARAMETER_TYPE_F32
					? eVitaGxmForwardScalarType_F32
					: static_cast<eVitaGxmForwardScalarType>(-1);
				reflected.mlComponentCount =
					sceGxmProgramParameterGetComponentCount(pParameter);
				reflected.mlArraySize =
					sceGxmProgramParameterGetArraySize(pParameter);
				reflected.mlResourceIndex =
					sceGxmProgramParameterGetResourceIndex(pParameter);
				reflected.mSemantic = ToForwardSemantic(
					sceGxmProgramParameterGetSemantic(pParameter));
				reflected.mlSemanticIndex =
					sceGxmProgramParameterGetSemanticIndex(pParameter);
				reflected.mbSamplerCube =
					sceGxmProgramParameterGetCategory(pParameter) ==
						SCE_GXM_PARAMETER_CATEGORY_SAMPLER &&
					sceGxmProgramParameterIsSamplerCube(pParameter) != 0;
				avReflection.push_back(reflected);
			}
			return true;
		}

		bool SameFragmentKey(const cVitaGxmFragmentProgramKey& aLeft,
			const cVitaGxmFragmentProgramKey& aRight)
		{
			return aLeft == aRight;
		}
	}

	cGpuProgramVitaGxm *cGpuProgramVitaGxm::mpCurrentProgram = NULL;

	cVitaGxmFragmentProgramState::cVitaGxmFragmentProgramState()
		: mOutputFormat(SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4),
		  mMultisampleMode(SCE_GXM_MULTISAMPLE_NONE),
		  mlColorMask(SCE_GXM_COLOR_MASK_ALL), mbBlendEnabled(false),
		  mColorFunction(SCE_GXM_BLEND_FUNC_ADD),
		  mColorSourceFactor(SCE_GXM_BLEND_FACTOR_ONE),
		  mColorDestinationFactor(SCE_GXM_BLEND_FACTOR_ZERO),
		  mAlphaFunction(SCE_GXM_BLEND_FUNC_ADD),
		  mAlphaSourceFactor(SCE_GXM_BLEND_FACTOR_ONE),
		  mAlphaDestinationFactor(SCE_GXM_BLEND_FACTOR_ZERO)
	{
	}

	cGpuProgramVitaGxm::cUniformSlot::cUniformSlot()
		: mStage(eVitaGxmForwardStage_Vertex),
		  mShape(eVitaGxmForwardValueShape_Float)
	{
	}

	cGpuProgramVitaGxm::cParameterSlot::cParameterSlot()
		: mlUniformIndex(-1)
	{
	}

	cGpuProgramVitaGxm::cParameterSlot::cParameterSlot(
		const tString& asName, int alUniformIndex)
		: msName(asName), mlUniformIndex(alUniformIndex)
	{
	}

	cGpuProgramVitaGxm::cGpuProgramVitaGxm(const tString& asName,
		cVitaGxmContext& aContext)
		: iGpuProgram(asName, eGpuProgramFormat_CG),
		  mpContextOwner(&aContext), mpPatcher(NULL), mpVertexRaw(NULL),
		  mpFragmentRaw(NULL), mVertexProgramId(NULL),
		  mFragmentProgramId(NULL), mbVertexRegistered(false),
		  mbFragmentRegistered(false), mpVertexProgram(NULL), mbLinked(false),
		  mlNativeGeneration(NextNativeProgramGeneration()),
		  mForwardProgram(eVitaGxmForwardProgram_Count),
		  mlBuiltInModelViewProjectionUniform(-1),
		  mlBuiltInModelViewUniform(-1), mlBuiltInNormalMatrixUniform(-1)
	{
	}

	cGpuProgramVitaGxm::~cGpuProgramVitaGxm()
	{
		if(!DestroyNativeObjects())
			Warning("Vita GXM program '%s' retained patcher objects after a "
				"teardown failure.\n", msName.c_str());
	}

	void cGpuProgramVitaGxm::ResetLinkState()
	{
		if(mpCurrentProgram == this) mpCurrentProgram = NULL;
		mpPatcher = NULL;
		mpVertexRaw = NULL;
		mpFragmentRaw = NULL;
		mVertexProgramId = NULL;
		mFragmentProgramId = NULL;
		mbVertexRegistered = false;
		mbFragmentRegistered = false;
		mpVertexProgram = NULL;
		mbLinked = false;
		mForwardProgram = eVitaGxmForwardProgram_Count;
		mlBuiltInModelViewProjectionUniform = -1;
		mlBuiltInModelViewUniform = -1;
		mlBuiltInNormalMatrixUniform = -1;
		mvUniforms.clear();
		mvParameters.clear();
		mvSamplerBindings.clear();
		mvFragmentVariants.clear();
		mvVertexDefaultUniformBuffer.clear();
		mvFragmentDefaultUniformBuffer.clear();
	}

	bool cGpuProgramVitaGxm::DestroyNativeObjects()
	{
		// Even a partially failed teardown can release a cached fragment variant.
		// Advance before touching native ownership so no later draw can reuse it.
		mlNativeGeneration = NextNativeProgramGeneration();
		if(mpCurrentProgram == this) mpCurrentProgram = NULL;
		if(mpPatcher == NULL)
		{
			ResetLinkState();
			return true;
		}

		/* If the owner already destroyed its patcher, all patcher allocations are
		 * gone as a unit and no GXM API may be called with the retained address. */
		if(mpContextOwner == NULL ||
			mpContextOwner->GetShaderPatcher() != mpPatcher)
		{
			ResetLinkState();
			return true;
		}

		mpContextOwner->WaitIdle();
		bool succeeded = true;
		for(size_t i = 0; i < mvFragmentVariants.size(); ++i)
		{
			if(mvFragmentVariants[i].mpProgram == NULL) continue;
			const int result = sceGxmShaderPatcherReleaseFragmentProgram(
				mpPatcher, mvFragmentVariants[i].mpProgram);
			if(result < 0)
			{
				Warning("Vita GXM program '%s' could not release fragment "
					"variant (0x%08X).\n", msName.c_str(),
					static_cast<unsigned int>(result));
				succeeded = false;
			}
			else
			{
				mvFragmentVariants[i].mpProgram = NULL;
			}
		}

		if(mpVertexProgram != NULL)
		{
			const int result = sceGxmShaderPatcherReleaseVertexProgram(
				mpPatcher, mpVertexProgram);
			if(result < 0)
			{
				Warning("Vita GXM program '%s' could not release its vertex "
					"program (0x%08X).\n", msName.c_str(),
					static_cast<unsigned int>(result));
				succeeded = false;
			}
			else
			{
				mpVertexProgram = NULL;
			}
		}

		bool allFragmentProgramsReleased = true;
		for(size_t i = 0; i < mvFragmentVariants.size(); ++i)
			if(mvFragmentVariants[i].mpProgram != NULL)
				allFragmentProgramsReleased = false;

		if(mbFragmentRegistered && allFragmentProgramsReleased)
		{
			const int result = sceGxmShaderPatcherUnregisterProgram(
				mpPatcher, mFragmentProgramId);
			if(result < 0)
			{
				Warning("Vita GXM program '%s' could not unregister its "
					"fragment GXP (0x%08X).\n", msName.c_str(),
					static_cast<unsigned int>(result));
				succeeded = false;
			}
			else
			{
				mbFragmentRegistered = false;
				mFragmentProgramId = NULL;
			}
		}

		if(mbVertexRegistered && mpVertexProgram == NULL &&
			!mbFragmentRegistered)
		{
			const int result = sceGxmShaderPatcherUnregisterProgram(
				mpPatcher, mVertexProgramId);
			if(result < 0)
			{
				Warning("Vita GXM program '%s' could not unregister its "
					"vertex GXP (0x%08X).\n", msName.c_str(),
					static_cast<unsigned int>(result));
				succeeded = false;
			}
			else
			{
				mbVertexRegistered = false;
				mVertexProgramId = NULL;
			}
		}

		const bool released = succeeded && mpVertexProgram == NULL &&
			allFragmentProgramsReleased && !mbVertexRegistered &&
			!mbFragmentRegistered;
		if(released) ResetLinkState();
		return released;
	}

	bool cGpuProgramVitaGxm::ReflectAndValidate()
	{
		const uint32_t vertexExpected =
			VitaGxmGetForwardReflectedParameterCount(mForwardProgram,
				eVitaGxmForwardStage_Vertex);
		const uint32_t fragmentExpected =
			VitaGxmGetForwardReflectedParameterCount(mForwardProgram,
				eVitaGxmForwardStage_Fragment);
		if(sceGxmProgramGetParameterCount(mpVertexRaw) != vertexExpected ||
			sceGxmProgramGetParameterCount(mpFragmentRaw) != fragmentExpected)
		{
			Warning("Vita GXM program '%s' rejected an unexpected reflected "
				"parameter count.\n", msName.c_str());
			return false;
		}

		std::vector<cVitaGxmForwardReflectedParameter> reflection;
		reflection.reserve(vertexExpected + fragmentExpected);
		if(!AppendReflection(mpVertexRaw, eVitaGxmForwardStage_Vertex,
				reflection) ||
			!AppendReflection(mpFragmentRaw, eVitaGxmForwardStage_Fragment,
				reflection))
		{
			Warning("Vita GXM program '%s' could not read bounded GXP "
				"reflection.\n", msName.c_str());
			return false;
		}

		cVitaGxmForwardInterfaceValidation validation;
		if(!VitaGxmValidateForwardProgramInterface(mForwardProgram,
				reflection.empty() ? NULL : &reflection[0],
				static_cast<uint32_t>(reflection.size()), validation))
		{
			Warning("Vita GXM program '%s' failed interface validation "
				"(error=%d, stage=%d, parameter=%s).\n", msName.c_str(),
				static_cast<int>(validation.mError),
				static_cast<int>(validation.mStage),
				validation.mpParameterName ? validation.mpParameterName : "-");
			return false;
		}

		mvUniforms.clear();
		mvSamplerBindings.clear();
		const uint32_t vertexBufferBytes =
			sceGxmProgramGetDefaultUniformBufferSize(mpVertexRaw);
		const uint32_t fragmentBufferBytes =
			sceGxmProgramGetDefaultUniformBufferSize(mpFragmentRaw);
		if((vertexBufferBytes % sizeof(float)) != 0 ||
			(fragmentBufferBytes % sizeof(float)) != 0)
			return false;
		const uint32_t vertexBufferFloats =
			vertexBufferBytes / sizeof(float);
		const uint32_t fragmentBufferFloats =
			fragmentBufferBytes / sizeof(float);
		mvVertexDefaultUniformBuffer.assign(vertexBufferFloats, 0.0f);
		mvFragmentDefaultUniformBuffer.assign(fragmentBufferFloats, 0.0f);
		std::vector<uint8_t> vertexOccupied(vertexBufferFloats, 0);
		std::vector<uint8_t> fragmentOccupied(fragmentBufferFloats, 0);
		for(uint32_t stageValue = eVitaGxmForwardStage_Vertex;
			stageValue <= eVitaGxmForwardStage_Fragment; ++stageValue)
		{
			const eVitaGxmForwardStage stage =
				static_cast<eVitaGxmForwardStage>(stageValue);
			const SceGxmProgram *pRaw =
				stage == eVitaGxmForwardStage_Vertex
				? mpVertexRaw : mpFragmentRaw;
			const uint32_t bufferFloats =
				stage == eVitaGxmForwardStage_Vertex
				? vertexBufferFloats : fragmentBufferFloats;
			const uint32_t uniformCount = VitaGxmGetForwardUniformCount(
				mForwardProgram, stage);
			if(uniformCount != 0 && bufferFloats == 0)
				return false;
			for(uint32_t i = 0; i < uniformCount; ++i)
			{
				const cVitaGxmForwardUniformContract *pContract =
					VitaGxmGetForwardUniform(mForwardProgram, stage, i);
				const SceGxmProgramParameter *pParameter =
					sceGxmProgramFindParameterByName(pRaw, pContract->mpName);
				uint32_t components = 0;
				uint32_t arraySize = 0;
				if(pParameter == NULL ||
					sceGxmProgramParameterGetCategory(pParameter) !=
						SCE_GXM_PARAMETER_CATEGORY_UNIFORM ||
					sceGxmProgramParameterGetContainerIndex(pParameter) !=
						SCE_GXM_MAX_UNIFORM_BUFFERS ||
					!VitaGxmForwardShapeLayout(pContract->mShape, components,
						arraySize))
					return false;

				const uint32_t resourceIndex =
					sceGxmProgramParameterGetResourceIndex(pParameter);
				cVitaGxmPackedUniformLayout packedLayout;
				if(!VitaGxmBuildPackedF32UniformLayout(resourceIndex,
						components, arraySize, bufferFloats, packedLayout) ||
					packedLayout.mlValueCount > 16)
					return false;

				std::vector<uint8_t>& occupied =
					stage == eVitaGxmForwardStage_Vertex
						? vertexOccupied : fragmentOccupied;
				if(occupied.empty() || !VitaGxmReservePackedF32Uniform(
						&occupied[0], bufferFloats, packedLayout))
					return false;

				/* Verify the portable packing rule once when linking each GXP.
				 * Draws can then update the retained packed image without invoking
				 * sceGxmSetUniformDataF once per reflected parameter. */
				float validationValues[16];
				for(uint32_t value = 0;
					value < packedLayout.mlValueCount; ++value)
					validationValues[value] =
						static_cast<float>(value + 1u) * 0.125f;
				std::vector<float> nativePacked(bufferFloats, 0.0f);
				std::vector<float> policyPacked(bufferFloats, 0.0f);
				if(sceGxmSetUniformDataF(&nativePacked[0], pParameter, 0,
						packedLayout.mlValueCount, validationValues) < 0 ||
					!VitaGxmWritePackedF32Uniform(&policyPacked[0],
						bufferFloats, packedLayout, validationValues,
						packedLayout.mlValueCount) ||
					memcmp(&nativePacked[0], &policyPacked[0],
						static_cast<size_t>(bufferFloats) * sizeof(float)) != 0)
					return false;

				cUniformSlot slot;
				slot.msName = pContract->mpName;
				slot.mStage = stage;
				slot.mShape = pContract->mShape;
				slot.mPackedLayout = packedLayout;
				mvUniforms.push_back(slot);
			}
		}

		const uint32_t samplerCount =
			VitaGxmGetForwardSamplerCount(mForwardProgram);
		for(uint32_t i = 0; i < samplerCount; ++i)
		{
			const cVitaGxmForwardSamplerContract *pContract =
				VitaGxmGetForwardSampler(mForwardProgram, i);
			const SceGxmProgramParameter *pParameter =
				sceGxmProgramFindParameterByName(mpFragmentRaw,
					pContract->mpName);
			if(pParameter == NULL ||
				sceGxmProgramParameterGetCategory(pParameter) !=
					SCE_GXM_PARAMETER_CATEGORY_SAMPLER)
				return false;

			cSamplerBinding binding;
			binding.msName = pContract->mpName;
			binding.mlTextureUnit = pContract->mlTextureUnit;
			binding.mlResourceIndex =
				sceGxmProgramParameterGetResourceIndex(pParameter);
			binding.mbCube =
				sceGxmProgramParameterIsSamplerCube(pParameter) != 0;
			mvSamplerBindings.push_back(binding);
		}
		mlBuiltInModelViewProjectionUniform =
			FindUniform("gl_ModelViewProjectionMatrix");
		mlBuiltInModelViewUniform = FindUniform("gl_ModelViewMatrix");
		mlBuiltInNormalMatrixUniform = FindUniform("gl_NormalMatrix");
		if(mlBuiltInModelViewProjectionUniform < 0)
			return false;
		return true;
	}

	bool cGpuProgramVitaGxm::CreateFixedVertexProgram()
	{
		const uint32_t attributeCount =
			VitaGxmGetForwardAttributeCount(mForwardProgram);
		if(attributeCount == 0 || attributeCount > SCE_GXM_MAX_VERTEX_ATTRIBUTES)
			return false;

		SceGxmVertexAttribute attributes[SCE_GXM_MAX_VERTEX_ATTRIBUTES];
		memset(attributes, 0, sizeof(attributes));
		for(uint32_t i = 0; i < attributeCount; ++i)
		{
			const cVitaGxmForwardAttributeContract *pContract =
				VitaGxmGetForwardAttribute(mForwardProgram, i);
			const SceGxmProgramParameter *pParameter =
				sceGxmProgramFindParameterByName(mpVertexRaw,
					pContract->mpName);
			const uint32_t offset =
				ForwardAttributeOffset(pContract->mSemantic);
			const uint32_t registerIndex = pParameter == NULL ? UINT32_MAX :
				sceGxmProgramParameterGetResourceIndex(pParameter);
			if(pParameter == NULL || offset == UINT32_MAX ||
				offset > UINT16_MAX || registerIndex > UINT16_MAX ||
				pContract->mlStreamComponentCount == 0 ||
				pContract->mlStreamComponentCount > 4)
				return false;

			attributes[i].streamIndex = 0;
			attributes[i].offset = static_cast<uint16_t>(offset);
			attributes[i].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
			attributes[i].componentCount = static_cast<uint8_t>(
				pContract->mlStreamComponentCount);
			attributes[i].regIndex = static_cast<uint16_t>(registerIndex);
		}

		SceGxmVertexStream stream;
		memset(&stream, 0, sizeof(stream));
		stream.stride = static_cast<uint16_t>(kVitaGxmForwardVertexStride);
		stream.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
		const int result = sceGxmShaderPatcherCreateVertexProgram(mpPatcher,
			mVertexProgramId, attributes, attributeCount, &stream, 1,
			&mpVertexProgram);
		if(result < 0)
		{
			Warning("Vita GXM program '%s' could not create its fixed-layout "
				"vertex program (0x%08X).\n", msName.c_str(),
				static_cast<unsigned int>(result));
			return false;
		}
		return true;
	}

	bool cGpuProgramVitaGxm::Link()
	{
		if(!DestroyNativeObjects()) return false;
		const cVitaGxmForwardProgramContract *pContract =
			VitaGxmFindForwardProgramContract(msName.c_str());
		if(pContract == NULL || mpContextOwner == NULL ||
			!mpContextOwner->IsInitialized() ||
			mpContextOwner->GetShaderPatcher() == NULL)
		{
			Warning("Vita GXM program '%s' is unsupported or its context is "
				"not initialized.\n", msName.c_str());
			return false;
		}

		iGpuShader *pVertexBase = mpShader[eGpuShaderType_Vertex];
		iGpuShader *pFragmentBase = mpShader[eGpuShaderType_Fragment];
		if(pVertexBase == NULL || pFragmentBase == NULL ||
			pVertexBase->GetType() != eGpuShaderType_Vertex ||
			pFragmentBase->GetType() != eGpuShaderType_Fragment ||
			pVertexBase->GetFormat() != eGpuProgramFormat_CG ||
			pFragmentBase->GetFormat() != eGpuProgramFormat_CG)
		{
			Warning("Vita GXM program '%s' requires one native Cg shader per "
				"stage.\n", msName.c_str());
			return false;
		}

		cGpuShaderVitaGxm *pVertex =
			dynamic_cast<cGpuShaderVitaGxm *>(pVertexBase);
		cGpuShaderVitaGxm *pFragment =
			dynamic_cast<cGpuShaderVitaGxm *>(pFragmentBase);
		if(pVertex == NULL || pFragment == NULL ||
			pVertex->GetProgram() == NULL || pFragment->GetProgram() == NULL)
		{
			Warning("Vita GXM program '%s' received an incompatible or "
				"uncompiled shader.\n", msName.c_str());
			return false;
		}

		mpPatcher = mpContextOwner->GetShaderPatcher();
		mpVertexRaw = pVertex->GetProgram();
		mpFragmentRaw = pFragment->GetProgram();
		mForwardProgram = pContract->mProgram;
		if(sceGxmProgramCheck(mpVertexRaw) < 0 ||
			sceGxmProgramCheck(mpFragmentRaw) < 0 ||
			sceGxmProgramGetSize(mpVertexRaw) != pVertex->GetProgramSize() ||
			sceGxmProgramGetSize(mpFragmentRaw) !=
				pFragment->GetProgramSize() ||
			sceGxmProgramGetType(mpVertexRaw) != SCE_GXM_VERTEX_PROGRAM ||
			sceGxmProgramGetType(mpFragmentRaw) != SCE_GXM_FRAGMENT_PROGRAM ||
			!ReflectAndValidate())
		{
			Warning("Vita GXM program '%s' rejected invalid stage binaries.\n",
				msName.c_str());
			ResetLinkState();
			return false;
		}

		int result = sceGxmShaderPatcherRegisterProgram(mpPatcher,
			mpVertexRaw, &mVertexProgramId);
		if(result < 0)
		{
			Warning("Vita GXM program '%s' could not register its vertex GXP "
				"(0x%08X).\n", msName.c_str(),
				static_cast<unsigned int>(result));
			ResetLinkState();
			return false;
		}
		mbVertexRegistered = true;

		result = sceGxmShaderPatcherRegisterProgram(mpPatcher,
			mpFragmentRaw, &mFragmentProgramId);
		if(result < 0)
		{
			Warning("Vita GXM program '%s' could not register its fragment GXP "
				"(0x%08X).\n", msName.c_str(),
				static_cast<unsigned int>(result));
			(void)DestroyNativeObjects();
			return false;
		}
		mbFragmentRegistered = true;

		if(!CreateFixedVertexProgram())
		{
			(void)DestroyNativeObjects();
			return false;
		}

		mbLinked = true;
		mlNativeGeneration = NextNativeProgramGeneration();
		return true;
	}

	void cGpuProgramVitaGxm::Bind()
	{
		if(mbLinked) mpCurrentProgram = this;
	}

	void cGpuProgramVitaGxm::UnBind()
	{
		if(mpCurrentProgram == this) mpCurrentProgram = NULL;
	}

	bool cGpuProgramVitaGxm::SetSamplerToUnit(
		const tString& asSamplerName, int alUnit)
	{
		if(!mbLinked || alUnit < 0) return false;
		for(size_t i = 0; i < mvSamplerBindings.size(); ++i)
		{
			const cSamplerBinding& binding = mvSamplerBindings[i];
			if(binding.msName == asSamplerName)
				return binding.mlTextureUnit == static_cast<uint32_t>(alUnit) &&
					binding.mlResourceIndex == static_cast<uint32_t>(alUnit);
		}
		return false;
	}

	int cGpuProgramVitaGxm::FindUniform(const tString& asName) const
	{
		for(size_t i = 0; i < mvUniforms.size(); ++i)
			if(mvUniforms[i].msName == asName) return static_cast<int>(i);
		return -1;
	}

	int cGpuProgramVitaGxm::GetVariableId(const tString& asName)
	{
		if(!mbLinked) return -1;
		for(size_t i = 0; i < mvParameters.size(); ++i)
			if(mvParameters[i].msName == asName) return static_cast<int>(i);
		const int uniformIndex = FindUniform(asName);
		if(uniformIndex < 0) return -1;
		mvParameters.push_back(cParameterSlot(asName, uniformIndex));
		return static_cast<int>(mvParameters.size() - 1);
	}

	bool cGpuProgramVitaGxm::GetVariableAsId(const tString& asName,
		int alId)
	{
		if(!mbLinked || alId < 0 || alId > kMaximumRequestedVariableId)
			return false;
		const int uniformIndex = FindUniform(asName);
		if(uniformIndex < 0) return false;

		for(size_t i = 0; i < mvParameters.size(); ++i)
		{
			if(mvParameters[i].msName != asName) continue;
			return static_cast<int>(i) == alId;
		}
		if(alId >= static_cast<int>(mvParameters.size()))
			mvParameters.resize(static_cast<size_t>(alId) + 1);
		if(mvParameters[alId].mlUniformIndex >= 0 &&
			mvParameters[alId].mlUniformIndex != uniformIndex)
			return false;
		mvParameters[alId] = cParameterSlot(asName, uniformIndex);
		return true;
	}

	bool cGpuProgramVitaGxm::WriteParameter(int alVarId,
		eVitaGxmForwardValueShape aExpectedShape, const float *apValues,
		uint32_t alValueCount)
	{
		if(!mbLinked || alVarId < 0 ||
			alVarId >= static_cast<int>(mvParameters.size()) ||
			apValues == NULL)
			return false;
		const int uniformIndex = mvParameters[alVarId].mlUniformIndex;
		if(uniformIndex < 0 ||
			uniformIndex >= static_cast<int>(mvUniforms.size()))
			return false;
		cUniformSlot& uniform = mvUniforms[uniformIndex];
		if(uniform.mShape != aExpectedShape ||
			uniform.mPackedLayout.mlValueCount != alValueCount ||
			alValueCount > 16)
			return false;
		std::vector<float>& packedBuffer =
			uniform.mStage == eVitaGxmForwardStage_Vertex
				? mvVertexDefaultUniformBuffer
				: mvFragmentDefaultUniformBuffer;
		return !packedBuffer.empty() && VitaGxmWritePackedF32Uniform(
			&packedBuffer[0], static_cast<uint32_t>(packedBuffer.size()),
			uniform.mPackedLayout, apValues, alValueCount);
	}

	bool cGpuProgramVitaGxm::SetInt(int alVarId, int alX)
	{
		const float value = static_cast<float>(alX);
		return WriteParameter(alVarId, eVitaGxmForwardValueShape_Float,
			&value, 1);
	}

	bool cGpuProgramVitaGxm::SetFloat(int alVarId, float afX)
	{
		return WriteParameter(alVarId, eVitaGxmForwardValueShape_Float,
			&afX, 1);
	}

	bool cGpuProgramVitaGxm::SetVec2f(int alVarId, float afX, float afY)
	{
		const float values[2] = { afX, afY };
		return WriteParameter(alVarId, eVitaGxmForwardValueShape_Float2,
			values, 2);
	}

	bool cGpuProgramVitaGxm::SetVec3f(int alVarId, float afX, float afY,
		float afZ)
	{
		const float values[3] = { afX, afY, afZ };
		return WriteParameter(alVarId, eVitaGxmForwardValueShape_Float3,
			values, 3);
	}

	bool cGpuProgramVitaGxm::SetVec4f(int alVarId, float afX, float afY,
		float afZ, float afW)
	{
		const float values[4] = { afX, afY, afZ, afW };
		return WriteParameter(alVarId, eVitaGxmForwardValueShape_Float4,
			values, 4);
	}

	bool cGpuProgramVitaGxm::WriteMatrix(int alUniformIndex,
		const cMatrixf& aMatrix)
	{
		if(!mbLinked || alUniformIndex < 0 ||
			alUniformIndex >= static_cast<int>(mvUniforms.size()))
			return false;
		cUniformSlot& uniform = mvUniforms[alUniformIndex];
		if(uniform.mShape == eVitaGxmForwardValueShape_Float4x4 &&
			uniform.mPackedLayout.mlValueCount == 16)
		{
			float values[16];
			for(uint32_t column = 0; column < 4; ++column)
				for(uint32_t row = 0; row < 4; ++row)
					values[column * 4 + row] =
						aMatrix.m[row][column];
			std::vector<float>& packedBuffer =
				uniform.mStage == eVitaGxmForwardStage_Vertex
					? mvVertexDefaultUniformBuffer
					: mvFragmentDefaultUniformBuffer;
			return !packedBuffer.empty() && VitaGxmWritePackedF32Uniform(
				&packedBuffer[0], static_cast<uint32_t>(packedBuffer.size()),
				uniform.mPackedLayout, values, 16);
		}
		if(uniform.mShape == eVitaGxmForwardValueShape_Float3x3 &&
			uniform.mPackedLayout.mlValueCount == 9)
		{
			float values[9];
			for(uint32_t column = 0; column < 3; ++column)
				for(uint32_t row = 0; row < 3; ++row)
					values[column * 3 + row] =
						aMatrix.m[row][column];
			std::vector<float>& packedBuffer =
				uniform.mStage == eVitaGxmForwardStage_Vertex
					? mvVertexDefaultUniformBuffer
					: mvFragmentDefaultUniformBuffer;
			return !packedBuffer.empty() && VitaGxmWritePackedF32Uniform(
				&packedBuffer[0], static_cast<uint32_t>(packedBuffer.size()),
				uniform.mPackedLayout, values, 9);
		}
		return false;
	}

	bool cGpuProgramVitaGxm::SetMatrixf(int alVarId,
		const cMatrixf& aMatrix)
	{
		if(alVarId < 0 || alVarId >= static_cast<int>(mvParameters.size()))
			return false;
		return WriteMatrix(mvParameters[alVarId].mlUniformIndex, aMatrix);
	}

	bool cGpuProgramVitaGxm::SetMatrixf(int alVarId,
		eGpuShaderMatrix aType, eGpuShaderMatrixOp aOperation)
	{
		(void)alVarId;
		(void)aType;
		(void)aOperation;
		return false;
	}

	bool cGpuProgramVitaGxm::SetBuiltInMatrix(const tString& asName,
		const cMatrixf& aMatrix)
	{
		return WriteMatrix(FindUniform(asName), aMatrix);
	}

	bool cGpuProgramVitaGxm::SetBuiltInMatrices(
		const cMatrixf& aModelViewProjection, const cMatrixf& aModelView,
		const cMatrixf* apNormalMatrix)
	{
		if(mlBuiltInModelViewProjectionUniform < 0 ||
			!WriteMatrix(mlBuiltInModelViewProjectionUniform,
				aModelViewProjection))
			return false;
		if(mlBuiltInModelViewUniform >= 0 &&
			!WriteMatrix(mlBuiltInModelViewUniform, aModelView))
			return false;
		if(mlBuiltInNormalMatrixUniform >= 0 &&
			(apNormalMatrix == NULL ||
			 !WriteMatrix(mlBuiltInNormalMatrixUniform, *apNormalMatrix)))
			return false;
		return true;
	}

	bool cGpuProgramVitaGxm::PrepareUniformBuffers(
		SceGxmContext *apContext) const
	{
		if(!mbLinked || apContext == NULL || mpContextOwner == NULL ||
			apContext != mpContextOwner->GetNativeContext())
			return false;

		for(uint32_t stageValue = eVitaGxmForwardStage_Vertex;
			stageValue <= eVitaGxmForwardStage_Fragment; ++stageValue)
		{
			const eVitaGxmForwardStage stage =
				static_cast<eVitaGxmForwardStage>(stageValue);
			const std::vector<float>& packedBuffer =
				stage == eVitaGxmForwardStage_Vertex
					? mvVertexDefaultUniformBuffer
					: mvFragmentDefaultUniformBuffer;
			if(packedBuffer.empty()) continue;

			void *pUniformBuffer = NULL;
			int result = stage == eVitaGxmForwardStage_Vertex
				? sceGxmReserveVertexDefaultUniformBuffer(apContext,
					&pUniformBuffer)
				: sceGxmReserveFragmentDefaultUniformBuffer(apContext,
					&pUniformBuffer);
			if(result >= 0 && pUniformBuffer == NULL)
			{
				Warning("Vita GXM program '%s' reserved no storage for its %s "
					"default uniform buffer.\n", msName.c_str(),
					stage == eVitaGxmForwardStage_Vertex ? "vertex" :
						"fragment");
				return false;
			}
			if(result < 0)
			{
				Warning("Vita GXM program '%s' could not upload its %s default "
					"uniform buffer (0x%08X).\n", msName.c_str(),
					stage == eVitaGxmForwardStage_Vertex ? "vertex" :
						"fragment",
					static_cast<unsigned int>(result));
				return false;
			}
			/* The CPU image already uses GXM's validated default-buffer layout,
			 * so each stage needs one bounded copy instead of one SDK call per
			 * uniform for every draw. */
			memcpy(pUniformBuffer, &packedBuffer[0],
				packedBuffer.size() * sizeof(float));
		}
		return true;
	}

	bool cGpuProgramVitaGxm::MakeFragmentKey(
		const cVitaGxmFragmentProgramState& aState,
		cVitaGxmFragmentProgramKey& aKey) const
	{
		if(!mbLinked || !IsOutputFormatValid(aState.mOutputFormat) ||
			!IsMultisampleModeValid(aState.mMultisampleMode) ||
			(aState.mlColorMask & ~static_cast<uint8_t>(
				SCE_GXM_COLOR_MASK_ALL)) != 0)
			return false;
		if(aState.mbBlendEnabled &&
			(!IsBlendFunctionValid(aState.mColorFunction) ||
			 !IsBlendFunctionValid(aState.mAlphaFunction) ||
			 !IsBlendFactorValid(aState.mColorSourceFactor) ||
			 !IsBlendFactorValid(aState.mColorDestinationFactor) ||
			 !IsBlendFactorValid(aState.mAlphaSourceFactor) ||
			 !IsBlendFactorValid(aState.mAlphaDestinationFactor)))
			return false;

		memset(&aKey, 0, sizeof(aKey));
		aKey.mlFragmentShaderId = static_cast<uint32_t>(
			reinterpret_cast<uintptr_t>(mpFragmentRaw));
		aKey.mlVertexShaderId = static_cast<uint32_t>(
			reinterpret_cast<uintptr_t>(mpVertexRaw));
		aKey.mlOutputFormat = static_cast<uint16_t>(aState.mOutputFormat);
		aKey.mlMultisampleMode = static_cast<uint8_t>(
			aState.mMultisampleMode);
		aKey.mlColorMask = aState.mlColorMask;
		if(aState.mbBlendEnabled)
		{
			aKey.mlColorFunction = static_cast<uint8_t>(
				aState.mColorFunction);
			aKey.mlColorSourceFactor = static_cast<uint8_t>(
				aState.mColorSourceFactor);
			aKey.mlColorDestinationFactor = static_cast<uint8_t>(
				aState.mColorDestinationFactor);
			aKey.mlAlphaFunction = static_cast<uint8_t>(
				aState.mAlphaFunction);
			aKey.mlAlphaSourceFactor = static_cast<uint8_t>(
				aState.mAlphaSourceFactor);
			aKey.mlAlphaDestinationFactor = static_cast<uint8_t>(
				aState.mAlphaDestinationFactor);
		}
		else
		{
			aKey.mlColorFunction = SCE_GXM_BLEND_FUNC_NONE;
			aKey.mlColorSourceFactor = SCE_GXM_BLEND_FACTOR_ONE;
			aKey.mlColorDestinationFactor = SCE_GXM_BLEND_FACTOR_ZERO;
			aKey.mlAlphaFunction = SCE_GXM_BLEND_FUNC_NONE;
			aKey.mlAlphaSourceFactor = SCE_GXM_BLEND_FACTOR_ONE;
			aKey.mlAlphaDestinationFactor = SCE_GXM_BLEND_FACTOR_ZERO;
		}
		return true;
	}

	SceGxmFragmentProgram *cGpuProgramVitaGxm::GetOrCreateFragmentProgram(
		const cVitaGxmFragmentProgramState& aState)
	{
		cVitaGxmFragmentProgramKey key;
		if(!MakeFragmentKey(aState, key)) return NULL;
		for(size_t i = 0; i < mvFragmentVariants.size(); ++i)
			if(SameFragmentKey(mvFragmentVariants[i].mKey, key))
				return mvFragmentVariants[i].mpProgram;
		if(mvFragmentVariants.size() >= kMaximumFragmentVariants)
		{
			Warning("Vita GXM program '%s' reached its bounded fragment "
				"variant cache.\n", msName.c_str());
			return NULL;
		}

		SceGxmBlendInfo blend;
		memset(&blend, 0, sizeof(blend));
		blend.colorMask = key.mlColorMask;
		blend.colorFunc = key.mlColorFunction;
		blend.colorSrc = key.mlColorSourceFactor;
		blend.colorDst = key.mlColorDestinationFactor;
		blend.alphaFunc = key.mlAlphaFunction;
		blend.alphaSrc = key.mlAlphaSourceFactor;
		blend.alphaDst = key.mlAlphaDestinationFactor;
		const bool needsBlendInfo =
			key.mlColorMask != SCE_GXM_COLOR_MASK_ALL ||
			key.mlColorFunction != SCE_GXM_BLEND_FUNC_NONE ||
			key.mlAlphaFunction != SCE_GXM_BLEND_FUNC_NONE;

		SceGxmFragmentProgram *pProgram = NULL;
		const int result = sceGxmShaderPatcherCreateFragmentProgram(mpPatcher,
			mFragmentProgramId,
			static_cast<SceGxmOutputRegisterFormat>(key.mlOutputFormat),
			static_cast<SceGxmMultisampleMode>(key.mlMultisampleMode),
			needsBlendInfo ? &blend : NULL, mpVertexRaw, &pProgram);
		if(result < 0 || pProgram == NULL)
		{
			Warning("Vita GXM program '%s' could not patch a fragment "
				"variant (0x%08X).\n", msName.c_str(),
				static_cast<unsigned int>(result));
			return NULL;
		}

		cFragmentVariant variant;
		variant.mKey = key;
		variant.mpProgram = pProgram;
		mvFragmentVariants.push_back(variant);
		return pProgram;
	}

	unsigned int cGpuProgramVitaGxm::GetSamplerBindingCount() const
	{
		return static_cast<unsigned int>(mvSamplerBindings.size());
	}

	bool cGpuProgramVitaGxm::GetSamplerBinding(unsigned int alIndex,
		unsigned int& alTextureUnit, unsigned int& alResourceIndex,
		bool& abCube) const
	{
		if(!mbLinked || alIndex >= mvSamplerBindings.size()) return false;
		const cSamplerBinding& binding = mvSamplerBindings[alIndex];
		alTextureUnit = binding.mlTextureUnit;
		alResourceIndex = binding.mlResourceIndex;
		abCube = binding.mbCube;
		return true;
	}
}

#endif // HPL2_VITA
