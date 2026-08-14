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

#include "impl/DepthStencilBufferVulkan.h"

#include "impl/LowLevelGraphicsVulkan.h"
#include "system/LowLevelSystem.h"

#include <cstring>
#include <limits>

namespace hpl {

	namespace {

		bool SupportsDepthStencilAttachment(VkPhysicalDevice aPhysicalDevice, VkFormat aFormat)
		{
			VkFormatProperties properties;
			vkGetPhysicalDeviceFormatProperties(aPhysicalDevice, aFormat, &properties);
			return (properties.optimalTilingFeatures &
				VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0;
		}

		VkFormat SelectDepthStencilFormat(VkPhysicalDevice aPhysicalDevice,
			int alDepthBits, int alStencilBits, int& alActualDepthBits,
			int& alActualStencilBits)
		{
			alActualDepthBits = 0;
			alActualStencilBits = 0;

			if (alDepthBits <= 0 && alStencilBits <= 0) return VK_FORMAT_UNDEFINED;

			if (alStencilBits > 0 && alStencilBits != 8)
			{
				Error("[Vulkan] Vulkan exposes only an 8-bit standalone/packed stencil format; %d stencil bits were requested.\n",
					alStencilBits);
				return VK_FORMAT_UNDEFINED;
			}

			if (alDepthBits > 0 && alStencilBits > 0)
			{
				if (alDepthBits <= 24 &&
					SupportsDepthStencilAttachment(aPhysicalDevice, VK_FORMAT_D24_UNORM_S8_UINT))
				{
					alActualDepthBits = 24;
					alActualStencilBits = 8;
					return VK_FORMAT_D24_UNORM_S8_UINT;
				}
				if (SupportsDepthStencilAttachment(aPhysicalDevice, VK_FORMAT_D32_SFLOAT_S8_UINT))
				{
					alActualDepthBits = 32;
					alActualStencilBits = 8;
					return VK_FORMAT_D32_SFLOAT_S8_UINT;
				}
				return VK_FORMAT_UNDEFINED;
			}

			if (alStencilBits > 0)
			{
				if (SupportsDepthStencilAttachment(aPhysicalDevice, VK_FORMAT_S8_UINT))
				{
					alActualStencilBits = 8;
					return VK_FORMAT_S8_UINT;
				}
				return VK_FORMAT_UNDEFINED;
			}

			if (alDepthBits <= 16 &&
				SupportsDepthStencilAttachment(aPhysicalDevice, VK_FORMAT_D16_UNORM))
			{
				alActualDepthBits = 16;
				return VK_FORMAT_D16_UNORM;
			}
			if (alDepthBits <= 24 &&
				SupportsDepthStencilAttachment(aPhysicalDevice, VK_FORMAT_X8_D24_UNORM_PACK32))
			{
				alActualDepthBits = 24;
				return VK_FORMAT_X8_D24_UNORM_PACK32;
			}
			if (SupportsDepthStencilAttachment(aPhysicalDevice, VK_FORMAT_D32_SFLOAT))
			{
				alActualDepthBits = 32;
				return VK_FORMAT_D32_SFLOAT;
			}
			return VK_FORMAT_UNDEFINED;
		}

	}

	cDepthStencilBufferVulkan::cDepthStencilBufferVulkan(
		const cVector2l& avSize, int alDepthBits, int alStencilBits,
		cLowLevelGraphicsVulkan* apLowLevelGraphics)
		: iDepthStencilBuffer(avSize, alDepthBits, alStencilBits),
		  mpVulkanGraphics(NULL), mImage(VK_NULL_HANDLE),
		  mMemory(VK_NULL_HANDLE), mImageView(VK_NULL_HANDLE),
		  mFormat(VK_FORMAT_UNDEFINED), mLayout(VK_IMAGE_LAYOUT_UNDEFINED),
		  mAspectMask(0)
	{
		Initialize(apLowLevelGraphics);
	}

	cDepthStencilBufferVulkan::cDepthStencilBufferVulkan(
		cLowLevelGraphicsVulkan* apLowLevelGraphics, const cVector2l& avSize,
		int alDepthBits, int alStencilBits)
		: iDepthStencilBuffer(avSize, alDepthBits, alStencilBits),
		  mpVulkanGraphics(NULL), mImage(VK_NULL_HANDLE),
		  mMemory(VK_NULL_HANDLE), mImageView(VK_NULL_HANDLE),
		  mFormat(VK_FORMAT_UNDEFINED), mLayout(VK_IMAGE_LAYOUT_UNDEFINED),
		  mAspectMask(0)
	{
		Initialize(apLowLevelGraphics);
	}

