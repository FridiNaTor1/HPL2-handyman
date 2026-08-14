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

#include "impl/VertexBufferVulkan.h"

#include "impl/LowLevelGraphicsVulkan.h"
#include "impl/VulkanRenderTargetPolicy.h"

#include "math/Math.h"
#include "system/LowLevelSystem.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <limits>

namespace hpl {

	namespace {

		static VkDeviceSize AlignUp(VkDeviceSize alValue, VkDeviceSize alAlignment)
		{
			if(alAlignment <= 1) return alValue;
			return (alValue + alAlignment - 1) / alAlignment * alAlignment;
		}

		static unsigned char FloatToByte(float afValue, bool abNormalized)
		{
			if(abNormalized) afValue *= 255.0f;
			if(afValue < 0.0f) afValue = 0.0f;
			if(afValue > 255.0f) afValue = 255.0f;
			return static_cast<unsigned char>(afValue + 0.5f);
		}

		static int FloatToInt(float afValue)
		{
			return afValue < 0.0f ? static_cast<int>(afValue - 0.5f)
								 : static_cast<int>(afValue + 0.5f);
		}

		static bool IsColorElement(eVertexBufferElement aElement)
		{
			return aElement == eVertexBufferElement_Color0 ||
				   aElement == eVertexBufferElement_Color1;
		}

	}

	//////////////////////////////////////////////////////////////////////////
	// ELEMENT LAYOUT
	//////////////////////////////////////////////////////////////////////////

	cVulkanVertexElementLayout::cVulkanVertexElementLayout()
		: mElement(eVertexBufferElement_LastEnum),
		  mFormat(eVertexBufferElementFormat_LastEnum),
		  mlElementNum(0), mlProgramVarIndex(0), mlLocation(0),
		  mVulkanFormat(VK_FORMAT_UNDEFINED), mlOffset(0), mlStride(0),
		  mbNormalized(false)
	{
	}

	//////////////////////////////////////////////////////////////////////////
	// CPU ELEMENT ARRAY
	//////////////////////////////////////////////////////////////////////////

	cVertexBufferVulkan::cElementArray::cElementArray(
		eVertexBufferElement aType, eVertexBufferElementFormat aFormat,
		int alElementNum, int alProgramVarIndex)
		: mType(aType), mFlag(GetVertexElementFlagFromEnum(aType)),
		  mFormat(aFormat), mlElementNum(alElementNum),
		  mlProgramVarIndex(alProgramVarIndex)
	{
	}

	void cVertexBufferVulkan::cElementArray::Reserve(size_t alSize)
	{
		switch(mFormat)
		{
		case eVertexBufferElementFormat_Float: mvFloatArray.reserve(alSize); break;
		case eVertexBufferElementFormat_Int:   mvIntArray.reserve(alSize); break;
		case eVertexBufferElementFormat_Byte:  mvByteArray.reserve(alSize); break;
		default: break;
		}
	}

	void cVertexBufferVulkan::cElementArray::Resize(size_t alSize)
	{
		switch(mFormat)
		{
		case eVertexBufferElementFormat_Float: mvFloatArray.resize(alSize); break;
		case eVertexBufferElementFormat_Int:   mvIntArray.resize(alSize); break;
		case eVertexBufferElementFormat_Byte:  mvByteArray.resize(alSize); break;
		default: break;
		}
	}

	void cVertexBufferVulkan::cElementArray::PushFloat(float afValue)
	{
		mvFloatArray.push_back(afValue);
	}

	void cVertexBufferVulkan::cElementArray::PushInt(int alValue)
	{
		mvIntArray.push_back(alValue);
	}

	void cVertexBufferVulkan::cElementArray::PushByte(unsigned char alValue)
	{
		mvByteArray.push_back(alValue);
	}

	void* cVertexBufferVulkan::cElementArray::GetArrayPtr()
	{
		switch(mFormat)
		{
		case eVertexBufferElementFormat_Float:
			return mvFloatArray.empty() ? NULL : &mvFloatArray[0];
		case eVertexBufferElementFormat_Int:
			return mvIntArray.empty() ? NULL : &mvIntArray[0];
		case eVertexBufferElementFormat_Byte:
			return mvByteArray.empty() ? NULL : &mvByteArray[0];
		default:
			return NULL;
		}
	}

	const void* cVertexBufferVulkan::cElementArray::GetArrayPtr() const
	{
		switch(mFormat)
		{
		case eVertexBufferElementFormat_Float:
			return mvFloatArray.empty() ? NULL : &mvFloatArray[0];
		case eVertexBufferElementFormat_Int:
			return mvIntArray.empty() ? NULL : &mvIntArray[0];
		case eVertexBufferElementFormat_Byte:
			return mvByteArray.empty() ? NULL : &mvByteArray[0];
		default:
			return NULL;
		}
	}

	size_t cVertexBufferVulkan::cElementArray::Size() const
	{
		switch(mFormat)
		{
		case eVertexBufferElementFormat_Float: return mvFloatArray.size();
		case eVertexBufferElementFormat_Int:   return mvIntArray.size();
		case eVertexBufferElementFormat_Byte:  return mvByteArray.size();
		default:                               return 0;
		}
	}

	size_t cVertexBufferVulkan::cElementArray::VertexCount() const
	{
		return mlElementNum > 0 ? Size() / static_cast<size_t>(mlElementNum) : 0;
	}

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTION
	//////////////////////////////////////////////////////////////////////////

	cVertexBufferVulkan::cVertexBufferVulkan(
		cLowLevelGraphicsVulkan* apLowLevelGraphics,
		eVertexBufferType aType, eVertexBufferDrawType aDrawType,
		eVertexBufferUsageType aUsageType,
		int alReserveVtxSize, int alReserveIdxSize)
		: iVertexBuffer(apLowLevelGraphics, aType, aDrawType, aUsageType,
						alReserveVtxSize, alReserveIdxSize),
		  mpVulkanGraphics(apLowLevelGraphics),
		  mlVertexDataGeneration(0), mlIndexDataGeneration(0),
		  mlVertexStride(0), mlUploadedVertexNum(0),
		  mbHasShadowDouble(false), mbCompiled(false)
	{
		for(int i = 0; i < eVertexBufferElement_LastEnum; ++i)
			mvElementArrayIndex[i] = -1;

		if(alReserveIdxSize > 0)
			mvIndexArray.reserve(static_cast<size_t>(alReserveIdxSize));

		std::memset(&mBindingDescription, 0, sizeof(mBindingDescription));
		mBindingDescription.binding = 0;
		mBindingDescription.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
		mbTangents = false;
	}

