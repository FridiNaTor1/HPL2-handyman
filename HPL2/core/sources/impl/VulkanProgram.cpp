/*
 * Copyright © 2009-2020 Frictional Games
 * Copyright © 2026 HPL2-handyman contributors
 *
 * GPL-3.0-or-later
 */

#include "impl/VulkanProgram.h"

#include "impl/LowLevelGraphicsVulkan.h"
#include "impl/VulkanShader.h"
#include "system/LowLevelSystem.h"

#include <algorithm>
#include <atomic>
#include <cstring>

namespace hpl {
	namespace {
		std::atomic<uint64_t> glNextVulkanProgramInstanceId(1);
	}

	cVulkanProgram* cVulkanProgram::mpCurrentProgram = NULL;

	cVulkanProgram::cVulkanProgram(const tString& asName, VkDevice aDevice,
		cLowLevelGraphicsVulkan* apOwner)
		: iGpuProgram(asName, eGpuProgramFormat_GLSL), mDevice(aDevice),
		  mpOwner(apOwner),
		  mVertexModule(VK_NULL_HANDLE), mFragmentModule(VK_NULL_HANDLE),
		  mNoColorFragmentModule(VK_NULL_HANDLE),
		  mDescriptorSetLayout(VK_NULL_HANDLE), mPipelineLayout(VK_NULL_HANDLE),
		  mbLinked(false),
		  mlInstanceId(glNextVulkanProgramInstanceId.fetch_add(1)),
		  mlLinkGeneration(0)
	{
	}

	cVulkanProgram::~cVulkanProgram()
	{
		if(mpCurrentProgram == this) mpCurrentProgram = NULL;
		DestroyVulkanObjects();
	}

	void cVulkanProgram::DestroyVulkanObjects()
	{
		if(mbLinked && mpOwner != NULL)
			mpOwner->InvalidatePipelinesForProgram(this);
		if(mDevice == VK_NULL_HANDLE) return;
		if(mPipelineLayout != VK_NULL_HANDLE)
			vkDestroyPipelineLayout(mDevice, mPipelineLayout, NULL);
		if(mDescriptorSetLayout != VK_NULL_HANDLE)
			vkDestroyDescriptorSetLayout(mDevice, mDescriptorSetLayout, NULL);
		if(mVertexModule != VK_NULL_HANDLE)
			vkDestroyShaderModule(mDevice, mVertexModule, NULL);
		if(mFragmentModule != VK_NULL_HANDLE)
			vkDestroyShaderModule(mDevice, mFragmentModule, NULL);
		if(mNoColorFragmentModule != VK_NULL_HANDLE)
			vkDestroyShaderModule(mDevice, mNoColorFragmentModule, NULL);
		mPipelineLayout = VK_NULL_HANDLE;
		mDescriptorSetLayout = VK_NULL_HANDLE;
		mVertexModule = VK_NULL_HANDLE;
		mFragmentModule = VK_NULL_HANDLE;
		mNoColorFragmentModule = VK_NULL_HANDLE;
		mbLinked = false;
	}

	VkShaderModule cVulkanProgram::GetNoColorFragmentModule()
	{
		if(!mbLinked || mDevice == VK_NULL_HANDLE) return VK_NULL_HANDLE;
		if(mNoColorFragmentModule != VK_NULL_HANDLE) return mNoColorFragmentModule;

		std::vector<uint32_t> fragmentSpirv;
		tString diagnostics;
		if(!cVulkanShaderTranslator::CompileToSpirV(
			mTranslation.msNoColorFragmentSource, false,
			msName + " (no-color fragment)", fragmentSpirv, diagnostics))
		{
			Error("Failed to compile no-color fragment variant for '%s':\n%s\n",
				msName.c_str(), diagnostics.c_str());
			return VK_NULL_HANDLE;
		}

		VkShaderModuleCreateInfo moduleInfo;
		std::memset(&moduleInfo, 0, sizeof(moduleInfo));
		moduleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
		moduleInfo.codeSize = fragmentSpirv.size() * sizeof(uint32_t);
		moduleInfo.pCode = fragmentSpirv.empty() ? NULL : &fragmentSpirv[0];
		if(vkCreateShaderModule(mDevice, &moduleInfo, NULL,
			&mNoColorFragmentModule) != VK_SUCCESS)
		{
			Error("vkCreateShaderModule failed for the no-color fragment variant of '%s'.\n",
				msName.c_str());
			mNoColorFragmentModule = VK_NULL_HANDLE;
		}
		return mNoColorFragmentModule;
	}

