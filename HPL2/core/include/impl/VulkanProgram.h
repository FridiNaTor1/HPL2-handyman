/*
 * Copyright © 2009-2020 Frictional Games
 * Copyright © 2026 HPL2-handyman contributors
 *
 * GPL-3.0-or-later
 */

#ifndef HPL_VULKAN_PROGRAM_H
#define HPL_VULKAN_PROGRAM_H

#include "graphics/GPUProgram.h"
#include "impl/VulkanRenderTargetPolicy.h"
#include "impl/VulkanShaderTranslator.h"

#include <vulkan/vulkan.h>

#include <map>
#include <vector>

namespace hpl {
	class cLowLevelGraphicsVulkan;

	/**
	 * A linked HPL GLSL program translated to a Vulkan vertex/fragment pair.
	 *
	 * The legacy renderer updates uniforms by small integer handles.  Vulkan has
	 * no equivalent mutable program object, so values are retained in a CPU-side
	 * std140 image and copied into the current frame's uniform ring by the low
	 * level renderer immediately before a draw.
	 */
	class cVulkanProgram : public iGpuProgram
	{
	public:
		cVulkanProgram(const tString& asName, VkDevice aDevice,
			cLowLevelGraphicsVulkan* apOwner);
		~cVulkanProgram();

		bool Link();

		void Bind();
		void UnBind();
		bool CanAccessAPIMatrix() { return false; }

		bool SetSamplerToUnit(const tString& asSamplerName, int alUnit);

		int GetVariableId(const tString& asName);
		bool GetVariableAsId(const tString& asName, int alId);

		bool SetInt(int alVarId, int alX);
		bool SetFloat(int alVarId, float afX);
		bool SetVec2f(int alVarId, float afX, float afY);
		bool SetVec3f(int alVarId, float afX, float afY, float afZ);
		bool SetVec4f(int alVarId, float afX, float afY, float afZ, float afW);
		bool SetMatrixf(int alVarId, const cMatrixf& aMtx);
		bool SetMatrixf(int alVarId, eGpuShaderMatrix aType, eGpuShaderMatrixOp aOp);

		bool IsLinked() const { return mbLinked; }
		cVulkanProgramCacheIdentity GetCacheIdentity() const
		{
			return cVulkanProgramCacheIdentity(mlInstanceId, mlLinkGeneration);
		}
		VkShaderModule GetVertexModule() const { return mVertexModule; }
		VkShaderModule GetFragmentModule() const { return mFragmentModule; }
		/** Lazily builds the fragment variant whose legacy color outputs are private. */
		VkShaderModule GetNoColorFragmentModule();
		VkDescriptorSetLayout GetDescriptorSetLayout() const { return mDescriptorSetLayout; }
		VkPipelineLayout GetPipelineLayout() const { return mPipelineLayout; }

		const cVulkanShaderTranslation& GetTranslation() const { return mTranslation; }
		const std::vector<unsigned char>& GetUniformData() const { return mvUniformData; }
		unsigned int GetUniformDataSize() const { return (unsigned int)mvUniformData.size(); }

		/** Update a renderer-owned member of the compatibility uniform block. */
		bool SetBuiltInVec4(const tString& asName, const float* apValues);
		bool SetBuiltInMatrix(const tString& asName, const cMatrixf& aMtx);

		static cVulkanProgram* GetCurrentProgram() { return mpCurrentProgram; }

	private:
		struct cParameterSlot
		{
			cParameterSlot() : mlUniformIndex(-1) {}
			cParameterSlot(const tString& asName, int alUniformIndex)
				: msName(asName), mlUniformIndex(alUniformIndex) {}

			tString msName;
			int mlUniformIndex;
		};

		int FindUniform(const tString& asName) const;
		bool WriteParameter(int alVarId, eVulkanUniformType aExpectedType,
						const void* apData, unsigned int alDataSize);
		bool WriteUniform(int alUniformIndex, const void* apData,
					 unsigned int alDataSize);
		void DestroyVulkanObjects();

		VkDevice mDevice;
		cLowLevelGraphicsVulkan* mpOwner;
		VkShaderModule mVertexModule;
		VkShaderModule mFragmentModule;
		VkShaderModule mNoColorFragmentModule;
		VkDescriptorSetLayout mDescriptorSetLayout;
		VkPipelineLayout mPipelineLayout;
		bool mbLinked;
		uint64_t mlInstanceId;
		uint64_t mlLinkGeneration;

		cVulkanShaderTranslation mTranslation;
		std::vector<unsigned char> mvUniformData;
		std::vector<cParameterSlot> mvParameters;
		std::map<tString, int> mRequestedSamplerUnits;

		static cVulkanProgram* mpCurrentProgram;
	};
}

#endif // HPL_VULKAN_PROGRAM_H