	cVertexBufferVulkan::~cVertexBufferVulkan()
	{
		// Destruction is rare. Finish both submitted and currently recorded uses;
		// frequent UpdateData calls are handled by per-frame buffer renaming below.
		if(mpVulkanGraphics != NULL &&
		   mpVulkanGraphics->GetVulkanDevice() != VK_NULL_HANDLE)
			mpVulkanGraphics->WaitDeviceIdle();
		DestroyGpuBuffers();
		STLDeleteAll(mvElementArrays);
	}

	//////////////////////////////////////////////////////////////////////////
	// LEGACY CPU-SIDE API
	//////////////////////////////////////////////////////////////////////////

	void cVertexBufferVulkan::CreateElementArray(
		eVertexBufferElement aType, eVertexBufferElementFormat aFormat,
		int alElementNum, int alProgramVarIndex)
	{
		if(aType < 0 || aType >= eVertexBufferElement_LastEnum ||
		   aFormat < 0 || aFormat >= eVertexBufferElementFormat_LastEnum ||
		   alElementNum <= 0)
		{
			Error("Invalid Vulkan vertex element description (type %d, format %d, components %d).\n",
				  static_cast<int>(aType), static_cast<int>(aFormat), alElementNum);
			return;
		}

		const tVertexElementFlag lFlag = GetVertexElementFlagFromEnum(aType);
		if(lFlag == 0 || (mVertexFlags & lFlag) != 0)
		{
			Error("Vertex element of type %d is already present in Vulkan buffer %p.\n",
				  static_cast<int>(aType), static_cast<void*>(this));
			return;
		}

		cElementArray* pElement = hplNew(cElementArray,
			(aType, aFormat, alElementNum, alProgramVarIndex));
		if(mlReservedVtxSize > 0)
			pElement->Reserve(static_cast<size_t>(alElementNum) *
							  static_cast<size_t>(mlReservedVtxSize));

		mvElementArrayIndex[aType] = static_cast<int>(mvElementArrays.size());
		mvElementArrays.push_back(pElement);
		mVertexFlags |= lFlag;
		mbCompiled = false;
	}

	void cVertexBufferVulkan::AddComponents(cElementArray* apElement,
		const float* apValues, int alValueCount)
	{
		if(apElement == NULL) return;

		const bool bNormalizedByte = IsColorElement(apElement->mType);
		for(int i = 0; i < apElement->mlElementNum; ++i)
		{
			const float fValue = i < alValueCount ? apValues[i] : 0.0f;
			switch(apElement->mFormat)
			{
			case eVertexBufferElementFormat_Float:
				apElement->PushFloat(fValue);
				break;
			case eVertexBufferElementFormat_Int:
				apElement->PushInt(FloatToInt(fValue));
				break;
			case eVertexBufferElementFormat_Byte:
				apElement->PushByte(FloatToByte(fValue, bNormalizedByte));
				break;
			default:
				break;
			}
		}
		mbCompiled = false;
	}

	void cVertexBufferVulkan::AddVertexVec3f(
		eVertexBufferElement aElement, const cVector3f& avVtx)
	{
		cElementArray* pElement = GetElementArray(aElement);
		if(pElement == NULL)
		{
			Error("Cannot add vertex: Vulkan element %d does not exist.\n",
				  static_cast<int>(aElement));
			return;
		}
		const float vValues[4] = { avVtx.x, avVtx.y, avVtx.z, 1.0f };
		AddComponents(pElement, vValues, 4);
	}

	void cVertexBufferVulkan::AddVertexVec4f(
		eVertexBufferElement aElement, const cVector3f& avVtx, float afW)
	{
		cElementArray* pElement = GetElementArray(aElement);
		if(pElement == NULL)
		{
			Error("Cannot add vertex: Vulkan element %d does not exist.\n",
				  static_cast<int>(aElement));
			return;
		}
		const float vValues[4] = { avVtx.x, avVtx.y, avVtx.z, afW };
		AddComponents(pElement, vValues, 4);
	}

	void cVertexBufferVulkan::AddVertexColor(
		eVertexBufferElement aElement, const cColor& aColor)
	{
		cElementArray* pElement = GetElementArray(aElement);
		if(pElement == NULL)
		{
			Error("Cannot add color: Vulkan element %d does not exist.\n",
				  static_cast<int>(aElement));
			return;
		}
		const float vValues[4] = { aColor.r, aColor.g, aColor.b, aColor.a };
		AddComponents(pElement, vValues, 4);
	}

	void cVertexBufferVulkan::AddIndex(unsigned int alIndex)
	{
		mvIndexArray.push_back(alIndex);
		mbCompiled = false;
	}

	cBoundingVolume cVertexBufferVulkan::CreateBoundingVolume()
	{
		cBoundingVolume bv;
		cElementArray* pPosition = GetElementArray(eVertexBufferElement_Position);
		if(pPosition == NULL)
		{
			Warning("Cannot create a bounding volume: Vulkan buffer %p has no positions.\n",
					static_cast<void*>(this));
			return bv;
		}
		if(pPosition->mFormat != eVertexBufferElementFormat_Float ||
		   pPosition->mlElementNum < 3 || pPosition->mvFloatArray.empty())
		{
			Warning("Cannot create a bounding volume: Vulkan positions are not float3/float4.\n");
			return bv;
		}

		bv.AddArrayPoints(&pPosition->mvFloatArray[0], GetVertexNum());
		bv.CreateFromPoints(pPosition->mlElementNum);
		return bv;
	}

	//////////////////////////////////////////////////////////////////////////
	// COMPILATION AND UPLOAD
	//////////////////////////////////////////////////////////////////////////

