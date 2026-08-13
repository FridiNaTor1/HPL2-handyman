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

#ifndef HPL_DEPTH_STENCIL_BUFFER_VULKAN_H
#define HPL_DEPTH_STENCIL_BUFFER_VULKAN_H

#include "graphics/FrameBuffer.h"

#include <vulkan/vulkan.h>

namespace hpl {

	class cLowLevelGraphicsVulkan;

	/** Vulkan image replacing HPL2's OpenGL depth/stencil renderbuffer. */
	class cDepthStencilBufferVulkan : public iDepthStencilBuffer
	{
	public:
		cDepthStencilBufferVulkan(const cVector2l& avSize, int alDepthBits,
			int alStencilBits, cLowLevelGraphicsVulkan* apLowLevelGraphics);
		cDepthStencilBufferVulkan(cLowLevelGraphicsVulkan* apLowLevelGraphics,
			const cVector2l& avSize, int alDepthBits, int alStencilBits);
		~cDepthStencilBufferVulkan();

		bool IsValid() const;
		VkImage GetVulkanImage() const;
		VkImageView GetVulkanImageView() const;
		VkFormat GetVulkanFormat() const;
		VkImageLayout GetVulkanImageLayout() const;
		void SetVulkanImageLayout(VkImageLayout aLayout);
		VkImageAspectFlags GetVulkanAspectMask() const;

		bool TransitionLayout(VkCommandBuffer aCommandBuffer,
			VkImageLayout aNewLayout,
			VkPipelineStageFlags aSourceStage,
			VkPipelineStageFlags aDestinationStage,
			VkAccessFlags aSourceAccess,
			VkAccessFlags aDestinationAccess);

	private:
		cDepthStencilBufferVulkan(const cDepthStencilBufferVulkan&);
		cDepthStencilBufferVulkan& operator=(const cDepthStencilBufferVulkan&);

		void Initialize(cLowLevelGraphicsVulkan* apLowLevelGraphics);
		void DestroyResources();

		cLowLevelGraphicsVulkan* mpVulkanGraphics;
		VkImage mImage;
		VkDeviceMemory mMemory;
		VkImageView mImageView;
		VkFormat mFormat;
		VkImageLayout mLayout;
		VkImageAspectFlags mAspectMask;
	};
}

#endif // HPL_DEPTH_STENCIL_BUFFER_VULKAN_H