	void cDepthStencilBufferVulkan::Initialize(cLowLevelGraphicsVulkan* apLowLevelGraphics)
	{
		mpVulkanGraphics = apLowLevelGraphics;
		if (mpVulkanGraphics == NULL ||
			mpVulkanGraphics->GetVulkanDevice() == VK_NULL_HANDLE ||
			mpVulkanGraphics->GetVulkanPhysicalDevice() == VK_NULL_HANDLE)
		{
			Error("[Vulkan] Cannot create a depth/stencil buffer without a Vulkan device.\n");
			return;
		}
		if (mvSize.x <= 0 || mvSize.y <= 0)
		{
			Error("[Vulkan] Invalid depth/stencil buffer size %dx%d.\n", mvSize.x, mvSize.y);
			return;
		}

		int actualDepthBits = 0;
		int actualStencilBits = 0;
		mFormat = SelectDepthStencilFormat(mpVulkanGraphics->GetVulkanPhysicalDevice(),
			mlDepthBits, mlStencilBits, actualDepthBits, actualStencilBits);
		if (mFormat == VK_FORMAT_UNDEFINED)
		{
			Error("[Vulkan] No supported attachment format satisfies depth=%d, stencil=%d.\n",
				mlDepthBits, mlStencilBits);
			return;
		}

		if (actualDepthBits != mlDepthBits || actualStencilBits != mlStencilBits)
		{
			Log("[Vulkan] Depth/stencil request %d/%d uses supported %d/%d-bit format %d.\n",
				mlDepthBits, mlStencilBits, actualDepthBits, actualStencilBits, (int)mFormat);
		}
		mlDepthBits = actualDepthBits;
		mlStencilBits = actualStencilBits;
		if (mlDepthBits > 0) mAspectMask |= VK_IMAGE_ASPECT_DEPTH_BIT;
		if (mlStencilBits > 0) mAspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;

		VkImageFormatProperties imageProperties;
		VkResult result = vkGetPhysicalDeviceImageFormatProperties(
			mpVulkanGraphics->GetVulkanPhysicalDevice(), mFormat,
			VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
			VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
				VK_IMAGE_USAGE_TRANSFER_DST_BIT,
			0, &imageProperties);
		if (result != VK_SUCCESS ||
			static_cast<unsigned int>(mvSize.x) > imageProperties.maxExtent.width ||
			static_cast<unsigned int>(mvSize.y) > imageProperties.maxExtent.height)
		{
			Error("[Vulkan] Depth/stencil format %d cannot create a %dx%d attachment with clear-transfer usage (%d).\n",
				(int)mFormat, mvSize.x, mvSize.y, (int)result);
			mFormat = VK_FORMAT_UNDEFINED;
			mAspectMask = 0;
			return;
		}

		const VkDevice device = mpVulkanGraphics->GetVulkanDevice();
		VkImageCreateInfo imageInfo;
		std::memset(&imageInfo, 0, sizeof(imageInfo));
		imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
		imageInfo.imageType = VK_IMAGE_TYPE_2D;
		imageInfo.format = mFormat;
		imageInfo.extent.width = static_cast<unsigned int>(mvSize.x);
		imageInfo.extent.height = static_cast<unsigned int>(mvSize.y);
		imageInfo.extent.depth = 1;
		imageInfo.mipLevels = 1;
		imageInfo.arrayLayers = 1;
		imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
		imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
		imageInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
			VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

		result = vkCreateImage(device, &imageInfo, NULL, &mImage);
		if (result != VK_SUCCESS)
		{
			Error("[Vulkan] vkCreateImage for %dx%d depth/stencil buffer failed (%d).\n",
				mvSize.x, mvSize.y, (int)result);
			mImage = VK_NULL_HANDLE;
			return;
		}

		VkMemoryRequirements requirements;
		vkGetImageMemoryRequirements(device, mImage, &requirements);
		const unsigned int memoryType = mpVulkanGraphics->FindMemoryType(
			requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		if (memoryType == std::numeric_limits<unsigned int>::max())
		{
			Error("[Vulkan] No device-local memory type is available for the depth/stencil buffer.\n");
			DestroyResources();
			return;
		}

		VkMemoryAllocateInfo allocationInfo;
		std::memset(&allocationInfo, 0, sizeof(allocationInfo));
		allocationInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		allocationInfo.allocationSize = requirements.size;
		allocationInfo.memoryTypeIndex = memoryType;
		result = vkAllocateMemory(device, &allocationInfo, NULL, &mMemory);
		if (result != VK_SUCCESS)
		{
			Error("[Vulkan] Could not allocate %llu bytes for the depth/stencil buffer (%d).\n",
				static_cast<unsigned long long>(requirements.size), (int)result);
			DestroyResources();
			return;
		}
		result = vkBindImageMemory(device, mImage, mMemory, 0);
		if (result != VK_SUCCESS)
		{
			Error("[Vulkan] vkBindImageMemory for the depth/stencil buffer failed (%d).\n",
				(int)result);
			DestroyResources();
			return;
		}

		VkImageViewCreateInfo viewInfo;
		std::memset(&viewInfo, 0, sizeof(viewInfo));
		viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		viewInfo.image = mImage;
		viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
		viewInfo.format = mFormat;
		viewInfo.subresourceRange.aspectMask = mAspectMask;
		viewInfo.subresourceRange.levelCount = 1;
		viewInfo.subresourceRange.layerCount = 1;
		result = vkCreateImageView(device, &viewInfo, NULL, &mImageView);
		if (result != VK_SUCCESS)
		{
			Error("[Vulkan] vkCreateImageView for the depth/stencil buffer failed (%d).\n",
				(int)result);
			DestroyResources();
			return;
		}

		const VkImageLayout oldLayout = mLayout;
		const bool submitted = mpVulkanGraphics->ImmediateSubmit(
			[this](VkCommandBuffer aCommandBuffer) {
				TransitionLayout(aCommandBuffer,
					VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
					VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
					VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
						VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
					0, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
						VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
			});
		if (!submitted)
		{
			mLayout = oldLayout;
			Error("[Vulkan] Initial depth/stencil layout transition failed.\n");
			DestroyResources();
			return;
		}

		Log("[Vulkan] Created %dx%d depth/stencil attachment, format %d, aspects 0x%x.\n",
			mvSize.x, mvSize.y, (int)mFormat, (unsigned int)mAspectMask);
	}

	cDepthStencilBufferVulkan::~cDepthStencilBufferVulkan()
	{
		if (mpVulkanGraphics != NULL &&
			mpVulkanGraphics->GetVulkanDevice() != VK_NULL_HANDLE && IsValid())
			mpVulkanGraphics->WaitDeviceIdle();
		DestroyResources();
	}

	void cDepthStencilBufferVulkan::DestroyResources()
	{
		if (mpVulkanGraphics != NULL)
		{
			const VkDevice device = mpVulkanGraphics->GetVulkanDevice();
			if (device != VK_NULL_HANDLE)
			{
				if (mImageView != VK_NULL_HANDLE) vkDestroyImageView(device, mImageView, NULL);
				if (mImage != VK_NULL_HANDLE) vkDestroyImage(device, mImage, NULL);
				if (mMemory != VK_NULL_HANDLE) vkFreeMemory(device, mMemory, NULL);
			}
		}
		mImageView = VK_NULL_HANDLE;
		mImage = VK_NULL_HANDLE;
		mMemory = VK_NULL_HANDLE;
		mFormat = VK_FORMAT_UNDEFINED;
		mLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		mAspectMask = 0;
	}

	bool cDepthStencilBufferVulkan::TransitionLayout(
		VkCommandBuffer aCommandBuffer, VkImageLayout aNewLayout,
		VkPipelineStageFlags aSourceStage, VkPipelineStageFlags aDestinationStage,
		VkAccessFlags aSourceAccess, VkAccessFlags aDestinationAccess)
	{
		if (aCommandBuffer == VK_NULL_HANDLE || mImage == VK_NULL_HANDLE)
		{
			Error("[Vulkan] Cannot transition an invalid depth/stencil image.\n");
			return false;
		}
		if(mLayout == aNewLayout &&
		   (mLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL ||
			mLayout == VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL ||
			mLayout == VK_IMAGE_LAYOUT_STENCIL_ATTACHMENT_OPTIMAL))
		{
			// Same-layout attachment reuse still needs a dependency between
			// dynamic-rendering scopes and between queue submissions.
			aSourceStage = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
				VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
			aSourceAccess = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
				VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
		}

		VkImageMemoryBarrier barrier;
		std::memset(&barrier, 0, sizeof(barrier));
		barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		barrier.srcAccessMask = aSourceAccess;
		barrier.dstAccessMask = aDestinationAccess;
		barrier.oldLayout = mLayout;
		barrier.newLayout = aNewLayout;
		barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.image = mImage;
		barrier.subresourceRange.aspectMask = mAspectMask;
		barrier.subresourceRange.levelCount = 1;
		barrier.subresourceRange.layerCount = 1;
		vkCmdPipelineBarrier(aCommandBuffer, aSourceStage, aDestinationStage,
			0, 0, NULL, 0, NULL, 1, &barrier);
		mLayout = aNewLayout;
		return true;
	}

	bool cDepthStencilBufferVulkan::IsValid() const
	{
		return mImage != VK_NULL_HANDLE && mMemory != VK_NULL_HANDLE &&
			mImageView != VK_NULL_HANDLE && mFormat != VK_FORMAT_UNDEFINED;
	}

	VkImage cDepthStencilBufferVulkan::GetVulkanImage() const { return mImage; }
	VkImageView cDepthStencilBufferVulkan::GetVulkanImageView() const { return mImageView; }
	VkFormat cDepthStencilBufferVulkan::GetVulkanFormat() const { return mFormat; }
	VkImageLayout cDepthStencilBufferVulkan::GetVulkanImageLayout() const { return mLayout; }
	void cDepthStencilBufferVulkan::SetVulkanImageLayout(VkImageLayout aLayout) { mLayout = aLayout; }
	VkImageAspectFlags cDepthStencilBufferVulkan::GetVulkanAspectMask() const { return mAspectMask; }

}