	bool cVertexBufferVulkan::CreateTangents()
	{
		if(GetElementArray(eVertexBufferElement_Texture1Tangent) != NULL)
		{
			mbTangents = true;
			return true;
		}
		if((mVertexFlags & eVertexElementFlag_Texture1) != 0)
		{
			Error("Cannot create tangents: texture unit 1 is already used by another element.\n");
			return false;
		}

		cElementArray* pPosition = GetElementArray(eVertexBufferElement_Position);
		cElementArray* pNormal = GetElementArray(eVertexBufferElement_Normal);
		cElementArray* pTexture = GetElementArray(eVertexBufferElement_Texture0);
		if(pPosition == NULL || pNormal == NULL || pTexture == NULL ||
		   pPosition->mFormat != eVertexBufferElementFormat_Float ||
		   pNormal->mFormat != eVertexBufferElementFormat_Float ||
		   pTexture->mFormat != eVertexBufferElementFormat_Float ||
		   pPosition->mlElementNum < 3 || pNormal->mlElementNum < 3 ||
		   pTexture->mlElementNum < 3 || mvIndexArray.empty() ||
		   (mvIndexArray.size() % 3) != 0 || GetVertexNum() <= 0 ||
		   pNormal->VertexCount() < static_cast<size_t>(GetVertexNum()) ||
		   pTexture->VertexCount() < static_cast<size_t>(GetVertexNum()))
		{
			Error("Cannot create Vulkan tangents: float positions, normals, 3D texcoords, and indices are required.\n");
			return false;
		}
		for(size_t i = 0; i < mvIndexArray.size(); ++i)
		{
			if(mvIndexArray[i] >= static_cast<unsigned int>(GetVertexNum()))
			{
				Error("Cannot create Vulkan tangents: index %u is outside the vertex array.\n",
					  mvIndexArray[i]);
				return false;
			}
		}

		CreateElementArray(eVertexBufferElement_Texture1Tangent,
						   eVertexBufferElementFormat_Float, 4);
		cElementArray* pTangent = GetElementArray(eVertexBufferElement_Texture1Tangent);
		if(pTangent == NULL) return false;

		pTangent->Resize(static_cast<size_t>(GetVertexNum()) * 4);
		if(!cMath::CreateTriTangentVectors(&pTangent->mvFloatArray[0],
				&mvIndexArray[0], GetIndexNum(),
				&pPosition->mvFloatArray[0], pPosition->mlElementNum,
				&pTexture->mvFloatArray[0], &pNormal->mvFloatArray[0],
				GetVertexNum()))
		{
			Error("Failed to generate Vulkan vertex tangents.\n");
			return false;
		}

		mbTangents = true;
		return true;
	}

	bool cVertexBufferVulkan::Compile(tVertexCompileFlag aFlags)
	{
		if(mUsageType == eVertexBufferUsageType_Static &&
		   !mvFrameBackings.empty() && mpVulkanGraphics != NULL)
			mpVulkanGraphics->WaitDeviceIdle();
		if((aFlags & eVertexCompileFlag_CreateTangents) != 0 && !CreateTangents())
			return false;

		if(!BuildInterleavedData())
		{
			mbCompiled = false;
			return false;
		}
		MarkVertexDataUpdated();
		MarkIndexDataUpdated();

		mbCompiled = true;
		return true;
	}

	void cVertexBufferVulkan::UpdateData(tVertexElementFlag aTypes, bool abIndices)
	{
		if((aTypes != 0 || abIndices) &&
		   mUsageType == eVertexBufferUsageType_Static &&
		   !mvFrameBackings.empty() && mpVulkanGraphics != NULL)
			mpVulkanGraphics->WaitDeviceIdle();
		bool bSuccess = true;
		if(aTypes != 0)
		{
			bSuccess = BuildInterleavedData();
			if(bSuccess) MarkVertexDataUpdated();
		}
		if(abIndices)
			MarkIndexDataUpdated();

		if(!bSuccess)
		{
			mbCompiled = false;
			Error("Failed to update Vulkan vertex buffer %p.\n", static_cast<void*>(this));
		}
		else if(aTypes != 0 || abIndices)
		{
			mbCompiled = true;
		}
	}

