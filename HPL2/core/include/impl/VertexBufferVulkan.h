/*
 * Copyright © 2009-2020 Frictional Games
 * Copyright © 2026 HPL2-handyman contributors
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef HPL_VERTEXBUFFER_VULKAN_H
#define HPL_VERTEXBUFFER_VULKAN_H

#include "graphics/VertexBuffer.h"

#include <vulkan/vulkan.h>

#include <vector>

namespace hpl {

	class cLowLevelGraphicsVulkan;

	/** Description of one HPL element inside the interleaved Vulkan binding. */
	struct cVulkanVertexElementLayout
	{
		cVulkanVertexElementLayout();

		eVertexBufferElement mElement;
		eVertexBufferElementFormat mFormat;
		int mlElementNum;
		int mlProgramVarIndex;
		unsigned int mlLocation;
		VkFormat mVulkanFormat;
		VkDeviceSize mlOffset;
		unsigned int mlStride;
		bool mbNormalized;
	};

	/**
	 * Vulkan implementation of HPL's legacy vertex-buffer contract.
	 *
	 * HPL keeps one CPU array per semantic. Vulkan receives a single interleaved
	 * binding plus a uint32 index buffer. Keeping both representations is
	 * intentional: map loading, tangent generation, shadow doubles, and several
	 * dynamic render paths still edit the legacy CPU arrays directly.
	 */
	class cVertexBufferVulkan : public iVertexBuffer
	{
	public:
		cVertexBufferVulkan(cLowLevelGraphicsVulkan* apLowLevelGraphics,
						 eVertexBufferType aType,
						 eVertexBufferDrawType aDrawType,
						 eVertexBufferUsageType aUsageType,
						 int alReserveVtxSize, int alReserveIdxSize);
		~cVertexBufferVulkan();

		void CreateElementArray(eVertexBufferElement aType,
							eVertexBufferElementFormat aFormat,
							int alElementNum, int alProgramVarIndex=0);

		void AddVertexVec3f(eVertexBufferElement aElement, const cVector3f& avVtx);
		void AddVertexVec4f(eVertexBufferElement aElement, const cVector3f& avVtx, float afW);
		void AddVertexColor(eVertexBufferElement aElement, const cColor& aColor);
		void AddIndex(unsigned int alIndex);

		bool Compile(tVertexCompileFlag aFlags);
		void UpdateData(tVertexElementFlag aTypes, bool abIndices);

		void CreateShadowDouble(bool abUpdateData);
		void Transform(const cMatrixf& a_mtxTransform);

		void Draw(eVertexBufferDrawType aDrawType=eVertexBufferDrawType_LastEnum);
		void DrawIndices(unsigned int* apIndices, int alCount,
						 eVertexBufferDrawType aDrawType=eVertexBufferDrawType_LastEnum);

		void Bind();
		void UnBind();

		iVertexBuffer* CreateCopy(eVertexBufferType aType,
							  eVertexBufferUsageType aUsageType,
							  tVertexElementFlag alVtxToCopy);

		cBoundingVolume CreateBoundingVolume();

		int GetElementNum(eVertexBufferElement aElement);
		eVertexBufferElementFormat GetElementFormat(eVertexBufferElement aElement);
		int GetElementProgramVarIndex(eVertexBufferElement aElement);
		float* GetFloatArray(eVertexBufferElement aElement);
		int* GetIntArray(eVertexBufferElement aElement);
		unsigned char* GetByteArray(eVertexBufferElement aElement);

		unsigned int* GetIndices();
		int GetVertexNum();
		int GetIndexNum();

		void ResizeArray(eVertexBufferElement aElement, int alSize);
		void ResizeIndices(int alSize);

		VkBuffer GetVulkanVertexBuffer() const { return mVertexBuffer; }
		VkBuffer GetVulkanIndexBuffer() const { return mIndexBuffer; }
		VkDeviceMemory GetVulkanVertexMemory() const { return mVertexMemory; }
		VkDeviceMemory GetVulkanIndexMemory() const { return mIndexMemory; }
		VkDeviceSize GetVulkanVertexBufferSize() const { return mlVertexBufferSize; }
		VkDeviceSize GetVulkanIndexBufferSize() const { return mlIndexBufferSize; }

		unsigned int GetVulkanVertexStride() const { return mlVertexStride; }
		int GetUploadedVertexNum() const { return mlUploadedVertexNum; }
		int GetDrawIndexCount() const;
		bool HasShadowDouble() const { return mbHasShadowDouble; }
		bool IsCompiled() const { return mbCompiled; }

		const std::vector<cVulkanVertexElementLayout>& GetVulkanElementLayouts() const
		{
			return mvElementLayouts;
		}
		const cVulkanVertexElementLayout* GetVulkanElementLayout(eVertexBufferElement aElement) const;
		const VkVertexInputBindingDescription& GetVulkanBindingDescription() const
		{
			return mBindingDescription;
		}
		const std::vector<VkVertexInputAttributeDescription>& GetVulkanAttributeDescriptions() const
		{
			return mvAttributeDescriptions;
		}
		const unsigned char* GetInterleavedData() const;

		static unsigned int GetVulkanLocation(eVertexBufferElement aElement);
		static VkFormat GetVulkanFormat(eVertexBufferElement aElement,
									eVertexBufferElementFormat aFormat,
									int alElementNum,
									bool* apNormalized=NULL);

	private:
		struct cElementArray
		{
			cElementArray(eVertexBufferElement aType,
						  eVertexBufferElementFormat aFormat,
						  int alElementNum, int alProgramVarIndex);

			void Reserve(size_t alSize);
			void Resize(size_t alSize);
			void PushFloat(float afValue);
			void PushInt(int alValue);
			void PushByte(unsigned char alValue);
			void* GetArrayPtr();
			const void* GetArrayPtr() const;
			size_t Size() const;
			size_t VertexCount() const;

			eVertexBufferElement mType;
			tVertexElementFlag mFlag;
			eVertexBufferElementFormat mFormat;
			int mlElementNum;
			int mlProgramVarIndex;
			tByteVec mvByteArray;
			tIntVec mvIntArray;
			tFloatVec mvFloatArray;
		};

		cElementArray* GetElementArray(eVertexBufferElement aElement);
		const cElementArray* GetElementArray(eVertexBufferElement aElement) const;

		void AddComponents(cElementArray* apElement, const float* apValues, int alValueCount);
		bool CreateTangents();
		bool BuildInterleavedData();
		bool UploadVertexData();
		bool UploadIndexData();
		bool CreateOrResizeBuffer(VkDeviceSize alSize, VkBufferUsageFlags aUsage,
								  VkBuffer& aBuffer, VkDeviceMemory& aMemory,
								  VkDeviceSize& alAllocatedSize);
		bool UploadBuffer(VkDeviceMemory aMemory, const void* apData, VkDeviceSize alSize);
		void DestroyBuffer(VkBuffer& aBuffer, VkDeviceMemory& aMemory,
						   VkDeviceSize& alAllocatedSize);
		void DestroyGpuBuffers();

		cLowLevelGraphicsVulkan* mpVulkanGraphics;
		int mvElementArrayIndex[eVertexBufferElement_LastEnum];
		std::vector<cElementArray*> mvElementArrays;
		tUIntVec mvIndexArray;
		tByteVec mvInterleavedData;

		std::vector<cVulkanVertexElementLayout> mvElementLayouts;
		std::vector<VkVertexInputAttributeDescription> mvAttributeDescriptions;
		VkVertexInputBindingDescription mBindingDescription;

		VkBuffer mVertexBuffer;
		VkDeviceMemory mVertexMemory;
		VkDeviceSize mlVertexBufferSize;
		VkBuffer mIndexBuffer;
		VkDeviceMemory mIndexMemory;
		VkDeviceSize mlIndexBufferSize;

		unsigned int mlVertexStride;
		int mlUploadedVertexNum;
		bool mbHasShadowDouble;
		bool mbCompiled;
	};
}

#endif // HPL_VERTEXBUFFER_VULKAN_H