	bool cVulkanProgram::Link()
	{
		DestroyVulkanObjects();
		mTranslation = cVulkanShaderTranslation();
		mvUniformData.clear();
		mvParameters.clear();

		if(mDevice == VK_NULL_HANDLE)
		{
			Error("Cannot link Vulkan program '%s' without a Vulkan device.\n", msName.c_str());
			return false;
		}

		cVulkanShader* pVertex = dynamic_cast<cVulkanShader*>(mpShader[eGpuShaderType_Vertex]);
		cVulkanShader* pFragment = dynamic_cast<cVulkanShader*>(mpShader[eGpuShaderType_Fragment]);
		if(pVertex == NULL || pFragment == NULL)
		{
			Error("Vulkan program '%s' requires a Vulkan vertex and fragment shader.\n", msName.c_str());
			return false;
		}

		std::map<tString, int> samplerUnits = mRequestedSamplerUnits;
		for(int i = 0; i < pFragment->GetSamplerUnitNum(); ++i)
		{
			cGpuShader_SamplerUnit* pSampler = pFragment->GetSamplerUnit(i);
			if(pSampler != NULL) samplerUnits[pSampler->msName] = pSampler->mlUnit;
		}

		bool bClipDistance = false;
		if(mpOwner != NULL)
		{
			VkPhysicalDeviceFeatures features;
			vkGetPhysicalDeviceFeatures(mpOwner->GetVulkanPhysicalDevice(), &features);
			bClipDistance = features.shaderClipDistance == VK_TRUE;
		}
		if(!cVulkanShaderTranslator::TranslatePair(pVertex->GetSource(), pFragment->GetSource(),
											samplerUnits, mTranslation, bClipDistance))
		{
			Error("Failed to translate Vulkan program '%s': %s\n", msName.c_str(),
				mTranslation.msDiagnostics.c_str());
			return false;
		}

		std::vector<uint32_t> vertexSpirv;
		std::vector<uint32_t> fragmentSpirv;
		tString diagnostics;
		if(!cVulkanShaderTranslator::CompileToSpirV(mTranslation.msVertexSource, true,
				msName + " (vertex)", vertexSpirv, diagnostics))
		{
			Error("Failed to compile translated vertex shader for '%s':\n%s\n",
				msName.c_str(), diagnostics.c_str());
			return false;
		}
		if(!cVulkanShaderTranslator::CompileToSpirV(mTranslation.msFragmentSource, false,
				msName + " (fragment)", fragmentSpirv, diagnostics))
		{
			Error("Failed to compile translated fragment shader for '%s':\n%s\n",
				msName.c_str(), diagnostics.c_str());
			return false;
		}

		VkShaderModuleCreateInfo moduleInfo;
		std::memset(&moduleInfo, 0, sizeof(moduleInfo));
		moduleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
		moduleInfo.codeSize = vertexSpirv.size() * sizeof(uint32_t);
		moduleInfo.pCode = vertexSpirv.empty() ? NULL : &vertexSpirv[0];
		if(vkCreateShaderModule(mDevice, &moduleInfo, NULL, &mVertexModule) != VK_SUCCESS)
		{
			Error("vkCreateShaderModule failed for the vertex stage of '%s'.\n", msName.c_str());
			DestroyVulkanObjects();
			return false;
		}

		moduleInfo.codeSize = fragmentSpirv.size() * sizeof(uint32_t);
		moduleInfo.pCode = fragmentSpirv.empty() ? NULL : &fragmentSpirv[0];
		if(vkCreateShaderModule(mDevice, &moduleInfo, NULL, &mFragmentModule) != VK_SUCCESS)
		{
			Error("vkCreateShaderModule failed for the fragment stage of '%s'.\n", msName.c_str());
			DestroyVulkanObjects();
			return false;
		}

		std::vector<VkDescriptorSetLayoutBinding> bindings(9);
		std::memset(&bindings[0], 0, bindings.size() * sizeof(bindings[0]));
		bindings[0].binding = 0;
		bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
		bindings[0].descriptorCount = 1;
		bindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
		for(unsigned int i = 0; i < 8; ++i)
		{
			bindings[i + 1].binding = i + 1;
			bindings[i + 1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			bindings[i + 1].descriptorCount = 1;
			bindings[i + 1].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
		}

		VkDescriptorSetLayoutCreateInfo descriptorInfo;
		std::memset(&descriptorInfo, 0, sizeof(descriptorInfo));
		descriptorInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
		descriptorInfo.bindingCount = (unsigned int)bindings.size();
		descriptorInfo.pBindings = &bindings[0];
		if(vkCreateDescriptorSetLayout(mDevice, &descriptorInfo, NULL, &mDescriptorSetLayout) != VK_SUCCESS)
		{
			Error("vkCreateDescriptorSetLayout failed for '%s'.\n", msName.c_str());
			DestroyVulkanObjects();
			return false;
		}

		VkPipelineLayoutCreateInfo pipelineLayoutInfo;
		std::memset(&pipelineLayoutInfo, 0, sizeof(pipelineLayoutInfo));
		pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
		pipelineLayoutInfo.setLayoutCount = 1;
		pipelineLayoutInfo.pSetLayouts = &mDescriptorSetLayout;
		if(vkCreatePipelineLayout(mDevice, &pipelineLayoutInfo, NULL, &mPipelineLayout) != VK_SUCCESS)
		{
			Error("vkCreatePipelineLayout failed for '%s'.\n", msName.c_str());
			DestroyVulkanObjects();
			return false;
		}

		mvUniformData.assign(mTranslation.mlUniformBufferSize, 0);
		mbLinked = true;
		++mlLinkGeneration;
		if(mlLinkGeneration == 0) ++mlLinkGeneration;
		return true;
	}

	void cVulkanProgram::Bind()
	{
		if(mbLinked) mpCurrentProgram = this;
	}

	void cVulkanProgram::UnBind()
	{
		if(mpCurrentProgram == this) mpCurrentProgram = NULL;
	}

	bool cVulkanProgram::SetSamplerToUnit(const tString& asSamplerName, int alUnit)
	{
		if(alUnit < 0 || alUnit >= 8) return false;
		mRequestedSamplerUnits[asSamplerName] = alUnit;
		if(mbLinked)
		{
			std::map<tString, int>::const_iterator it = mTranslation.mSamplerUnits.find(asSamplerName);
			return it != mTranslation.mSamplerUnits.end() && it->second == alUnit;
		}
		return true;
	}

	int cVulkanProgram::FindUniform(const tString& asName) const
	{
		for(size_t i = 0; i < mTranslation.mvUniforms.size(); ++i)
			if(mTranslation.mvUniforms[i].msName == asName) return (int)i;
		return -1;
	}

	int cVulkanProgram::GetVariableId(const tString& asName)
	{
		for(size_t i = 0; i < mvParameters.size(); ++i)
			if(mvParameters[i].msName == asName) return (int)i;
		const int lUniformIndex = FindUniform(asName);
		if(lUniformIndex < 0) return -1;
		mvParameters.push_back(cParameterSlot(asName, lUniformIndex));
		return (int)mvParameters.size() - 1;
	}

	bool cVulkanProgram::GetVariableAsId(const tString& asName, int alId)
	{
		if(alId < 0) return false;
		const int lUniformIndex = FindUniform(asName);
		if(lUniformIndex < 0) return false;

		for(size_t i = 0; i < mvParameters.size(); ++i)
		{
			if(mvParameters[i].msName != asName) continue;
			return (int)i == alId;
		}
		if(alId >= (int)mvParameters.size()) mvParameters.resize(alId + 1);
		if(mvParameters[alId].mlUniformIndex >= 0 && mvParameters[alId].mlUniformIndex != lUniformIndex)
			return false;
		mvParameters[alId] = cParameterSlot(asName, lUniformIndex);
		return true;
	}

	bool cVulkanProgram::WriteUniform(int alUniformIndex, const void* apData,
								 unsigned int alDataSize)
	{
		if(alUniformIndex < 0 || alUniformIndex >= (int)mTranslation.mvUniforms.size() ||
			apData == NULL) return false;
		const cVulkanUniformInfo& uniform = mTranslation.mvUniforms[alUniformIndex];
		if(uniform.mlOffset + uniform.mlSize > mvUniformData.size()) return false;
		const unsigned int copySize = std::min(alDataSize, uniform.mlSize);
		std::memcpy(&mvUniformData[uniform.mlOffset], apData, copySize);
		if(copySize < uniform.mlSize)
			std::memset(&mvUniformData[uniform.mlOffset + copySize], 0, uniform.mlSize - copySize);
		return true;
	}

	bool cVulkanProgram::WriteParameter(int alVarId, eVulkanUniformType aExpectedType,
								  const void* apData, unsigned int alDataSize)
	{
		if(alVarId < 0 || alVarId >= (int)mvParameters.size()) return false;
		const int lUniformIndex = mvParameters[alVarId].mlUniformIndex;
		if(lUniformIndex < 0 || lUniformIndex >= (int)mTranslation.mvUniforms.size()) return false;
		if(mTranslation.mvUniforms[lUniformIndex].mType != aExpectedType) return false;
		return WriteUniform(lUniformIndex, apData, alDataSize);
	}

	bool cVulkanProgram::SetInt(int alVarId, int alX)
	{
		return WriteParameter(alVarId, eVulkanUniformType_Int, &alX, sizeof(alX));
	}

	bool cVulkanProgram::SetFloat(int alVarId, float afX)
	{
		return WriteParameter(alVarId, eVulkanUniformType_Float, &afX, sizeof(afX));
	}

	bool cVulkanProgram::SetVec2f(int alVarId, float afX, float afY)
	{
		const float values[2] = {afX, afY};
		return WriteParameter(alVarId, eVulkanUniformType_Vec2, values, sizeof(values));
	}

	bool cVulkanProgram::SetVec3f(int alVarId, float afX, float afY, float afZ)
	{
		const float values[3] = {afX, afY, afZ};
		return WriteParameter(alVarId, eVulkanUniformType_Vec3, values, sizeof(values));
	}

	bool cVulkanProgram::SetVec4f(int alVarId, float afX, float afY, float afZ, float afW)
	{
		const float values[4] = {afX, afY, afZ, afW};
		return WriteParameter(alVarId, eVulkanUniformType_Vec4, values, sizeof(values));
	}

	bool cVulkanProgram::SetMatrixf(int alVarId, const cMatrixf& aMtx)
	{
		// HPL matrices are row-major. GLSL's default block layout is column-major,
		// matching glUniformMatrix4fv(..., transpose=GL_TRUE) in the OpenGL backend.
		const cMatrixf transpose = aMtx.GetTranspose();
		return WriteParameter(alVarId, eVulkanUniformType_Mat4, transpose.v, sizeof(transpose.v));
	}

	bool cVulkanProgram::SetMatrixf(int, eGpuShaderMatrix, eGpuShaderMatrixOp)
	{
		// GLSL programs in HPL2 never use the Cg state-matrix API. Compatibility
		// matrices are supplied directly by cLowLevelGraphicsVulkan at draw time.
		return false;
	}

	bool cVulkanProgram::SetBuiltInVec4(const tString& asName, const float* apValues)
	{
		const int lUniformIndex = FindUniform(asName);
		if(lUniformIndex < 0 || apValues == NULL) return false;
		return WriteUniform(lUniformIndex, apValues, sizeof(float) * 4);
	}

	bool cVulkanProgram::SetBuiltInMatrix(const tString& asName, const cMatrixf& aMtx)
	{
		const int lUniformIndex = FindUniform(asName);
		if(lUniformIndex < 0) return false;
		const cMatrixf transpose = aMtx.GetTranspose();
		return WriteUniform(lUniformIndex, transpose.v, sizeof(transpose.v));
	}
}