	bool cVertexBufferVulkan::BuildInterleavedData()
	{
		mvElementLayouts.clear();
		mvAttributeDescriptions.clear();
		mvInterleavedData.clear();
		mlVertexStride = 0;
		mlUploadedVertexNum = 0;

		VkDeviceSize lOffset = 0;
		VkDeviceSize lMaxAlignment = 1;
		for(size_t i = 0; i < mvElementArrays.size(); ++i)
		{
			const cElementArray* pElement = mvElementArrays[i];
			if(pElement->mlElementNum < 1 || pElement->mlElementNum > 4)
			{
				Error("Vulkan vertex element %d has unsupported component count %d.\n",
					  static_cast<int>(pElement->mType), pElement->mlElementNum);
				return false;
			}
			if(pElement->Size() % static_cast<size_t>(pElement->mlElementNum) != 0)
			{
				Error("Vulkan vertex element %d has a partial vertex.\n",
					  static_cast<int>(pElement->mType));
				return false;
			}

			const int lScalarSize = GetVertexFormatByteSize(pElement->mFormat);
			if(lScalarSize <= 0) return false;
			lOffset = AlignUp(lOffset, static_cast<VkDeviceSize>(lScalarSize));
			lMaxAlignment = std::max(lMaxAlignment, static_cast<VkDeviceSize>(lScalarSize));

			cVulkanVertexElementLayout layout;
			layout.mElement = pElement->mType;
			layout.mFormat = pElement->mFormat;
			layout.mlElementNum = pElement->mlElementNum;
			layout.mlProgramVarIndex = pElement->mlProgramVarIndex;
			layout.mlLocation = GetVulkanLocation(pElement->mType);
			layout.mVulkanFormat = GetVulkanFormat(pElement->mType,
				pElement->mFormat, pElement->mlElementNum, &layout.mbNormalized);
			layout.mlOffset = lOffset;
			if(layout.mVulkanFormat == VK_FORMAT_UNDEFINED)
			{
				Error("No Vulkan format for vertex element %d.\n",
					  static_cast<int>(pElement->mType));
				return false;
			}

			for(size_t j = 0; j < mvElementLayouts.size(); ++j)
			{
				if(mvElementLayouts[j].mlLocation == layout.mlLocation)
				{
					Error("Vulkan vertex elements %d and %d both use location %u.\n",
						  static_cast<int>(mvElementLayouts[j].mElement),
						  static_cast<int>(layout.mElement), layout.mlLocation);
					return false;
				}
			}

			mvElementLayouts.push_back(layout);
			lOffset += static_cast<VkDeviceSize>(lScalarSize * pElement->mlElementNum);
			mlUploadedVertexNum = std::max(mlUploadedVertexNum,
								 static_cast<int>(pElement->VertexCount()));
		}

		lOffset = AlignUp(lOffset, lMaxAlignment);
		if(lOffset > static_cast<VkDeviceSize>(std::numeric_limits<unsigned int>::max()))
		{
			Error("Vulkan vertex stride is too large.\n");
			return false;
		}
		mlVertexStride = static_cast<unsigned int>(lOffset);
		mBindingDescription.binding = 0;
		mBindingDescription.stride = mlVertexStride;
		mBindingDescription.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

		for(size_t i = 0; i < mvElementLayouts.size(); ++i)
		{
			mvElementLayouts[i].mlStride = mlVertexStride;
			VkVertexInputAttributeDescription attribute;
			std::memset(&attribute, 0, sizeof(attribute));
			attribute.location = mvElementLayouts[i].mlLocation;
			attribute.binding = 0;
			attribute.format = mvElementLayouts[i].mVulkanFormat;
			attribute.offset = static_cast<unsigned int>(mvElementLayouts[i].mlOffset);
			mvAttributeDescriptions.push_back(attribute);
		}

		if(mlUploadedVertexNum == 0 || mlVertexStride == 0)
			return true;

		const VkDeviceSize lDataSize = static_cast<VkDeviceSize>(mlVertexStride) *
								   static_cast<VkDeviceSize>(mlUploadedVertexNum);
		if(lDataSize > static_cast<VkDeviceSize>(std::numeric_limits<size_t>::max()))
		{
			Error("Vulkan interleaved vertex data exceeds addressable memory.\n");
			return false;
		}
		mvInterleavedData.resize(static_cast<size_t>(lDataSize), 0);

		const int lBaseVertexNum = GetVertexNum();
		for(size_t i = 0; i < mvElementArrays.size(); ++i)
		{
			const cElementArray* pElement = mvElementArrays[i];
			const cVulkanVertexElementLayout& layout = mvElementLayouts[i];
			const size_t lScalarSize = static_cast<size_t>(GetVertexFormatByteSize(pElement->mFormat));
			const size_t lElementSize = lScalarSize * static_cast<size_t>(pElement->mlElementNum);
			const size_t lSourceVertices = pElement->VertexCount();
			const unsigned char* pSource = static_cast<const unsigned char*>(pElement->GetArrayPtr());

			for(int v = 0; v < mlUploadedVertexNum; ++v)
			{
				size_t lSourceVertex = static_cast<size_t>(v);
				if(lSourceVertex >= lSourceVertices)
				{
					if(mbHasShadowDouble && lBaseVertexNum > 0 &&
					   lSourceVertices == static_cast<size_t>(lBaseVertexNum) &&
					   v < lBaseVertexNum * 2)
						lSourceVertex = static_cast<size_t>(v - lBaseVertexNum);
					else
						continue;
				}

				unsigned char* pDestination = &mvInterleavedData[
					static_cast<size_t>(v) * mlVertexStride + static_cast<size_t>(layout.mlOffset)];
				std::memcpy(pDestination, pSource + lSourceVertex * lElementSize, lElementSize);
			}
		}
		return true;
	}

	void cVertexBufferVulkan::MarkVertexDataUpdated()
	{
		++mlVertexDataGeneration;
		if(mlVertexDataGeneration == 0) ++mlVertexDataGeneration;
	}

	void cVertexBufferVulkan::MarkIndexDataUpdated()
	{
		++mlIndexDataGeneration;
		if(mlIndexDataGeneration == 0) ++mlIndexDataGeneration;
	}

	bool cVertexBufferVulkan::CreateOrResizeBuffer(
		VkDeviceSize alSize, VkBufferUsageFlags aUsage,
		cGpuBufferAllocation& aAllocation)
	{
		if(alSize == 0)
		{
			DestroyBuffer(aAllocation);
			return true;
		}
		if(aAllocation.mBuffer != VK_NULL_HANDLE &&
		   aAllocation.mMemory != VK_NULL_HANDLE && aAllocation.mlSize == alSize)
			return true;

		DestroyBuffer(aAllocation);
		if(mpVulkanGraphics == NULL || mpVulkanGraphics->GetVulkanDevice() == VK_NULL_HANDLE)
		{
			Error("Cannot allocate Vulkan vertex data without a device.\n");
			return false;
		}

		const VkDevice lDevice = mpVulkanGraphics->GetVulkanDevice();
		VkBufferCreateInfo bufferInfo;
		std::memset(&bufferInfo, 0, sizeof(bufferInfo));
		bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
		bufferInfo.size = alSize;
		bufferInfo.usage = aUsage;
		bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		if(vkCreateBuffer(lDevice, &bufferInfo, NULL, &aAllocation.mBuffer) != VK_SUCCESS)
		{
			Error("Could not create a %llu-byte Vulkan buffer.\n",
				  static_cast<unsigned long long>(alSize));
			aAllocation.mBuffer = VK_NULL_HANDLE;
			return false;
		}

		VkMemoryRequirements requirements;
		vkGetBufferMemoryRequirements(lDevice, aAllocation.mBuffer, &requirements);
		const unsigned int lMemoryType = mpVulkanGraphics->FindMemoryType(
			requirements.memoryTypeBits,
			VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
		if(lMemoryType == std::numeric_limits<unsigned int>::max())
		{
			Error("Could not find host-visible coherent Vulkan buffer memory.\n");
			vkDestroyBuffer(lDevice, aAllocation.mBuffer, NULL);
			aAllocation.mBuffer = VK_NULL_HANDLE;
			return false;
		}

		VkMemoryAllocateInfo allocationInfo;
		std::memset(&allocationInfo, 0, sizeof(allocationInfo));
		allocationInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		allocationInfo.allocationSize = requirements.size;
		allocationInfo.memoryTypeIndex = lMemoryType;
		if(vkAllocateMemory(lDevice, &allocationInfo, NULL, &aAllocation.mMemory) != VK_SUCCESS)
		{
			Error("Could not allocate Vulkan vertex buffer memory.\n");
			vkDestroyBuffer(lDevice, aAllocation.mBuffer, NULL);
			aAllocation.mBuffer = VK_NULL_HANDLE;
			aAllocation.mMemory = VK_NULL_HANDLE;
			return false;
		}

		if(vkBindBufferMemory(lDevice, aAllocation.mBuffer,
			aAllocation.mMemory, 0) != VK_SUCCESS)
		{
			Error("Could not bind Vulkan vertex buffer memory.\n");
			vkFreeMemory(lDevice, aAllocation.mMemory, NULL);
			vkDestroyBuffer(lDevice, aAllocation.mBuffer, NULL);
			aAllocation.mBuffer = VK_NULL_HANDLE;
			aAllocation.mMemory = VK_NULL_HANDLE;
			return false;
		}

		aAllocation.mlSize = alSize;
		return true;
	}

	bool cVertexBufferVulkan::UploadBuffer(
		VkDeviceMemory aMemory, const void* apData, VkDeviceSize alSize)
	{
		if(alSize == 0) return true;
		if(mpVulkanGraphics == NULL || aMemory == VK_NULL_HANDLE || apData == NULL)
			return false;

		void* pMappedMemory = NULL;
		const VkDevice lDevice = mpVulkanGraphics->GetVulkanDevice();
		if(vkMapMemory(lDevice, aMemory, 0, alSize, 0, &pMappedMemory) != VK_SUCCESS)
		{
			Error("Could not map Vulkan vertex buffer memory.\n");
			return false;
		}
		std::memcpy(pMappedMemory, apData, static_cast<size_t>(alSize));
		vkUnmapMemory(lDevice, aMemory);
		return true;
	}

	bool cVertexBufferVulkan::PrepareBufferForDraw(cFrameBacking& aFrame,
		cGpuBufferAllocation& aAllocation, uint64_t alDataGeneration,
		const void* apData, VkDeviceSize alSize, VkBufferUsageFlags aUsage,
		uint64_t alRecordingGeneration)
	{
		if(aAllocation.mlDataGeneration == alDataGeneration)
		{
			aAllocation.mlPreparedRecordingGeneration = alRecordingGeneration;
			return true;
		}

		// If an earlier draw in this same command-buffer recording may reference
		// the allocation, rename it. It is retired only when this frame slot's
		// fence has been waited on its next reuse.
		if(VulkanBufferUpdateNeedsRename(
			aAllocation.mlPreparedRecordingGeneration, alRecordingGeneration,
			aAllocation.mBuffer != VK_NULL_HANDLE ||
				aAllocation.mMemory != VK_NULL_HANDLE))
		{
			aFrame.mvRetired.push_back(aAllocation);
			aAllocation = cGpuBufferAllocation();
		}

		if(!CreateOrResizeBuffer(alSize, aUsage, aAllocation)) return false;
		if(!UploadBuffer(aAllocation.mMemory, apData, alSize))
		{
			aAllocation.mlDataGeneration = 0;
			return false;
		}
		aAllocation.mlDataGeneration = alDataGeneration;
		aAllocation.mlPreparedRecordingGeneration = alRecordingGeneration;
		return true;
	}

	void cVertexBufferVulkan::DestroyBuffer(cGpuBufferAllocation& aAllocation)
	{
		if(mpVulkanGraphics != NULL && mpVulkanGraphics->GetVulkanDevice() != VK_NULL_HANDLE)
		{
			const VkDevice lDevice = mpVulkanGraphics->GetVulkanDevice();
			if(aAllocation.mBuffer != VK_NULL_HANDLE)
				vkDestroyBuffer(lDevice, aAllocation.mBuffer, NULL);
			if(aAllocation.mMemory != VK_NULL_HANDLE)
				vkFreeMemory(lDevice, aAllocation.mMemory, NULL);
		}
		aAllocation = cGpuBufferAllocation();
	}

	void cVertexBufferVulkan::DestroyRetired(cFrameBacking& aFrame)
	{
		for(size_t i = 0; i < aFrame.mvRetired.size(); ++i)
			DestroyBuffer(aFrame.mvRetired[i]);
		aFrame.mvRetired.clear();
	}

	void cVertexBufferVulkan::DestroyGpuBuffers()
	{
		for(size_t i = 0; i < mvFrameBackings.size(); ++i)
		{
			DestroyRetired(mvFrameBackings[i]);
			DestroyBuffer(mvFrameBackings[i].mVertex);
			DestroyBuffer(mvFrameBackings[i].mIndex);
		}
		mvFrameBackings.clear();
	}

	cVertexBufferVulkan::cFrameBacking* cVertexBufferVulkan::GetCurrentFrameBacking()
	{
		if(mpVulkanGraphics == NULL) return NULL;
		cVulkanContext& context = mpVulkanGraphics->GetVulkanContext();
		if(!context.IsFrameActive()) return NULL;
		const unsigned int index = mUsageType == eVertexBufferUsageType_Static
			? 0 : context.GetCurrentFrameIndex();
		return index < mvFrameBackings.size() ? &mvFrameBackings[index] : NULL;
	}

	const cVertexBufferVulkan::cFrameBacking*
	cVertexBufferVulkan::GetCurrentFrameBacking() const
	{
		if(mpVulkanGraphics == NULL) return NULL;
		const cVulkanContext& context = mpVulkanGraphics->GetVulkanContext();
		if(!context.IsFrameActive()) return NULL;
		const unsigned int index = mUsageType == eVertexBufferUsageType_Static
			? 0 : context.GetCurrentFrameIndex();
		return index < mvFrameBackings.size() ? &mvFrameBackings[index] : NULL;
	}

	bool cVertexBufferVulkan::PrepareForDraw()
	{
		if(mpVulkanGraphics == NULL || !mbCompiled) return false;
		cVulkanContext& context = mpVulkanGraphics->GetVulkanContext();
		if(!context.IsFrameActive()) return false;

		const unsigned int backingCount = mUsageType == eVertexBufferUsageType_Static
			? 1 : context.GetFramesInFlight();
		if(backingCount == 0) return false;
		if(mvFrameBackings.empty()) mvFrameBackings.resize(backingCount);
		if(mvFrameBackings.size() != backingCount)
		{
			// The context's frame count is immutable after initialization. Treat a
			// mismatch defensively rather than orphaning potentially live buffers.
			Error("Vulkan vertex backing count changed unexpectedly for buffer %p.\n",
				static_cast<void*>(this));
			return false;
		}

		cFrameBacking* pFrame = GetCurrentFrameBacking();
		if(pFrame == NULL) return false;
		const uint64_t recordingGeneration = context.GetFrameRecordingGeneration();
		if(recordingGeneration == 0) return false;
		if(pFrame->mlRecordingGeneration != recordingGeneration)
		{
			// BeginFrame has waited this slot's fence before advancing the recording
			// generation, so allocations retired by its prior use are now reclaimable.
			DestroyRetired(*pFrame);
			pFrame->mlRecordingGeneration = recordingGeneration;
		}

		const VkDeviceSize vertexSize =
			static_cast<VkDeviceSize>(mvInterleavedData.size());
		const VkDeviceSize indexSize = static_cast<VkDeviceSize>(mvIndexArray.size()) *
			static_cast<VkDeviceSize>(sizeof(unsigned int));
		if(!PrepareBufferForDraw(*pFrame, pFrame->mVertex,
			mlVertexDataGeneration,
			mvInterleavedData.empty() ? NULL : &mvInterleavedData[0], vertexSize,
			VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, recordingGeneration))
			return false;
		if(!PrepareBufferForDraw(*pFrame, pFrame->mIndex,
			mlIndexDataGeneration,
			mvIndexArray.empty() ? NULL : &mvIndexArray[0], indexSize,
			VK_BUFFER_USAGE_INDEX_BUFFER_BIT, recordingGeneration))
			return false;

		assert(pFrame->mVertex.mlDataGeneration == mlVertexDataGeneration);
		assert(pFrame->mIndex.mlDataGeneration == mlIndexDataGeneration);
		return vertexSize == 0 || pFrame->mVertex.mBuffer != VK_NULL_HANDLE;
	}

	VkBuffer cVertexBufferVulkan::GetVulkanVertexBuffer() const
	{
		const cFrameBacking* pFrame = GetCurrentFrameBacking();
		return pFrame == NULL ? VK_NULL_HANDLE : pFrame->mVertex.mBuffer;
	}

	VkBuffer cVertexBufferVulkan::GetVulkanIndexBuffer() const
	{
		const cFrameBacking* pFrame = GetCurrentFrameBacking();
		return pFrame == NULL ? VK_NULL_HANDLE : pFrame->mIndex.mBuffer;
	}

	VkDeviceMemory cVertexBufferVulkan::GetVulkanVertexMemory() const
	{
		const cFrameBacking* pFrame = GetCurrentFrameBacking();
		return pFrame == NULL ? VK_NULL_HANDLE : pFrame->mVertex.mMemory;
	}

	VkDeviceMemory cVertexBufferVulkan::GetVulkanIndexMemory() const
	{
		const cFrameBacking* pFrame = GetCurrentFrameBacking();
		return pFrame == NULL ? VK_NULL_HANDLE : pFrame->mIndex.mMemory;
	}

	VkDeviceSize cVertexBufferVulkan::GetVulkanVertexBufferSize() const
	{
		const cFrameBacking* pFrame = GetCurrentFrameBacking();
		return pFrame == NULL ? 0 : pFrame->mVertex.mlSize;
	}

	VkDeviceSize cVertexBufferVulkan::GetVulkanIndexBufferSize() const
	{
		const cFrameBacking* pFrame = GetCurrentFrameBacking();
		return pFrame == NULL ? 0 : pFrame->mIndex.mlSize;
	}

	//////////////////////////////////////////////////////////////////////////
	// SHADOWS, TRANSFORMS, AND COPYING
	//////////////////////////////////////////////////////////////////////////

	void cVertexBufferVulkan::CreateShadowDouble(bool abUpdateData)
	{
		if(mbHasShadowDouble) return;
		cElementArray* pPosition = GetElementArray(eVertexBufferElement_Position);
		if(pPosition == NULL || pPosition->mlElementNum < 4 || pPosition->Size() == 0)
		{
			Error("Cannot create Vulkan shadow double without four-component positions.\n");
			return;
		}

		const size_t lOriginalSize = pPosition->Size();
		const size_t lVertexCount = pPosition->VertexCount();
		pPosition->Reserve(lOriginalSize * 2);
		switch(pPosition->mFormat)
		{
		case eVertexBufferElementFormat_Float:
			pPosition->mvFloatArray.resize(lOriginalSize * 2);
			std::copy(pPosition->mvFloatArray.begin(),
				pPosition->mvFloatArray.begin() + lOriginalSize,
				pPosition->mvFloatArray.begin() + lOriginalSize);
			for(size_t i = 0; i < lVertexCount; ++i)
				pPosition->mvFloatArray[(lVertexCount + i) * pPosition->mlElementNum + 3] = 0.0f;
			break;
		case eVertexBufferElementFormat_Int:
			pPosition->mvIntArray.resize(lOriginalSize * 2);
			std::copy(pPosition->mvIntArray.begin(),
				pPosition->mvIntArray.begin() + lOriginalSize,
				pPosition->mvIntArray.begin() + lOriginalSize);
			for(size_t i = 0; i < lVertexCount; ++i)
				pPosition->mvIntArray[(lVertexCount + i) * pPosition->mlElementNum + 3] = 0;
			break;
		case eVertexBufferElementFormat_Byte:
			pPosition->mvByteArray.resize(lOriginalSize * 2);
			std::copy(pPosition->mvByteArray.begin(),
				pPosition->mvByteArray.begin() + lOriginalSize,
				pPosition->mvByteArray.begin() + lOriginalSize);
			for(size_t i = 0; i < lVertexCount; ++i)
				pPosition->mvByteArray[(lVertexCount + i) * pPosition->mlElementNum + 3] = 0;
			break;
		default:
			return;
		}

		mbHasShadowDouble = true;
		mbCompiled = false;
		if(abUpdateData)
			UpdateData(eVertexElementFlag_Position, false);
	}

	void cVertexBufferVulkan::Transform(const cMatrixf& a_mtxTransform)
	{
		cElementArray* pPosition = GetElementArray(eVertexBufferElement_Position);
		if(pPosition == NULL || pPosition->mFormat != eVertexBufferElementFormat_Float ||
		   pPosition->mlElementNum < 3 || pPosition->mvFloatArray.empty())
		{
			Warning("Cannot transform Vulkan vertex buffer without float positions.\n");
			return;
		}

		cElementArray* pNormal = GetElementArray(eVertexBufferElement_Normal);
		if(pNormal != NULL &&
		   (pNormal->mFormat != eVertexBufferElementFormat_Float || pNormal->mlElementNum < 3))
			pNormal = NULL;
		cElementArray* pTangent = GetElementArray(eVertexBufferElement_Texture1Tangent);
		if(pTangent != NULL &&
		   (pTangent->mFormat != eVertexBufferElementFormat_Float || pTangent->mlElementNum < 3))
			pTangent = NULL;

		const int lVertexNum = GetVertexNum();
		const int lPositionStride = pPosition->mlElementNum;
		const cMatrixf mtxRotation = a_mtxTransform.GetRotation();
		const cMatrixf mtxNormalRotation = cMath::MatrixInverse(mtxRotation).GetTranspose();

		for(int i = 0; i < lVertexNum; ++i)
		{
			float* pPos = &pPosition->mvFloatArray[static_cast<size_t>(i) * lPositionStride];
			const cVector3f vPosition = cMath::MatrixMul(
				a_mtxTransform, cVector3f(pPos[0], pPos[1], pPos[2]));
			pPos[0] = vPosition.x;
			pPos[1] = vPosition.y;
			pPos[2] = vPosition.z;
			if(mbHasShadowDouble)
			{
				float* pShadow = &pPosition->mvFloatArray[
					static_cast<size_t>(lVertexNum + i) * lPositionStride];
				pShadow[0] = vPosition.x;
				pShadow[1] = vPosition.y;
				pShadow[2] = vPosition.z;
			}

			if(pNormal != NULL && i < static_cast<int>(pNormal->VertexCount()))
			{
				float* pValue = &pNormal->mvFloatArray[
					static_cast<size_t>(i) * pNormal->mlElementNum];
				cVector3f vNormal = cMath::MatrixMul3x3(
					mtxNormalRotation, cVector3f(pValue[0], pValue[1], pValue[2]));
				vNormal.Normalize();
				pValue[0] = vNormal.x;
				pValue[1] = vNormal.y;
				pValue[2] = vNormal.z;
			}

			if(pTangent != NULL && i < static_cast<int>(pTangent->VertexCount()))
			{
				float* pValue = &pTangent->mvFloatArray[
					static_cast<size_t>(i) * pTangent->mlElementNum];
				cVector3f vTangent = cMath::MatrixMul3x3(
					mtxRotation, cVector3f(pValue[0], pValue[1], pValue[2]));
				vTangent.Normalize();
				pValue[0] = vTangent.x;
				pValue[1] = vTangent.y;
				pValue[2] = vTangent.z;
			}
		}

		tVertexElementFlag lFlags = eVertexElementFlag_Position;
		if(pNormal != NULL) lFlags |= eVertexElementFlag_Normal;
		if(pTangent != NULL) lFlags |= eVertexElementFlag_Texture1;
		UpdateData(lFlags, false);
	}

	iVertexBuffer* cVertexBufferVulkan::CreateCopy(
		eVertexBufferType aType, eVertexBufferUsageType aUsageType,
		tVertexElementFlag alVtxToCopy)
	{
		if(alVtxToCopy == eFlagBit_All) alVtxToCopy = mVertexFlags;
		cVertexBufferVulkan* pCopy = hplNew(cVertexBufferVulkan,
			(mpVulkanGraphics, aType, mDrawType, aUsageType,
			 GetVertexNum(), GetIndexNum()));

		for(size_t i = 0; i < mvElementArrays.size(); ++i)
		{
			const cElementArray* pSource = mvElementArrays[i];
			if((pSource->mFlag & alVtxToCopy) == 0) continue;
			pCopy->CreateElementArray(pSource->mType, pSource->mFormat,
				pSource->mlElementNum, pSource->mlProgramVarIndex);
			cElementArray* pDestination = pCopy->GetElementArray(pSource->mType);
			if(pDestination == NULL) continue;
			pDestination->mvFloatArray = pSource->mvFloatArray;
			pDestination->mvIntArray = pSource->mvIntArray;
			pDestination->mvByteArray = pSource->mvByteArray;
		}

		pCopy->mvIndexArray = mvIndexArray;
		pCopy->mbTangents = mbTangents &&
			pCopy->GetElementArray(eVertexBufferElement_Texture1Tangent) != NULL;
		pCopy->mbHasShadowDouble = mbHasShadowDouble &&
			pCopy->GetElementArray(eVertexBufferElement_Position) != NULL;
		pCopy->mlElementNum = mlElementNum;
		if(!pCopy->Compile(0))
		{
			hplDelete(pCopy);
			return NULL;
		}
		return pCopy;
	}

	//////////////////////////////////////////////////////////////////////////
	// DRAWING AND ACCESSORS
	//////////////////////////////////////////////////////////////////////////

	void cVertexBufferVulkan::Draw(eVertexBufferDrawType aDrawType)
	{
		if(mpVulkanGraphics == NULL) return;
		const eVertexBufferDrawType drawType =
			aDrawType == eVertexBufferDrawType_LastEnum ? mDrawType : aDrawType;
		mpVulkanGraphics->DrawVertexBuffer(this, drawType, NULL, 0);
	}

	void cVertexBufferVulkan::DrawIndices(
		unsigned int* apIndices, int alCount, eVertexBufferDrawType aDrawType)
	{
		if(mpVulkanGraphics == NULL || apIndices == NULL || alCount <= 0) return;
		const eVertexBufferDrawType drawType =
			aDrawType == eVertexBufferDrawType_LastEnum ? mDrawType : aDrawType;
		mpVulkanGraphics->DrawVertexBuffer(this, drawType, apIndices, alCount);
	}

	void cVertexBufferVulkan::Bind()
	{
		if(mpVulkanGraphics) mpVulkanGraphics->SetBoundVertexBuffer(this);
	}

	void cVertexBufferVulkan::UnBind()
	{
		if(mpVulkanGraphics) mpVulkanGraphics->SetBoundVertexBuffer(NULL);
	}

	int cVertexBufferVulkan::GetElementNum(eVertexBufferElement aElement)
	{
		const cElementArray* pElement = GetElementArray(aElement);
		return pElement == NULL ? 0 : pElement->mlElementNum;
	}

	eVertexBufferElementFormat cVertexBufferVulkan::GetElementFormat(
		eVertexBufferElement aElement)
	{
		const cElementArray* pElement = GetElementArray(aElement);
		return pElement == NULL ? eVertexBufferElementFormat_LastEnum : pElement->mFormat;
	}

	int cVertexBufferVulkan::GetElementProgramVarIndex(eVertexBufferElement aElement)
	{
		const cElementArray* pElement = GetElementArray(aElement);
		return pElement == NULL ? 0 : pElement->mlProgramVarIndex;
	}

	float* cVertexBufferVulkan::GetFloatArray(eVertexBufferElement aElement)
	{
		cElementArray* pElement = GetElementArray(aElement);
		if(pElement == NULL || pElement->mFormat != eVertexBufferElementFormat_Float ||
		   pElement->mvFloatArray.empty()) return NULL;
		return &pElement->mvFloatArray[0];
	}

	int* cVertexBufferVulkan::GetIntArray(eVertexBufferElement aElement)
	{
		cElementArray* pElement = GetElementArray(aElement);
		if(pElement == NULL || pElement->mFormat != eVertexBufferElementFormat_Int ||
		   pElement->mvIntArray.empty()) return NULL;
		return &pElement->mvIntArray[0];
	}

	unsigned char* cVertexBufferVulkan::GetByteArray(eVertexBufferElement aElement)
	{
		cElementArray* pElement = GetElementArray(aElement);
		if(pElement == NULL || pElement->mFormat != eVertexBufferElementFormat_Byte ||
		   pElement->mvByteArray.empty()) return NULL;
		return &pElement->mvByteArray[0];
	}

	unsigned int* cVertexBufferVulkan::GetIndices()
	{
		return mvIndexArray.empty() ? NULL : &mvIndexArray[0];
	}

	int cVertexBufferVulkan::GetVertexNum()
	{
		const cElementArray* pPosition = GetElementArray(eVertexBufferElement_Position);
		if(pPosition == NULL || pPosition->mlElementNum <= 0) return 0;
		const int lVertexNum = static_cast<int>(pPosition->VertexCount());
		return mbHasShadowDouble ? lVertexNum / 2 : lVertexNum;
	}

	int cVertexBufferVulkan::GetIndexNum()
	{
		return static_cast<int>(mvIndexArray.size());
	}

	int cVertexBufferVulkan::GetDrawIndexCount() const
	{
		const int lIndexCount = static_cast<int>(mvIndexArray.size());
		return mlElementNum < 0 ? lIndexCount : std::min(mlElementNum, lIndexCount);
	}

	void cVertexBufferVulkan::ResizeArray(eVertexBufferElement aElement, int alSize)
	{
		cElementArray* pElement = GetElementArray(aElement);
		if(pElement == NULL || alSize < 0) return;
		pElement->Resize(static_cast<size_t>(alSize));
		mbCompiled = false;
	}

	void cVertexBufferVulkan::ResizeIndices(int alSize)
	{
		if(alSize < 0) return;
		mvIndexArray.resize(static_cast<size_t>(alSize));
		mbCompiled = false;
	}

	cVertexBufferVulkan::cElementArray* cVertexBufferVulkan::GetElementArray(
		eVertexBufferElement aElement)
	{
		if(aElement < 0 || aElement >= eVertexBufferElement_LastEnum) return NULL;
		const int lIndex = mvElementArrayIndex[aElement];
		return lIndex < 0 ? NULL : mvElementArrays[static_cast<size_t>(lIndex)];
	}

	const cVertexBufferVulkan::cElementArray* cVertexBufferVulkan::GetElementArray(
		eVertexBufferElement aElement) const
	{
		if(aElement < 0 || aElement >= eVertexBufferElement_LastEnum) return NULL;
		const int lIndex = mvElementArrayIndex[aElement];
		return lIndex < 0 ? NULL : mvElementArrays[static_cast<size_t>(lIndex)];
	}

	const cVulkanVertexElementLayout* cVertexBufferVulkan::GetVulkanElementLayout(
		eVertexBufferElement aElement) const
	{
		for(size_t i = 0; i < mvElementLayouts.size(); ++i)
			if(mvElementLayouts[i].mElement == aElement) return &mvElementLayouts[i];
		return NULL;
	}

	const unsigned char* cVertexBufferVulkan::GetInterleavedData() const
	{
		return mvInterleavedData.empty() ? NULL : &mvInterleavedData[0];
	}

	unsigned int cVertexBufferVulkan::GetVulkanLocation(eVertexBufferElement aElement)
	{
		switch(aElement)
		{
		case eVertexBufferElement_Position:        return 0;
		case eVertexBufferElement_Normal:          return 1;
		case eVertexBufferElement_Color0:          return 2;
		case eVertexBufferElement_Color1:          return 3;
		case eVertexBufferElement_Texture0:        return 4;
		case eVertexBufferElement_Texture1Tangent: return 5;
		case eVertexBufferElement_Texture1:        return 5;
		case eVertexBufferElement_Texture2:        return 6;
		case eVertexBufferElement_Texture3:        return 7;
		case eVertexBufferElement_Texture4:        return 8;
		case eVertexBufferElement_User0:           return 9;
		case eVertexBufferElement_User1:           return 10;
		case eVertexBufferElement_User2:           return 11;
		case eVertexBufferElement_User3:           return 12;
		default:                                   return 0;
		}
	}

	VkFormat cVertexBufferVulkan::GetVulkanFormat(
		eVertexBufferElement aElement, eVertexBufferElementFormat aFormat,
		int alElementNum, bool* apNormalized)
	{
		if(apNormalized) *apNormalized = false;
		if(alElementNum < 1 || alElementNum > 4) return VK_FORMAT_UNDEFINED;

		if(aFormat == eVertexBufferElementFormat_Float)
		{
			const VkFormat formats[4] = {
				VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32G32_SFLOAT,
				VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT
			};
			return formats[alElementNum - 1];
		}
		if(aFormat == eVertexBufferElementFormat_Int)
		{
			const VkFormat formats[4] = {
				VK_FORMAT_R32_SINT, VK_FORMAT_R32G32_SINT,
				VK_FORMAT_R32G32B32_SINT, VK_FORMAT_R32G32B32A32_SINT
			};
			return formats[alElementNum - 1];
		}
		if(aFormat == eVertexBufferElementFormat_Byte)
		{
			const bool bNormalized = IsColorElement(aElement);
			if(apNormalized) *apNormalized = bNormalized;
			if(bNormalized)
			{
				const VkFormat formats[4] = {
					VK_FORMAT_R8_UNORM, VK_FORMAT_R8G8_UNORM,
					VK_FORMAT_R8G8B8_UNORM, VK_FORMAT_R8G8B8A8_UNORM
				};
				return formats[alElementNum - 1];
			}
			const VkFormat formats[4] = {
				VK_FORMAT_R8_UINT, VK_FORMAT_R8G8_UINT,
				VK_FORMAT_R8G8B8_UINT, VK_FORMAT_R8G8B8A8_UINT
			};
			return formats[alElementNum - 1];
		}
		return VK_FORMAT_UNDEFINED;
	}

}
